/* mkhotline: hotline:// URLs.
 *
 * hotline://[user[:password]@]host[:port]/folder/.../ logs in to the server,
 * as a guest if there is no user, asks for that folder's list and shows it
 * as a page of links. Each page is its own connection, so a login that works
 * is remembered until quit and the links carry the user's name, never the
 * password. A missing password, or a refused login (a guest's too), is asked
 * for. The server's agreement is shown above the top folder; no "agreed" is
 * sent back.
 *
 * hotline://host:5498/ is a tracker: its list of servers is shown as a page
 * of links to them.
 *
 * hotline://host:5600/ (Mobius's TLS port) is the same over TLS, file
 * transfers included.
 *
 * Without the last "/" the URL is a file. Its reply gives a reference
 * number, which is sent on a second connection, to the next port up, while
 * the first one stays open. That brings "FILP", then the file in forks: an
 * information fork (type, creator, Finder flags), the data fork, which goes
 * to the stream, and maybe a resource fork.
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
#include "libi18n.h"
#include "mkhotline.h"
#include "ssl.h"
#include "tlsio.h"

extern int MK_OUT_OF_MEMORY;
extern int MK_MALFORMED_URL_ERROR;
extern int MK_TCP_READ_ERROR;
extern int MK_TCP_WRITE_ERROR;

#define HOTLINE_PORT 5500
#define HL_TRACKER_PORT 5498	/* a URL on it is a tracker's list */
#define HL_TLS_PORT 5600	/* a URL on it is over TLS */
#define HL_MAX_SERVERS 2000	/* of a tracker's list that are shown */

#define HL_TRAN_LOGIN		107
#define HL_TRAN_AGREEMENT	109
#define HL_TRAN_FILE_LIST	200
#define HL_TRAN_DOWNLOAD	202

#define HL_FIELD_REFNUM		107
#define HL_FIELD_WAITING	116
#define HL_FIELD_FILE_NAME	201

#define HL_FIELD_ERROR		100
#define HL_FIELD_DATA		101
#define HL_FIELD_USER_NAME	102
#define HL_FIELD_USER_ICON	104
#define HL_FIELD_USER_LOGIN	105
#define HL_FIELD_PASSWORD	106
#define HL_FIELD_NO_AGREEMENT	154
#define HL_FIELD_SERVER_NAME	162
#define HL_FIELD_FILE_INFO	200
#define HL_FIELD_FILE_PATH	202

#define HL_HEADER	20
#define HL_MAX_DATA	(512L * 1024)	/* of one transaction */
#define HL_LOGIN_ID	1
#define HL_LIST_ID	2
#define HL_DOWNLOAD_ID	3
#define HL_MAX_INFO	(140L * 1024)	/* the information fork */

#define HL_MAX_NAME	255	/* of a user name or password */
#define HL_LOGIN_TRIES	3
#define HL_REMEMBERED	4

/* Mobius servers take one connection per address every 2 seconds, and drop
 * any more before the greeting. */
#define HL_RETRIES	3
#define HL_RETRY_WAIT	2	/* seconds, at least */

typedef enum {
	HOTLINE_WAIT,
	HOTLINE_START_CONNECT,
	HOTLINE_FINISH_CONNECT,
	HOTLINE_START_TLS,
	HOTLINE_TLS_HANDSHAKE,
	HOTLINE_SEND_HELLO,
	HOTLINE_READ,
	HOTLINE_XFER_READ,
	HOTLINE_DONE,
	HOTLINE_ERROR_DONE,
	HOTLINE_FREE
} HotlineState;

/* The parts of a file on the second connection. */
typedef enum {
	XFER_HEADER,		/* "FILP" and the fork count */
	XFER_INFO_HEADER,
	XFER_INFO,
	XFER_DATA_HEADER,
	XFER_DATA,
	XFER_RSRC_HEADER,
	XFER_RSRC
} HotlineStage;

typedef struct {
	HotlineState next_state;
	Bool greeted;		/* the reply to the hello has been read */
	PRFileDesc *sock;
	TCP_ConData *tcp_con_data;
	NET_StreamClass *stream;
	Bool pause_for_read;
	char *hostport;		/* the URL's host[:port] */
	Bool secure;		/* TLS, on both connections */
	char *user;		/* NULL for a guest */
	char *pass;		/* NULL until known */
	Bool need_login;	/* ask before connecting */
	char *login_error;	/* why the last login was refused */
	int login_tries;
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

	/* A tracker's list */
	Bool tracker;
	unsigned int total;	/* servers the tracker says it has */
	unsigned int listed;	/* of them, those shown */
	unsigned int batch;	/* of them, still to come before a header */

	/* Downloading a file */
	Bool is_file;
	char *refused;		/* why the server wouldn't send it */
	char *xfer_url;		/* set once on the second connection */
	PRFileDesc *xsock;
	uint32 refnum;
	HotlineStage stage;
	unsigned int forks;
	uint32 left;		/* of the fork being read */
	unsigned int finder_flags;
	Bool graph;		/* the progress graph is up */
} HotlineConData;

#define CE_URL_S ce->URL_s
#define CE_STATUS ce->status
#define CE_WINDOW_ID ce->window_id

static int32 net_ProcessHotline(ActiveEntry *ce);
static int hotline_retry(ActiveEntry *ce, HotlineConData *cd);
static void hotline_close(ActiveEntry *ce, HotlineConData *cd);
static int hotline_puts_html(HotlineConData *cd, const char *s);
static int hotline_fail(ActiveEntry *ce, const char *what, const char *why);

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

