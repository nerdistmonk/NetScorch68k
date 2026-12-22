/* mkgopher: gopher:// URLs (RFC 1436).
 *
 * gopher://host[:port]/<type><selector> sends the selector and shows what
 * comes back by its item type: menus (1, and 7 searches) become a page of
 * links with the gopher icons, text (0) is shown as plain text, HTML (h) and
 * images (g, I) are shown, and anything else goes to the browser as its
 * extension's type, so binaries are downloaded. A search item without a query
 * asks for one with <ISINDEX>, which comes back as ...?words.
 *
 * gophers:// is the same over TLS, on the same default port. There's no
 * standard for it: a menu's links to its own host and port stay gophers://,
 * and links to other servers are plain gopher://.
 */
#include "xp.h"
#include "plstr.h"
#include "prerror.h"
#include "prmem.h"
#include "netutils.h"
#include "mkselect.h"
#include "mktcp.h"
#include "mkgeturl.h"
#include "mkstream.h"
#include "mkformat.h"
#include "mkparse.h"
#include "merrors.h"
#include "mkgopher.h"
#include "ssl.h"
#include "tlsio.h"

#include "xpgetstr.h"
extern int XP_HTML_GOPHER_INDEX;
extern int XP_PROGRESS_WAITREPLY_GOTHER;
extern int MK_OUT_OF_MEMORY;
extern int MK_MALFORMED_URL_ERROR;
extern int MK_TCP_READ_ERROR;
extern int MK_TCP_WRITE_ERROR;
extern int MK_ZERO_LENGTH_FILE;
extern int MK_TLS_CERT_UNTRUSTED;
extern int MK_TLS_CERT_WRONG_NAME;
extern int MK_TLS_CERT_EXPIRED;
extern int MK_TLS_CERT_BAD;

#define GOPHER_PORT 70
/* Longest line kept from a menu or text item; the rest of a longer line is
 * shown as further lines. */
#define GOPHER_LINE_MAX 4096

typedef enum {
	GOPHER_START_CONNECT,
	GOPHER_FINISH_CONNECT,
	GOPHER_START_TLS,
	GOPHER_TLS_HANDSHAKE,
	GOPHER_SEND_REQUEST,
	GOPHER_SETUP_STREAM,
	GOPHER_SEARCH_PROMPT,
	GOPHER_READ,
	GOPHER_DONE,
	GOPHER_ERROR_DONE,
	GOPHER_FREE
} GopherState;

/* How the reply is read. */
typedef enum {
	GOPHER_MENU,	/* item lines, made into HTML */
	GOPHER_TEXT,	/* lines ending at a lone ".", shown as text */
	GOPHER_RAW	/* bytes until the server closes */
} GopherMode;

typedef struct {
	GopherState next_state;
	GopherMode mode;
	char type;
	Bool secure;		/* gophers: */
	char *hostport;		/* the URL's host[:port] */
	char *selector;		/* unescaped */
	char *query;		/* unescaped search words, or NULL */
	PRFileDesc *sock;
	TCP_ConData *tcp_con_data;
	NET_StreamClass *stream;
	Bool pause_for_read;
	Bool destroy_graph_progress;
	Bool got_data;
	Bool held_dot;		/* a "." line that ends a text item if last */
	Bool done_menu;		/* the menu's "." line has been seen */
	char line[GOPHER_LINE_MAX + 1];
	int32 line_len;
	char *out;		/* HTML or text waiting to go to the stream */
	int32 out_len;
	int32 out_size;
} GopherConData;

#define CE_URL_S ce->URL_s
#define CE_STATUS ce->status
#define CE_WINDOW_ID ce->window_id

static int32 net_ProcessGopher(ActiveEntry *ce);

static int gopher_out(GopherConData *cd, const char *s, int32 len)
{
	if (cd->out_len + len + 1 > cd->out_size) {
		int32 size = cd->out_size ? cd->out_size : 1024;
		char *p;

		while (size < cd->out_len + len + 1)
			size *= 2;
		p = (char *)PR_Realloc(cd->out, size);
		if (!p)
			return MK_OUT_OF_MEMORY;
		cd->out = p;
		cd->out_size = size;
	}
	memcpy(cd->out + cd->out_len, s, len);
	cd->out_len += len;
	return 0;
}

static int gopher_puts(GopherConData *cd, const char *s)
{
	return gopher_out(cd, s, PL_strlen(s));
}

