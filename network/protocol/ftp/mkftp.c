/* mkftp: ftp:// URLs (RFC 959), read-only.
 *
 * Logs in as anonymous, or as the URL's user:password@ (asking for what's
 * missing or wrong), then fetches the path in binary mode over a passive data
 * connection (EPSV, or PASV, always to the control connection's host). A file
 * goes to the browser by its extension's type, so it's shown or saved; a
 * directory is listed with MLSD, or LIST in the Unix or DOS format, and goes
 * to the browser as application/http-index-format, which mkfile.c draws as
 * the same folder listing as file: URLs. A path that turns out to be a
 * directory is reloaded with a slash, so its links resolve inside it.
 *
 * Paths are relative to the login directory, as RFC 1738 has them; %2F at the
 * start makes one absolute. ;type=a fetches in ASCII and ;type=d lists.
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
#include "mkftp.h"

#include "xpgetstr.h"
extern int XP_COULD_NOT_LOGIN_TO_FTP_SERVER;
extern int XP_PROGRESS_RECEIVE_FTPFILE;
extern int XP_PROGRESS_RECEIVE_FTPDIR;
extern int MK_OUT_OF_MEMORY;
extern int MK_MALFORMED_URL_ERROR;
extern int MK_TCP_READ_ERROR;
extern int MK_TCP_WRITE_ERROR;
extern int MK_SERVER_DISCONNECTED;
extern int MK_UNABLE_TO_LOCATE_FILE;
extern int MK_UNABLE_TO_USE_PASV_FTP;
extern int MK_UNABLE_TO_CHANGE_FTP_MODE;

#define FTP_PORT 21
#define FTP_ANON_PASSWORD "netscorch@"
/* Longest reply or listing line kept; the rest of a longer one is dropped. */
#define FTP_LINE_MAX 4096
/* How much of a reply is kept to show in an error. */
#define FTP_REPLY_MAX 2048
#define FTP_LOGIN_TRIES 3

typedef enum {
	FTP_START_CONNECT,
	FTP_FINISH_CONNECT,
	FTP_READ_REPLY,
	FTP_GREETING,
	FTP_USER_REPLY,
	FTP_PASS_REPLY,
	FTP_TYPE_REPLY,
	FTP_SIZE_REPLY,
	FTP_CWD_REPLY,
	FTP_EPSV_REPLY,
	FTP_PASV_REPLY,
	FTP_DATA_FINISH_CONNECT,
	FTP_XFER_REPLY,
	FTP_RETR_CWD_REPLY,
	FTP_DATA_READ,
	FTP_XFER_DONE_REPLY,
	FTP_DONE,
	FTP_ERROR_DONE,
	FTP_FREE
} FTPState;

/* What the data connection is for. */
typedef enum {
	FTP_RETR,
	FTP_MLSD,
	FTP_LIST
} FTPOp;

typedef struct {
	FTPState next_state;
	FTPState reply_state;	/* where FTP_READ_REPLY goes with a reply */
	char *hostport;		/* host[:port] from the URL */
	char *host;		/* the host alone, for the data connection */
	char *user;		/* NULL for anonymous */
	char *pass;
	char *path;		/* unescaped, relative to the login directory */
	char type;		/* 'i', 'a', or 'd' to list */
	Bool is_dir;
	Bool no_epsv;
	int login_tries;
	FTPOp op;
	PRFileDesc *csock;
	PRFileDesc *dsock;
	TCP_ConData *ctcp;
	TCP_ConData *dtcp;
	char *data_addr;	/* host:port of the data connection */
	NET_StreamClass *stream;
	Bool pause_for_read;
	Bool destroy_graph_progress;
	int reply_code;
	int multi_code;		/* code of a multi-line reply in progress */
	char *reply;		/* the reply's text, for errors */
	char cbuf[FTP_LINE_MAX];	/* control bytes not yet used */
	int32 cbuf_len;
	char line[FTP_LINE_MAX + 1];	/* listing line being built */
	int32 line_len;
	Bool line_skip;		/* dropping the rest of a long line */
	int32 size;		/* from SIZE, or 0 */
} FTPConData;

#define CE_URL_S ce->URL_s
#define CE_STATUS ce->status
#define CE_WINDOW_ID ce->window_id

static int32 net_ProcessFTP(ActiveEntry *ce);

static void ftp_close(ActiveEntry *ce, PRFileDesc **sock)
{
	if (!*sock)
		return;
	NET_ClearDNSSelect(CE_WINDOW_ID, *sock);
	NET_ClearReadSelect(CE_WINDOW_ID, *sock);
	NET_ClearConnectSelect(CE_WINDOW_ID, *sock);
	if (ce->socket == *sock)
		ce->socket = NULL;
	if (ce->con_sock == *sock)
		ce->con_sock = NULL;
	PR_Close(*sock);
	NET_TotalNumberOfOpenConnections--;
	*sock = NULL;
}

/* Makes sock the one netlib waits to read from. */
static void ftp_wait_on(ActiveEntry *ce, PRFileDesc *sock)
{
	if (ce->socket && ce->socket != sock)
		NET_ClearReadSelect(CE_WINDOW_ID, ce->socket);
	ce->socket = sock;
	NET_SetReadSelect(CE_WINDOW_ID, sock);
}