/* A login or password field: each byte's bits flipped. */
static unsigned char *hl_put_secret(unsigned char *p, unsigned int type,
				    const char *s)
{
	int32 i, len = PL_strlen(s);

	if (len > HL_MAX_NAME)
		len = HL_MAX_NAME;
	hl_put16(p, type);
	hl_put16(p + 2, (unsigned int)len);
	for (i = 0; i < len; i++)
		p[4 + i] = (unsigned char)~s[i];
	return p + 4 + len;
}

static void hotline_free_pass(char **pass)
{
	if (!*pass)
		return;
	memset(*pass, 0, PL_strlen(*pass));
	PR_Free(*pass);
	*pass = NULL;
}

/* The logins that have worked, kept until quit. */
static struct {
	char *hostport, *user, *pass;
} remembered[HL_REMEMBERED];
static int remember_next;

/* The entry for hostport and user (NULL: any user), or -1. */
static int hotline_recall(const char *hostport, const char *user)
{
	int i;

	for (i = 0; i < HL_REMEMBERED; i++)
		if (remembered[i].pass &&
		    !PL_strcasecmp(remembered[i].hostport, hostport) &&
		    (!user || !PL_strcmp(remembered[i].user, user)))
			return i;
	return -1;
}

static void hotline_forget(int i)
{
	PR_FREEIF(remembered[i].hostport);
	remembered[i].hostport = NULL;
	PR_FREEIF(remembered[i].user);
	remembered[i].user = NULL;
	hotline_free_pass(&remembered[i].pass);
}

static void hotline_remember(const HotlineConData *cd)
{
	int i = hotline_recall(cd->hostport, cd->user);

	if (i < 0) {
		i = remember_next;
		remember_next = (i + 1) % HL_REMEMBERED;
	}
	hotline_forget(i);
	remembered[i].hostport = PL_strdup(cd->hostport);
	remembered[i].user = PL_strdup(cd->user);
	remembered[i].pass = PL_strdup(cd->pass);
	if (!remembered[i].hostport || !remembered[i].user)
		hotline_forget(i);
}

/* Takes user[:password]@ from the URL, which NET_ParseURL drops. */
static int hotline_userinfo(HotlineConData *cd, const char *address)
{
	const char *start = PL_strstr(address, "://");
	const char *end, *at = NULL, *p;
	char *info, *colon;
	int i;

	if (!start)
		return 0;
	start += 3;
	end = start + strcspn(start, "/?#");
	for (p = start; p < end; p++)
		if (*p == '@')
			at = p;
	if (!at)
		return 0;
	info = PL_strndup(start, at - start);
	if (!info)
		return MK_OUT_OF_MEMORY;
	colon = PL_strchr(info, ':');
	if (colon)
		*colon++ = '\0';
	/* An empty user is a guest. */
	if (*info) {
		cd->user = PL_strdup(info);
		if (cd->user)
			NET_UnEscape(cd->user);
		if (colon) {
			cd->pass = PL_strdup(colon);
			if (cd->pass)
				NET_UnEscape(cd->pass);
		}
	}
	i = *info && (!cd->user || (colon && !cd->pass));
	if (colon)
		memset(colon, 0, PL_strlen(colon));
	PR_Free(info);
	if (i)
		return MK_OUT_OF_MEMORY;
	/* In case NET_ParseURL ever keeps it. */
	if ((p = PL_strrchr(cd->hostport, '@')) != NULL)
		memmove(cd->hostport, p + 1, PL_strlen(p + 1) + 1);
	if (cd->user && !cd->pass &&
	    (i = hotline_recall(cd->hostport, cd->user)) >= 0)
		cd->pass = PL_strdup(remembered[i].pass);
	return 0;
}

/* Asks for the user name and password. */
static Bool hotline_ask(ActiveEntry *ce, HotlineConData *cd)
{
	char *def = cd->user ? PL_strdup(cd->user) : NULL;
	char *u = def, *p = NULL;
	char *msg = PR_smprintf("Enter your name and password for the Hotline "
				"server at %s.", cd->hostport);
	Bool ok;

	if (!msg) {
		PR_FREEIF(def);
		return FALSE;
	}
	ok = FE_PromptUsernameAndPassword(CE_WINDOW_ID, msg, &u, &p);
	PR_Free(msg);
	if (u != def)
		PR_FREEIF(def);
	if (!ok || !u || !*u) {
		PR_FREEIF(u);
		hotline_free_pass(&p);
		return FALSE;
	}
	PR_FREEIF(cd->user);
	hotline_free_pass(&cd->pass);
	cd->user = u;
	cd->pass = p ? p : PL_strdup("");
	return cd->pass != NULL;
}