static int gopher_puts_html(GopherConData *cd, const char *s)
{
	char *h = NET_EscapeHTML(s);
	int status;

	if (!h)
		return MK_OUT_OF_MEMORY;
	status = gopher_puts(cd, h);
	PR_Free(h);
	return status;
}

static int gopher_flush(GopherConData *cd)
{
	int status = 0;

	if (cd->out_len > 0)
		status = (*cd->stream->put_block)(cd->stream, cd->out,
						  cd->out_len);
	cd->out_len = 0;
	return status;
}

/* The content type for an item of this type, from its selector's extension
 * where the type alone doesn't say. */
static void gopher_content_type(GopherConData *cd, URL_Struct *URL_s)
{
	NET_cinfo *ci = NET_cinfo_find_type(cd->selector);
	const char *ext = ci && !ci->is_default ? ci->type : NULL;
	const char *type;

	cd->mode = GOPHER_RAW;
	switch (cd->type) {
	case '1':
	case '7':
		cd->mode = GOPHER_MENU;
		type = TEXT_HTML;
		break;
	case '0':
		cd->mode = GOPHER_TEXT;
		type = TEXT_PLAIN;
		break;
	case 'h':
		type = TEXT_HTML;
		break;
	case 'g':
		type = IMAGE_GIF;
		break;
	case 'I':
	case ':':
		/* The image library works out an unlabelled image. */
		type = ext && !PL_strncasecmp(ext, "image/", 6) ? ext
								 : IMAGE_GIF;
		break;
	case '4':
		type = "application/mac-binhex40";
		break;
	case '6':
	case 'M':
		type = TEXT_PLAIN;
		break;
	case 'P':
		type = "application/pdf";
		break;
	case '5':
	case '9':
	case 'd':
	case 's':
	case ';':
	case '<':
		type = ext ? ext : APPLICATION_OCTET_STREAM;
		break;
	default:
		type = ext ? ext : TEXT_PLAIN;
		break;
	}
	StrAllocCopy(URL_s->content_type, type);
}

/* Splits gopher://host[:port]/<type><selector>[?query] into cd. */
static int gopher_parse_url(GopherConData *cd, const char *address)
{
	const char *p = PL_strstr(address, "://");
	char *path, *q, *tab;

	if (!p)
		return MK_MALFORMED_URL_ERROR;
	cd->secure = !PL_strncasecmp(address, "gophers:", 8);
	cd->hostport = NET_ParseURL(address, GET_HOST_PART);
	if (!cd->hostport)
		return MK_OUT_OF_MEMORY;
	p = PL_strchr(p + 3, '/');
	cd->type = '1';
	if (!p || !p[1]) {
		StrAllocCopy(cd->selector, "");
		return cd->selector ? 0 : MK_OUT_OF_MEMORY;
	}
	cd->type = p[1];
	path = PL_strdup(p + 2);
	if (!path)
		return MK_OUT_OF_MEMORY;
	q = PL_strchr(path, '#');
	if (q)
		*q = '\0';
	/* A search's words come as ?words from <ISINDEX>. */
	if (cd->type == '7' && (q = PL_strchr(path, '?')) != NULL) {
		char *w;

		*q++ = '\0';
		for (w = q; *w; w++)
			if (*w == '+')
				*w = ' ';
		NET_UnEscape(q);
		cd->query = PL_strdup(q);
		if (!cd->query) {
			PR_Free(path);
			return MK_OUT_OF_MEMORY;
		}
	}
	NET_UnEscape(path);
	/* Or as selector%09words, as the RFC's URL form has it. */
	if (cd->type == '7' && !cd->query &&
	    (tab = PL_strchr(path, '\t')) != NULL) {
		*tab++ = '\0';
		cd->query = PL_strdup(tab);
		if (!cd->query) {
			PR_Free(path);
			return MK_OUT_OF_MEMORY;
		}
	}
	cd->selector = path;
	/* A line break would end the request early and send the rest as
	 * another one. */
	if (PL_strpbrk(cd->selector, "\r\n") ||
	    (cd->query && PL_strpbrk(cd->query, "\r\n")))
		return MK_MALFORMED_URL_ERROR;
	if (cd->query && !*cd->query) {
		PR_Free(cd->query);
		cd->query = NULL;
	}
	return 0;
}

