/* mkhotline: hotline:// URLs.
 *
 * hotline://host[:port]/folder/.../ logs in to the server as a guest, asks
 * for that folder's list and shows it as a page: folders are links, files
 * are listed with their sizes. Each page is its own connection. The server's
 * agreement is shown above the top folder; no "agreed" is sent back.
 *
 * On the wire, a 12 byte hello is answered by 8 bytes, then both sides send
 * transactions: a 20 byte header (flags, is-reply, type, id, error, total
 * size, this part's size) and a count of fields, each a type, a size and the
 * data. All numbers are big-endian and all names are Mac Roman.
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
#include "mkhotline.h"

extern int MK_OUT_OF_MEMORY;
extern int MK_MALFORMED_URL_ERROR;
extern int MK_TCP_READ_ERROR;
extern int MK_TCP_WRITE_ERROR;

#define HOTLINE_PORT 5500

#define HL_TRAN_LOGIN		107
#define HL_TRAN_AGREEMENT	109
#define HL_TRAN_FILE_LIST	200

#define HL_FIELD_ERROR		100
#define HL_FIELD_DATA		101
#define HL_FIELD_USER_NAME	102
#define HL_FIELD_USER_ICON	104
#define HL_FIELD_NO_AGREEMENT	154
#define HL_FIELD_SERVER_NAME	162
#define HL_FIELD_FILE_INFO	200
#define HL_FIELD_FILE_PATH	202

#define HL_HEADER	20
#define HL_MAX_DATA	(512L * 1024)	/* of one transaction */
#define HL_LOGIN_ID	1
#define HL_LIST_ID	2

/* Mobius servers take one connection per address every 2 seconds, and drop
 * any more before the greeting. */
#define HL_RETRIES	3
#define HL_RETRY_WAIT	2	/* seconds, at least */

typedef enum {
	HOTLINE_WAIT,
	HOTLINE_START_CONNECT,
	HOTLINE_FINISH_CONNECT,
	HOTLINE_SEND_HELLO,
	HOTLINE_READ,
	HOTLINE_DONE,
	HOTLINE_ERROR_DONE,
	HOTLINE_FREE
} HotlineState;

typedef struct {
	HotlineState next_state;
	Bool greeted;		/* the reply to the hello has been read */
	PRFileDesc *sock;
	TCP_ConData *tcp_con_data;
	NET_StreamClass *stream;
	Bool pause_for_read;
	char *hostport;		/* the URL's host[:port] */
	char *path;		/* the folder, escaped: "/" or "/a/b/" */
	unsigned char *in;	/* bytes read and not yet used */
	int32 in_len;
	int32 in_size;
	char *server_name;
	char *agreement;
	char *out;		/* the page */
	int32 out_len;
	int32 out_size;
	int retries;
	time_t retry_at;
} HotlineConData;

#define CE_URL_S ce->URL_s
#define CE_STATUS ce->status
#define CE_WINDOW_ID ce->window_id

static int32 net_ProcessHotline(ActiveEntry *ce);

static unsigned int hl_get16(const unsigned char *p)
{
	return (p[0] << 8) | p[1];
}

static uint32 hl_get32(const unsigned char *p)
{
	return ((uint32)hl_get16(p) << 16) | hl_get16(p + 2);
}

static void hl_put16(unsigned char *p, unsigned int v)
{
	p[0] = (v >> 8) & 0xff;
	p[1] = v & 0xff;
}

static void hl_put32(unsigned char *p, uint32 v)
{
	hl_put16(p, (unsigned int)(v >> 16));
	hl_put16(p + 2, (unsigned int)v);
}

static int hotline_out(HotlineConData *cd, const char *s, int32 len)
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

static int hotline_puts(HotlineConData *cd, const char *s)
{
	return hotline_out(cd, s, PL_strlen(s));
}

static int hotline_puts_html(HotlineConData *cd, const char *s)
{
	char *h = NET_EscapeHTML(s);
	int status;

	if (!h)
		return MK_OUT_OF_MEMORY;
	status = hotline_puts(cd, h);
	PR_Free(h);
	return status;
}

