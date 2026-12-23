/* Edit > Preferences: a movable modal dialog whose popup menu picks a
 * panel. Each panel's items (DITL 141 on) are appended to the dialog's
 * own and removed for the next. The values are kept in a struct while the
 * dialog is up and written to the prefs on OK; netlib and layout take
 * most of them up through their pref callbacks. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <MacWindows.h>
#include <Controls.h>
#include <ControlDefinitions.h>
#include <Dialogs.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Scrap.h>
#include <ColorPicker.h>
#include <Resources.h>
#include <ToolUtils.h>
#include <Events.h>
#include <Sound.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "gui.h"
#include "prefapi.h"
#include "qdfe.h"
#include "download.h"
#include "prefsdlg.h"
#include "helpersdlg.h"

enum { DLOG_PREFS = 140, DITL_PANEL = 141 };
enum { MENU_PANEL = 140, MENU_FONT_PROP, MENU_FONT_FIXED, MENU_SIZE_PROP,
       MENU_SIZE_FIXED, MENU_AGENT };
enum { I_OK = 1, I_CANCEL, I_PANEL, I_LINE, BASE_N = I_LINE };
enum { P_NAV, P_LOOK, P_IMAGES, P_COOKIES, P_CACHE, P_PROXY, P_HELPERS,
       P_N };

/* Each panel's items, numbered from 1 after the dialog's own. */
enum { NAV_HOME = 2, NAV_BLANK, NAV_LOC = 5, NAV_CURRENT, NAV_AGENT = 8 };
enum { LOOK_PROP_FONT = 2, LOOK_PROP_SIZE, LOOK_FIXED_FONT = 5,
       LOOK_FIXED_SIZE, LOOK_COLOR /* 4 pairs: button, swatch */,
       LOOK_MINE = LOOK_COLOR + 8, LOOK_UNDERLINE, LOOK_MY_FONTS };
enum { IMG_AUTO = 1 };
enum { CK_ALL = 1, CK_WARN = 4, CK_DELETE, CK_NO_REFERER };
enum { CA_MEM = 2, CA_MEM_CLEAR = 4, CA_DISK = 6, CA_DISK_CLEAR = 8,
       CA_SESSION = 10 };
enum { PX_DIRECT = 1, PX_MANUAL, PX_HTTP = 4, PX_PORT = 6, PX_SSL = 8,
       PX_SSL_PORT = 10, PX_NONE = 12 };

/* browser.startup.page and network.proxy.type values. */
enum { START_BLANK = 0, START_HOME = 1 };
enum { PROXY_MANUAL = 1, PROXY_NONE = 3 };

enum { COLOR_FG, COLOR_BG, COLOR_LINK, COLOR_VLINK, COLOR_N };

static const char *const color_pref[COLOR_N] = {
	"browser.foreground_color", "browser.background_color",
	"browser.anchor_color", "browser.visited_color"
};
static const intn color_lo[COLOR_N] = {
	LO_COLOR_FG, LO_COLOR_BG, LO_COLOR_LINK, LO_COLOR_VLINK
};
static const char *const color_prompt[COLOR_N] = {
	"Choose the text colour:", "Choose the background colour:",
	"Choose the link colour:", "Choose the visited link colour:"
};

/* The User-Agent choices, sent as name/version; MENU 145 names them. */
static const struct { const char *name, *version; } agents[] = {
	{ "Mozilla", "5.0 [en] (Macintosh; I; 68K)" },
	{ "Mozilla", "5.0 (Macintosh; Intel Mac OS X 10.15; rv:140.0) "
		     "Gecko/20100101 Firefox/140.0" },
	{ "Mozilla", "5.0 (Android 14; Mobile; rv:140.0) Gecko/140.0 "
		     "Firefox/140.0" },
	{ "Lynx", "2.9.0 libwww-FM/2.14" }
};
#define AGENT_N ((int32)(sizeof agents / sizeof agents[0]))