static int32 net_GopherLoad(ActiveEntry *ce)
{
	GopherConData *cd = PR_NEWZAP(GopherConData);
	int status;

	ce->con_data = cd;
	if (!cd) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_OUT_OF_MEMORY);
		CE_STATUS = MK_OUT_OF_MEMORY;
		return CE_STATUS;
	}
	status = gopher_parse_url(cd, CE_URL_S->address);
	if (status < 0) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(status,
							      CE_URL_S->address);
		cd->next_state = GOPHER_ERROR_DONE;
		CE_STATUS = status;
		return net_ProcessGopher(ce);
	}
	if (cd->type == '7' && !cd->query)
		cd->next_state = GOPHER_SEARCH_PROMPT;
	else
		cd->next_state = GOPHER_START_CONNECT;
	return net_ProcessGopher(ce);
}

static int gopher_start_connect(ActiveEntry *ce, GopherConData *cd)
{
	int status = NET_BeginConnect(CE_URL_S->address,
				      CE_URL_S->IPAddressString, "Gopher",
				      GOPHER_PORT, &cd->sock, FALSE,
				      &cd->tcp_con_data, CE_WINDOW_ID,
				      &CE_URL_S->error_msg, ce->socks_host,
				      ce->socks_port);

	ce->socket = cd->sock;
	if (cd->sock)
		NET_TotalNumberOfOpenConnections++;
	if (status < 0) {
		cd->next_state = GOPHER_ERROR_DONE;
		return status;
	}
	if (status == MK_CONNECTED) {
		cd->next_state = cd->secure ? GOPHER_START_TLS
					    : GOPHER_SEND_REQUEST;
		NET_SetReadSelect(CE_WINDOW_ID, cd->sock);
	} else {
		cd->next_state = GOPHER_FINISH_CONNECT;
		cd->pause_for_read = TRUE;
		ce->con_sock = cd->sock;
		NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
	}
	return status;
}

static int gopher_finish_connect(ActiveEntry *ce, GopherConData *cd)
{
	int status = NET_FinishConnect(CE_URL_S->address, "Gopher",
				       GOPHER_PORT, &cd->sock,
				       &cd->tcp_con_data, CE_WINDOW_ID,
				       &CE_URL_S->error_msg);

	if (status < 0) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = NULL;
		cd->next_state = GOPHER_ERROR_DONE;
		return status;
	}
	if (status == MK_CONNECTED) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = NULL;
		ce->socket = cd->sock;
		cd->next_state = cd->secure ? GOPHER_START_TLS
					    : GOPHER_SEND_REQUEST;
		NET_SetReadSelect(CE_WINDOW_ID, cd->sock);
	} else {
		if (ce->con_sock != cd->sock) {
			NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
			ce->con_sock = cd->sock;
			NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
		}
		cd->pause_for_read = TRUE;
	}
	return status;
}

static int gopher_start_tls(ActiveEntry *ce, GopherConData *cd)
{
	int status = NET_TLSStart(cd->sock, cd->hostport);

	if (status < 0)
		CE_URL_S->error_msg = NET_ExplainErrorDetails(status,
							      cd->hostport, 0);
	else
		cd->next_state = GOPHER_TLS_HANDSHAKE;
	return status;
}

/* As for https:, a document whose server's certificate failed its check is
 * replaced by a page saying so. FALSE if that page wasn't shown. */
static Bool gopher_tls_error_page(ActiveEntry *ce, GopherConData *cd,
				  int status)
{
	NET_StreamClass *stream;
	char *page;
	int rv;

	if ((status != MK_TLS_CERT_UNTRUSTED &&
	     status != MK_TLS_CERT_WRONG_NAME &&
	     status != MK_TLS_CERT_EXPIRED && status != MK_TLS_CERT_BAD) ||
	    CLEAR_CACHE_BIT(ce->format_out) != FO_PRESENT)
		return FALSE;
	page = NET_TLSErrorPage(cd->sock, status, cd->hostport,
				CE_URL_S->address);
	if (!page)
		return FALSE;
	StrAllocCopy(CE_URL_S->content_type, TEXT_HTML);
	ce->format_out = CLEAR_CACHE_BIT(ce->format_out);
	stream = NET_StreamBuilder(ce->format_out, CE_URL_S, CE_WINDOW_ID);
	if (!stream) {
		PR_Free(page);
		return FALSE;
	}
	rv = (*stream->put_block)(stream, page, (int32)PL_strlen(page));
	if (rv < 0)
		(*stream->abort)(stream, rv);
	else
		(*stream->complete)(stream);
	PR_Free(stream);
	PR_Free(page);
	return TRUE;
}