static int ftp_fail(ActiveEntry *ce, FTPConData *cd, int status,
		    const char *what)
{
	PR_FREEIF(CE_URL_S->error_msg);
	if (cd->reply && *cd->reply)
		CE_URL_S->error_msg = PR_smprintf("%s\n\n%s", what, cd->reply);
	else
		CE_URL_S->error_msg = PL_strdup(what);
	return status;
}

/* Splits ftp://[user[:pass]@]host[:port]/path[;type=X] into cd. */
static int ftp_parse_url(FTPConData *cd, const char *address)
{
	const char *start = PL_strstr(address, "://");
	const char *end, *at, *p;
	char *semi, *colon;

	if (!start)
		return MK_MALFORMED_URL_ERROR;
	start += 3;
	end = start + strcspn(start, "/?#");
	at = NULL;
	for (p = start; p < end; p++)
		if (*p == '@')
			at = p;
	if (at) {
		char *userinfo = PL_strndup(start, at - start);

		if (!userinfo)
			return MK_OUT_OF_MEMORY;
		colon = PL_strchr(userinfo, ':');
		if (colon) {
			*colon++ = '\0';
			cd->pass = PL_strdup(colon);
			if (cd->pass)
				NET_UnEscape(cd->pass);
		}
		NET_UnEscape(userinfo);
		cd->user = userinfo;
		start = at + 1;
	}
	cd->hostport = PL_strndup(start, end - start);
	cd->host = PL_strndup(start, end - start);
	if (!cd->hostport || !cd->host || (at && !cd->user))
		return MK_OUT_OF_MEMORY;
	colon = PL_strchr(cd->host, ':');
	if (colon)
		*colon = '\0';
	if (!*cd->host)
		return MK_MALFORMED_URL_ERROR;
	/* An empty user is anonymous. */
	if (cd->user && !*cd->user) {
		PR_FREEIF(cd->user);
		PR_FREEIF(cd->pass);
	}

	cd->type = 'i';
	p = *end == '/' ? end + 1 : end;
	cd->path = PL_strndup(p, strcspn(p, "?#"));
	if (!cd->path)
		return MK_OUT_OF_MEMORY;
	semi = PL_strcasestr(cd->path, ";type=");
	if (semi) {
		char t = XP_TO_LOWER(semi[6]);

		if ((t == 'a' || t == 'i' || t == 'd') && !semi[7])
			cd->type = t;
		*semi = '\0';
	}
	NET_UnEscape(cd->path);
	if (PL_strpbrk(cd->path, "\r\n") ||
	    (cd->user && PL_strpbrk(cd->user, "\r\n")) ||
	    (cd->pass && PL_strpbrk(cd->pass, "\r\n")))
		return MK_MALFORMED_URL_ERROR;
	{
		size_t n = PL_strlen(cd->path);

		cd->is_dir = cd->type == 'd' || n == 0 ||
			     cd->path[n - 1] == '/';
		/* CWD to "pub", not "pub/"; but "/" alone is the root. */
		if (n > 1 && cd->path[n - 1] == '/')
			cd->path[n - 1] = '\0';
	}
	return 0;
}

/* Sends a command and goes on to state with its reply. */
static int ftp_send(ActiveEntry *ce, FTPConData *cd, const char *cmd,
		    const char *arg, FTPState state)
{
	char *line = PR_smprintf("%s%s%s\r\n", cmd, arg ? " " : "",
				 arg ? arg : "");
	int status;

	if (!line)
		return MK_OUT_OF_MEMORY;
	status = NET_BlockingWrite(cd->csock, line, PL_strlen(line));
	/* The password isn't left lying about. */
	memset(line, 0, PL_strlen(line));
	PR_Free(line);
	if (status < 0) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_TCP_WRITE_ERROR,
							      PR_GetError());
		return MK_TCP_WRITE_ERROR;
	}
	PR_FREEIF(cd->reply);
	cd->reply_code = 0;
	cd->multi_code = 0;
	cd->reply_state = state;
	cd->next_state = FTP_READ_REPLY;
	ftp_wait_on(ce, cd->csock);
	return 0;
}

static int ftp_start_connect(ActiveEntry *ce, FTPConData *cd)
{
	int status = NET_BeginConnect(cd->hostport, CE_URL_S->IPAddressString,
				      "FTP", FTP_PORT, &cd->csock, FALSE,
				      &cd->ctcp, CE_WINDOW_ID,
				      &CE_URL_S->error_msg, ce->socks_host,
				      ce->socks_port);

	ce->socket = cd->csock;
	if (cd->csock)
		NET_TotalNumberOfOpenConnections++;
	if (status < 0)
		return status;
	cd->reply_state = FTP_GREETING;
	if (status == MK_CONNECTED) {
		cd->next_state = FTP_READ_REPLY;
		ftp_wait_on(ce, cd->csock);
	} else {
		cd->next_state = FTP_FINISH_CONNECT;
		cd->pause_for_read = TRUE;
		ce->con_sock = cd->csock;
		NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
	}
	return status;
}

/* Asks for the data once its connection is there. */
static int ftp_send_data_cmd(ActiveEntry *ce, FTPConData *cd)
{
	switch (cd->op) {
	case FTP_RETR:
		return ftp_send(ce, cd, "RETR", cd->path, FTP_XFER_REPLY);
	case FTP_MLSD:
		return ftp_send(ce, cd, "MLSD", NULL, FTP_XFER_REPLY);
	default:
		return ftp_send(ce, cd, "LIST", NULL, FTP_XFER_REPLY);
	}
}