typedef struct {
	int32 agent;
	int32 start_page;
	char home[256];
	char prop_font[64], fixed_font[64];
	int32 prop_size, fixed_size;
	uint8 color[COLOR_N][3];
	XP_Bool use_doc_colors, underline;
	XP_Bool autoload;
	int32 cookie;
	XP_Bool warn, send_referer;
	int32 doc_fonts; /* 0: the page's fonts are ignored */
	int32 mem_kb, disk_kb, check;
	int32 proxy;
	char http[256];
	int32 http_port;
	char ssl[256];
	int32 ssl_port;
	char no_proxy[256];
} prefs_vals;

static prefs_vals vals;
static const char *cur_url;

static void c2p(const char *s, Str255 p)
{
	size_t n = strlen(s);

	if (n > 255)
		n = 255;
	p[0] = (unsigned char)n;
	memcpy(p + 1, s, n);
}

static void p2c(ConstStr255Param p, char *s, size_t size)
{
	size_t n = p[0];

	if (n > size - 1)
		n = size - 1;
	memcpy(s, p + 1, n);
	s[n] = '\0';
}

static void get_str(const char *name, char *s, int size)
{
	int len = size;

	*s = '\0';
	if (PREF_GetCharPref(name, s, &len) != PREF_NOERROR)
		*s = '\0';
}

static void load_vals(prefs_vals *v)
{
	int i;

	memset(v, 0, sizeof *v);
	PREF_GetIntPref("general.useragent.choice", &v->agent);
	if (v->agent < 0 || v->agent >= AGENT_N)
		v->agent = 0;
	PREF_GetIntPref("browser.startup.page", &v->start_page);
	get_str("browser.startup.homepage", v->home, sizeof v->home);
	get_str("browser.font.proportional", v->prop_font,
		sizeof v->prop_font);
	get_str("browser.font.fixed", v->fixed_font, sizeof v->fixed_font);
	PREF_GetIntPref("browser.font.proportional_size", &v->prop_size);
	PREF_GetIntPref("browser.font.fixed_size", &v->fixed_size);
	for (i = 0; i < COLOR_N; i++)
		PREF_GetColorPref(color_pref[i], &v->color[i][0],
				  &v->color[i][1], &v->color[i][2]);
	PREF_GetBoolPref("browser.use_document_colors", &v->use_doc_colors);
	PREF_GetBoolPref("browser.underline_anchors", &v->underline);
	PREF_GetBoolPref("general.always_load_images", &v->autoload);
	PREF_GetIntPref("network.cookie.cookieBehavior", &v->cookie);
	PREF_GetBoolPref("network.cookie.warnAboutCookies", &v->warn);
	PREF_GetBoolPref("network.sendRefererHeader", &v->send_referer);
	PREF_GetIntPref("browser.use_document_fonts", &v->doc_fonts);
	PREF_GetIntPref("browser.cache.memory_cache_size", &v->mem_kb);
	PREF_GetIntPref("browser.cache.disk_cache_size", &v->disk_kb);
	PREF_GetIntPref("browser.cache.check_doc_frequency", &v->check);
	PREF_GetIntPref("network.proxy.type", &v->proxy);
	get_str("network.proxy.http", v->http, sizeof v->http);
	PREF_GetIntPref("network.proxy.http_port", &v->http_port);
	get_str("network.proxy.ssl", v->ssl, sizeof v->ssl);
	PREF_GetIntPref("network.proxy.ssl_port", &v->ssl_port);
	get_str("network.proxy.no_proxies_on", v->no_proxy,
		sizeof v->no_proxy);
}