/* "hotline://[user@]host[:port]", for the page's links. */
static int hotline_puts_base(HotlineConData *cd)
{
	char *user = NULL, *base;
	int status;

	if (cd->user) {
		user = NET_Escape(cd->user, URL_XALPHAS);
		if (!user)
			return MK_OUT_OF_MEMORY;
	}
	base = PR_smprintf("hotline://%s%s%s", user ? user : "",
			   user ? "@" : "", cd->hostport);
	PR_FREEIF(user);
	if (!base)
		return MK_OUT_OF_MEMORY;
	status = hotline_puts_html(cd, base);
	PR_Free(base);
	return status;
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
	if (NET_BlockingWrite(cd->xfer_url ? cd->xsock : cd->sock, buf,
			      len) < 0) {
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
	unsigned char buf[HL_HEADER + 2 + 4 + sizeof name - 1 + 4 + 2 +
			  2 * (4 + HL_MAX_NAME)];
	unsigned char *p = buf + HL_HEADER;
	int status;

	hl_put16(p, cd->user ? 4 : 2);
	p += 2;
	hl_put16(p, HL_FIELD_USER_NAME);
	hl_put16(p + 2, sizeof name - 1);
	memcpy(p + 4, name, sizeof name - 1);
	p += 4 + sizeof name - 1;
	hl_put16(p, HL_FIELD_USER_ICON);
	hl_put16(p + 2, 2);
	hl_put16(p + 4, 128);
	p += 6;
	if (cd->user) {
		p = hl_put_secret(p, HL_FIELD_USER_LOGIN, cd->user);
		p = hl_put_secret(p, HL_FIELD_PASSWORD, cd->pass);
	}
	status = hotline_send(ce, cd, buf, HL_TRAN_LOGIN, HL_LOGIN_ID,
			      (int32)(p - buf) - HL_HEADER);
	memset(buf, 0, sizeof buf);
	return status;
}

/* Asks for the URL's folder list or file. A path field is a count and then,
 * for each folder, two zero bytes, a length byte and the name; the top folder
 * has no field. A file's name has a field of its own. */
static int hotline_request(ActiveEntry *ce, HotlineConData *cd,
			   unsigned int tran, uint32 id)
{
	/* Unescaping only shrinks a name, and each "/x" adds 3 bytes to
	 * its x. */
	unsigned char *buf = (unsigned char *)
		PR_Malloc(HL_HEADER + 16 + 3 * PL_strlen(cd->path));
	unsigned char *p, *field;
	char *path = PL_strdup(cd->path), *seg, *next, *file = NULL;
	unsigned int count = 0, fields = 0;
	int status = 0;

	if (!buf || !path) {
		PR_FREEIF(buf);
		PR_FREEIF(path);
		return MK_OUT_OF_MEMORY;
	}
	p = buf + HL_HEADER + 2;
	if (tran == HL_TRAN_DOWNLOAD) {
		int32 len;

		file = PL_strrchr(path, '/');
		if (file)
			*file++ = '\0';
		len = file ? NET_UnEscapeBytes(file, PL_strlen(file)) : 0;
		if (!len || len > 255)
			status = MK_MALFORMED_URL_ERROR;
		else {
			hl_put16(p, HL_FIELD_FILE_NAME);
			hl_put16(p + 2, (unsigned int)len);
			memcpy(p + 4, file, len);
			p += 4 + len;
			fields++;
		}
	}
	field = p;
	p = field + 6;
	for (seg = path; seg && status >= 0; seg = next) {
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
			fields++;
		} else
			p = field;
		hl_put16(buf + HL_HEADER, fields);
		status = hotline_send(ce, cd, buf, tran, id,
				      (int32)(p - buf) - HL_HEADER);
	} else
		CE_URL_S->error_msg = NET_ExplainErrorDetails(status,
							      CE_URL_S->address);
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
	esc = NET_EscapeBytes((const char *)p + 20, name_len, URL_XALPHAS,
			      NULL);
	if (!esc)
		status = MK_OUT_OF_MEMORY;
	if (status >= 0)
		status = hotline_puts(cd, "<IMG ALIGN=absbottom BORDER=0 "
					  "SRC=\"");
	if (status >= 0)
		status = hotline_puts(cd, hotline_icon(p));
	if (status >= 0)
		status = hotline_puts(cd, "\"> <A HREF=\"");
	if (status >= 0)
		status = hotline_puts_base(cd);
	if (status >= 0)
		status = hotline_puts_html(cd, cd->path);
	if (status >= 0)
		status = hotline_puts(cd, esc);
	if (status >= 0)
		status = hotline_puts(cd, folder ? "/\">" : "\">");
	if (status >= 0)
		status = hotline_puts_html(cd, name);
	if (status >= 0)
		status = hotline_puts(cd, "</A>");
	if (folder)
		PR_snprintf(note, sizeof note, "  (%lu item%s)\n",
			    (unsigned long)size, size == 1 ? "" : "s");
	else if (size < 1024)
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
		status = hotline_puts(cd, "<A HREF=\"");
		if (status >= 0)
			status = hotline_puts_base(cd);
		if (status >= 0)
			status = hotline_puts_html(cd, up);
		if (status >= 0)
			status = hotline_puts(cd, "\">Up one folder</A>\n\n");
		PR_Free(up);
	}
	return status;
}

/* Hands the finished page over to be shown. */
static int hotline_show(ActiveEntry *ce, HotlineConData *cd)
{
	int status;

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
	return status < 0 ? status : hotline_show(ce, cd);
}

static int hotline_tracker_head(HotlineConData *cd)
{
	int status = hotline_puts(cd, "<TITLE>");

	if (status >= 0)
		status = hotline_puts_html(cd, cd->hostport);
	if (status >= 0)
		status = hotline_puts(cd, "</TITLE>\n<H2>Hotline servers</H2>\n"
					  "<DL>\n");
	return status;
}

/* One server: address, port, user count, 2 more bytes, then its name and
 * description, each after a length byte. A list's divider lines have no
 * address, and get no link. */
