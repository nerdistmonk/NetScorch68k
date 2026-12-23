/* What the front end and the other libraries give netlib, for the host
 * harness: timers, preferences, the context and its alerts, and the few
 * no-ops netlib calls on every load. Entry points that a plain HTTP fetch
 * should never reach are in unused.c instead, and abort if called.
 *
 * Preferences are the defaults from the same scripts the Mac build puts
 * in its resources (cmd/macfe68k/prefjs.cmake), read from the source tree:
 * each pref("name", value) line, later files overriding earlier ones.
 * nethost's -p name=value overrides them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "fe_proto.h"
#include "prefapi.h"
#include "plstr.h"
#include "glhist.h"
#include "shist.h"
#include "libi18n.h"
#include "intl_csi.h"
#include "xp_ncent.h"
#include "httpurl.h"
#include "fileurl.h"
#include "mkgopher.h"
#include "mkhotline.h"
#include "mkftp.h"
#include "netcache.h"
#include "libevent.h"
#include "il_strm.h"
#include "nethost.h"
#include "pa_tags.h"
#include "tlsio.h"

MWContext *STUBFE_CreateMWContext(void);

/* The clock TLS checks certificate dates with: nethost -T's, or the real
 * one. */
long long nethost_clock;

time_t FE_UTCTime(void)
{
	return nethost_clock ? (time_t)nethost_clock : time(NULL);
}

/* Timers, as cmd/macfe68k/fetimer68k.c but on a millisecond clock. */

typedef struct host_timer {
	struct host_timer *next;
	TimeoutCallbackFunction func;
	void *closure;
	long long due;
} host_timer;

static host_timer *timers;

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void *FE_SetTimeout(TimeoutCallbackFunction func, void *closure, uint32 msecs)
{
	host_timer *t = malloc(sizeof *t);

	if (!t)
		return NULL;
	t->func = func;
	t->closure = closure;
	/* At least a tick (1/60 s) ahead, as on the Mac. */
	t->due = now_ms() + 17 + msecs;
	t->next = timers;
	timers = t;
	return t;
}

void FE_ClearTimeout(void *timer_id)
{
	host_timer **pp;

	for (pp = &timers; *pp; pp = &(*pp)->next) {
		if (*pp == timer_id) {
			host_timer *t = *pp;

			*pp = t->next;
			free(t);
			return;
		}
	}
}

void nethost_fire_timeouts(void)
{
	long long now = now_ms();
	host_timer **pp = &timers;

	while (*pp) {
		host_timer *t = *pp;

		if (now >= t->due) {
			TimeoutCallbackFunction func = t->func;
			void *closure = t->closure;

			*pp = t->next;
			free(t);
			func(closure);
			pp = &timers;
		} else {
			pp = &t->next;
		}
	}
}

/* WaitNextEvent's sleep of 6 ticks when nothing is loading. */
void nethost_idle(void)
{
	usleep(timers ? 2000 : 10000);
}

/* Preferences */

typedef struct host_pref {
	struct host_pref *next;
	char *name;
	char *str;	/* the string value, or NULL */
	int32 num;	/* the number or boolean */
} host_pref;

static host_pref *prefs;

static host_pref *find_pref(const char *name)
{
	host_pref *p;

	for (p = prefs; p; p = p->next)
		if (!strcmp(p->name, name))
			return p;
	return NULL;
}

/* value is a JavaScript literal: "string", true, false or a number. */
void nethost_set_pref(const char *name, const char *value)
{
	host_pref *p = find_pref(name);
	size_t n;

	if (!p) {
		p = calloc(1, sizeof *p);
		if (!p)
			return;
		p->name = strdup(name);
		p->next = prefs;
		prefs = p;
	}
	free(p->str);
	p->str = NULL;
	p->num = 0;
	n = strlen(value);
	if (value[0] == '"' && n >= 2 && value[n - 1] == '"') {
		p->str = strndup(value + 1, n - 2);
	} else if (!strcmp(value, "true")) {
		p->num = 1;
	} else if (strcmp(value, "false")) {
		p->num = (int32)strtol(value, NULL, 0);
	}
}