static int gopher_tls_handshake(ActiveEntry *ce, GopherConData *cd)
{
	int status = NET_TLSHandshake(cd->sock);

	if (status == 0) {
		cd->pause_for_read = TRUE;
		return 0;
	}
	if (status > 0) {
		CE_URL_S->security_on = NET_TLSSecure(cd->sock)
						? SSL_SECURITY_STATUS_ON_HIGH
						: SSL_SECURITY_STATUS_OFF;
		cd->next_state = GOPHER_SEND_REQUEST;
		return 0;
	}
	if (!gopher_tls_error_page(ce, cd, status))
		CE_URL_S->error_msg = NET_ExplainErrorDetails(
			status, cd->hostport, NET_TLSError(cd->sock));
	return status;
}

static int gopher_send_request(ActiveEntry *ce, GopherConData *cd)
{
	char *req = NULL;
	int status;

	StrAllocCopy(req, cd->selector);
	if (cd->query) {
		StrAllocCat(req, "\t");
		StrAllocCat(req, cd->query);
	}
	StrAllocCat(req, "\r\n");
	if (!req)
		return MK_OUT_OF_MEMORY;
	status = NET_BlockingWrite(cd->sock, req, PL_strlen(req));
	PR_Free(req);
	if (status < 0) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_TCP_WRITE_ERROR,
							      PR_GetError());
		return MK_TCP_WRITE_ERROR;
	}
	NET_Progress(CE_WINDOW_ID, XP_GetString(XP_PROGRESS_WAITREPLY_GOTHER));
	cd->next_state = GOPHER_SETUP_STREAM;
	cd->pause_for_read = TRUE;
	return 0;
}

/* The title and heading of a menu page: the host and the selector. */
static int gopher_menu_head(ActiveEntry *ce, GopherConData *cd)
{
	char *host = NET_ParseURL(CE_URL_S->address, GET_HOST_PART);
	char *title = NULL;
	int status;

	StrAllocCopy(title, host ? host : "");
	if (*cd->selector) {
		StrAllocCat(title, " ");
		StrAllocCat(title, cd->selector);
	}
	if (cd->query) {
		StrAllocCat(title, ": ");
		StrAllocCat(title, cd->query);
	}
	PR_FREEIF(host);
	if (!title)
		return MK_OUT_OF_MEMORY;
	status = gopher_puts(cd, "<TITLE>");
	if (status >= 0)
		status = gopher_puts_html(cd, title);
	if (status >= 0)
		status = gopher_puts(cd, "</TITLE>\n<PRE>\n");
	PR_Free(title);
	return status;
}

static int gopher_setup_stream(ActiveEntry *ce, GopherConData *cd)
{
	int status = 0;

	gopher_content_type(cd, CE_URL_S);
	cd->stream = NET_StreamBuilder(ce->format_out, CE_URL_S, CE_WINDOW_ID);
	if (!cd->stream) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_UNABLE_TO_CONVERT);
		return MK_UNABLE_TO_CONVERT;
	}
	FE_GraphProgressInit(CE_WINDOW_ID, CE_URL_S, 0);
	cd->destroy_graph_progress = TRUE;
	if (cd->mode == GOPHER_MENU)
		status = gopher_menu_head(ce, cd);
	cd->next_state = GOPHER_READ;
	return status;
}

/* The search page for a search item opened without words. */
static int gopher_search_prompt(ActiveEntry *ce, GopherConData *cd)
{
	char *host = NET_ParseURL(CE_URL_S->address, GET_HOST_PART);
	char *h_host = NET_EscapeHTML(host ? host : "");
	char *h_sel = NET_EscapeHTML(cd->selector);
	char *page = NULL;
	int status = MK_OUT_OF_MEMORY;

	PR_FREEIF(host);
	if (h_host && h_sel)
		page = PR_smprintf(XP_GetString(XP_HTML_GOPHER_INDEX), h_host,
				   *h_sel ? h_sel : h_host);
	PR_FREEIF(h_host);
	PR_FREEIF(h_sel);
	if (!page)
		return status;
	StrAllocCopy(CE_URL_S->content_type, TEXT_HTML);
	cd->stream = NET_StreamBuilder(ce->format_out, CE_URL_S, CE_WINDOW_ID);
	if (!cd->stream) {
		PR_Free(page);
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_UNABLE_TO_CONVERT);
		return MK_UNABLE_TO_CONVERT;
	}
	status = (*cd->stream->put_block)(cd->stream, page, PL_strlen(page));
	PR_Free(page);
	cd->next_state = GOPHER_DONE;
	return status;
}