/* Writes what changed: libpref runs the callbacks of each pref set. */
static void save_vals(const prefs_vals *v, const prefs_vals *old)
{
	int i;

#define SAVE_INT(f, name) \
	if (v->f != old->f) PREF_SetIntPref(name, v->f)
#define SAVE_BOOL(f, name) \
	if (v->f != old->f) PREF_SetBoolPref(name, v->f)
#define SAVE_STR(f, name) \
	if (strcmp(v->f, old->f)) PREF_SetCharPref(name, v->f)
	SAVE_INT(agent, "general.useragent.choice");
	SAVE_INT(start_page, "browser.startup.page");
	SAVE_STR(home, "browser.startup.homepage");
	SAVE_STR(prop_font, "browser.font.proportional");
	SAVE_STR(fixed_font, "browser.font.fixed");
	SAVE_INT(prop_size, "browser.font.proportional_size");
	SAVE_INT(fixed_size, "browser.font.fixed_size");
	for (i = 0; i < COLOR_N; i++)
		if (memcmp(v->color[i], old->color[i], 3))
			PREF_SetColorPref(color_pref[i], v->color[i][0],
					  v->color[i][1], v->color[i][2]);
	SAVE_BOOL(use_doc_colors, "browser.use_document_colors");
	SAVE_BOOL(underline, "browser.underline_anchors");
	SAVE_BOOL(autoload, "general.always_load_images");
	SAVE_INT(cookie, "network.cookie.cookieBehavior");
	SAVE_BOOL(warn, "network.cookie.warnAboutCookies");
	SAVE_BOOL(send_referer, "network.sendRefererHeader");
	SAVE_INT(doc_fonts, "browser.use_document_fonts");
	SAVE_INT(mem_kb, "browser.cache.memory_cache_size");
	SAVE_INT(disk_kb, "browser.cache.disk_cache_size");
	SAVE_INT(check, "browser.cache.check_doc_frequency");
	/* Netlib reads the proxy host and port when the type is set. */
	SAVE_STR(http, "network.proxy.http");
	SAVE_INT(http_port, "network.proxy.http_port");
	SAVE_STR(ssl, "network.proxy.ssl");
	SAVE_INT(ssl_port, "network.proxy.ssl_port");
	SAVE_STR(no_proxy, "network.proxy.no_proxies_on");
	SAVE_INT(proxy, "network.proxy.type");
#undef SAVE_INT
#undef SAVE_BOOL
#undef SAVE_STR
}

/* The font with that name, or fallback if it isn't installed. */
static short font_id(const char *name, short fallback)
{
	Str255 p, sys;
	short id;

	if (!*name)
		return fallback;
	c2p(name, p);
	GetFNum(p, &id);
	if (id == 0) {
		GetFontName(0, sys);
		if (!EqualString(p, sys, false, false))
			id = fallback;
	}
	return id;
}

static short font_size(int32 size)
{
	return (short)(size < 6 ? 6 : size > 72 ? 72 : size);
}

static void set_agent(int32 i)
{
	XP_AppCodeName = (char *)agents[i].name;
	XP_AppVersion = (char *)agents[i].version;
}

void PrefsDlg_Apply(void)
{
	prefs_vals v;
	int i;

	load_vals(&v);
	set_agent(v.agent);
	for (i = 0; i < COLOR_N; i++)
		LO_SetDefaultColor(color_lo[i], v.color[i][0], v.color[i][1],
				   v.color[i][2]);
	qdfe_set_bg(v.color[COLOR_BG][0], v.color[COLOR_BG][1],
		    v.color[COLOR_BG][2]);
	LO_SetUserOverride(!v.use_doc_colors);
	qdfe_set_fonts(font_id(v.prop_font, 20), font_size(v.prop_size),
		       font_id(v.fixed_font, 22), font_size(v.fixed_size));
}

char *PrefsDlg_StartPage(void)
{
	int32 page = START_HOME;

	PREF_GetIntPref("browser.startup.page", &page);
	return page == START_HOME ? PrefsDlg_HomePage() : NULL;
}

char *PrefsDlg_HomePage(void)
{
	char *url = NULL;

	if (PREF_CopyCharPref("browser.startup.homepage", &url) !=
	    PREF_NOERROR || !url || !*url) {
		XP_FREEIF(url);
		return NULL;
	}
	return url;
}

static Handle item(DialogPtr d, short i, Rect *r)
{
	short type;
	Handle h;
	Rect box;

	GetDialogItem(d, (short)(BASE_N + i), &type, &h, r ? r : &box);
	return h;
}

static void set_ctl(DialogPtr d, short i, short value)
{
	SetControlValue((ControlHandle)item(d, i, NULL), value);
}

static short get_ctl(DialogPtr d, short i)
{
	return GetControlValue((ControlHandle)item(d, i, NULL));
}