/* A mime_type(root, mimetype, extension, load_action, appname, appsig,
 * filetype); line: sets root.mimetype and the rest, as initpref.js's
 * mime_type function does. */
static int read_mime_type(const char *line)
{
	char arg[7][256], key[300];
	static const char *leaf[7] = { NULL, "mimetype", "extension",
		"load_action", "mac_appname", "mac_appsig", "mac_filetype" };
	const char *p;
	int i;

	if (sscanf(line, " mime_type ( %c", key) != 1)
		return 0;
	p = strchr(line, '(') + 1;
	for (i = 0; i < 7; i++) {
		size_t n = 0;

		while (*p == ' ')
			p++;
		if (*p == '"') {
			arg[i][n++] = *p++;
			while (*p && *p != '"')
				if (n < sizeof arg[i] - 2)
					arg[i][n++] = *p++;
				else
					p++;
			if (*p != '"')
				return 0;
			arg[i][n++] = *p++;
		} else {
			while (*p && *p != ',' && *p != ')' && *p != ' ')
				if (n < sizeof arg[i] - 1)
					arg[i][n++] = *p++;
				else
					p++;
		}
		arg[i][n] = 0;
		while (*p == ' ')
			p++;
		if (*p != (i < 6 ? ',' : ')'))
			return 0;
		p++;
	}
	if (arg[0][0] != '"')
		return 0;
	for (i = 1; i < 7; i++) {
		snprintf(key, sizeof key, "%.*s.%s",
			 (int)strlen(arg[0]) - 2, arg[0] + 1, leaf[i]);
		nethost_set_pref(key, arg[i]);
	}
	return 1;
}

/* Reads the pref("name", value); lines (any function name) of a script. */
static void read_prefs(const char *path)
{
	FILE *f = fopen(path, "rb");
	char line[1024], name[256], value[512];
	int c;
	size_t n = 0;

	if (!f) {
		fprintf(stderr, "nethost: can't read %s\n", path);
		exit(2);
	}
	for (;;) {
		c = fgetc(f);
		if (c != EOF && c != '\r' && c != '\n') {
			if (n < sizeof line - 1)
				line[n++] = (char)c;
			continue;
		}
		line[n] = 0;
		n = 0;
		if (read_mime_type(line))
			continue;
		if (sscanf(line, " %*[A-Za-z_] ( \"%255[^\"]\" , %511[^)]", name,
			   value) == 2) {
			char *e = value + strlen(value);

			while (e > value && e[-1] == ' ')
				*--e = 0;
			nethost_set_pref(name, value);
		}
		if (c == EOF)
			break;
	}
	fclose(f);
}

void nethost_prefs_init(void)
{
	static const char *files[] = {
		"initpref.js", "init/all.js", "init/security.js",
		"init/configr.js", "mac/macprefsNav.js"
	};
	char path[1024];
	size_t i;

	for (i = 0; i < sizeof files / sizeof *files; i++) {
		snprintf(path, sizeof path, "%s/%s", NETHOST_PREFDIR, files[i]);
		read_prefs(path);
	}
	/* As browser.c's start_engine. */
	nethost_set_pref("javascript.enabled", "false");
}