/* A host and port from a menu line that are safe to put in a URL. */
static Bool gopher_host_ok(const char *host, const char *port)
{
	const char *p;
	long n;

	if (!*host)
		return FALSE;
	for (p = host; *p; p++)
		if (!XP_IS_ALPHA(*p) && !XP_IS_DIGIT(*p) && *p != '.' &&
		    *p != '-' && *p != '_')
			return FALSE;
	if (!*port)
		return TRUE;
	n = 0;
	for (p = port; *p; p++) {
		if (!XP_IS_DIGIT(*p) || (n = n * 10 + (*p - '0')) > 65535)
			return FALSE;
	}
	return n > 0;
}

static const char *gopher_icon(char type)
{
	switch (type) {
	case '0': case '6': case 'M': case 'h':
		return "internal-gopher-text";
	case '1':
		return "internal-gopher-menu";
	case '7': case '2':
		return "internal-gopher-index";
	case 'g': case 'I': case ':':
		return "internal-gopher-image";
	case 's': case '<':
		return "internal-gopher-sound";
	case ';':
		return "internal-gopher-movie";
	case '8': case 'T':
		return "internal-gopher-telnet";
	case '4': case '5': case '9': case 'd': case 'P':
		return "internal-gopher-binary";
	default:
		return "internal-gopher-unknown";
	}
}

/* Schemes an h item's "URL:" selector may link to. */
static Bool gopher_url_ok(const char *url)
{
	switch (NET_URL_Type(url)) {
	case HTTP_TYPE_URL:
	case SECURE_HTTP_TYPE_URL:
	case FTP_TYPE_URL:
	case GOPHER_TYPE_URL:
	case MAILTO_TYPE_URL:
	case NEWS_TYPE_URL:
		return TRUE;
	default:
		return FALSE;
	}
}

/* True if a menu item's host and port are the menu's own. */
static Bool gopher_same_server(const char *hostport, const char *host,
			       const char *port)
{
	int32 len = PL_strlen(host);
	const char *p = hostport + len;
	int mine = GOPHER_PORT;

	if (PL_strncasecmp(hostport, host, len) || (*p && *p != ':'))
		return FALSE;
	if (*p && p[1])
		mine = XP_ATOI(p + 1);
	return mine == (*port ? XP_ATOI(port) : GOPHER_PORT);
}

/* The link for a menu item, or NULL to show it without one. */
static char *gopher_item_url(GopherConData *cd, char type, const char *sel,
			     const char *host, const char *port)
{
	const char *scheme;
	char *esc, *url;

	if (type == 'h' && !PL_strncmp(sel, "URL:", 4))
		return gopher_url_ok(sel + 4) ? PL_strdup(sel + 4) : NULL;
	if (type == '2' || !gopher_host_ok(host, port))
		return NULL;
	if (type == '8' || type == 'T')
		return PR_smprintf("%s://%s%s%s/",
				   type == '8' ? "telnet" : "tn3270", host,
				   *port ? ":" : "", port);
	esc = NET_Escape(sel, URL_PATH);
	if (!esc)
		return NULL;
	scheme = cd->secure && gopher_same_server(cd->hostport, host, port)
			 ? "gophers" : "gopher";
	if (!*port || !PL_strcmp(port, "70"))
		url = PR_smprintf("%s://%s/%c%s", scheme, host, type, esc);
	else
		url = PR_smprintf("%s://%s:%s/%c%s", scheme, host, port, type,
				  esc);
	PR_Free(esc);
	return url;
}