static void set_radio(DialogPtr d, short first, short n, short which)
{
	short i;

	for (i = 0; i < n; i++)
		set_ctl(d, (short)(first + i), i == which);
}

static short get_radio(DialogPtr d, short first, short n)
{
	short i;

	for (i = 0; i < n; i++)
		if (get_ctl(d, (short)(first + i)))
			return i;
	return -1;
}

static void set_text(DialogPtr d, short i, const char *s)
{
	Str255 p;

	c2p(s, p);
	SetDialogItemText(item(d, i, NULL), p);
}

static void get_text(DialogPtr d, short i, char *s, size_t size)
{
	Str255 p;

	GetDialogItemText(item(d, i, NULL), p);
	p2c(p, s, size);
}

static void set_num(DialogPtr d, short i, int32 n)
{
	char s[16];

	sprintf(s, "%ld", (long)n);
	set_text(d, i, s);
}

/* The number typed, or old if it isn't a number from 0 to max. */
static int32 get_num(DialogPtr d, short i, int32 old, int32 max)
{
	char s[256], *end;
	long n;

	get_text(d, i, s, sizeof s);
	n = strtol(s, &end, 10);
	if (end == s || *end || n < 0 || n > max)
		return old;
	return (int32)n;
}

/* A popup control's menu. */
static MenuHandle popup_menu(DialogPtr d, short i)
{
	ControlHandle c = (ControlHandle)item(d, i, NULL);
	PopupPrivateDataHandle data = (PopupPrivateDataHandle)(**c).contrlData;

	return data ? (**data).mHandle : NULL;
}

/* The popup's item with that text, or 1. */
static short menu_find(DialogPtr d, short popup, const char *s)
{
	MenuHandle m = popup_menu(d, popup);
	Str255 p, q;
	short i, n;

	if (!m)
		return 1;
	c2p(s, p);
	n = CountMenuItems(m);
	for (i = 1; i <= n; i++) {
		GetMenuItemText(m, i, q);
		if (EqualString(p, q, false, false))
			return i;
	}
	return 1;
}

/* The text of the popup's item chosen. */
static void menu_text(DialogPtr d, short popup, char *s, size_t size)
{
	MenuHandle m = popup_menu(d, popup);
	Str255 p;

	*s = '\0';
	if (!m)
		return;
	GetMenuItemText(m, get_ctl(d, popup), p);
	p2c(p, s, size);
}

/* The size popup's item nearest size. */
static short size_find(DialogPtr d, short popup, int32 size)
{
	MenuHandle m = popup_menu(d, popup);
	Str255 p;
	short i, n, best = 1;
	long v, diff, best_diff = 0x7FFFFFFF;

	if (!m)
		return 1;
	n = CountMenuItems(m);
	for (i = 1; i <= n; i++) {
		GetMenuItemText(m, i, p);
		StringToNum(p, &v);
		diff = v > size ? v - size : size - v;
		if (diff < best_diff) {
			best_diff = diff;
			best = i;
		}
	}
	return best;
}

static int32 size_value(DialogPtr d, short popup, int32 old)
{
	MenuHandle m = popup_menu(d, popup);
	Str255 p;
	long v;

	if (!m)
		return old;
	GetMenuItemText(m, get_ctl(d, popup), p);
	StringToNum(p, &v);
	return (int32)v;
}

static pascal void draw_line(DialogPtr d, short i)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(d, i, &type, &h, &r);
	MoveTo(r.left, r.top);
	LineTo((short)(r.right - 1), r.top);
}

/* A colour swatch: the colour framed, or on a 1-bit screen the nearest
 * grey pattern. */