static int hotline_server(HotlineConData *cd, const unsigned char *p)
{
	unsigned int port = hl_get16(p + 4), users = hl_get16(p + 6);
	int32 name_len = p[10], desc_len = p[11 + name_len];
	char *name, *desc;
	char link[64], note[40];
	int status;

	name = hotline_string(p + 11, name_len, FALSE);
	desc = hotline_string(p + 12 + name_len, desc_len, FALSE);
	if (!name || !desc) {
		PR_FREEIF(name);
		PR_FREEIF(desc);
		return MK_OUT_OF_MEMORY;
	}
	link[0] = '\0';
	if (port && hl_get32(p)) {
		if (port == HOTLINE_PORT)
			PR_snprintf(link, sizeof link, "%d.%d.%d.%d",
				    p[0], p[1], p[2], p[3]);
		else
			PR_snprintf(link, sizeof link, "%d.%d.%d.%d:%u",
				    p[0], p[1], p[2], p[3], port);
	}
	status = hotline_puts(cd, "<DT>");
	if (status >= 0 && *link) {
		status = hotline_puts(cd, "<IMG ALIGN=absbottom BORDER=0 "
					  "SRC=\"internal-gopher-menu\"> "
					  "<A HREF=\"hotline://");
		if (status >= 0)
			status = hotline_puts(cd, link);
		if (status >= 0)
			status = hotline_puts(cd, "/\">");
	}
	if (status >= 0)
		status = hotline_puts_html(cd, *name ? name : link);
	if (status >= 0 && *link) {
		PR_snprintf(note, sizeof note, "</A>  (%u user%s)", users,
			    users == 1 ? "" : "s");
		status = hotline_puts(cd, note);
	}
	if (status >= 0 && *desc) {
		status = hotline_puts(cd, "<DD>");
		if (status >= 0)
			status = hotline_puts_html(cd, desc);
	}
	if (status >= 0)
		status = hotline_puts(cd, "\n");
	PR_Free(name);
	PR_Free(desc);
	return status;
}

static int hotline_tracker_end(ActiveEntry *ce, HotlineConData *cd)
{
	int status = 0;
	char note[80];

	if (!cd->total)
		status = hotline_puts(cd, "<DT>This tracker lists no "
					  "servers.\n");
	else if (cd->listed < cd->total) {
		PR_snprintf(note, sizeof note,
			    "<DT>Entries shown: %u of %u.\n",
			    cd->listed, cd->total);
		status = hotline_puts(cd, note);
	}
	if (status >= 0)
		status = hotline_puts(cd, "</DL>\n");
	return status < 0 ? status : hotline_show(ce, cd);
}

/* Uses up the tracker's greeting, "HTRK" and a version, and then its batches:
 * a header (type, size, the total and the count in this batch) and that many
 * servers. */
static int hotline_parse_tracker(ActiveEntry *ce, HotlineConData *cd)
{
	int32 used = 0;
	int status = 0;

	while (status >= 0 && cd->next_state == HOTLINE_READ) {
		const unsigned char *p = cd->in + used;
		int32 left = cd->in_len - used;
		int32 size;

		if (!cd->greeted) {
			if (left < 6)
				break;
			if (PL_strncmp((const char *)p, "HTRK", 4))
				return hotline_fail(ce,
					"This isn't a Hotline tracker.", NULL);
			cd->greeted = TRUE;
			used += 6;
			status = hotline_tracker_head(cd);
			continue;
		}
		if (!cd->batch) {
			if (left < 8)
				break;
			if (hl_get16(p) != 1)
				return hotline_fail(ce,
					"The Hotline tracker's list is garbled.",
					NULL);
			cd->total = hl_get16(p + 4);
			cd->batch = hl_get16(p + 6);
			used += 8;
		} else {
			if (left < 11)
				break;
			size = 12 + p[10];
			if (left < size || left < (size += p[size - 1]))
				break;
			status = hotline_server(cd, p);
			used += size;
			cd->listed++;
			cd->batch--;
		}
		if (status >= 0 && (cd->listed >= cd->total ||
				    cd->listed >= HL_MAX_SERVERS))
			status = hotline_tracker_end(ce, cd);
	}
	cd->in_len -= used;
	memmove(cd->in, cd->in + used, cd->in_len);
	return status;
}

static int hotline_fail(ActiveEntry *ce, const char *what, const char *why)
{
	CE_URL_S->error_msg = PR_smprintf("%s%s%s", what, why ? "\n\n" : "",
					  why ? why : "");
	return MK_TCP_READ_ERROR;
}

/* The reply to a download: connect to the next port up and give its
 * reference number. */
static int hotline_start_transfer(ActiveEntry *ce, HotlineConData *cd,
				  const unsigned char *p,
				  const unsigned char *end)
{
	const unsigned char *data;
	unsigned int type, waiting = 0;
	int32 len;
	Bool found = FALSE;
	char *host, *colon;
	long port = HOTLINE_PORT;

	while ((data = hotline_field(&p, end, &type, &len)) != NULL)
		if (type == HL_FIELD_REFNUM && len == 4) {
			cd->refnum = hl_get32(data);
			found = TRUE;
		} else if (type == HL_FIELD_WAITING && len == 2)
			waiting = hl_get16(data);
	if (!found)
		return hotline_fail(ce,
			"The Hotline server's reply is too big or garbled.",
			NULL);
	host = PL_strdup(cd->hostport);
	if (!host)
		return MK_OUT_OF_MEMORY;
	colon = PL_strchr(host, ':');
	if (colon) {
		*colon = '\0';
		port = atol(colon + 1);
	}
	cd->xfer_url = PR_smprintf("hotline://%s:%ld/", host, port + 1);
	PR_Free(host);
	if (!cd->xfer_url)
		return MK_OUT_OF_MEMORY;
	if (waiting)
		NET_Progress(CE_WINDOW_ID,
			     "Waiting in the Hotline server's queue...");
	/* From here the login's connection is only drained, not waited on. */
	NET_ClearReadSelect(CE_WINDOW_ID, cd->sock);
	cd->next_state = HOTLINE_START_CONNECT;
	cd->pause_for_read = FALSE;
	return 0;
}