/* One menu line: TYPE display TAB selector TAB host TAB port [TAB ...]. */
static int gopher_menu_line(GopherConData *cd, char *line)
{
	char *field[4];
	char *url;
	int n, status;
	char type;

	if (!PL_strcmp(line, ".")) {
		cd->done_menu = TRUE;
		return 0;
	}
	if (!*line)
		return 0;
	type = *line++;
	for (n = 0; n < 4; n++) {
		field[n] = line;
		line = PL_strchr(line, '\t');
		if (line)
			*line++ = '\0';
		else
			line = field[n] + PL_strlen(field[n]);
	}
	if (type == 'i' || type == '3' || type == '+')
		url = NULL;
	else
		url = gopher_item_url(cd, type, field[1], field[2], field[3]);
	if (!url) {
		/* Info lines and items there's no way to open are text. */
		status = gopher_puts_html(cd, field[0]);
		if (status >= 0)
			status = gopher_puts(cd, "\n");
		return status;
	}
	status = gopher_puts(cd, "<A HREF=\"");
	if (status >= 0)
		status = gopher_puts_html(cd, url);
	PR_Free(url);
	if (status >= 0)
		status = gopher_puts(cd, "\"><IMG ALIGN=absbottom BORDER=0 "
				     "SRC=\"");
	if (status >= 0)
		status = gopher_puts(cd, gopher_icon(type));
	if (status >= 0)
		status = gopher_puts(cd, "\"> ");
	if (status >= 0)
		status = gopher_puts_html(cd, field[0]);
	if (status >= 0)
		status = gopher_puts(cd, "</A>\n");
	return status;
}

/* One line of a text item; a "." line ends it only if nothing follows. */
static int gopher_text_line(GopherConData *cd, char *line, Bool full)
{
	int status = 0;

	if (cd->held_dot) {
		status = gopher_puts(cd, ".\n");
		cd->held_dot = FALSE;
	}
	if (status >= 0 && full && !PL_strcmp(line, ".")) {
		cd->held_dot = TRUE;
		return 0;
	}
	if (status >= 0)
		status = gopher_puts(cd, line);
	if (status >= 0 && full)
		status = gopher_puts(cd, "\n");
	return status;
}

static int gopher_line(GopherConData *cd, Bool full)
{
	char *line = cd->line;
	int32 len = cd->line_len;

	if (full && len > 0 && line[len - 1] == '\r')
		len--;
	line[len] = '\0';
	cd->line_len = 0;
	if (cd->mode == GOPHER_MENU)
		return cd->done_menu ? 0 : gopher_menu_line(cd, line);
	return gopher_text_line(cd, line, full);
}

/* Splits the bytes read into lines for a menu or text item. */
static int gopher_lines(GopherConData *cd, const char *buf, int32 len)
{
	int32 i;
	int status = 0;

	for (i = 0; i < len && status >= 0; i++) {
		if (buf[i] == '\n')
			status = gopher_line(cd, TRUE);
		else {
			cd->line[cd->line_len++] = buf[i];
			if (cd->line_len == GOPHER_LINE_MAX)
				status = gopher_line(cd, FALSE);
		}
	}
	if (status >= 0)
		status = gopher_flush(cd);
	return status;
}

static int gopher_finish(GopherConData *cd)
{
	int status = 0;

	if (cd->mode == GOPHER_RAW)
		return 0;
	if (cd->line_len > 0)
		status = gopher_line(cd, TRUE);
	if (status >= 0 && cd->mode == GOPHER_MENU)
		status = gopher_puts(cd, "</PRE>\n");
	if (status >= 0)
		status = gopher_flush(cd);
	return status;
}

static int gopher_read(ActiveEntry *ce, GopherConData *cd)
{
	unsigned int ready = (*cd->stream->is_write_ready)(cd->stream);
	int32 size = NET_Socket_Buffer_Size;
	int32 n;

	cd->pause_for_read = TRUE;
	if (!ready)
		return 0;
	if (cd->mode == GOPHER_RAW && ready < (unsigned int)size)
		size = ready;
	n = PR_Read(cd->sock, NET_Socket_Buffer, size);
	if (n < 0) {
		int err = PR_GetError();

		if (err == PR_WOULD_BLOCK_ERROR)
			return 0;
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_TCP_READ_ERROR,
							      err);
		return MK_TCP_READ_ERROR;
	}
	if (n == 0) {
		cd->pause_for_read = FALSE;
		if (!cd->got_data && cd->mode != GOPHER_MENU) {
			CE_URL_S->error_msg =
				NET_ExplainErrorDetails(MK_ZERO_LENGTH_FILE);
			return MK_ZERO_LENGTH_FILE;
		}
		cd->next_state = GOPHER_DONE;
		return gopher_finish(cd);
	}
	cd->got_data = TRUE;
	ce->bytes_received += n;
	FE_GraphProgress(CE_WINDOW_ID, CE_URL_S, ce->bytes_received, n, 0);
	if (cd->mode == GOPHER_RAW)
		return (*cd->stream->put_block)(cd->stream, NET_Socket_Buffer,
						n);
	return gopher_lines(cd, NET_Socket_Buffer, n);
}