static pascal void draw_swatch(DialogPtr d, short i)
{
	const uint8 *c = vals.color[(i - BASE_N - LOOK_COLOR - 1) / 2];
	RGBColor rgb;
	short type;
	Handle h;
	Rect r;
	long y;

	GetDialogItem(d, i, &type, &h, &r);
	PenNormal();
	FrameRect(&r);
	InsetRect(&r, 1, 1);
	if (qdfe_depth() > 1) {
		rgb.red = (unsigned short)(c[0] * 257);
		rgb.green = (unsigned short)(c[1] * 257);
		rgb.blue = (unsigned short)(c[2] * 257);
		RGBForeColor(&rgb);
		PaintRect(&r);
		ForeColor(blackColor);
		return;
	}
	y = (299L * c[0] + 587L * c[1] + 114L * c[2]) / 1000;
	FillRect(&r, y >= 240 ? &qd.white : y >= 176 ? &qd.ltGray :
		 y >= 112 ? &qd.gray : y >= 48 ? &qd.dkGray : &qd.black);
}

static UserItemUPP line_upp, swatch_upp;

static void set_user_item(DialogPtr d, short i, UserItemUPP upp)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(d, i, &type, &h, &r);
	SetDialogItem(d, i, type, (Handle)upp, &r);
}

/* The menus of the font popups, from the fonts installed. */
static void font_menus(void)
{
	MenuHandle m;
	short id;

	for (id = MENU_FONT_PROP; id <= MENU_FONT_FIXED; id++) {
		if (GetMenuHandle(id))
			continue;
		m = NewMenu(id, (ConstStr255Param)"\p");
		if (!m)
			continue;
		AppendResMenu(m, 'FONT');
		InsertMenu(m, -1);
	}
}

/* Since System 7.1 the popup control leaves its menu in the menu list. */
static void free_menus(void)
{
	MenuHandle m;
	short id;

	for (id = MENU_PANEL; id <= MENU_AGENT; id++) {
		m = GetMenuHandle(id);
		if (!m)
			continue;
		DeleteMenu(id);
		if (id == MENU_FONT_PROP || id == MENU_FONT_FIXED)
			DisposeMenu(m);
		else
			ReleaseResource((Handle)m);
	}
}

static void load_panel(DialogPtr d, int p)
{
	short i, first_edit = 0;

	switch (p) {
	case P_NAV:
		set_radio(d, NAV_HOME, 2,
			  vals.start_page == START_HOME ? 0 : 1);
		set_text(d, NAV_LOC, vals.home);
		set_ctl(d, NAV_AGENT, (short)(vals.agent + 1));
		if (!cur_url)
			HiliteControl((ControlHandle)item(d, NAV_CURRENT, NULL),
				      255);
		first_edit = NAV_LOC;
		break;
	case P_LOOK:
		set_ctl(d, LOOK_PROP_FONT,
			menu_find(d, LOOK_PROP_FONT, vals.prop_font));
		set_ctl(d, LOOK_FIXED_FONT,
			menu_find(d, LOOK_FIXED_FONT, vals.fixed_font));
		set_ctl(d, LOOK_PROP_SIZE,
			size_find(d, LOOK_PROP_SIZE, vals.prop_size));
		set_ctl(d, LOOK_FIXED_SIZE,
			size_find(d, LOOK_FIXED_SIZE, vals.fixed_size));
		for (i = 0; i < COLOR_N; i++)
			set_user_item(d, (short)(BASE_N + LOOK_COLOR + 2 * i + 1),
				      swatch_upp);
		set_ctl(d, LOOK_MINE, !vals.use_doc_colors);
		set_ctl(d, LOOK_UNDERLINE, vals.underline);
		set_ctl(d, LOOK_MY_FONTS, !vals.doc_fonts);
		break;
	case P_IMAGES:
		set_ctl(d, IMG_AUTO, vals.autoload);
		break;
	case P_COOKIES:
		set_radio(d, CK_ALL, 3, (short)vals.cookie);
		set_ctl(d, CK_WARN, vals.warn);
		set_ctl(d, CK_NO_REFERER, !vals.send_referer);
		break;
	case P_CACHE:
		set_num(d, CA_MEM, vals.mem_kb);
		set_num(d, CA_DISK, vals.disk_kb);
		set_radio(d, CA_SESSION, 3, (short)vals.check);
		first_edit = CA_MEM;
		break;
	case P_PROXY:
		/* Neither for a type this panel doesn't offer. */
		set_radio(d, PX_DIRECT, 2,
			  vals.proxy == PROXY_NONE ? 0 :
			  vals.proxy == PROXY_MANUAL ? 1 : -1);
		set_text(d, PX_HTTP, vals.http);
		if (vals.http_port)
			set_num(d, PX_PORT, vals.http_port);
		set_text(d, PX_SSL, vals.ssl);
		if (vals.ssl_port)
			set_num(d, PX_SSL_PORT, vals.ssl_port);
		set_text(d, PX_NONE, vals.no_proxy);
		first_edit = PX_HTTP;
		break;
	default:
		break;
	}
	if (first_edit)
		SelectDialogItemText(d, (short)(BASE_N + first_edit), 0, 32767);
}