/* A string from the server: control characters become spaces, or new lines
 * for the CRs of a many-lined one. */
static char *hotline_string(const unsigned char *p, int32 len, Bool lines)
{
	char *s = (char *)PR_Malloc(len + 1);
	int32 i;

	if (!s)
		return NULL;
	for (i = 0; i < len; i++) {
		if (lines && (p[i] == '\r' || p[i] == '\n'))
			s[i] = '\n';
		else
			s[i] = p[i] < ' ' ? ' ' : (char)p[i];
	}
	s[len] = '\0';
	return s;
}

/* The next field of a transaction's data, or NULL when there are no more. */
static const unsigned char *hotline_field(const unsigned char **pos,
					  const unsigned char *end,
					  unsigned int *type, int32 *len)
{
	const unsigned char *p = *pos;

	if (end - p < 4)
		return NULL;
	*type = hl_get16(p);
	*len = hl_get16(p + 2);
	p += 4;
	if (end - p < *len)
		return NULL;
	*pos = p + *len;
	return p;
}

static int hotline_write(ActiveEntry *ce, HotlineConData *cd,
			 const void *buf, int32 len)
{
	if (NET_BlockingWrite(cd->sock, buf, len) < 0) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_TCP_WRITE_ERROR,
							      PR_GetError());
		return MK_TCP_WRITE_ERROR;
	}
	return 0;
}

/* Sends a transaction whose fields, count and all, are already at
 * buf + HL_HEADER. */
static int hotline_send(ActiveEntry *ce, HotlineConData *cd,
			unsigned char *buf, unsigned int type, uint32 id,
			int32 size)
{
	memset(buf, 0, HL_HEADER);
	hl_put16(buf + 2, type);
	hl_put32(buf + 4, id);
	hl_put32(buf + 12, size);
	hl_put32(buf + 16, size);
	return hotline_write(ce, cd, buf, HL_HEADER + size);
}

/* A guest login: no account name or password, just a nickname and icon. */
static int hotline_login(ActiveEntry *ce, HotlineConData *cd)
{
	static const char name[] = "NetScorch";
	unsigned char buf[HL_HEADER + 2 + 4 + sizeof name - 1 + 4 + 2];
	unsigned char *p = buf + HL_HEADER;

	hl_put16(p, 2);
	p += 2;
	hl_put16(p, HL_FIELD_USER_NAME);
	hl_put16(p + 2, sizeof name - 1);
	memcpy(p + 4, name, sizeof name - 1);
	p += 4 + sizeof name - 1;
	hl_put16(p, HL_FIELD_USER_ICON);
	hl_put16(p + 2, 2);
	hl_put16(p + 4, 128);
	p += 6;
	return hotline_send(ce, cd, buf, HL_TRAN_LOGIN, HL_LOGIN_ID,
			    (int32)(p - buf) - HL_HEADER);
}

/* Asks for the URL's folder. Its path field is a count and then, for each
 * folder, two zero bytes, a length byte and the name; the top folder has no
 * field. */
static int hotline_request_list(ActiveEntry *ce, HotlineConData *cd)
{
	/* Unescaping only shrinks a name, and each "/x" adds 3 bytes to
	 * its x. */
	unsigned char *buf = (unsigned char *)
		PR_Malloc(HL_HEADER + 8 + 3 * PL_strlen(cd->path));
	unsigned char *p, *field;
	char *path = PL_strdup(cd->path), *seg, *next;
	unsigned int count = 0;
	int status = 0;

	if (!buf || !path) {
		PR_FREEIF(buf);
		PR_FREEIF(path);
		return MK_OUT_OF_MEMORY;
	}
	field = buf + HL_HEADER + 2;
	p = field + 6;
	for (seg = path; seg; seg = next) {
		int32 len;

		next = PL_strchr(seg, '/');
		if (next)
			*next++ = '\0';
		NET_UnEscape(seg);
		len = PL_strlen(seg);
		if (!len)
			continue;
		if (len > 255 || p + 3 + len - field > 0xffff) {
			status = MK_MALFORMED_URL_ERROR;
			CE_URL_S->error_msg = NET_ExplainErrorDetails(
				status, CE_URL_S->address);
			break;
		}
		p[0] = p[1] = 0;
		p[2] = (unsigned char)len;
		memcpy(p + 3, seg, len);
		p += 3 + len;
		count++;
	}
	if (status >= 0) {
		if (count) {
			hl_put16(field, HL_FIELD_FILE_PATH);
			hl_put16(field + 2, (unsigned int)(p - field - 4));
			hl_put16(field + 4, count);
		} else
			p = field;
		hl_put16(buf + HL_HEADER, count ? 1 : 0);
		status = hotline_send(ce, cd, buf, HL_TRAN_FILE_LIST,
				      HL_LIST_ID,
				      (int32)(p - buf) - HL_HEADER);
	}
	PR_Free(buf);
	PR_Free(path);
	return status;
}