static void gopher_close(ActiveEntry *ce, GopherConData *cd)
{
	if (!cd->sock)
		return;
	NET_ClearDNSSelect(CE_WINDOW_ID, cd->sock);
	NET_ClearReadSelect(CE_WINDOW_ID, cd->sock);
	NET_ClearConnectSelect(CE_WINDOW_ID, cd->sock);
	PR_Close(cd->sock);
	NET_TotalNumberOfOpenConnections--;
	cd->sock = NULL;
	ce->socket = NULL;
	ce->con_sock = NULL;
}

static int32 net_ProcessGopher(ActiveEntry *ce)
{
	GopherConData *cd = (GopherConData *)ce->con_data;

	cd->pause_for_read = FALSE;
	while (!cd->pause_for_read) {
		switch (cd->next_state) {
		case GOPHER_START_CONNECT:
			CE_STATUS = gopher_start_connect(ce, cd);
			break;
		case GOPHER_FINISH_CONNECT:
			CE_STATUS = gopher_finish_connect(ce, cd);
			break;
		case GOPHER_START_TLS:
			CE_STATUS = gopher_start_tls(ce, cd);
			break;
		case GOPHER_TLS_HANDSHAKE:
			CE_STATUS = gopher_tls_handshake(ce, cd);
			break;
		case GOPHER_SEND_REQUEST:
			CE_STATUS = gopher_send_request(ce, cd);
			break;
		case GOPHER_SETUP_STREAM:
			CE_STATUS = gopher_setup_stream(ce, cd);
			break;
		case GOPHER_SEARCH_PROMPT:
			CE_STATUS = gopher_search_prompt(ce, cd);
			break;
		case GOPHER_READ:
			CE_STATUS = gopher_read(ce, cd);
			break;
		case GOPHER_DONE:
			gopher_close(ce, cd);
			if (cd->stream)
				(*cd->stream->complete)(cd->stream);
			cd->next_state = GOPHER_FREE;
			CE_STATUS = MK_DATA_LOADED;
			break;
		case GOPHER_ERROR_DONE:
			gopher_close(ce, cd);
			if (cd->stream)
				(*cd->stream->abort)(cd->stream, CE_STATUS);
			cd->next_state = GOPHER_FREE;
			break;
		case GOPHER_FREE:
			if (cd->destroy_graph_progress)
				FE_GraphProgressDestroy(CE_WINDOW_ID, CE_URL_S,
							0, ce->bytes_received);
			PR_FREEIF(cd->stream);
			PR_FREEIF(cd->hostport);
			PR_FREEIF(cd->selector);
			PR_FREEIF(cd->query);
			PR_FREEIF(cd->out);
			if (cd->tcp_con_data)
				NET_FreeTCPConData(cd->tcp_con_data);
			PR_Free(cd);
			ce->con_data = NULL;
			return -1;
		}
		if (CE_STATUS < 0 && cd->next_state != GOPHER_FREE &&
		    cd->next_state != GOPHER_ERROR_DONE) {
			cd->pause_for_read = FALSE;
			cd->next_state = GOPHER_ERROR_DONE;
		}
	}
	return 0;
}

static int32 net_InterruptGopher(ActiveEntry *ce)
{
	GopherConData *cd = (GopherConData *)ce->con_data;

	cd->next_state = GOPHER_ERROR_DONE;
	CE_STATUS = MK_INTERRUPTED;
	return net_ProcessGopher(ce);
}

static void net_CleanupGopher(void)
{
}

void NET_InitGopherProtocol(void)
{
	static NET_ProtoImpl gopher_proto_impl;

	gopher_proto_impl.init = net_GopherLoad;
	gopher_proto_impl.process = net_ProcessGopher;
	gopher_proto_impl.interrupt = net_InterruptGopher;
	gopher_proto_impl.cleanup = net_CleanupGopher;
	NET_RegisterProtocolImplementation(&gopher_proto_impl,
					   GOPHER_TYPE_URL);
}