/* Connects again from the start. */
static void hotline_reconnect(ActiveEntry *ce, HotlineConData *cd)
{
	hotline_close(ce, cd);
	PR_FREEIF(cd->server_name);
	cd->server_name = NULL;
	PR_FREEIF(cd->agreement);
	cd->agreement = NULL;
	cd->greeted = FALSE;
	cd->retries = 0;
	cd->next_state = HOTLINE_START_CONNECT;
	cd->pause_for_read = FALSE;
}

/* Tries again with a remembered login, or else one to be asked for. */
static int hotline_login_refused(ActiveEntry *ce, HotlineConData *cd,
				 const char *why)
{
	int i;

	PR_FREEIF(cd->login_error);
	cd->login_error = PR_smprintf("The Hotline server refused the %slogin."
				      "%s%s", cd->user ? "" : "guest ",
				      why ? "\n\n" : "", why ? why : "");
	if (!cd->login_error)
		return MK_OUT_OF_MEMORY;
	if (!cd->user && (i = hotline_recall(cd->hostport, NULL)) >= 0) {
		cd->user = PL_strdup(remembered[i].user);
		cd->pass = PL_strdup(remembered[i].pass);
		if (!cd->user || !cd->pass)
			return MK_OUT_OF_MEMORY;
	} else {
		if (cd->user &&
		    (i = hotline_recall(cd->hostport, cd->user)) >= 0)
			hotline_forget(i);
		hotline_free_pass(&cd->pass);
		cd->need_login = TRUE;
	}
	hotline_reconnect(ce, cd);
	return 0;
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

	if (reply && id >= HL_LOGIN_ID && id <= HL_DOWNLOAD_ID &&
	    hl_get32(hdr + 8) != 0) {
		char *why = NULL;
		int status;

		while ((data = hotline_field(&q, end, &type, &len)) != NULL)
			if (type == HL_FIELD_ERROR && !why)
				why = hotline_string(data, len, TRUE);
		if (id == HL_DOWNLOAD_ID) {
			/* It may be a folder typed without its "/". */
			cd->refused = PR_smprintf("%s%s%s",
				"The Hotline server wouldn't send this file.",
				why ? "\n\n" : "", why ? why : "");
			PR_FREEIF(why);
			cd->is_file = FALSE;
			StrAllocCat(cd->path, "/");
			if (!cd->refused || !cd->path)
				return MK_OUT_OF_MEMORY;
			return hotline_request(ce, cd, HL_TRAN_FILE_LIST,
					       HL_LIST_ID);
		}
		if (id == HL_LOGIN_ID)
			status = hotline_login_refused(ce, cd, why);
		else if (id == HL_LIST_ID && cd->refused)
			status = hotline_fail(ce, cd->refused, NULL);
		else
			status = hotline_fail(ce,
				"The Hotline server wouldn't list this folder.",
				why);
		PR_FREEIF(why);
		return status;
	}
	if (reply && id == HL_LOGIN_ID) {
		if (cd->user)
			hotline_remember(cd);
		while ((data = hotline_field(&q, end, &type, &len)) != NULL)
			if (type == HL_FIELD_SERVER_NAME && !cd->server_name)
				cd->server_name = hotline_string(data, len,
								 FALSE);
		return cd->is_file
			? hotline_request(ce, cd, HL_TRAN_DOWNLOAD,
					  HL_DOWNLOAD_ID)
			: hotline_request(ce, cd, HL_TRAN_FILE_LIST,
					  HL_LIST_ID);
	}
	if (reply && id == HL_LIST_ID)
		return hotline_page(ce, cd, p, end);
	if (reply && id == HL_DOWNLOAD_ID)
		return hotline_start_transfer(ce, cd, p, end);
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

static void hotline_close_sock(ActiveEntry *ce, PRFileDesc **sock)
{
	if (!*sock)
		return;
	NET_ClearDNSSelect(CE_WINDOW_ID, *sock);
	NET_ClearReadSelect(CE_WINDOW_ID, *sock);
	NET_ClearConnectSelect(CE_WINDOW_ID, *sock);
	PR_Close(*sock);
	NET_TotalNumberOfOpenConnections--;
	*sock = NULL;
}

static void hotline_close(ActiveEntry *ce, HotlineConData *cd)
{
	hotline_close_sock(ce, &cd->xsock);
	hotline_close_sock(ce, &cd->sock);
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
		/* Show as much of a tracker's list as came. */
		if (cd->tracker && cd->listed)
			return hotline_tracker_end(ce, cd);
		return hotline_fail(ce, cd->tracker
				    ? "The Hotline tracker closed the connection."
				    : "The Hotline server closed the "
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
	return cd->tracker ? hotline_parse_tracker(ce, cd)
			   : hotline_parse(ce, cd);
}

/* The information fork: platform, type, creator, flags, the Finder's flags
 * at 16, and the name's length at 70. */
static int hotline_info(ActiveEntry *ce, HotlineConData *cd,
			const unsigned char *p, int32 len)
{
	char type[5], creator[5];
	int32 name_len = hl_get16(p + 70), i;
	char *name, *utf8;

	memcpy(type, p + 4, 4);
	memcpy(creator, p + 8, 4);
	type[4] = creator[4] = '\0';
	cd->finder_flags = hl_get16(p + 18);
	if (PL_strlen(type) == 4)
		StrAllocCopy(CE_URL_S->x_mac_type, type);
	if (PL_strlen(creator) == 4)
		StrAllocCopy(CE_URL_S->x_mac_creator, creator);
	if (name_len > len - 72)
		name_len = len - 72;
	name = hotline_string(p + 72, name_len, FALSE);
	if (!name)
		return MK_OUT_OF_MEMORY;
	/* The Save dialog's name is wanted in UTF-8. */
	for (i = 0; i < name_len && !(name[i] & 0x80); i++)
		;
	utf8 = i < name_len ? (char *)INTL_ConvertLineWithoutAutoDetect(
		CS_MAC_ROMAN, CS_UTF8, (unsigned char *)name,
		(uint32)name_len) : NULL;
	PR_FREEIF(CE_URL_S->content_name);
	CE_URL_S->content_name = PL_strdup(utf8 ? utf8 : name);
	if (utf8 && utf8 != name)
		PR_Free(utf8);
	PR_Free(name);
	return 0;
}

/* The stream for the data fork, typed by the name's extension or else by
 * the Mac type, so that pictures and text show in the window and everything
 * else is saved. */
static int hotline_start_stream(ActiveEntry *ce, HotlineConData *cd)
{
	const char *mac = CE_URL_S->x_mac_type ? CE_URL_S->x_mac_type : "";
	const char *name = CE_URL_S->content_name;
	const char *type = APPLICATION_OCTET_STREAM;
	NET_cinfo *ci = NET_cinfo_find_type((char *)name);

	if (ci && !ci->is_default && ci->type)
		type = ci->type;
	else if (!PL_strcmp(mac, "TEXT") && !PL_strchr(name, '.'))
		type = TEXT_PLAIN;	/* a "Read Me"; not a BinHex file */
	else if (!PL_strcmp(mac, "GIFf"))
		type = IMAGE_GIF;
	else if (!PL_strcmp(mac, "JPEG"))
		type = IMAGE_JPG;
	else if (!PL_strcmp(mac, "PNGf"))
		type = IMAGE_PNG;
	StrAllocCopy(CE_URL_S->content_type, type);
	if (!PL_strcmp(type, TEXT_PLAIN))
		StrAllocCopy(CE_URL_S->charset, "x-mac-roman");
	CE_URL_S->content_length = (int32)cd->left;
	/* A cached copy would have lost the Mac parts. */
	CE_URL_S->dont_cache = TRUE;
	ce->bytes_received = 0;
	cd->stream = NET_StreamBuilder(ce->format_out, CE_URL_S, CE_WINDOW_ID);
	if (!cd->stream) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_UNABLE_TO_CONVERT);
		return MK_UNABLE_TO_CONVERT;
	}
	FE_GraphProgressInit(CE_WINDOW_ID, CE_URL_S, CE_URL_S->content_length);
	cd->graph = TRUE;
	return 0;
}