/* The icon for a file of a Mac type. */
static const char *hotline_icon(const unsigned char *type)
{
	const char *t = (const char *)type;

	if (!PL_strncmp(t, "fldr", 4))
		return "internal-gopher-menu";
	if (!PL_strncmp(t, "TEXT", 4) || !PL_strncmp(t, "ttro", 4))
		return "internal-gopher-text";
	if (!PL_strncmp(t, "GIFf", 4) || !PL_strncmp(t, "JPEG", 4) ||
	    !PL_strncmp(t, "PNGf", 4) || !PL_strncmp(t, "PICT", 4))
		return "internal-gopher-image";
	return "internal-gopher-binary";
}

/* One file or folder: type, creator, size (a folder's is its item count),
 * 4 reserved, script, name length and name. */
static int hotline_entry(HotlineConData *cd, const unsigned char *p,
			 int32 len)
{
	Bool folder;
	uint32 size;
	int32 name_len;
	char *name, *esc = NULL;
	char note[40];
	int status = 0;

	if (len < 20)
		return 0;
	folder = !PL_strncmp((const char *)p, "fldr", 4);
	size = hl_get32(p + 8);
	name_len = hl_get16(p + 18);
	if (name_len > len - 20)
		name_len = len - 20;
	name = hotline_string(p + 20, name_len, FALSE);
	if (!name)
		return MK_OUT_OF_MEMORY;
	if (folder) {
		esc = NET_EscapeBytes((const char *)p + 20, name_len,
				      URL_XALPHAS, NULL);
		if (!esc)
			status = MK_OUT_OF_MEMORY;
		if (status >= 0)
			status = hotline_puts(cd, "<A HREF=\"hotline://");
		if (status >= 0)
			status = hotline_puts_html(cd, cd->hostport);
		if (status >= 0)
			status = hotline_puts_html(cd, cd->path);
		if (status >= 0)
			status = hotline_puts(cd, esc);
		if (status >= 0)
			status = hotline_puts(cd, "/\">");
		PR_snprintf(note, sizeof note, "  (%lu item%s)\n",
			    (unsigned long)size, size == 1 ? "" : "s");
	} else if (size < 1024)
		PR_snprintf(note, sizeof note, "  %lu byte%s\n",
			    (unsigned long)size, size == 1 ? "" : "s");
	else if (size < 1024L * 1024)
		PR_snprintf(note, sizeof note, "  %luK\n",
			    (unsigned long)((size + 512) / 1024));
	else
		PR_snprintf(note, sizeof note, "  %lu.%luMB\n",
			    (unsigned long)(size >> 20),
			    (unsigned long)(((size & 0xfffff) * 10) >> 20));
	if (status >= 0)
		status = hotline_puts(cd, "<IMG ALIGN=absbottom BORDER=0 "
					  "SRC=\"");
	if (status >= 0)
		status = hotline_puts(cd, hotline_icon(p));
	if (status >= 0)
		status = hotline_puts(cd, "\"> ");
	if (status >= 0)
		status = hotline_puts_html(cd, name);
	if (status >= 0 && folder)
		status = hotline_puts(cd, "</A>");
	if (status >= 0)
		status = hotline_puts(cd, note);
	PR_FREEIF(esc);
	PR_Free(name);
	return status;
}