/* As prefapi.c's: "parent.a;parent.b;", each child once. */
int PREF_CreateChildList(const char *parent_node, char **child_list)
{
	size_t plen = strlen(parent_node), size = 1, used = 0;
	host_pref *p;
	char *list = malloc(1);

	if (!list)
		return PREF_OUT_OF_MEMORY;
	*list = 0;
	for (p = prefs; p; p = p->next) {
		size_t n;
		char *hit;

		if (strncmp(p->name, parent_node, plen) || p->name[plen] != '.')
			continue;
		n = plen + 1 + strcspn(p->name + plen + 1, ".");
		for (hit = list; *hit; hit += strcspn(hit, ";") + 1)
			if (strcspn(hit, ";") == n && !strncmp(hit, p->name, n))
				break;
		if (*hit)
			continue;
		if (used + n + 2 > size) {
			char *grown = realloc(list, (used + n + 2) * 2);

			if (!grown) {
				free(list);
				return PREF_OUT_OF_MEMORY;
			}
			list = grown;
			size = (used + n + 2) * 2;
		}
		memcpy(list + used, p->name, n);
		used += n;
		list[used++] = ';';
		list[used] = 0;
	}
	*child_list = list;
	return PREF_NOERROR;
}

int PREF_GetCharPref(const char *pref, char *return_buf, int *buf_length)
{
	host_pref *p = find_pref(pref);

	if (!p || !p->str || *buf_length <= 0)
		return PREF_ERROR;
	snprintf(return_buf, (size_t)*buf_length, "%s", p->str);
	return PREF_NOERROR;
}

int PREF_CopyCharPref(const char *pref, char **return_buf)
{
	host_pref *p = find_pref(pref);

	*return_buf = NULL;
	if (!p || !p->str)
		return PREF_ERROR;
	*return_buf = strdup(p->str);
	return *return_buf ? PREF_NOERROR : PREF_OUT_OF_MEMORY;
}

int PREF_GetIntPref(const char *pref, int32 *return_int)
{
	host_pref *p = find_pref(pref);

	if (!p || p->str)
		return PREF_ERROR;
	*return_int = p->num;
	return PREF_NOERROR;
}

int PREF_GetBoolPref(const char *pref, XP_Bool *return_val)
{
	host_pref *p = find_pref(pref);

	if (!p || p->str)
		return PREF_ERROR;
	*return_val = p->num != 0;
	return PREF_NOERROR;
}

int PREF_SetIntPref(const char *pref, int32 value)
{
	char buf[16];

	snprintf(buf, sizeof buf, "%ld", (long)value);
	nethost_set_pref(pref, buf);
	return PREF_NOERROR;
}

/* Callbacks are for changes made in the preferences dialog; none here. */
void PREF_RegisterCallback(const char *domain, PrefChangedFunc callback,
			   void *instance_data)
{
	(void)domain;
	(void)callback;
	(void)instance_data;
}

/* The config objects are JavaScript (autoadmin); there are none. */
int PREF_GetConfigInt(const char *obj_name, int32 *return_int)
{
	(void)obj_name;
	(void)return_int;
	return PREF_ERROR;
}

int PREF_CopyConfigString(const char *obj_name, char **return_buffer)
{
	(void)obj_name;
	*return_buffer = NULL;
	return PREF_ERROR;
}

/* The context, and alerts */

static void cx_alert(MWContext *cx, const char *msg)
{
	(void)cx;
	nethost_alert(msg);
}

static XP_Bool cx_confirm(MWContext *cx, const char *msg)
{
	(void)cx;
	printf("confirm: %s (yes)\n", msg ? msg : "");
	return TRUE;
}

const char *nethost_login;
static int logins;

void nethost_login_reset(void)
{
	logins = 0;
}

/* Answers with nethost_login, at most three times a load, so a wrong
 * password can't loop. */
static XP_Bool cx_login(MWContext *cx, const char *msg, char **user,
			char **pass)
{
	const char *colon = nethost_login ? strchr(nethost_login, ':') : NULL;

	(void)cx;
	if (!colon || ++logins > 3) {
		printf("login: %s (cancel)\n", msg ? msg : "");
		return FALSE;
	}
	printf("login: %s (%s)\n", msg ? msg : "", nethost_login);
	*user = PL_strndup(nethost_login, colon - nethost_login);
	*pass = PL_strdup(colon + 1);
	return TRUE;
}