/* Starts again from the login, to list what was taken for a file. */
static int hotline_as_folder(ActiveEntry *ce, HotlineConData *cd)
{
	hotline_reconnect(ce, cd);
	PR_FREEIF(cd->xfer_url);
	cd->xfer_url = NULL;
	cd->is_file = FALSE;
	StrAllocCat(cd->path, "/");
	return cd->path ? 0 : MK_OUT_OF_MEMORY;
}

/* Uses up what it can of the file in cd->in. */
static int hotline_parse_file(ActiveEntry *ce, HotlineConData *cd)
{
	int32 used = 0;
	int status = 0;

	while (status >= 0 && cd->next_state == HOTLINE_XFER_READ) {
		const unsigned char *p = cd->in + used;
		int32 avail = cd->in_len - used;
		int32 n = (uint32)avail < cd->left ? avail : (int32)cd->left;

		switch (cd->stage) {
		case XFER_HEADER:
			if (avail < 24)
				goto out;
			if (PL_strncmp((const char *)p, "FILP", 4))
				goto garbled;
			cd->forks = hl_get16(p + 22);
			used += 24;
			cd->stage = XFER_INFO_HEADER;
			break;
		case XFER_INFO_HEADER:
			if (avail < 16)
				goto out;
			cd->left = hl_get32(p + 12);
			if (PL_strncmp((const char *)p, "INFO", 4) ||
			    cd->left < 72 || cd->left > HL_MAX_INFO)
				goto garbled;
			used += 16;
			cd->stage = XFER_INFO;
			break;
		case XFER_INFO:
			if ((uint32)avail < cd->left)
				goto out;
			/* Some servers (Mobius) "send" a folder typed without
			 * its "/" rather than refusing. */
			if (!PL_strncmp((const char *)p + 4, "fldr", 4))
				return hotline_as_folder(ce, cd);
			status = hotline_info(ce, cd, p, (int32)cd->left);
			used += (int32)cd->left;
			cd->stage = XFER_DATA_HEADER;
			break;
		case XFER_DATA_HEADER:
		case XFER_RSRC_HEADER:
			if (avail < 16)
				goto out;
			/* No server compresses. */
			if (PL_strncmp((const char *)p,
				       cd->stage == XFER_DATA_HEADER ? "DATA"
								     : "MACR",
				       4) || hl_get32(p + 4) != 0)
				goto garbled;
			cd->left = hl_get32(p + 12);
			used += 16;
			if (cd->stage == XFER_DATA_HEADER) {
				status = hotline_start_stream(ce, cd);
				cd->stage = XFER_DATA;
			} else
				cd->stage = XFER_RSRC;
			break;
		case XFER_DATA:
		case XFER_RSRC:
			if (cd->left && !n)
				goto out;
			if (n && cd->stage == XFER_DATA) {
				status = (*cd->stream->put_block)(cd->stream,
						(const char *)p, n);
				ce->bytes_received += n;
				FE_GraphProgress(CE_WINDOW_ID, CE_URL_S,
						 ce->bytes_received, n,
						 CE_URL_S->content_length);
			} else if (n)
				status = FE_SaveResourceFork(CE_WINDOW_ID,
						(const char *)p, n);
			used += n;
			cd->left -= n;
			if (status < 0 || cd->left)
				break;
			if (cd->stage == XFER_DATA && cd->forks > 2)
				cd->stage = XFER_RSRC_HEADER;
			else {
				cd->next_state = HOTLINE_DONE;
				cd->pause_for_read = FALSE;
			}
			break;
		}
	}
out:
	cd->in_len -= used;
	memmove(cd->in, cd->in + used, cd->in_len);
	return status;
garbled:
	return hotline_fail(ce, "The Hotline server's file is garbled.", NULL);
}