/* The page's top: title, the server's name and agreement at the top folder,
 * or else a link up. */
static int hotline_page_head(HotlineConData *cd)
{
	Bool top = !cd->path[1];
	char *title = NULL;
	int status;

	StrAllocCopy(title, cd->hostport);
	if (!top) {
		char *folder = PL_strdup(cd->path);

		if (folder) {
			NET_UnEscape(folder);
			StrAllocCat(title, " ");
			StrAllocCat(title, folder);
			PR_Free(folder);
		}
	}
	if (!title)
		return MK_OUT_OF_MEMORY;
	status = hotline_puts(cd, "<TITLE>");
	if (status >= 0)
		status = hotline_puts_html(cd, title);
	if (status >= 0)
		status = hotline_puts(cd, "</TITLE>\n<H2>");
	if (status >= 0)
		status = hotline_puts_html(cd, cd->server_name && top
						       ? cd->server_name
						       : title);
	if (status >= 0)
		status = hotline_puts(cd, "</H2>\n");
	PR_Free(title);
	if (status >= 0 && top && cd->agreement && *cd->agreement) {
		status = hotline_puts(cd, "<PRE>");
		if (status >= 0)
			status = hotline_puts_html(cd, cd->agreement);
		if (status >= 0)
			status = hotline_puts(cd, "</PRE>\n<HR>\n");
	}
	if (status >= 0)
		status = hotline_puts(cd, "<PRE>\n");
	if (status >= 0 && !top) {
		/* The path less its last folder. */
		char *up = PL_strdup(cd->path);
		int32 len;

		if (!up)
			return MK_OUT_OF_MEMORY;
		len = PL_strlen(up) - 1;
		while (len > 0 && up[len - 1] != '/')
			len--;
		up[len] = '\0';
		status = hotline_puts(cd, "<A HREF=\"hotline://");
		if (status >= 0)
			status = hotline_puts_html(cd, cd->hostport);
		if (status >= 0)
			status = hotline_puts_html(cd, up);
		if (status >= 0)
			status = hotline_puts(cd, "\">Up one folder</A>\n\n");
		PR_Free(up);
	}
	return status;
}

/* Shows the folder list in the reply's fields. */
static int hotline_page(ActiveEntry *ce, HotlineConData *cd,
			const unsigned char *p, const unsigned char *end)
{
	const unsigned char *data;
	unsigned int type;
	int32 len, entries = 0;
	int status = hotline_page_head(cd);

	while (status >= 0 &&
	       (data = hotline_field(&p, end, &type, &len)) != NULL)
		if (type == HL_FIELD_FILE_INFO) {
			status = hotline_entry(cd, data, len);
			entries++;
		}
	if (status >= 0 && !entries)
		status = hotline_puts(cd, "This folder is empty.\n");
	if (status >= 0)
		status = hotline_puts(cd, "</PRE>\n");
	if (status < 0)
		return status;
	StrAllocCopy(CE_URL_S->content_type, TEXT_HTML);
	StrAllocCopy(CE_URL_S->charset, "x-mac-roman");
	cd->stream = NET_StreamBuilder(ce->format_out, CE_URL_S, CE_WINDOW_ID);
	if (!cd->stream) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_UNABLE_TO_CONVERT);
		return MK_UNABLE_TO_CONVERT;
	}
	status = (*cd->stream->put_block)(cd->stream, cd->out, cd->out_len);
	if (status >= 0)
		cd->next_state = HOTLINE_DONE;
	cd->pause_for_read = FALSE;
	return status;
}

static int hotline_fail(ActiveEntry *ce, const char *what, const char *why)
{
	CE_URL_S->error_msg = PR_smprintf("%s%s%s", what, why ? "\n\n" : "",
					  why ? why : "");
	return MK_TCP_READ_ERROR;
}