static void save_panel(DialogPtr d, int p)
{
	short i;

	switch (p) {
	case P_NAV:
		vals.start_page = get_ctl(d, NAV_HOME) ? START_HOME :
							 START_BLANK;
		get_text(d, NAV_LOC, vals.home, sizeof vals.home);
		vals.agent = get_ctl(d, NAV_AGENT) - 1;
		break;
	case P_LOOK:
		menu_text(d, LOOK_PROP_FONT, vals.prop_font,
			  sizeof vals.prop_font);
		menu_text(d, LOOK_FIXED_FONT, vals.fixed_font,
			  sizeof vals.fixed_font);
		vals.prop_size = size_value(d, LOOK_PROP_SIZE, vals.prop_size);
		vals.fixed_size = size_value(d, LOOK_FIXED_SIZE,
					     vals.fixed_size);
		vals.use_doc_colors = !get_ctl(d, LOOK_MINE);
		vals.underline = get_ctl(d, LOOK_UNDERLINE) != 0;
		if (get_ctl(d, LOOK_MY_FONTS))
			vals.doc_fonts = 0;
		else if (!vals.doc_fonts)
			vals.doc_fonts = 2;
		break;
	case P_IMAGES:
		vals.autoload = get_ctl(d, IMG_AUTO) != 0;
		break;
	case P_COOKIES:
		i = get_radio(d, CK_ALL, 3);
		if (i >= 0)
			vals.cookie = i;
		vals.warn = get_ctl(d, CK_WARN) != 0;
		vals.send_referer = !get_ctl(d, CK_NO_REFERER);
		break;
	case P_CACHE:
		vals.mem_kb = get_num(d, CA_MEM, vals.mem_kb, 0x7FFFFF);
		vals.disk_kb = get_num(d, CA_DISK, vals.disk_kb, 0x7FFFFF);
		i = get_radio(d, CA_SESSION, 3);
		if (i >= 0)
			vals.check = i;
		break;
	case P_PROXY:
		i = get_radio(d, PX_DIRECT, 2);
		if (i >= 0)
			vals.proxy = i ? PROXY_MANUAL : PROXY_NONE;
		get_text(d, PX_HTTP, vals.http, sizeof vals.http);
		vals.http_port = get_num(d, PX_PORT, vals.http_port, 65535);
		get_text(d, PX_SSL, vals.ssl, sizeof vals.ssl);
		vals.ssl_port = get_num(d, PX_SSL_PORT, vals.ssl_port, 65535);
		get_text(d, PX_NONE, vals.no_proxy, sizeof vals.no_proxy);
		break;
	default:
		break;
	}
}

static void panel_rect(DialogPtr d, Rect *r)
{
	*r = d->portRect;
	r->top = 44;
	r->bottom = 252;
}

/* Replaces the panel's items with panel p's. */
static void show_panel(DialogPtr d, int p)
{
	DialogPeek dp = (DialogPeek)d;
	Handle ditl;
	short n = CountDITL(d);
	Rect r;

	/* The text field going away must not stay the active one. */
	if (dp->editField >= BASE_N) {
		TEDeactivate(dp->textH);
		dp->editField = -1;
	}
	Helpers_Hide();
	if (n > BASE_N)
		ShortenDITL(d, (short)(n - BASE_N));
	SetPort(d);
	panel_rect(d, &r);
	EraseRect(&r);
	InvalRect(&r);
	if (p == P_LOOK)
		font_menus();
	ditl = GetResource('DITL', (short)(DITL_PANEL + p));
	if (!ditl)
		return;
	AppendDITL(d, ditl, overlayDITL);
	ReleaseResource(ditl);
	if (p == P_HELPERS)
		Helpers_Show(d, BASE_N);
	load_panel(d, p);
}