static int hotline_read_file(ActiveEntry *ce, HotlineConData *cd)
{
	int32 n;

	cd->pause_for_read = TRUE;
	/* The login's connection must stay open; drop whatever it brings, so
	 * that the server is never left waiting to send. */
	while (PR_Read(cd->sock, NET_Socket_Buffer,
		       NET_Socket_Buffer_Size) > 0)
		;
	n = PR_Read(cd->xsock, NET_Socket_Buffer, NET_Socket_Buffer_Size);
	if (n < 0 && PR_GetError() == PR_WOULD_BLOCK_ERROR)
		return 0;
	if (n <= 0) {
		cd->pause_for_read = FALSE;
		/* Mobius gives a missing file headers, then nothing. */
		return hotline_fail(ce, cd->stream && CE_URL_S->content_length
				? "The Hotline download was cut short."
				: "The Hotline server couldn't send this file.",
				    NULL);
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
	return hotline_parse_file(ce, cd);
}

static int hotline_port(const char *hostport)
{
	const char *colon = PL_strrchr(hostport, ':');

	return colon ? (int)atol(colon + 1) : HOTLINE_PORT;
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
		int32 len = PL_strlen(cd->path);

		/* "" is the top folder; otherwise no last "/" means a file. */
		if (!len)
			StrAllocCopy(cd->path, "/");
		else
			cd->is_file = cd->path[len - 1] != '/';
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
	if (hotline_userinfo(cd, CE_URL_S->address) < 0) {
		cd->next_state = HOTLINE_ERROR_DONE;
		CE_STATUS = MK_OUT_OF_MEMORY;
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_OUT_OF_MEMORY);
	} else if (hotline_port(cd->hostport) == HL_TRACKER_PORT) {
		/* It has no folders, and takes no login. */
		cd->tracker = TRUE;
		cd->is_file = FALSE;
		PR_FREEIF(cd->user);
		cd->user = NULL;
		hotline_free_pass(&cd->pass);
	} else
		cd->secure = hotline_port(cd->hostport) == HL_TLS_PORT;
	return net_ProcessHotline(ce);
}

static int hotline_start_connect(ActiveEntry *ce, HotlineConData *cd)
{
	PRFileDesc **sock = cd->xfer_url ? &cd->xsock : &cd->sock;
	int status;

	if (!cd->xfer_url &&
	    (cd->need_login || (cd->user && !cd->pass))) {
		cd->need_login = FALSE;
		if (++cd->login_tries > HL_LOGIN_TRIES || !hotline_ask(ce, cd))
			return hotline_fail(ce, cd->login_error
					    ? cd->login_error
					    : "Not logged in.", NULL);
	}
	status = NET_BeginConnect(cd->xfer_url ? cd->xfer_url : cd->hostport,
				  CE_URL_S->IPAddressString, "Hotline",
				  HOTLINE_PORT, sock, FALSE,
				  &cd->tcp_con_data, CE_WINDOW_ID,
				  &CE_URL_S->error_msg, ce->socks_host,
				  ce->socks_port);

	ce->socket = *sock;
	if (*sock)
		NET_TotalNumberOfOpenConnections++;
	if (status < 0) {
		cd->next_state = HOTLINE_ERROR_DONE;
		return status;
	}
	if (status == MK_CONNECTED) {
		cd->next_state = cd->secure ? HOTLINE_START_TLS
					    : HOTLINE_SEND_HELLO;
		NET_SetReadSelect(CE_WINDOW_ID, *sock);
	} else {
		cd->next_state = HOTLINE_FINISH_CONNECT;
		cd->pause_for_read = TRUE;
		ce->con_sock = *sock;
		NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
	}
	return status;
}