MWContext *nethost_new_context(void)
{
	MWContext *cx = STUBFE_CreateMWContext();

	if (!cx) {
		fprintf(stderr, "nethost: no context\n");
		exit(2);
	}
	cx->type = MWContextBrowser;
	cx->funcs->Alert = cx_alert;
	cx->funcs->Confirm = cx_confirm;
	cx->funcs->PromptUsernameAndPassword = cx_login;
	return cx;
}

void FE_Alert(MWContext *context, const char *Msg)
{
	(void)context;
	nethost_alert(Msg);
}

/* As cmd/macfe68k/fe68k.c: the protocols the Mac build has. */
void NET_ClientProtocolInitialize(void)
{
	NET_InitHTTPProtocol();
	NET_InitFileProtocol();
	NET_InitGopherProtocol();
	NET_InitHotlineProtocol();
	NET_InitFTPProtocol();
	NET_InitMemCacProtocol();
}

/* lib/libmocha's event calls, as they behave with JavaScript off. */
void ET_SendLoadEvent(MWContext *pContext, int32 type, ETVoidPtrFunc fnClosure,
		      NET_StreamClass *stream, int32 layer_id, Bool resize_reload)
{
	(void)pContext;
	(void)type;
	(void)layer_id;
	(void)resize_reload;
	if (fnClosure)
		fnClosure(stream);
}

void ET_InterruptContext(MWContext *pContext)
{
	(void)pContext;
}

JSBool ET_PostMessageBox(MWContext *context, char *szMessage, JSBool bConfirm)
{
	if (bConfirm)
		return (JSBool)context->funcs->Confirm(context, szMessage);
	context->funcs->Alert(context, szMessage);
	return JS_TRUE;
}

/* As cmd/macfe68k/nojs.c. */
const char *LM_SkipWysiwygURLPrefix(const char *url_string)
{
	return url_string;
}

/* modules/libimg/src/if.c's il_type, which mkfile.c uses to tell images
 * from other files by their first bytes. */
int IL_Type(const char *buf, int32 len)
{
	int i;

	if (len >= 4 && !strncmp(buf, "GIF8", 4))
		return IL_GIF;
	if (len >= 4 && (unsigned char)buf[0] == 0x89 &&
	    (unsigned char)buf[1] == 0x50 && (unsigned char)buf[2] == 0x4E &&
	    (unsigned char)buf[3] == 0x47)
		return IL_PNG;
	if (len >= 3 && (unsigned char)buf[0] == 0xFF &&
	    (unsigned char)buf[1] == 0xD8 && (unsigned char)buf[2] == 0xFF)
		return IL_JPEG;
	if (len >= 8 && !strncmp(buf, "#define ", 8))
		return IL_XBM;
	if (len < 35)
		return IL_UNKNOWN;
	for (i = 0; i < 28; i++)
		if (!strncmp(&buf[i], "Not Fou", 7))
			return IL_NOTFOUND;
	return IL_UNKNOWN;
}

/* Where xp_file.c looks for the crypto policy file last. */
void fe_GetProgramDirectory(char *path, int len)
{
	snprintf(path, (size_t)len, ".");
}

/* hostprefix.h maps mkstemp here, as prefix68k.h does for posix68k.c. */
#undef mkstemp
int moz_mkstemp(char *path);
int moz_mkstemp(char *path)
{
	return mkstemp(path);
}

/* No global or session history, layout, or Navigation Center. */
void GH_UpdateGlobalHistory(URL_Struct *URL_s)
{
	(void)URL_s;
}

void GH_SaveGlobalHistory(void)
{
}

void GH_ClearGlobalHistory(void)
{
}

void NET_RegisterEnableUrlMatchCallback(void)
{
}

/* Session history is only a count of loads: the memory cache asks for the
 * current entry's index to serve a no-cache page only to its own page. */
static History_entry hist_current;
static int hist_count;

/* The page just loaded becomes the current one, for netlib's checks on
 * leaving a secure page. */