/* Finishes the control connection (data FALSE) or the data one. */
static int ftp_finish_connect(ActiveEntry *ce, FTPConData *cd, Bool data)
{
	PRFileDesc **sock = data ? &cd->dsock : &cd->csock;
	int status = NET_FinishConnect(data ? cd->data_addr : cd->hostport,
				       "FTP", FTP_PORT, sock,
				       data ? &cd->dtcp : &cd->ctcp,
				       CE_WINDOW_ID, &CE_URL_S->error_msg);

	if (status < 0) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = NULL;
		return status;
	}
	if (status == MK_CONNECTED) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = NULL;
		if (!data) {
			cd->next_state = FTP_READ_REPLY;
			ftp_wait_on(ce, cd->csock);
			return status;
		}
		return ftp_send_data_cmd(ce, cd);
	}
	if (ce->con_sock != *sock) {
		NET_ClearConnectSelect(CE_WINDOW_ID, ce->con_sock);
		ce->con_sock = *sock;
		NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
	}
	cd->pause_for_read = TRUE;
	return status;
}

/* Reads the control connection until a whole reply is in. */
static int ftp_read_reply(ActiveEntry *ce, FTPConData *cd)
{
	for (;;) {
		char *lf = memchr(cd->cbuf, '\n', cd->cbuf_len);
		int32 len, used;
		char *line;

		if (!lf && cd->cbuf_len < FTP_LINE_MAX) {
			int32 n = PR_Read(cd->csock, cd->cbuf + cd->cbuf_len,
					  FTP_LINE_MAX - cd->cbuf_len);

			if (n < 0) {
				int err = PR_GetError();

				if (err == PR_WOULD_BLOCK_ERROR) {
					cd->pause_for_read = TRUE;
					return 0;
				}
				CE_URL_S->error_msg = NET_ExplainErrorDetails(
					MK_TCP_READ_ERROR, err);
				return MK_TCP_READ_ERROR;
			}
			if (n == 0) {
				CE_URL_S->error_msg = NET_ExplainErrorDetails(
					MK_SERVER_DISCONNECTED);
				return MK_SERVER_DISCONNECTED;
			}
			cd->cbuf_len += n;
			continue;
		}
		/* A line too long for the buffer is cut short. */
		len = lf ? lf - cd->cbuf : cd->cbuf_len;
		used = lf ? len + 1 : len;
		if (len > 0 && cd->cbuf[len - 1] == '\r')
			len--;
		line = PL_strndup(cd->cbuf, len);
		memmove(cd->cbuf, cd->cbuf + used, cd->cbuf_len - used);
		cd->cbuf_len -= used;
		if (!line)
			return MK_OUT_OF_MEMORY;
		if (!cd->reply || PL_strlen(cd->reply) < FTP_REPLY_MAX) {
			if (cd->reply)
				StrAllocCat(cd->reply, "\n");
			StrAllocCat(cd->reply, line);
		}
		if (len >= 3 && XP_IS_DIGIT(line[0]) && XP_IS_DIGIT(line[1]) &&
		    XP_IS_DIGIT(line[2])) {
			int code = (line[0] - '0') * 100 + (line[1] - '0') * 10 +
				   (line[2] - '0');
			char sep = len > 3 ? line[3] : ' ';

			if (!cd->multi_code) {
				if (sep == '-')
					cd->multi_code = code;
				else
					cd->reply_code = code;
			} else if (code == cd->multi_code && sep == ' ') {
				cd->reply_code = code;
			}
		}
		PR_Free(line);
		if (cd->reply_code) {
			/* 1xx is a preliminary reply: another follows,
			 * except where the state wants it (150 before data). */
			if (cd->reply_code < 200 &&
			    cd->reply_state != FTP_XFER_REPLY) {
				PR_FREEIF(cd->reply);
				cd->reply_code = 0;
				cd->multi_code = 0;
				continue;
			}
			cd->multi_code = 0;
			cd->next_state = cd->reply_state;
			return 0;
		}
	}
}

/* Asks for a user name and password after a refused login. */
static Bool ftp_ask_login(ActiveEntry *ce, FTPConData *cd)
{
	char *def, *u, *p = NULL;
	char *msg;
	Bool ok;

	if (++cd->login_tries > FTP_LOGIN_TRIES)
		return FALSE;
	def = cd->user ? PL_strdup(cd->user) : NULL;
	u = def;
	msg = PR_smprintf("Enter your name and password for the FTP server "
			  "at %s.", cd->host);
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
		PR_FREEIF(p);
		return FALSE;
	}
	PR_FREEIF(cd->user);
	if (cd->pass) {
		memset(cd->pass, 0, PL_strlen(cd->pass));
		PR_Free(cd->pass);
	}
	cd->user = u;
	cd->pass = p ? p : PL_strdup("");
	return cd->pass != NULL;
}

static int ftp_login_failed(ActiveEntry *ce, FTPConData *cd)
{
	if (ftp_ask_login(ce, cd))
		return ftp_send(ce, cd, "USER", cd->user, FTP_USER_REPLY);
	return ftp_fail(ce, cd, MK_UNABLE_TO_LOGIN,
			XP_GetString(XP_COULD_NOT_LOGIN_TO_FTP_SERVER));
}

static int ftp_logged_in(ActiveEntry *ce, FTPConData *cd)
{
	return ftp_send(ce, cd, "TYPE", cd->type == 'a' ? "A" : "I",
			FTP_TYPE_REPLY);
}