static void pick_color(DialogPtr d, short i)
{
	int c = (i - LOOK_COLOR) / 2;
	RGBColor in, out;
	Point where = { -1, -1 }; /* centred on the main screen */
	Str255 prompt;
	Rect r;

	in.red = (unsigned short)(vals.color[c][0] * 257);
	in.green = (unsigned short)(vals.color[c][1] * 257);
	in.blue = (unsigned short)(vals.color[c][2] * 257);
	c2p(color_prompt[c], prompt);
	if (!GetColor(where, prompt, &in, &out))
		return;
	vals.color[c][0] = (uint8)(out.red >> 8);
	vals.color[c][1] = (uint8)(out.green >> 8);
	vals.color[c][2] = (uint8)(out.blue >> 8);
	SetPort(d);
	item(d, (short)(i + 1), &r);
	InvalRect(&r);
}

/* Empties a cache by setting its size to 0, then restores the size in
 * effect (the prefs, not the panel's fields, until OK). */
static void clear_cache(int disk)
{
	int32 kb = 0;

	if (disk) {
		PREF_GetIntPref("browser.cache.disk_cache_size", &kb);
		NET_SetDiskCacheSize(0);
		NET_SetDiskCacheSize(kb * 1024);
	} else {
		PREF_GetIntPref("browser.cache.memory_cache_size", &kb);
		NET_SetMemoryCacheSize(0);
		NET_SetMemoryCacheSize(kb * 1024);
	}
}

static void panel_hit(DialogPtr d, int p, short i)
{
	switch (p) {
	case P_NAV:
		if (i == NAV_HOME || i == NAV_BLANK)
			set_radio(d, NAV_HOME, 2, (short)(i - NAV_HOME));
		else if (i == NAV_CURRENT && cur_url) {
			set_text(d, NAV_LOC, cur_url);
			SelectDialogItemText(d, (short)(BASE_N + NAV_LOC), 0,
					     32767);
		}
		break;
	case P_LOOK:
		if (i == LOOK_MINE || i == LOOK_UNDERLINE || i == LOOK_MY_FONTS)
			set_ctl(d, i, !get_ctl(d, i));
		else if (i >= LOOK_COLOR && i < LOOK_MINE &&
			 !((i - LOOK_COLOR) & 1))
			pick_color(d, i);
		break;
	case P_IMAGES:
		if (i == IMG_AUTO)
			set_ctl(d, i, !get_ctl(d, i));
		break;
	case P_COOKIES:
		if (i >= CK_ALL && i < CK_WARN)
			set_radio(d, CK_ALL, 3, (short)(i - CK_ALL));
		else if (i == CK_WARN || i == CK_NO_REFERER)
			set_ctl(d, i, !get_ctl(d, i));
		else if (i == CK_DELETE)
			NET_DeleteAllCookies();
		break;
	case P_CACHE:
		if (i == CA_MEM_CLEAR || i == CA_DISK_CLEAR) {
			SetCursor(*GetCursor(watchCursor));
			clear_cache(i == CA_DISK_CLEAR);
			InitCursor();
		} else if (i >= CA_SESSION && i < CA_SESSION + 3)
			set_radio(d, CA_SESSION, 3, (short)(i - CA_SESSION));
		break;
	case P_PROXY:
		if (i == PX_DIRECT || i == PX_MANUAL)
			set_radio(d, PX_DIRECT, 2, (short)(i - PX_DIRECT));
		break;
	case P_HELPERS:
		Helpers_Hit(d, i);
		break;
	default:
		break;
	}
}