/* One whole transaction from the server: size bytes of fields follow hdr. */
static int hotline_transaction(ActiveEntry *ce, HotlineConData *cd,
			       const unsigned char *hdr, int32 size)
{
	Bool reply = hdr[1] == 1;
	unsigned int tran = hl_get16(hdr + 2);
	uint32 id = hl_get32(hdr + 4);
	const unsigned char *end = hdr + HL_HEADER + size;
	const unsigned char *p = size < 2 ? end : hdr + HL_HEADER + 2;
	const unsigned char *q = p, *data;
	unsigned int type;
	int32 len;

	if (reply && (id == HL_LOGIN_ID || id == HL_LIST_ID) &&
	    hl_get32(hdr + 8) != 0) {
		char *why = NULL;
		int status;

		while ((data = hotline_field(&q, end, &type, &len)) != NULL)
			if (type == HL_FIELD_ERROR && !why)
				why = hotline_string(data, len, TRUE);
		status = hotline_fail(ce, id == HL_LOGIN_ID
			? "The Hotline server refused the guest login."
			: "The Hotline server wouldn't list this folder.", why);
		PR_FREEIF(why);
		return status;
	}
	if (reply && id == HL_LOGIN_ID) {
		while ((data = hotline_field(&q, end, &type, &len)) != NULL)
			if (type == HL_FIELD_SERVER_NAME && !cd->server_name)
				cd->server_name = hotline_string(data, len,
								 FALSE);
		return hotline_request_list(ce, cd);
	}
	if (reply && id == HL_LIST_ID)
		return hotline_page(ce, cd, p, end);
	if (!reply && tran == HL_TRAN_AGREEMENT && !cd->agreement) {
		const unsigned char *text = NULL;
		int32 text_len = 0;

		while ((data = hotline_field(&q, end, &type, &len)) != NULL) {
			if (type == HL_FIELD_NO_AGREEMENT)
				return 0;
			if (type == HL_FIELD_DATA) {
				text = data;
				text_len = len;
			}
		}
		if (text)
			cd->agreement = hotline_string(text, text_len, TRUE);
	}
	return 0;
}

/* Uses up the hello's reply and each whole transaction in cd->in. */
static int hotline_parse(ActiveEntry *ce, HotlineConData *cd)
{
	int32 used = 0;
	int status = 0;

	while (status >= 0 && cd->next_state == HOTLINE_READ) {
		const unsigned char *p = cd->in + used;
		int32 left = cd->in_len - used;
		uint32 size;

		if (!cd->greeted) {
			if (left < 8)
				break;
			if (PL_strncmp((const char *)p, "TRTP", 4) ||
			    hl_get32(p + 4) != 0)
				return hotline_fail(ce,
					"This isn't a Hotline server.", NULL);
			cd->greeted = TRUE;
			used += 8;
			status = hotline_login(ce, cd);
			continue;
		}
		if (left < HL_HEADER)
			break;
		size = hl_get32(p + 16);
		/* Servers don't split a transaction into parts. */
		if (size != hl_get32(p + 12) || size > HL_MAX_DATA)
			return hotline_fail(ce,
				"The Hotline server's reply is too big or garbled.",
				NULL);
		if (left - HL_HEADER < (int32)size)
			break;
		status = hotline_transaction(ce, cd, p, (int32)size);
		used += HL_HEADER + (int32)size;
	}
	cd->in_len -= used;
	memmove(cd->in, cd->in + used, cd->in_len);
	return status;
}

static void hotline_close(ActiveEntry *ce, HotlineConData *cd)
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

/* Waits, with no socket, and then connects again. */
static int hotline_retry(ActiveEntry *ce, HotlineConData *cd)
{
	hotline_close(ce, cd);
	PR_FREEIF(CE_URL_S->error_msg);
	CE_URL_S->error_msg = NULL;
	cd->retries++;
	cd->retry_at = time(NULL) + HL_RETRY_WAIT;
	cd->next_state = HOTLINE_WAIT;
	cd->pause_for_read = TRUE;
	/* Without a socket, netlib only calls entries marked like this. */
	ce->memory_file = TRUE;
	NET_SetCallNetlibAllTheTime(CE_WINDOW_ID, "mkhotline");
	NET_Progress(CE_WINDOW_ID,
		     "The Hotline server is busy; trying again...");
	return 0;
}