/* Opens a passive data connection for op. */
static int ftp_passive(ActiveEntry *ce, FTPConData *cd, FTPOp op)
{
	cd->op = op;
	if (cd->no_epsv)
		return ftp_send(ce, cd, "PASV", NULL, FTP_PASV_REPLY);
	return ftp_send(ce, cd, "EPSV", NULL, FTP_EPSV_REPLY);
}

static int ftp_data_connect(ActiveEntry *ce, FTPConData *cd, long port)
{
	int status;

	if (port <= 0 || port > 65535)
		return ftp_fail(ce, cd, MK_UNABLE_TO_USE_PASV_FTP,
				XP_GetString(MK_UNABLE_TO_USE_PASV_FTP));
	/* Always the control connection's host, whatever PASV says: a server
	 * can't send the data connection anywhere else. */
	PR_FREEIF(cd->data_addr);
	cd->data_addr = PR_smprintf("%s:%ld", cd->host, port);
	if (!cd->data_addr)
		return MK_OUT_OF_MEMORY;
	if (cd->dtcp) {
		NET_FreeTCPConData(cd->dtcp);
		cd->dtcp = NULL;
	}
	status = NET_BeginConnect(cd->data_addr, NULL, "FTP", (int)port,
				  &cd->dsock, FALSE, &cd->dtcp, CE_WINDOW_ID,
				  &CE_URL_S->error_msg, ce->socks_host,
				  ce->socks_port);
	if (cd->dsock)
		NET_TotalNumberOfOpenConnections++;
	if (status < 0)
		return status;
	if (status == MK_CONNECTED)
		return ftp_send_data_cmd(ce, cd);
	if (ce->socket)
		NET_ClearReadSelect(CE_WINDOW_ID, ce->socket);
	ce->con_sock = cd->dsock;
	NET_SetConnectSelect(CE_WINDOW_ID, ce->con_sock);
	cd->next_state = FTP_DATA_FINISH_CONNECT;
	return status;
}

/* 229 Entering Extended Passive Mode (|||port|) */
static long ftp_epsv_port(const char *reply)
{
	const char *p = reply ? PL_strchr(reply, '(') : NULL;
	char d;
	long port = 0;

	if (!p || !p[1])
		return -1;
	d = p[1];
	if (p[2] != d || p[3] != d)
		return -1;
	for (p += 4; XP_IS_DIGIT(*p); p++)
		if ((port = port * 10 + (*p - '0')) > 65535)
			return -1;
	return *p == d ? port : -1;
}

/* 227 Entering Passive Mode (h1,h2,h3,h4,p1,p2) */
static long ftp_pasv_port(const char *reply)
{
	const char *p;
	long n[6];
	int i;

	if (!reply || PL_strlen(reply) < 4)
		return -1;
	for (p = reply + 4; *p && !XP_IS_DIGIT(*p); p++)
		;
	for (i = 0; i < 6; i++) {
		n[i] = 0;
		if (!XP_IS_DIGIT(*p))
			return -1;
		for (; XP_IS_DIGIT(*p); p++)
			if ((n[i] = n[i] * 10 + (*p - '0')) > 255)
				return -1;
		if (i < 5 && *p++ != ',')
			return -1;
	}
	return n[4] * 256 + n[5];
}

/* ftp://host/dir is a directory: load ftp://host/dir/ instead. */
static int ftp_redirect_to_dir(ActiveEntry *ce)
{
	char *addr = PL_strdup(CE_URL_S->address);
	char *end;

	if (!addr)
		return MK_OUT_OF_MEMORY;
	end = addr + strcspn(addr, "?#");
	*end = '\0';
	StrAllocCat(addr, "/");
	if (!addr)
		return MK_OUT_OF_MEMORY;
	PR_Free(CE_URL_S->address);
	CE_URL_S->address = addr;
	CE_URL_S->address_modified = TRUE;
	PR_FREEIF(CE_URL_S->content_type);
	CE_URL_S->content_type = NULL;
	CE_URL_S->content_length = 0;
	return MK_DO_REDIRECT;
}