static int hotline_finish_connect(ActiveEntry *ce, HotlineConData *cd)
{
	PRFileDesc **sock = cd->xfer_url ? &cd->xsock : &cd->sock;
	int status = NET_FinishConnect(cd->xfer_url ? cd->xfer_url
						    : cd->hostport,
				       "Hotline", HOTLINE_PORT, sock,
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
		ce->socket = *sock;
		cd->next_state = cd->secure ? HOTLINE_START_TLS
					    : HOTLINE_SEND_HELLO;
		NET_SetReadSelect(CE_WINDOW_ID, *sock);
	} else {
		if (ce->con_sock != *sock) {
			NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
			ce->con_sock = *sock;
			NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
		}
		cd->pause_for_read = TRUE;
	}
	return status;
}

static int hotline_start_tls(ActiveEntry *ce, HotlineConData *cd)
{
	/* The transfer's port is another server as far as TLS sessions go. */
	char *host = cd->xfer_url
		? NET_ParseURL(cd->xfer_url, GET_HOST_PART) : NULL;
	int status;

	if (cd->xfer_url && !host)
		return MK_OUT_OF_MEMORY;
	status = NET_TLSStart(cd->xfer_url ? cd->xsock : cd->sock,
			      host ? host : cd->hostport);
	if (status < 0)
		CE_URL_S->error_msg = NET_ExplainErrorDetails(status,
							      cd->hostport, 0);
	else
		cd->next_state = HOTLINE_TLS_HANDSHAKE;
	PR_FREEIF(host);
	return status;
}

static int hotline_tls_handshake(ActiveEntry *ce, HotlineConData *cd)
{
	PRFileDesc *sock = cd->xfer_url ? cd->xsock : cd->sock;
	int status = NET_TLSHandshake(sock);

	if (status == 0) {
		cd->pause_for_read = TRUE;
		return 0;
	}
	if (status > 0) {
		if (!cd->xfer_url)
			CE_URL_S->security_on = NET_TLSSecure(sock)
						? SSL_SECURITY_STATUS_ON_HIGH
						: SSL_SECURITY_STATUS_OFF;
		cd->next_state = HOTLINE_SEND_HELLO;
		return 0;
	}
	/* A busy Mobius drops the connection before the handshake. */
	if (!cd->xfer_url && NET_TLSError(sock) == BR_ERR_IO &&
	    cd->retries < HL_RETRIES)
		return hotline_retry(ce, cd);
	if (cd->xfer_url || !NET_TLSShowErrorPage(ce, sock, status,
						  cd->hostport))
		CE_URL_S->error_msg = NET_ExplainErrorDetails(
			status, cd->hostport, NET_TLSError(sock));
	return status;
}

/* The first bytes of a connection: the login's hello, or "HTXF", the
 * download's reference number and two zeroes. */
static int hotline_hello(ActiveEntry *ce, HotlineConData *cd)
{
	unsigned char htxf[16];
	int status;

	cd->pause_for_read = TRUE;
	/* Not on reconnecting: hotline_parse is still using it then. */
	cd->in_len = 0;
	if (cd->xfer_url) {
		memset(htxf, 0, sizeof htxf);
		memcpy(htxf, "HTXF", 4);
		hl_put32(htxf + 4, cd->refnum);
		cd->next_state = HOTLINE_XFER_READ;
		return hotline_write(ce, cd, htxf, sizeof htxf);
	}
	/* "TRTP" "HOTL", version 1, subversion 2; a tracker is asked with
	 * "HTRK", version 1 */
	status = cd->tracker
		? hotline_write(ce, cd, "HTRK\0\1", 6)
		: hotline_write(ce, cd, "TRTPHOTL\0\1\0\2", 12);
	cd->next_state = HOTLINE_READ;
	if (status < 0 && cd->retries < HL_RETRIES)
		status = hotline_retry(ce, cd);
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
		case HOTLINE_START_TLS:
			CE_STATUS = hotline_start_tls(ce, cd);
			break;
		case HOTLINE_TLS_HANDSHAKE:
			CE_STATUS = hotline_tls_handshake(ce, cd);
			break;
		case HOTLINE_SEND_HELLO:
			CE_STATUS = hotline_hello(ce, cd);
			break;
		case HOTLINE_READ:
			CE_STATUS = hotline_read(ce, cd);
			break;
		case HOTLINE_XFER_READ:
			CE_STATUS = hotline_read_file(ce, cd);
			break;
		case HOTLINE_DONE:
			hotline_close(ce, cd);
			if (cd->graph)
				FE_GraphProgressDestroy(CE_WINDOW_ID, CE_URL_S,
						CE_URL_S->content_length,
						ce->bytes_received);
			if (cd->graph)
				FE_SetFinderFlags(CE_WINDOW_ID,
						  (uint16)cd->finder_flags);
			if (cd->stream)
				(*cd->stream->complete)(cd->stream);
			cd->next_state = HOTLINE_FREE;
			CE_STATUS = MK_DATA_LOADED;
			break;
		case HOTLINE_ERROR_DONE:
			hotline_end_wait(ce);
			hotline_close(ce, cd);
			if (cd->graph)
				FE_GraphProgressDestroy(CE_WINDOW_ID, CE_URL_S,
						CE_URL_S->content_length,
						ce->bytes_received);
			if (cd->stream)
				(*cd->stream->abort)(cd->stream, CE_STATUS);
			cd->next_state = HOTLINE_FREE;
			break;
		case HOTLINE_FREE:
			PR_FREEIF(cd->refused);
			PR_FREEIF(cd->xfer_url);
			PR_FREEIF(cd->stream);
			PR_FREEIF(cd->hostport);
			PR_FREEIF(cd->user);
			hotline_free_pass(&cd->pass);
			PR_FREEIF(cd->login_error);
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