static void hotline_end_wait(ActiveEntry *ce)
{
	if (!ce->memory_file)
		return;
	ce->memory_file = FALSE;
	NET_ClearCallNetlibAllTheTime(CE_WINDOW_ID, "mkhotline");
}

static int hotline_read(ActiveEntry *ce, HotlineConData *cd)
{
	int32 n;

	cd->pause_for_read = TRUE;
	n = PR_Read(cd->sock, NET_Socket_Buffer, NET_Socket_Buffer_Size);
	if (n < 0) {
		int err = PR_GetError();

		if (err == PR_WOULD_BLOCK_ERROR)
			return 0;
		if (!cd->greeted && cd->retries < HL_RETRIES)
			return hotline_retry(ce, cd);
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_TCP_READ_ERROR,
							      err);
		return MK_TCP_READ_ERROR;
	}
	if (n == 0) {
		if (!cd->greeted && cd->retries < HL_RETRIES)
			return hotline_retry(ce, cd);
		cd->pause_for_read = FALSE;
		return hotline_fail(ce, "The Hotline server closed the "
					"connection.", NULL);
	}
	if (cd->in_len + n > cd->in_size) {
		int32 size = cd->in_len + n + 4096;
		unsigned char *p = (unsigned char *)PR_Realloc(cd->in, size);

		if (!p)
			return MK_OUT_OF_MEMORY;
		cd->in = p;
		cd->in_size = size;
	}
	memcpy(cd->in + cd->in_len, NET_Socket_Buffer, n);
	cd->in_len += n;
	ce->bytes_received += n;
	return hotline_parse(ce, cd);
}

static int32 net_HotlineLoad(ActiveEntry *ce)
{
	HotlineConData *cd = PR_NEWZAP(HotlineConData);

	ce->con_data = cd;
	if (cd) {
		cd->hostport = NET_ParseURL(CE_URL_S->address, GET_HOST_PART);
		cd->path = NET_ParseURL(CE_URL_S->address, GET_PATH_PART);
	}
	if (cd && cd->path) {
		/* Make it "/" or "/.../". */
		int32 len = PL_strlen(cd->path);

		if (!len || cd->path[len - 1] != '/')
			StrAllocCat(cd->path, "/");
	}
	if (!cd || !cd->hostport || !cd->path) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_OUT_OF_MEMORY);
		CE_STATUS = MK_OUT_OF_MEMORY;
		if (cd) {
			PR_FREEIF(cd->hostport);
			PR_FREEIF(cd->path);
			PR_Free(cd);
			ce->con_data = NULL;
		}
		return -1;
	}
	cd->next_state = HOTLINE_START_CONNECT;
	return net_ProcessHotline(ce);
}

static int hotline_start_connect(ActiveEntry *ce, HotlineConData *cd)
{
	int status = NET_BeginConnect(CE_URL_S->address,
				      CE_URL_S->IPAddressString, "Hotline",
				      HOTLINE_PORT, &cd->sock, FALSE,
				      &cd->tcp_con_data, CE_WINDOW_ID,
				      &CE_URL_S->error_msg, ce->socks_host,
				      ce->socks_port);

	ce->socket = cd->sock;
	if (cd->sock)
		NET_TotalNumberOfOpenConnections++;
	if (status < 0) {
		cd->next_state = HOTLINE_ERROR_DONE;
		return status;
	}
	if (status == MK_CONNECTED) {
		cd->next_state = HOTLINE_SEND_HELLO;
		NET_SetReadSelect(CE_WINDOW_ID, cd->sock);
	} else {
		cd->next_state = HOTLINE_FINISH_CONNECT;
		cd->pause_for_read = TRUE;
		ce->con_sock = cd->sock;
		NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
	}
	return status;
}