static const char *const ftp_months[12] = {
	"Jan", "Feb", "Mar", "Apr", "May", "Jun",
	"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

/* One http-index-format line for a listing entry. date is "" or a date
 * XP_ParseTimeString reads. */
static int ftp_index_entry(FTPConData *cd, const char *name, long size,
			   const char *kind, const char *date)
{
	char *esc_name, *esc_date, *line;
	const char *type;
	int status;

	if (!*name || !PL_strcmp(name, ".") || !PL_strcmp(name, ".."))
		return 0;
	if (!PL_strcmp(kind, "Directory"))
		type = APPLICATION_HTTP_INDEX;
	else
		type = NET_cinfo_find_type((char *)name)->type;
	esc_name = NET_Escape(name, URL_PATH);
	esc_date = NET_Escape(*date ? date : "-", URL_PATH);
	line = esc_name && esc_date
		? PR_smprintf("201: %s %ld %s %s %s\r\n", esc_name, size,
			      type ? type : "-", kind, esc_date)
		: NULL;
	PR_FREEIF(esc_name);
	PR_FREEIF(esc_date);
	if (!line)
		return MK_OUT_OF_MEMORY;
	status = (*cd->stream->put_block)(cd->stream, line, PL_strlen(line));
	PR_Free(line);
	return status;
}

/* type=dir;size=123;modify=20240101120000; name */
static int ftp_mlsd_line(FTPConData *cd, char *line)
{
	char *name = PL_strchr(line, ' ');
	char *fact, *next;
	const char *kind = "File";
	long size = 0;
	char date[40];

	date[0] = '\0';
	if (!name)
		return 0;
	*name++ = '\0';
	for (fact = line; *fact; fact = next) {
		next = PL_strchr(fact, ';');
		if (next)
			*next++ = '\0';
		else
			next = fact + PL_strlen(fact);
		if (!PL_strncasecmp(fact, "type=", 5)) {
			const char *t = fact + 5;

			if (!PL_strcasecmp(t, "cdir") || !PL_strcasecmp(t, "pdir"))
				return 0;
			if (!PL_strcasecmp(t, "dir"))
				kind = "Directory";
			else if (!PL_strncasecmp(t, "OS.unix=slink", 13) ||
				 !PL_strncasecmp(t, "OS.unix=symlink", 15))
				kind = "Symbolic-Link";
		} else if (!PL_strncasecmp(fact, "size=", 5)) {
			size = atol(fact + 5);
		} else if (!PL_strncasecmp(fact, "modify=", 7) &&
			   PL_strlen(fact + 7) >= 14) {
			const char *m = fact + 7;
			int mon = (m[4] - '0') * 10 + (m[5] - '0');

			if (mon >= 1 && mon <= 12)
				PR_snprintf(date, sizeof date,
					    "%.2s %s %.4s %.2s:%.2s:%.2s GMT",
					    m + 6, ftp_months[mon - 1], m,
					    m + 8, m + 10, m + 12);
		}
	}
	return ftp_index_entry(cd, name, size, kind, date);
}

static int ftp_month(const char *s)
{
	int i;

	for (i = 0; i < 12; i++)
		if (!PL_strncasecmp(s, ftp_months[i], 3) && !s[3])
			return i;
	return -1;
}

#define FTP_MAX_TOKENS 12

/* drwxr-xr-x 2 owner group 4096 Dec 19 19:04 name
 * -rw-r--r-- 1 owner 123 Dec 19  2020 name     (no group)
 * lrwxrwxrwx 1 owner group 7 Dec 19 19:04 name -> target */
static int ftp_unix_line(FTPConData *cd, char *line)
{
	char *tok[FTP_MAX_TOKENS];
	char *start[FTP_MAX_TOKENS];
	char *p = line;
	int n = 0, i, mon = -1;
	const char *kind;
	char date[40];
	char *name, *arrow;

	/* Tokens up to the date; the name is everything after it. */
	while (n < FTP_MAX_TOKENS) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (!*p)
			break;
		start[n] = p;
		while (*p && *p != ' ' && *p != '\t')
			p++;
		tok[n] = PL_strndup(start[n], p - start[n]);
		if (!tok[n])
			break;
		n++;
		if (n >= 4 && (mon = ftp_month(tok[n - 3])) >= 0 &&
		    XP_IS_DIGIT(tok[n - 2][0]) && XP_IS_DIGIT(tok[n - 1][0]))
			break;
		mon = -1;
	}
	if (mon < 0 || n < 5 || !*p) {
		for (i = 0; i < n; i++)
			PR_Free(tok[i]);
		return 0;
	}
	/* The name starts one space after the date's last token. */
	name = p + 1;
	switch (tok[0][0]) {
	case 'd':
		kind = "Directory";
		break;
	case 'l':
		kind = "Symbolic-Link";
		arrow = PL_strstr(name, " -> ");
		if (arrow)
			*arrow = '\0';
		break;
	default:
		kind = "File";
		break;
	}
	if (PL_strchr(tok[n - 1], ':')) {
		/* This year, unless that's in the future: then last year. */
		time_t now = time(NULL);
		struct tm *tm = gmtime(&now);
		int year = tm ? tm->tm_year + 1900 : 1970;

		if (tm && (mon > tm->tm_mon + 1 ||
			   (mon == tm->tm_mon + 1 &&
			    atoi(tok[n - 2]) > tm->tm_mday)))
			year--;
		PR_snprintf(date, sizeof date, "%.2s %s %d %.5s:00 GMT",
			    tok[n - 2], ftp_months[mon], year, tok[n - 1]);
	} else {
		PR_snprintf(date, sizeof date, "%.2s %s %.4s 00:00:00 GMT",
			    tok[n - 2], ftp_months[mon], tok[n - 1]);
	}
	i = ftp_index_entry(cd, name, kind[0] == 'D' ? 0 : atol(tok[n - 4]),
			    kind, date);
	{
		int j;

		for (j = 0; j < n; j++)
			PR_Free(tok[j]);
	}
	return i;
}

/* 12-19-20  07:04PM       <DIR>          name
 * 12-19-2020  07:04PM            1234 name */
static int ftp_dos_line(FTPConData *cd, char *line)
{
	int m, d, y, hh, mm;
	char ampm[3], what[32];
	int used = 0;
	char date[40];
	char *name;

	ampm[0] = '\0';
	if (sscanf(line, "%d-%d-%d %d:%d%2s %31s %n", &m, &d, &y, &hh, &mm,
		   ampm, what, &used) < 7 || !used || m < 1 || m > 12)
		return 0;
	name = line + used;
	if (y < 70)
		y += 2000;
	else if (y < 100)
		y += 1900;
	if (!PL_strcasecmp(ampm, "PM") && hh < 12)
		hh += 12;
	else if (!PL_strcasecmp(ampm, "AM") && hh == 12)
		hh = 0;
	PR_snprintf(date, sizeof date, "%02d %s %d %02d:%02d:00 GMT", d,
		    ftp_months[m - 1], y, hh, mm);
	if (!PL_strcasecmp(what, "<DIR>"))
		return ftp_index_entry(cd, name, 0, "Directory", date);
	return ftp_index_entry(cd, name, atol(what), "File", date);
}