int PrefsDlg_Update(DialogPtr d, EventRecord *ev)
{
	WindowPtr w;
	GrafPtr old;

	if (ev->what != updateEvt || (w = (WindowPtr)ev->message) == d)
		return 0;
	if (((WindowPeek)w)->windowKind == dialogKind) {
		GetPort(&old);
		SetPort(w);
		BeginUpdate(w);
		UpdateDialog(w, w->visRgn);
		EndUpdate(w);
		SetPort(old);
	} else if (!DL_Update(w))
		fe_hold_update(w);
	ev->what = nullEvent;
	return 1;
}

pascal Boolean PrefsDlg_Filter(DialogPtr d, EventRecord *ev, short *hit)
{
	DialogPeek dp = (DialogPeek)d;
	WindowPtr w;
	char c;

	if (PrefsDlg_Update(d, ev))
		return false;
	if (Helpers_Click(d, ev, hit))
		return true;
	if (ev->what == mouseDown && FindWindow(ev->where, &w) == inDrag &&
	    w == d) {
		DragWindow(d, ev->where, &qd.screenBits.bounds);
		ev->what = nullEvent;
		return false;
	}
	if (ev->what == keyDown && (ev->modifiers & cmdKey) &&
	    dp->editField >= 0) {
		c = (char)(ev->message & charCodeMask);
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		switch (c) {
		case 'x':
			DialogCut(d);
			ZeroScrap();
			TEToScrap();
			break;
		case 'c':
			DialogCopy(d);
			ZeroScrap();
			TEToScrap();
			break;
		case 'v':
			TEFromScrap();
			DialogPaste(d);
			break;
		case 'a':
			SelectDialogItemText(d, (short)(dp->editField + 1), 0,
					     32767);
			break;
		default:
			return fe_modal_filter(d, ev, hit);
		}
		ev->what = nullEvent;
		return false;
	}
	return fe_modal_filter(d, ev, hit);
}

int PrefsDlg_Run(const char *current_url)
{
	prefs_vals old;
	DialogPtr d;
	short hit, p = P_NAV, np, type;
	int relayout;
	Handle h;
	Rect r;

	if (!line_upp) {
		line_upp = NewUserItemUPP(draw_line);
		swatch_upp = NewUserItemUPP(draw_swatch);
	}
	load_vals(&vals);
	old = vals;
	cur_url = current_url;
	InitCursor();
	d = GetNewDialog(DLOG_PREFS, NULL, (WindowPtr)-1);
	if (!d) {
		free_menus();
		SysBeep(10);
		return 0;
	}
	set_user_item(d, I_LINE, line_upp);
	SetDialogDefaultItem(d, I_OK);
	SetDialogCancelItem(d, I_CANCEL);
	show_panel(d, p);
	ShowWindow(d);
	for (;;) {
		ModalDialog((ModalFilterUPP)PrefsDlg_Filter, &hit);
		if (hit == I_OK || hit == I_CANCEL)
			break;
		if (hit == I_PANEL) {
			GetDialogItem(d, I_PANEL, &type, &h, &r);
			np = (short)(GetControlValue((ControlHandle)h) - 1);
			if (np != p && np >= 0 && np < P_N) {
				save_panel(d, p);
				p = np;
				show_panel(d, p);
			}
		} else if (hit > BASE_N) {
			panel_hit(d, p, (short)(hit - BASE_N));
		}
	}
	if (hit == I_OK)
		save_panel(d, p);
	Helpers_Hide();
	DisposeDialog(d);
	free_menus();
	cur_url = NULL;
	if (hit == I_OK)
		Helpers_Save();
	Helpers_Free();
	if (hit != I_OK)
		return 0;
	save_vals(&vals, &old);
	PREF_SavePrefFile();
	set_agent(vals.agent);
	relayout = strcmp(vals.prop_font, old.prop_font) ||
		   strcmp(vals.fixed_font, old.fixed_font) ||
		   vals.prop_size != old.prop_size ||
		   vals.fixed_size != old.fixed_size ||
		   memcmp(vals.color, old.color, sizeof vals.color) ||
		   vals.use_doc_colors != old.use_doc_colors ||
		   vals.underline != old.underline ||
		   vals.doc_fonts != old.doc_fonts;
	if (relayout)
		PrefsDlg_Apply();
	return relayout;
}