static int hotline_finish_connect(ActiveEntry *ce, HotlineConData *cd)
{
	int status = NET_FinishConnect(CE_URL_S->address, "Hotline",
				       HOTLINE_PORT, &cd->sock,
				       &cd->tcp_con_data, CE_WINDOW_ID,
				       &CE_URL_S->error_msg);

	if (status < 0) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = NULL;
		cd->next_state = HOTLINE_ERROR_DONE;
		return status;
	}
	if (status == MK_CONNECTED) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = NULL;
		ce->socket = cd->sock;
		cd->next_state = HOTLINE_SEND_HELLO;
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

static int32 net_ProcessHotline(ActiveEntry *ce)
{
	HotlineConData *cd = (HotlineConData *)ce->con_data;

	cd->pause_for_read = FALSE;
	while (!cd->pause_for_read) {
		switch (cd->next_state) {
		case HOTLINE_WAIT:
			if (time(NULL) <= cd->retry_at) {
				cd->pause_for_read = TRUE;
				break;
			}
			hotline_end_wait(ce);
			cd->next_state = HOTLINE_START_CONNECT;
			break;
		case HOTLINE_START_CONNECT:
			CE_STATUS = hotline_start_connect(ce, cd);
			break;
		case HOTLINE_FINISH_CONNECT:
			CE_STATUS = hotline_finish_connect(ce, cd);
			break;
		case HOTLINE_SEND_HELLO:
			/* "TRTP" "HOTL", version 1, subversion 2 */
			CE_STATUS = hotline_write(ce, cd,
						  "TRTPHOTL\0\1\0\2", 12);
			cd->next_state = HOTLINE_READ;
			cd->pause_for_read = TRUE;
			if (CE_STATUS < 0 && cd->retries < HL_RETRIES)
				CE_STATUS = hotline_retry(ce, cd);
			break;
		case HOTLINE_READ:
			CE_STATUS = hotline_read(ce, cd);
			break;
		case HOTLINE_DONE:
			hotline_close(ce, cd);
			if (cd->stream)
				(*cd->stream->complete)(cd->stream);
			cd->next_state = HOTLINE_FREE;
			CE_STATUS = MK_DATA_LOADED;
			break;
		case HOTLINE_ERROR_DONE:
			hotline_end_wait(ce);
			hotline_close(ce, cd);
			if (cd->stream)
				(*cd->stream->abort)(cd->stream, CE_STATUS);
			cd->next_state = HOTLINE_FREE;
			break;
		case HOTLINE_FREE:
			PR_FREEIF(cd->stream);
			PR_FREEIF(cd->hostport);
			PR_FREEIF(cd->path);
			PR_FREEIF(cd->in);
			PR_FREEIF(cd->server_name);
			PR_FREEIF(cd->agreement);
			PR_FREEIF(cd->out);
			if (cd->tcp_con_data)
				NET_FreeTCPConData(cd->tcp_con_data);
			PR_Free(cd);
			ce->con_data = NULL;
			return -1;
		}
		if (CE_STATUS < 0 && cd->next_state != HOTLINE_FREE &&
		    cd->next_state != HOTLINE_ERROR_DONE) {
			cd->pause_for_read = FALSE;
			cd->next_state = HOTLINE_ERROR_DONE;
		}
	}
	return 0;
}

static int32 net_InterruptHotline(ActiveEntry *ce)
{
	HotlineConData *cd = (HotlineConData *)ce->con_data;

	cd->next_state = HOTLINE_ERROR_DONE;
	CE_STATUS = MK_INTERRUPTED;
	return net_ProcessHotline(ce);
}

static void net_CleanupHotline(void)
{
}

void NET_InitHotlineProtocol(void)
{
	static NET_ProtoImpl hotline_proto_impl;

	hotline_proto_impl.init = net_HotlineLoad;
	hotline_proto_impl.process = net_ProcessHotline;
	hotline_proto_impl.interrupt = net_InterruptHotline;
	hotline_proto_impl.cleanup = net_CleanupHotline;
	NET_RegisterProtocolImplementation(&hotline_proto_impl,
					   HOTLINE_TYPE_URL);
}