static int ftp_list_line(FTPConData *cd, char *line)
{
	if (cd->op == FTP_MLSD)
		return ftp_mlsd_line(cd, line);
	if (XP_IS_DIGIT(line[0]))
		return ftp_dos_line(cd, line);
	return ftp_unix_line(cd, line);
}

static int ftp_list_data(FTPConData *cd, const char *buf, int32 len)
{
	int32 i;
	int status = 0;

	for (i = 0; i < len && status >= 0; i++) {
		if (buf[i] == '\n') {
			int32 n = cd->line_len;

			if (n > 0 && cd->line[n - 1] == '\r')
				n--;
			cd->line[n] = '\0';
			if (!cd->line_skip)
				status = ftp_list_line(cd, cd->line);
			cd->line_len = 0;
			cd->line_skip = FALSE;
		} else if (cd->line_len < FTP_LINE_MAX) {
			cd->line[cd->line_len++] = buf[i];
		} else {
			cd->line_skip = TRUE;
		}
	}
	return status;
}

/* What a downloaded file is: its extension's type, else text if the start
 * of it looks like text. */
static void ftp_file_type(ActiveEntry *ce, FTPConData *cd, const char *buf,
			  int32 len)
{
	NET_cinfo *ci = NET_cinfo_find_type(cd->path);
	const char *type = APPLICATION_OCTET_STREAM;

	if (ci && !ci->is_default && ci->type) {
		type = ci->type;
	} else if (cd->type == 'a') {
		type = TEXT_PLAIN;
	} else {
		int32 i;

		for (i = 0; i < len; i++) {
			unsigned char c = (unsigned char)buf[i];

			if (c < 0x20 && c != '\t' && c != '\n' && c != '\r' &&
			    c != '\f')
				break;
		}
		if (len > 0 && i == len)
			type = TEXT_PLAIN;
	}
	StrAllocCopy(CE_URL_S->content_type, type);
}

static int ftp_setup_stream(ActiveEntry *ce, FTPConData *cd)
{
	cd->stream = NET_StreamBuilder(ce->format_out, CE_URL_S, CE_WINDOW_ID);
	if (!cd->stream) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_UNABLE_TO_CONVERT);
		return MK_UNABLE_TO_CONVERT;
	}
	FE_GraphProgressInit(CE_WINDOW_ID, CE_URL_S, CE_URL_S->content_length);
	cd->destroy_graph_progress = TRUE;
	return 0;
}

/* The start of a listing: the base URL and the fields that follow. */
static int ftp_start_listing(ActiveEntry *ce, FTPConData *cd)
{
	char *head, *base, *end;
	int status;

	StrAllocCopy(CE_URL_S->content_type, APPLICATION_HTTP_INDEX);
	status = ftp_setup_stream(ce, cd);
	if (status < 0)
		return status;
	/* Links are relative to the directory itself, so the base is its URL
	 * with a slash and without ;type=d. */
	base = PL_strdup(CE_URL_S->address);
	if (!base)
		return MK_OUT_OF_MEMORY;
	end = base + strcspn(base, "?#");
	*end = '\0';
	end = PL_strcasestr(base, ";type=");
	if (end)
		*end = '\0';
	if (*base && base[PL_strlen(base) - 1] != '/')
		StrAllocCat(base, "/");
	if (!base)
		return MK_OUT_OF_MEMORY;
	head = PR_smprintf("300: %s\r\n200: Filename Content-Length "
			   "Content-Type File-type Last-Modified\r\n", base);
	PR_Free(base);
	if (!head)
		return MK_OUT_OF_MEMORY;
	status = (*cd->stream->put_block)(cd->stream, head, PL_strlen(head));
	PR_Free(head);
	return status;
}

static int ftp_data_read(ActiveEntry *ce, FTPConData *cd)
{
	int32 size = NET_Socket_Buffer_Size;
	int32 n;

	cd->pause_for_read = TRUE;
	if (cd->stream) {
		unsigned int ready = (*cd->stream->is_write_ready)(cd->stream);

		if (!ready)
			return 0;
		if (cd->op == FTP_RETR && ready < (unsigned int)size)
			size = ready;
	}
	n = PR_Read(cd->dsock, NET_Socket_Buffer, size);
	if (n < 0) {
		int err = PR_GetError();

		if (err == PR_WOULD_BLOCK_ERROR)
			return 0;
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_TCP_READ_ERROR,
							      err);
		return MK_TCP_READ_ERROR;
	}
	if (n == 0) {
		int status = 0;

		ftp_close(ce, &cd->dsock);
		/* An empty file still makes a (blank) page or download. */
		if (!cd->stream) {
			ftp_file_type(ce, cd, NULL, 0);
			status = ftp_setup_stream(ce, cd);
		}
		if (status < 0)
			return status;
		PR_FREEIF(cd->reply);
		cd->reply_code = 0;
		cd->multi_code = 0;
		cd->reply_state = FTP_XFER_DONE_REPLY;
		cd->next_state = FTP_READ_REPLY;
		cd->pause_for_read = FALSE;
		ftp_wait_on(ce, cd->csock);
		return 0;
	}
	if (!cd->stream) {
		int status;

		ftp_file_type(ce, cd, NET_Socket_Buffer, n);
		status = ftp_setup_stream(ce, cd);
		if (status < 0)
			return status;
	}
	ce->bytes_received += n;
	FE_GraphProgress(CE_WINDOW_ID, CE_URL_S, ce->bytes_received, n,
			 CE_URL_S->content_length);
	if (cd->op == FTP_RETR)
		return (*cd->stream->put_block)(cd->stream, NET_Socket_Buffer,
						n);
	return ftp_list_data(cd, NET_Socket_Buffer, n);
}