void nethost_history_add(URL_Struct *url)
{
	hist_count++;
	hist_current.security_on = url ? url->security_on : 0;
}

History_entry *SHIST_GetCurrent(History *hist)
{
	(void)hist;
	return hist_count ? &hist_current : NULL;
}

int SHIST_GetIndex(History *hist, History_entry *entry)
{
	(void)hist;
	(void)entry;
	return hist_count;
}

void LO_RefreshAnchors(MWContext *context)
{
	(void)context;
}

Bool LO_LocateNamedAnchor(MWContext *context, URL_Struct *url_struct,
			  int32 *xpos, int32 *ypos)
{
	(void)context;
	(void)url_struct;
	(void)xpos;
	(void)ypos;
	return FALSE;
}

int16 LO_WindowWidthInFixedChars(MWContext *context)
{
	(void)context;
	return 80;
}

void XP_RemoveContextFromLastActiveStack(MWContext *pCX)
{
	(void)pCX;
}

void XP_RemoveNavCenterInfo(MWContext *pContext)
{
	(void)pContext;
}

/* Character sets: the sink takes the bytes as they come. */
INTL_CharSetInfo INTL_CSICreate(void)
{
	return calloc(1, 256);
}

void INTL_CSIDestroy(INTL_CharSetInfo obj)
{
	free(obj);
}

int16 INTL_CharSetNameToID(char *charset)
{
	(void)charset;
	return 0;
}

int16 INTL_DocToWinCharSetID(int16 csid)
{
	return csid;
}

XP_Bool INTL_CanAutoSelect(int16 csid)
{
	(void)csid;
	return FALSE;
}

/* view-source's colouring stream (cvcolor.c) copies the page's charset
 * to the window it opens, which here are both the one context, and asks
 * the parser what each tag is. */
static INTL_CharSetInfo doc_csi;

INTL_CharSetInfo LO_GetDocumentCharacterSetInfo(MWContext *context)
{
	(void)context;
	if (!doc_csi)
		doc_csi = INTL_CSICreate();
	return doc_csi;
}

int16 INTL_GetCSIDocCSID(INTL_CharSetInfo obj)
{
	(void)obj;
	return 0;
}

void INTL_SetCSIDocCSID(INTL_CharSetInfo obj, int16 csid)
{
	(void)obj;
	(void)csid;
}

int16 INTL_GetCSIWinCSID(INTL_CharSetInfo obj)
{
	(void)obj;
	return 0;
}

void INTL_SetCSIWinCSID(INTL_CharSetInfo obj, int16 csid)
{
	(void)obj;
	(void)csid;
}

/* Only MacRoman to UTF-8, and only the test server's e-acute. */
unsigned char *INTL_ConvertLineWithoutAutoDetect(int16 from, int16 to,
		unsigned char *in, uint32 len)
{
	unsigned char *out = malloc(2 * len + 1), *o = out;
	uint32 i;

	(void)from;
	(void)to;
	if (!out)
		return NULL;
	for (i = 0; i < len; i++)
		if (in[i] == 0x8E) {
			*o++ = 0xC3;
			*o++ = 0xA9;
		} else
			*o++ = in[i];
	*o = '\0';
	return out;
}

static long rsrc_bytes;

int FE_SaveResourceFork(MWContext *cx, const char *buf, int32 len)
{
	(void)cx;
	(void)buf;
	rsrc_bytes += len;
	return 0;
}

void FE_SetFinderFlags(MWContext *cx, uint16 flags)
{
	(void)cx;
	printf("finder: flags=%04x rsrc=%ld bytes\n", (unsigned)flags,
	       rsrc_bytes);
	rsrc_bytes = 0;
}

/* Every tag is unknown, so the source comes out uncoloured. parsehost
   links the real one. */
#ifndef PARSEHOST
intn pa_tokenize_tag(char *str)
{
	(void)str;
	return P_UNKNOWN;
}
#endif