/* Handles a reply; returns the status for CE_STATUS. */
static int ftp_reply(ActiveEntry *ce, FTPConData *cd)
{
	int code = cd->reply_code;

	switch (cd->next_state) {
	case FTP_GREETING:
		if (code != 220)
			return ftp_fail(ce, cd, MK_UNABLE_TO_LOGIN,
					XP_GetString(XP_COULD_NOT_LOGIN_TO_FTP_SERVER));
		return ftp_send(ce, cd, "USER",
				cd->user ? cd->user : "anonymous",
				FTP_USER_REPLY);
	case FTP_USER_REPLY:
		if (code == 230)
			return ftp_logged_in(ce, cd);
		if (code == 331) {
			if (cd->user && !cd->pass && !ftp_ask_login(ce, cd))
				return ftp_fail(ce, cd, MK_UNABLE_TO_LOGIN,
						XP_GetString(XP_COULD_NOT_LOGIN_TO_FTP_SERVER));
			return ftp_send(ce, cd, "PASS",
					cd->user ? cd->pass : FTP_ANON_PASSWORD,
					FTP_PASS_REPLY);
		}
		return ftp_login_failed(ce, cd);
	case FTP_PASS_REPLY:
		if (code == 230 || code == 202)
			return ftp_logged_in(ce, cd);
		return ftp_login_failed(ce, cd);
	case FTP_TYPE_REPLY:
		if (code != 200)
			return ftp_fail(ce, cd, MK_UNABLE_TO_CHANGE_FTP_MODE,
					XP_GetString(MK_UNABLE_TO_CHANGE_FTP_MODE));
		if (cd->is_dir) {
			NET_Progress(CE_WINDOW_ID,
				     XP_GetString(XP_PROGRESS_RECEIVE_FTPDIR));
			if (!*cd->path)
				return ftp_passive(ce, cd, FTP_MLSD);
			return ftp_send(ce, cd, "CWD", cd->path, FTP_CWD_REPLY);
		}
		NET_Progress(CE_WINDOW_ID,
			     XP_GetString(XP_PROGRESS_RECEIVE_FTPFILE));
		if (cd->type == 'a')
			return ftp_passive(ce, cd, FTP_RETR);
		return ftp_send(ce, cd, "SIZE", cd->path, FTP_SIZE_REPLY);
	case FTP_SIZE_REPLY:
		if (code == 213 && cd->reply && PL_strlen(cd->reply) > 4) {
			long size = atol(cd->reply + 4);

			if (size > 0)
				CE_URL_S->content_length = (int32)size;
		}
		return ftp_passive(ce, cd, FTP_RETR);
	case FTP_CWD_REPLY:
		if (code != 250 && code != 200)
			return ftp_fail(ce, cd, MK_UNABLE_TO_LOCATE_FILE,
					"The FTP server couldn't open this "
					"directory.");
		return ftp_passive(ce, cd, FTP_MLSD);
	case FTP_EPSV_REPLY:
		if (code == 229)
			return ftp_data_connect(ce, cd,
						ftp_epsv_port(cd->reply));
		cd->no_epsv = TRUE;
		return ftp_send(ce, cd, "PASV", NULL, FTP_PASV_REPLY);
	case FTP_PASV_REPLY:
		if (code != 227)
			return ftp_fail(ce, cd, MK_UNABLE_TO_USE_PASV_FTP,
					XP_GetString(MK_UNABLE_TO_USE_PASV_FTP));
		return ftp_data_connect(ce, cd, ftp_pasv_port(cd->reply));
	case FTP_XFER_REPLY:
		if (code == 150 || code == 125) {
			int status = 0;

			if (cd->op != FTP_RETR)
				status = ftp_start_listing(ce, cd);
			cd->next_state = FTP_DATA_READ;
			ftp_wait_on(ce, cd->dsock);
			return status;
		}
		ftp_close(ce, &cd->dsock);
		if (cd->op == FTP_MLSD && code >= 500 && code != 550)
			return ftp_passive(ce, cd, FTP_LIST);
		if (cd->op == FTP_RETR && code >= 500)
			return ftp_send(ce, cd, "CWD", cd->path,
					FTP_RETR_CWD_REPLY);
		if (cd->op == FTP_RETR) {
			char *msg = NET_ExplainErrorDetails(
				MK_UNABLE_TO_LOCATE_FILE, cd->path);
			int status = ftp_fail(ce, cd, MK_UNABLE_TO_LOCATE_FILE,
					      msg ? msg : "");

			PR_FREEIF(msg);
			return status;
		}
		return ftp_fail(ce, cd, MK_UNABLE_TO_LOCATE_FILE,
				"The FTP server couldn't list this directory.");
	case FTP_RETR_CWD_REPLY:
		if (code == 250 || code == 200) {
			int status = ftp_redirect_to_dir(ce);

			if (status == MK_DO_REDIRECT)
				cd->next_state = FTP_DONE;
			return status;
		} else {
			char *msg = NET_ExplainErrorDetails(
				MK_UNABLE_TO_LOCATE_FILE, cd->path);
			int status;

			/* The RETR reply says more than the CWD one. */
			status = ftp_fail(ce, cd, MK_UNABLE_TO_LOCATE_FILE,
					  msg ? msg : "");
			PR_FREEIF(msg);
			return status;
		}
	case FTP_XFER_DONE_REPLY:
		if (code != 226 && code != 250)
			return ftp_fail(ce, cd, MK_TCP_READ_ERROR,
					"The FTP transfer failed.");
		cd->next_state = FTP_DONE;
		return MK_DATA_LOADED;
	default:
		return MK_MALFORMED_URL_ERROR;
	}
}

static void ftp_free(ActiveEntry *ce, FTPConData *cd)
{
	if (cd->destroy_graph_progress)
		FE_GraphProgressDestroy(CE_WINDOW_ID, CE_URL_S,
					CE_URL_S->content_length,
					ce->bytes_received);
	PR_FREEIF(cd->stream);
	PR_FREEIF(cd->hostport);
	PR_FREEIF(cd->host);
	PR_FREEIF(cd->user);
	if (cd->pass) {
		memset(cd->pass, 0, PL_strlen(cd->pass));
		PR_Free(cd->pass);
	}
	PR_FREEIF(cd->path);
	PR_FREEIF(cd->data_addr);
	PR_FREEIF(cd->reply);
	if (cd->ctcp)
		NET_FreeTCPConData(cd->ctcp);
	if (cd->dtcp)
		NET_FreeTCPConData(cd->dtcp);
	PR_Free(cd);
	ce->con_data = NULL;
}

static int32 net_ProcessFTP(ActiveEntry *ce)
{
	FTPConData *cd = (FTPConData *)ce->con_data;

	cd->pause_for_read = FALSE;
	while (!cd->pause_for_read) {
		switch (cd->next_state) {
		case FTP_START_CONNECT:
			CE_STATUS = ftp_start_connect(ce, cd);
			break;
		case FTP_FINISH_CONNECT:
			CE_STATUS = ftp_finish_connect(ce, cd, FALSE);
			break;
		case FTP_DATA_FINISH_CONNECT:
			CE_STATUS = ftp_finish_connect(ce, cd, TRUE);
			break;
		case FTP_READ_REPLY:
			CE_STATUS = ftp_read_reply(ce, cd);
			break;
		case FTP_DATA_READ:
			CE_STATUS = ftp_data_read(ce, cd);
			break;
		case FTP_DONE:
			if (cd->csock)
				NET_BlockingWrite(cd->csock, "QUIT\r\n", 6);
			ftp_close(ce, &cd->dsock);
			ftp_close(ce, &cd->csock);
			if (cd->stream)
				(*cd->stream->complete)(cd->stream);
			cd->next_state = FTP_FREE;
			break;
		case FTP_ERROR_DONE:
			ftp_close(ce, &cd->dsock);
			ftp_close(ce, &cd->csock);
			if (cd->stream)
				(*cd->stream->abort)(cd->stream, CE_STATUS);
			cd->next_state = FTP_FREE;
			break;
		case FTP_FREE:
			ftp_free(ce, cd);
			return -1;
		default:
			CE_STATUS = ftp_reply(ce, cd);
			break;
		}
		if (CE_STATUS < 0 && CE_STATUS != MK_DO_REDIRECT &&
		    cd->next_state != FTP_FREE &&
		    cd->next_state != FTP_ERROR_DONE) {
			cd->pause_for_read = FALSE;
			cd->next_state = FTP_ERROR_DONE;
		}
	}
	return 0;
}

static int32 net_FTPLoad(ActiveEntry *ce)
{
	FTPConData *cd = PR_NEWZAP(FTPConData);
	int status;

	ce->con_data = cd;
	if (!cd) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(MK_OUT_OF_MEMORY);
		CE_STATUS = MK_OUT_OF_MEMORY;
		return CE_STATUS;
	}
	status = ftp_parse_url(cd, CE_URL_S->address);
	if (status < 0) {
		CE_URL_S->error_msg = NET_ExplainErrorDetails(status,
							      CE_URL_S->address);
		CE_STATUS = status;
		cd->next_state = FTP_ERROR_DONE;
	} else {
		cd->next_state = FTP_START_CONNECT;
	}
	return net_ProcessFTP(ce);
}

static int32 net_InterruptFTP(ActiveEntry *ce)
{
	FTPConData *cd = (FTPConData *)ce->con_data;

	cd->next_state = FTP_ERROR_DONE;
	CE_STATUS = MK_INTERRUPTED;
	return net_ProcessFTP(ce);
}

static void net_CleanupFTP(void)
{
}

void NET_InitFTPProtocol(void)
{
	static NET_ProtoImpl ftp_proto_impl;

	ftp_proto_impl.init = net_FTPLoad;
	ftp_proto_impl.process = net_ProcessFTP;
	ftp_proto_impl.interrupt = net_InterruptFTP;
	ftp_proto_impl.cleanup = net_CleanupFTP;
	NET_RegisterProtocolImplementation(&ftp_proto_impl, FTP_TYPE_URL);
}
