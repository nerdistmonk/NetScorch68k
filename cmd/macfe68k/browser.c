/* NetScorch: the browser application. One page window with a vertical
 * scroll bar; links, Open Location, Back, Forward and form submission load
 * pages through netlib, and layout draws them with the QuickDraw front end.
 *
 * The window port is normally in "page state": origin set so layout draws
 * in document coordinates, and clip limited to the page area. Anything
 * that draws the toolbar, scroll bar or status line switches to "chrome
 * state" (origin 0, full clip) and back. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <Events.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Controls.h>
#include <ControlDefinitions.h>
#include <MacWindows.h>
#include <Devices.h>
#include <ToolUtils.h>
#include <Sound.h>
#include <AppleEvents.h>
#include <Files.h>
#include <StandardFile.h>
#include <Icons.h>
#include <Scrap.h>
#include <Resources.h>
#include <Notification.h>
#include <Gestalt.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "mkgeturl.h"
#include "mkstream.h"
#include "nspr.h"
#include "libi18n.h"
#include "gui.h"
#include "prefapi.h"
#include "plevent.h"
#include "glhist.h"
#include "shist.h"
#include "secnav.h"
#include "il_strm.h"
#include "libimg.h"
#include "cvchunk.h"
#include "cvunzip.h"
#include "qdfe.h"
#include "report.h"
#include "fetimer68k.h"
#include "xpfile68k.h"
#include "netcache.h"
#include "malloc68k.h"
#include "download.h"
#include "prefsdlg.h"
#include "rand68k.h"
#include "trust68k.h"
#include "xp_thrmo.h"
#include "bookmarks.h"

extern void CloseOpenTransport(void) __asm__("CLOSEOPENTRANSPORT");

#define BAR_W 16
#define LINE_H 16
#define ARROW_STEP (3 * LINE_H) /* an up or down arrow key scrolls this far */
#define KEY_F5 0x60 /* virtual key code on Apple's extended keyboards */
#define STATUS_H 15
#define TOOL_H 26 /* toolbar: 22-pixel buttons, then a dividing line */
#define BTN_W 22
#define HOLD_TICKS 30	/* press on a picture for its menu */
#define HOLD_MENU_ID 231
#define GO_MENU_MAX 15 /* pages listed in the Go menu */
#define MIN_W 292 /* the smallest a window can be sized */
#define MIN_H 120
#define STAGGER 20 /* a new window is this far down and right of the last */
#define PSTR(s) ((ConstStr255Param)(s))

enum { MENU_APPLE = 128, MENU_FILE, MENU_EDIT, MENU_GO, MENU_VIEW, MENU_MARKS,
       MENU_SEARCH, MENU_HELP };

/* The Search menu: results pages that work without JavaScript. */
static const struct {
	const char *name, *url;
} engines[] = {
	{ "DuckDuckGo", "https://html.duckduckgo.com/html/?q=" },
	{ "Bing", "https://www.bing.com/search?q=" },
	{ "Yahoo", "https://search.yahoo.com/search?p=" },
	{ "Kagi", "https://kagi.com/html/search?q=" },
	{ "Lycos", "https://search1.lycos.com/search?kw=" },
	{ "FrogFind", "http://frogfind.com/?q=" },
	{ "Wiby", "https://www.wiby.org/?q=" },
};
#define ENGINE_N ((int)(sizeof engines / sizeof engines[0]))
enum { FILE_NEW = 1, FILE_OPEN, FILE_OPEN_FILE, FILE_CLOSE, FILE_SAVE,
       FILE_TEXT, FILE_QUIT = 8 };
enum { EDIT_UNDO = 1, EDIT_CUT = 3, EDIT_COPY, EDIT_PASTE, EDIT_CLEAR, EDIT_ALL,
       EDIT_FIND = 9, EDIT_AGAIN, EDIT_PREFS = 12 };
enum { GO_BACK = 1, GO_FORWARD, GO_HOME, GO_FIRST_PAGE = 5 };
enum { VIEW_RELOAD = 1, VIEW_STOP, VIEW_IMAGES = 4, VIEW_TIDY, VIEW_STYLES,
       VIEW_SOURCE = 8 };
enum { MARKS_TOGGLE = 1, MARKS_FIRST = 3 };
enum { ALERT_NOTE = 128, ALERT_CONFIRM = 129, DLOG_OPEN = 130,
       DLOG_LOGIN = 131, ALERT_ABOUT = 132, DLOG_FIND = 133,
       DLOG_GUIDE = 134 };
enum { OPEN_FIELD = 4 };
enum { GUIDE_LIST = 2 };
enum { LOGIN_NAME = 5, LOGIN_PASS = 7 };

/* Toolbar buttons; each has a 16x16 icon family, ID 130 + its index.
 * The View menu toggles come last, right of the Location field. */
enum { BTN_BACK, BTN_FORWARD, BTN_RELOAD, BTN_STOP, BTN_HOME,
       BTN_TIDY, BTN_STYLES, BTN_IMAGES, BTN_N };
#define BTN_LEFT BTN_TIDY /* how many are left of the field */
#define BTN_ICON 130
#define BTN_ENABLED 1 /* button state bits */
#define BTN_ON 2

/* A browser window and its page's context. */
typedef struct bwin {
	struct bwin *next;
	WindowPtr win;
	TEHandle loc; /* the Location field */
	Rect loc_frame;
	int loc_active;
	int search; /* Search menu item awaiting words, or 0 */
	signed char btn_shown[BTN_N]; /* state as drawn; -1 = never */
	ControlHandle vbar;
	ControlHandle hbar; /* shown only for a page wider than the window */
	MWContext *cx;
	Rect page; /* page area at origin 0 */
	short scroll_x, scroll_y;
	int loading;
	int doc_started; /* the load in progress has reached layout */
	int stopped; /* Command-. stopped the current load */
	char status[256];
	char hover[256]; /* TITLE under the pointer; shown over status */
	int lock_shown; /* the status strip shows the padlock */
	unsigned long prog_total, prog_read, prog_start;
	int prog_unknown; /* connections of unknown length */
	RgnHandle damage; /* updates held back by a modal dialog */
	URL_Struct *nav_url; /* the page load in progress, if any */
	URL_Struct *save_url; /* Save Page's fetch, until download.c has it */
	/* A Refresh (header or META) waiting to load refresh_to; then the
	 * load it started, which replaces the refreshing page's history entry
	 * (refresh_from, matched by its unique_id too) once it shows. */
	void *refresh_timer;
	char *refresh_to;
	URL_Struct *refresh_load;
	History_entry *refresh_from;
	int32 refresh_from_id;
} bwin;

/* The window being worked on. Event handling sets it to the window the
 * event is for, and each callback from the engine to its context's
 * window, restoring it on return. */
static bwin *B;
static bwin *windows;
static int quit;
/* Whether NetScorch is the front application (suspend and resume). */
static int in_front = 1;
static long loc_gen = 1; /* bumped when a field gains focus or is set */
static long low_free = -1; /* lowest free heap seen, for the About box */
static int go_first; /* session history index of the Go menu's first page */
static void (*layout_new_doc)(MWContext *, URL_Struct *, int32 *, int32 *,
			      int32 *, int32 *);

static void *pa_alloc(unsigned int n) { return malloc(n); }
static void pa_free(void *p) { free(p); }

static void layout_chrome(void);
static bwin *new_window(void);
static void new_window_home(void);
static void close_window(bwin *b);

/* The window showing a context. */
static bwin *window_of(MWContext *c)
{
	return (bwin *)c->fe.newView;
}

static int any_loading(void)
{
	bwin *b;

	for (b = windows; b; b = b->next)
		if (b->loading)
			return 1;
	return 0;
}

/* The browser window w, or NULL if it isn't one. */
static bwin *find_window(WindowPtr w)
{
	bwin *b;

	for (b = windows; b; b = b->next)
		if (b->win == w)
			return b;
	return NULL;
}

/* The frontmost browser window, which menu commands and keys act on. */
static bwin *front_window(void)
{
	WindowPtr w;
	bwin *b;

	for (w = FrontWindow(); w; w = (WindowPtr)((WindowPeek)w)->nextWindow)
		if ((b = find_window(w)) != NULL)
			return b;
	return NULL;
}

/* The page area in page state's coordinates. */
static Rect page_area(void)
{
	Rect r = B->page;

	OffsetRect(&r, B->scroll_x, (short)(B->scroll_y - B->page.top));
	return r;
}

static void page_state(void)
{
	Rect r = page_area();

	SetPort(B->win);
	SetOrigin(B->scroll_x, (short)(B->scroll_y - B->page.top));
	ClipRect(&r);
}

static void chrome_state(void)
{
	SetPort(B->win);
	SetOrigin(0, 0);
	ClipRect(&B->win->portRect);
}

static void c2p(const char *s, Str255 p)
{
	size_t n = strlen(s);

	if (n > 255)
		n = 255;
	p[0] = (unsigned char)n;
	memcpy(p + 1, s, n);
}

/* Whether the page came wholly over checked TLS: the top page itself
 * (a plain frameset of secure frames doesn't count) and every frame.
 * A secure page with plain images or style sheets is ON_LOW. */
static int page_locked(void)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);
	int all;

	if (!h || h->security_on != SSL_SECURITY_STATUS_ON_HIGH)
		return 0;
	all = XP_GetSecurityStatus(B->cx);
	return all == SSL_SECURITY_STATUS_ON_HIGH ||
	       all == SSL_SECURITY_STATUS_NOOPT;
}

/* A closed padlock, 8 by 10, its bottom on the status text's baseline. */
static void draw_lock(short x, short base)
{
	Rect body;

	SetRect(&body, x, (short)(base - 5), (short)(x + 8), (short)(base + 1));
	PaintRect(&body);
	MoveTo((short)(x + 1), (short)(base - 6));
	LineTo((short)(x + 1), (short)(base - 8));
	MoveTo((short)(x + 2), (short)(base - 9));
	LineTo((short)(x + 5), (short)(base - 9));
	MoveTo((short)(x + 6), (short)(base - 8));
	LineTo((short)(x + 6), (short)(base - 6));
}

/* The status strip below the page and scroll bar. */
static void draw_status(void)
{
	Rect r;
	short font = B->win->txFont, size = B->win->txSize, face = B->win->txFace;
	Str255 p;

	chrome_state();
	r = B->win->portRect;
	r.top = (short)(r.bottom - STATUS_H);
	MoveTo(r.left, r.top);
	LineTo(r.right, r.top);
	r.top++;
	r.right -= BAR_W - 1; /* the grow box */
	EraseRect(&r);
	TextFont(kFontIDGeneva);
	TextSize(9);
	TextFace(0);
	c2p(B->hover[0] ? B->hover : B->status, p);
	B->lock_shown = page_locked();
	if (B->lock_shown)
		draw_lock((short)(r.left + 4), (short)(r.bottom - 4));
	MoveTo((short)(r.left + (B->lock_shown ? 16 : 4)), (short)(r.bottom - 4));
	DrawString(p);
	TextFont(font);
	TextSize(size);
	TextFace(face);
	page_state();
}

/* The grow box, clipped so DrawGrowIcon's scroll bar outlines don't cross
 * the toolbar and status strip. */
static void draw_grow(void)
{
	Rect r = B->win->portRect;

	chrome_state();
	r.left = (short)(r.right - (BAR_W - 1));
	r.top = (short)(r.bottom - (BAR_W - 1));
	ClipRect(&r);
	DrawGrowIcon(B->win);
	page_state();
}

static void set_status(const char *msg)
{
	if (!msg)
		msg = "";
	if (!strncmp(B->status, msg, sizeof B->status - 1) &&
	    page_locked() == B->lock_shown)
		return;
	strncpy(B->status, msg, sizeof B->status - 1);
	draw_status();
}

static void set_hover(const char *t)
{
	if (!t)
		t = "";
	if (!strncmp(B->hover, t, sizeof B->hover - 1))
		return;
	strncpy(B->hover, t, sizeof B->hover - 1);
	draw_status();
}

/* Shows the TITLE of what the pointer is over in the front window's
 * status strip.  Looked up when the pointer moves, and now and then
 * while it rests, since the page can change under it. */
static void track_hover(void)
{
	static Point last;
	static bwin *last_win;
	static unsigned long last_tick;
	Point pt;
	unsigned long now = TickCount();
	const char *t = NULL;

	chrome_state();
	GetMouse(&pt);
	if (B == last_win && pt.h == last.h && pt.v == last.v &&
	    now - last_tick < 30) {
		page_state();
		return;
	}
	last = pt;
	last_win = B;
	last_tick = now;
	if (pt.h >= B->page.left && pt.h < B->page.right &&
	    pt.v >= B->page.top && pt.v < B->page.bottom) {
		page_state();
		GetMouse(&pt);
		t = qdfe_title_at(B->cx, pt);
	}
	set_hover(t);
	page_state();
}

static int have_home; /* a home page is set: Home is enabled */

/* Brings have_home up to date with the prefs. */
static void check_home(void)
{
	char *url = PrefsDlg_HomePage();

	have_home = url != NULL;
	XP_FREEIF(url);
}

/* A user prefs file with an error is skipped whole and left as it is
 * (prefapi.c); says so once the first window is up. */
static void check_prefs(void)
{
	const char *error;
	char *msg;
	int line;

	if (!PREF_UserPrefsError(&line, &error))
		return;
	if (line)
		msg = PR_smprintf("The file \"NetScorch Preferences\" has an "
			"error on line %d (%s), so the default settings are being "
			"used. The file hasn't been changed, so it can be fixed.",
			line, error);
	else
		msg = PR_smprintf("The file \"NetScorch Preferences\" couldn't be "
			"read (%s), so the default settings are being used. The "
			"file hasn't been changed.", error);
	if (msg) {
		fe_note(msg);
		PR_smprintf_free(msg);
	}
}

static XP_Bool style_sheets_on(void)
{
	XP_Bool on = TRUE;

	PREF_GetBoolPref("browser.enable_style_sheets", &on);
	return on;
}

static int autoload_images(void)
{
	XP_Bool on = TRUE;

	PREF_GetBoolPref("general.always_load_images", &on);
	return on;
}

static int btn_enabled(int i)
{
	switch (i) {
	case BTN_BACK:
		return B->cx && SHIST_CanGoBack(B->cx);
	case BTN_FORWARD:
		return B->cx && SHIST_CanGoForward(B->cx);
	case BTN_RELOAD:
		return B->cx && SHIST_GetCurrent(&B->cx->hist);
	case BTN_HOME:
		return have_home;
	case BTN_STOP:
		return B->cx && (B->refresh_timer ||
				 NET_AreThereActiveConnectionsForWindow(B->cx));
	default:
		return B->cx != NULL;
	}
}

static int btn_state(int i)
{
	int on = (i == BTN_TIDY && LO_TidyPage) ||
		(i == BTN_STYLES && style_sheets_on()) ||
		(i == BTN_IMAGES && autoload_images());

	return (btn_enabled(i) ? BTN_ENABLED : 0) | (on ? BTN_ON : 0);
}

static void btn_rect(int i, Rect *r)
{
	short left = (short)(i < BTN_LEFT ? 4 + i * (BTN_W + 2) :
		B->loc_frame.right + 4 + (i - BTN_LEFT) * (BTN_W + 2));

	SetRect(r, left, 2, (short)(left + BTN_W), 2 + BTN_W);
}

/* The pushed-in look of a toggle that is on. */
static void draw_sunken(const Rect *r)
{
	static const RGBColor face = { 0xBBBB, 0xBBBB, 0xBBBB };
	static const RGBColor shade = { 0x5555, 0x5555, 0x5555 };

	RGBForeColor(&face);
	PaintRect(r);
	RGBForeColor(&shade);
	MoveTo(r->left, (short)(r->bottom - 1));
	LineTo(r->left, r->top);
	LineTo((short)(r->right - 1), r->top);
	ForeColor(blackColor);
}

/* In chrome state. */
static void plot_button(int i, int state, int pressed)
{
	Rect r, icon;

	btn_rect(i, &r);
	EraseRect(&r);
	if (state & BTN_ON)
		draw_sunken(&r);
	SetRect(&icon, (short)(r.left + 3), (short)(r.top + 3),
		(short)(r.left + 19), (short)(r.top + 19));
	PlotIconID(&icon, kAlignNone,
		   !(state & BTN_ENABLED) ? kTransformDisabled :
		   pressed ? kTransformSelected : kTransformNone,
		   (short)(BTN_ICON + i));
}

/* In chrome state. */
static void draw_button(int i, int pressed)
{
	int state = btn_state(i);

	plot_button(i, state, pressed);
	B->btn_shown[i] = (signed char)state;
}

/* Redraws the buttons whose state has changed. */
static void update_buttons(void)
{
	int i, drawn = 0;

	for (i = 0; i < BTN_N; i++) {
		if (btn_state(i) == B->btn_shown[i])
			continue;
		if (!drawn)
			chrome_state();
		drawn = 1;
		draw_button(i, 0);
	}
	if (drawn)
		page_state();
}

/* In chrome state, during an update. Only the update region is drawn, so
 * the buttons are drawn as they were last drawn, and update_buttons shows
 * any change on the whole button; recording a new state here would leave
 * the old one on screen outside the region (the Stop button stayed lit
 * when a page finished while its area was being redrawn). */
static void draw_toolbar(void)
{
	Rect r = B->win->portRect;
	int i;

	/* A resize moves the right-hand buttons: clear where they were. */
	r.bottom = (short)(r.top + TOOL_H - 1);
	EraseRect(&r);
	for (i = 0; i < BTN_N; i++)
		if (B->btn_shown[i] >= 0)
			plot_button(i, B->btn_shown[i], 0);
	FrameRect(&B->loc_frame);
	TEUpdate(&(**B->loc).viewRect, B->loc);
	MoveTo(B->win->portRect.left, TOOL_H - 1);
	LineTo(B->win->portRect.right, TOOL_H - 1);
}

static void set_loc(const char *addr)
{
	Rect r;

	chrome_state();
	loc_gen++;
	B->search = 0;
	TESetText(addr, (long)strlen(addr), B->loc);
	qdfe_te_home(B->loc, 1);
	TECalText(B->loc);
	TESetSelect(32767, 32767, B->loc);
	r = (**B->loc).viewRect;
	EraseRect(&r);
	TEUpdate(&r, B->loc);
	page_state();
}

static void loc_focus(int on)
{
	if (on == B->loc_active)
		return;
	if (on) {
		page_state();
		qdfe_blur(B->cx);
		qdfe_tab_reset(B->cx);
		loc_gen++;
	}
	chrome_state();
	if (on)
		TEActivate(B->loc);
	else
		TEDeactivate(B->loc);
	B->loc_active = on;
	page_state();
	/* Leaving without Return gives up the search. */
	if (!on && B->search) {
		History_entry *he = SHIST_GetCurrent(&B->cx->hist);

		set_loc(he && he->address ? he->address : "");
		set_status("");
	}
}

static void fe_progress(MWContext *c, const char *msg)
{
	bwin *was = B;

	B = window_of(c);
	set_status(msg);
	B = was;
}

/* Byte counts for all of a load's connections, as macfe's CNSContext
 * keeps them. */
static void fe_graph_init(MWContext *c, URL_Struct *url, int32 len)
{
	bwin *b = window_of(c);

	(void)url;
	if (!b->prog_start)
		b->prog_start = TickCount() / 60;
	if (len > 0)
		b->prog_total += (unsigned long)len;
	else
		b->prog_unknown++;
}

static void fe_graph_destroy(MWContext *c, URL_Struct *url, int32 len,
			     int32 read)
{
	(void)c;
	(void)url;
	(void)len;
	(void)read;
}

static void fe_graph(MWContext *c, URL_Struct *url, int32 got, int32 since,
		     int32 len)
{
	bwin *was = B;
	const char *msg;

	(void)url;
	B = window_of(c);
	B->prog_read += (unsigned long)since;
	msg = XP_ProgressText(B->prog_unknown || got > len ? 0 : B->prog_total,
			      B->prog_read, B->prog_start, TickCount() / 60);
	if (msg)
		set_status(msg);
	B = was;
}

static void fe_all_complete(MWContext *c)
{
	bwin *was = B;

	B = window_of(c);
	B->prog_total = B->prog_read = B->prog_start = 0;
	B->prog_unknown = 0;
	set_status(B->stopped ? "Transfer interrupted" : "Document: Done");
#ifdef LAYOUT_REPORT
	report_page_done(c);
#endif
	B = was;
}

static short page_h(void)
{
	return (short)(B->page.bottom - B->page.top);
}

static short page_w(void)
{
	return (short)(B->page.right - B->page.left);
}

/* Fits the page above the status strip, leaving room for the sideways bar
 * if the page is wider than the window. */
static void place_hbar(void)
{
	short bottom;

	chrome_state();
	bottom = (short)(B->win->portRect.bottom - STATUS_H);
	if (GetControlMaximum(B->hbar) > 0) {
		B->page.bottom = (short)(bottom - (BAR_W - 1));
		MoveControl(B->hbar, -1, B->page.bottom);
		SizeControl(B->hbar, (short)(B->win->portRect.right - BAR_W + 3),
			    BAR_W);
		ShowControl(B->hbar);
	} else {
		B->page.bottom = bottom;
		HideControl(B->hbar);
	}
	page_state();
}

static short bar_max(long over)
{
	if (over < 0)
		return 0;
	return (short)(over > 32000 ? 32000 : over);
}

static void update_bar(void)
{
	int32 w, h;
	short max, was;

	qdfe_doc_size(B->cx, &w, &h);
	max = bar_max((long)w - page_w());
	was = GetControlMaximum(B->hbar);
	if (max != was) {
		chrome_state();
		SetControlMaximum(B->hbar, max);
		if (!max != !was)
			place_hbar();
		if (B->scroll_x > max) {
			B->scroll_x = max;
			chrome_state();
			InvalRect(&B->page);
		}
		page_state();
	}
	/* The sideways bar changes the page's height, so this comes second. */
	max = bar_max((long)h - page_h());
	if (max == GetControlMaximum(B->vbar))
		return;
	chrome_state();
	SetControlMaximum(B->vbar, max);
	page_state();
}

/* Scroll the page so document point x, y is at the top left. */
static void scroll_view(long x, long y)
{
	short dx, dy;
	Rect r;
	RgnHandle junk;

	if (x > GetControlMaximum(B->hbar))
		x = GetControlMaximum(B->hbar);
	if (x < 0)
		x = 0;
	if (y > GetControlMaximum(B->vbar))
		y = GetControlMaximum(B->vbar);
	if (y < 0)
		y = 0;
	dx = (short)(B->scroll_x - x);
	dy = (short)(B->scroll_y - y);
	if (!dx && !dy)
		return;
	page_state();
	r = page_area();
	if (dx > -page_w() && dx < page_w() && dy > -page_h() &&
	    dy < page_h()) {
		junk = NewRgn();
		ScrollRect(&r, dx, dy, junk);
		DisposeRgn(junk);
	}
	B->scroll_x = (short)x;
	B->scroll_y = (short)y;
	page_state();
	/* Redraw what scrolled into view: a strip if it moved one way. */
	r = page_area();
	if (!dx && dy < 0 && -dy < page_h())
		r.top = r.bottom + dy;
	else if (!dx && dy > 0 && dy < page_h())
		r.bottom = r.top + dy;
	else if (!dy && dx < 0 && -dx < page_w())
		r.left = r.right + dx;
	else if (!dy && dx > 0 && dx < page_w())
		r.right = r.left + dx;
	ClipRect(&r);
	qdfe_refresh(B->cx);
	chrome_state();
	SetControlValue(B->hbar, B->scroll_x);
	SetControlValue(B->vbar, B->scroll_y);
	page_state();
}

static void scroll_to(long y)
{
	scroll_view(B->scroll_x, y);
}

static pascal void bar_action(ControlHandle c, short part)
{
	int across = c == B->hbar;
	long at = across ? B->scroll_x : B->scroll_y;
	long page = (across ? page_w() : page_h()) - LINE_H;

	switch (part) {
	case kControlUpButtonPart:
		at -= LINE_H;
		break;
	case kControlDownButtonPart:
		at += LINE_H;
		break;
	case kControlPageUpPart:
		at -= page;
		break;
	case kControlPageDownPart:
		at += page;
		break;
	default:
		return;
	}
	if (across)
		scroll_view(at, B->scroll_y);
	else
		scroll_to(at);
	chrome_state(); /* TrackControl expects the port as it left it */
}

static void bar_click(Point pt)
{
	ControlHandle c;
	short part;

	chrome_state();
	part = FindControl(pt, B->win, &c);
	if ((c != B->vbar && c != B->hbar) || !part) {
		page_state();
		return;
	}
	if (part == kControlIndicatorPart) {
		if (TrackControl(c, pt, NULL)) {
			if (c == B->hbar)
				scroll_view(GetControlValue(c), B->scroll_y);
			else
				scroll_to(GetControlValue(c));
		}
	} else {
		TrackControl(c, pt, (ControlActionUPP)bar_action);
	}
	page_state();
}

/*
 * Modal filter for alerts and dialogs.  A NULL filter ignores updates for
 * other windows, so a damaged browser window keeps returning its update
 * event, the app never sees a null event and background apps get no time.
 * Drawing the page here could re-enter layout (alerts come from inside
 * netlib), so the damage is saved, cleared, and handed back afterwards by
 * modal_done().
 */
void fe_hold_update(WindowPtr w)
{
	bwin *b = find_window(w);

	if (b) {
		if (!b->damage)
			b->damage = NewRgn();
		if (b->damage)
			UnionRgn(b->damage, ((WindowPeek)w)->updateRgn,
				b->damage);
	}
	BeginUpdate(w);
	EndUpdate(w);
}

/* Download progress windows draw nothing of the page, so they are drawn. */
pascal Boolean fe_modal_filter(DialogPtr d, EventRecord *ev, short *item)
{
	ModalFilterUPP std;
	WindowPtr w;

	if (ev->what == updateEvt && (w = (WindowPtr)ev->message) != d) {
		if (!DL_Update(w))
			fe_hold_update(w);
		ev->what = nullEvent;
		return false;
	}
	if (GetStdFilterProc(&std) == noErr && std)
		return InvokeModalFilterUPP(d, ev, item, std);
	return false;
}

void fe_modal_done(void)
{
	GrafPtr old;
	Point o;
	bwin *b;

	GetPort(&old);
	for (b = windows; b; b = b->next) {
		if (!b->damage)
			continue;
		if (!EmptyRgn(b->damage)) {
			SetPort(b->win);
			o.h = o.v = 0;
			LocalToGlobal(&o);
			OffsetRgn(b->damage, (short)-o.h, (short)-o.v);
			InvalRgn(b->damage);
		}
		DisposeRgn(b->damage);
		b->damage = NULL;
	}
	SetPort(old);
}

/* The cursor belongs to the front application. */
static void busy_cursor(void)
{
	if (in_front)
		SetCursor(*GetCursor(watchCursor));
}

static void arrow_cursor(void)
{
	if (in_front)
		InitCursor();
}

/* A dialog that isn't the answer to something the user did (a page's
 * alert, a login, a download's Save dialog) may be needed while
 * NetScorch is behind another application. As Apple's guidelines ask,
 * it isn't put up there: NetScorch's icon flashes in the menu bar, a
 * diamond marks it in the Application menu and the alert sound plays,
 * and the dialog waits until NetScorch is brought forward. Returns
 * whether to go on with the dialog: not if a Quit came meanwhile. */
int fe_wait_front(void)
{
	NMRec nm;
	EventRecord ev;
	Boolean got;
	int posted;

	if (in_front)
		return !quit;
	memset(&nm, 0, sizeof nm);
	nm.qType = nmType;
	nm.nmMark = 1;
	nm.nmIcon = GetResource('SICN', 128);
	nm.nmSound = (Handle)-1;
	posted = NMInstall(&nm) == noErr;
	while (!in_front && !quit) {
		got = WaitNextEvent(everyEvent, &ev, 30, NULL);
		fe68k_RandEvent(&ev);
		if (!got)
			continue;
		if (ev.what == osEvt &&
		    (ev.message >> 24 & 0xFF) == suspendResumeMessage)
			in_front = (ev.message & resumeFlag) != 0;
		else if (ev.what == updateEvt && !DL_Update((WindowPtr)ev.message))
			fe_hold_update((WindowPtr)ev.message);
		else if (ev.what == kHighLevelEvent)
			AEProcessAppleEvent(&ev);
	}
	if (posted)
		NMRemove(&nm);
	return !quit;
}

/* Alerts 128 and 129 (browser.r) are 130 high with an 80-high message
 * at 70..388 across and buttons 98..118 down. */
enum { ALERT_TEXT_H = 80, ALERT_TEXT_W = 318, ALERT_BOTTOM = 190,
       ALERT_BTN_TOP = 98 };

/* Grows alert id's window, message box and buttons so the whole message
 * in p fits; the resources are reset from the base sizes every time. */
static void fit_alert(short id, ConstStr255Param p)
{
	Handle alrt = GetResource('ALRT', id);
	Handle ditl = GetResource('DITL', id);
	GrafPtr port;
	short font, size, extra, n, k, max;
	Rect r;
	TEHandle te;
	unsigned char *q;

	if (!alrt || !ditl)
		return;
	GetPort(&port);
	font = port->txFont;
	size = port->txSize;
	TextFont(systemFont);
	TextSize(0);
	SetRect(&r, 0, 0, ALERT_TEXT_W, ALERT_TEXT_H);
	extra = 0;
	te = TENew(&r, &r);
	if (te) {
		TESetText(p + 1, p[0], te);
		extra = (short)((**te).nLines * (**te).lineHeight - ALERT_TEXT_H);
		TEDispose(te);
	}
	TextFont(font);
	TextSize(size);
	max = (short)(qd.screenBits.bounds.bottom - ALERT_BOTTOM - 20);
	if (extra < 0)
		extra = 0;
	if (extra > max)
		extra = max;

	HNoPurge(alrt);
	HNoPurge(ditl);
	((Rect *)*alrt)->bottom = (short)(ALERT_BOTTOM + extra);
	/* DITL: item count - 1, then per item a 4-byte handle, its Rect, a
	 * type byte, a data length byte and the data padded to even. */
	n = (short)(*(short *)*ditl + 1);
	q = (unsigned char *)*ditl + 2;
	for (k = 0; k < n; k++) {
		Rect *ir = (Rect *)(q + 4);
		unsigned char type = q[12] & 0x7F;

		if (type == statText) {
			ir->bottom = (short)(ir->top + ALERT_TEXT_H + extra);
		} else {
			ir->bottom = (short)(ALERT_BTN_TOP + 20 + extra);
			ir->top = (short)(ALERT_BTN_TOP + extra);
		}
		q += 14 + ((q[13] + 1) & ~1);
	}
}

static void show_alert(short id, const char *msg, short *item)
{
	Str255 p;
	short i;

	if (!fe_wait_front()) {
		if (item)
			*item = cancel;
		return;
	}
	c2p(msg, p);
	/* Netscape's messages break lines with LF; dialog text breaks on CR. */
	for (i = 1; i <= p[0]; i++)
		if (p[i] == '\n')
			p[i] = '\r';
	ParamText(p, PSTR("\p"), PSTR("\p"), PSTR("\p"));
	/* The About alert's size is fixed. */
	if (id != ALERT_ABOUT)
		fit_alert(id, p);
	InitCursor();
	i = id == ALERT_CONFIRM ?
		CautionAlert(id, (ModalFilterUPP)fe_modal_filter) :
		NoteAlert(id, (ModalFilterUPP)fe_modal_filter);
	fe_modal_done();
	if (item)
		*item = i;
	if (any_loading())
		busy_cursor();
	if (B)
		page_state();
}

void fe_note(const char *msg)
{
	show_alert(ALERT_NOTE, msg, NULL);
}

static void fe_alert(MWContext *c, const char *msg)
{
	bwin *was = B;

	B = window_of(c);
	show_alert(ALERT_NOTE, msg, NULL);
	B = was;
}

static XP_Bool fe_confirm(MWContext *c, const char *msg)
{
	bwin *was = B;
	short item;

	B = window_of(c);
	show_alert(ALERT_CONFIRM, msg, &item);
	B = was;
	return item == ok;
}

/* The password typed so far; its field shows a bullet for each character. */
static char login_pass[256];
static size_t login_pass_len;

/* Keeps login_pass in step with keys typed into the password field and
 * shows bullets in their place. Tab, Return, Enter and the arrows pass
 * through; other control keys, forward delete among them, are dropped. */
static pascal Boolean login_filter(DialogPtr d, EventRecord *ev, short *item)
{
	TEHandle te = ((DialogPeek)d)->textH;
	unsigned char ch = (unsigned char)(ev->message & charCodeMask);
	size_t s, e;

	if ((ev->what != keyDown && ev->what != autoKey) ||
	    (ev->modifiers & cmdKey) ||
	    ((DialogPeek)d)->editField + 1 != LOGIN_PASS || !te ||
	    ch == '\t' || ch == '\r' || ch == 3 || (ch >= 0x1C && ch <= 0x1F))
		return fe_modal_filter(d, ev, item);
	s = (size_t)(*te)->selStart;
	e = (size_t)(*te)->selEnd;
	if (e > login_pass_len)
		e = login_pass_len;
	if (s > e)
		s = e;
	if (ch == '\b') {
		if (s == e && s > 0)
			s--;
		memmove(login_pass + s, login_pass + e, login_pass_len - e);
		login_pass_len -= e - s;
	} else if (ch < 0x20 || ch == 0x7F ||
		   login_pass_len - (e - s) >= sizeof login_pass - 1) {
		ev->what = nullEvent;
	} else {
		memmove(login_pass + s + 1, login_pass + e, login_pass_len - e);
		login_pass[s] = (char)ch;
		login_pass_len -= e - s - 1;
		ev->message = (ev->message & ~charCodeMask) | 0xA5;
	}
	return fe_modal_filter(d, ev, item);
}

/* HTTP login: msg names the realm and host. *user, if set, is offered as
 * the name; on OK both are replaced with new strings (the old name is left
 * for netlib to free). Nothing is remembered between sessions. */
static XP_Bool fe_login(MWContext *c, const char *msg, char **user,
			char **pass)
{
	bwin *was = B;
	DialogPtr d;
	short item, type;
	Handle name, h;
	Rect r;
	Str255 p;
	char *u = NULL, *pw = NULL;
	short i;

	if (!fe_wait_front())
		return FALSE;
	B = window_of(c);
	InitCursor();
	c2p(msg ? msg : "", p);
	for (i = 1; i <= p[0]; i++)
		if (p[i] == '\n')
			p[i] = '\r';
	ParamText(p, PSTR("\p"), PSTR("\p"), PSTR("\p"));
	item = cancel;
	d = GetNewDialog(DLOG_LOGIN, NULL, (WindowPtr)-1);
	if (d) {
		login_pass_len = 0;
		GetDialogItem(d, LOGIN_NAME, &type, &name, &r);
		c2p(*user ? *user : "", p);
		SetDialogItemText(name, p);
		SelectDialogItemText(d, p[0] ? LOGIN_PASS : LOGIN_NAME,
				     0, 32767);
		SetDialogDefaultItem(d, ok);
		SetDialogCancelItem(d, cancel);
		do
			ModalDialog((ModalFilterUPP)login_filter, &item);
		while (item != ok && item != cancel);
		GetDialogItemText(name, p);
		/* Blank the bullets too before the dialog's memory goes. */
		GetDialogItem(d, LOGIN_PASS, &type, &h, &r);
		SetDialogItemText(h, PSTR("\p"));
		DisposeDialog(d);
		fe_modal_done();
		if (item == ok) {
			u = malloc((size_t)p[0] + 1);
			pw = malloc(login_pass_len + 1);
			if (u && pw) {
				memcpy(u, p + 1, p[0]);
				u[p[0]] = '\0';
				memcpy(pw, login_pass, login_pass_len);
				pw[login_pass_len] = '\0';
			} else {
				free(u);
				free(pw);
				u = pw = NULL;
				item = cancel;
			}
		}
		memset(login_pass, 0, sizeof login_pass);
		login_pass_len = 0;
	}
	if (any_loading())
		busy_cursor();
	if (B)
		page_state();
	B = was;
	if (item != ok)
		return FALSE;
	*user = u;
	*pass = pw;
	return TRUE;
}

/* Failed assertions end here: XP_ASSERT through XP_AssertFailed, PR_ASSERT
 * through dprintf. NSPR's version called DebugStr, which with no debugger
 * installed is a fatal system error (type 12). Show each distinct message
 * once and carry on, so an assertion inside a loop doesn't repeat. */
void debugstr(const char *s)
{
	static unsigned long seen[32];
	static int n_seen, busy;
	char msg[256];
	unsigned long h = 5381;
	size_t n;
	int i;

	if (busy || !windows)
		return;
	strncpy(msg, s, sizeof msg - 1);
	msg[sizeof msg - 1] = '\0';
	n = strlen(msg);
	while (n > 0 && msg[n - 1] == '\n')
		msg[--n] = '\0';
	for (i = 0; msg[i]; i++)
		h = h * 33 + (unsigned char)msg[i];
	for (i = 0; i < n_seen; i++)
		if (seen[i] == h)
			return;
	if (n_seen < (int)(sizeof seen / sizeof seen[0]))
		seen[n_seen++] = h;
	busy = 1;
	show_alert(ALERT_NOTE, msg, NULL);
	busy = 0;
}

void XP_AssertFailed(const char *expr, const char *file, int line)
{
	char msg[256];

	snprintf(msg, sizeof msg, "Assertion failure: %s\nat %s, line %d", expr, file, line);
	debugstr(msg);
}

/* Free bytes in the application heap, counting the room it can still grow
 * into (the startup code doesn't call MaxApplZone). */
static long heap_free(void)
{
	THz z = ApplicationZone();
	long grow = (long)(GetApplLimit() - z->bkLim);

	return FreeMem() + (grow > 0 ? grow : 0);
}

static void track_memory(void)
{
	long f = heap_free();

	if (low_free < 0 || f < low_free)
		low_free = f;
}

static void show_about(void)
{
	char msg[128];
	long total = (long)(GetApplLimit() - (Ptr)ApplicationZone());

	track_memory();
	snprintf(msg, sizeof msg, "Memory: %ld K free of %ld K; lowest %ld K.",
		 heap_free() / 1024, total / 1024, low_free / 1024);
	show_alert(ALERT_ABOUT, msg, NULL);
}

static void fe_set_title(MWContext *c, char *title)
{
	History_entry *he;
	Str255 p;

	if (title && *title)
		StrAllocCopy(c->title, title);
	else
		XP_FREEIF(c->title);
	SHIST_SetTitleOfCurrentDoc(c);
	he = SHIST_GetCurrent(&c->hist);
	if ((!title || !*title) && he)
		title = he->address;
	c2p(title ? title : "", p);
	SetWTitle(window_of(c)->win, p);
}

static void fe_get_doc_position(MWContext *c, int where, int32 *x, int32 *y)
{
	(void)where;
	*x = window_of(c)->scroll_x;
	*y = window_of(c)->scroll_y;
}

static void fe_set_doc_position(MWContext *c, int where, int32 x, int32 y)
{
	bwin *was = B;

	(void)where;
	B = window_of(c);
	update_bar();
	scroll_view(x, y);
	/* Layout positions the view after holding back drawing (restored
	 * history position, #name targets) and expects the compositor to
	 * repaint it all; without one, repaint the whole view here. */
	page_state();
	qdfe_refresh(B->cx);
	B = was;
}

static void fe_layout_new_doc(MWContext *c, URL_Struct *url, int32 *w,
			      int32 *h, int32 *mw, int32 *mh)
{
	bwin *was = B;

	/* Layout has saved the old page's form data in its entry; the new page
	 * becomes the current one, or an existing entry if it came from
	 * history. */
	B = window_of(c);
	B->doc_started = 1;
	SHIST_AddDocument(c, SHIST_CreateHistoryEntry(url, NULL));
	if (url && url->address)
		set_loc(url->address);
	/* Layout takes the page's size from the view: give it all of it. */
	B->scroll_x = 0;
	chrome_state();
	SetControlMaximum(B->hbar, 0);
	place_hbar();
	B = was;
	layout_new_doc(c, url, w, h, mw, mh);
}

static void cancel_refresh(bwin *b)
{
	if (b->refresh_timer)
		FE_ClearTimeout(b->refresh_timer);
	b->refresh_timer = NULL;
	XP_FREEIF(b->refresh_to);
}

static void load_url(URL_Struct *url);

static void refresh_due(void *closure)
{
	bwin *b = closure, *was = B;
	History_entry *h = SHIST_GetCurrent(&b->cx->hist);
	char *to = b->refresh_to;
	URL_Struct *url;

	b->refresh_timer = NULL;
	b->refresh_to = NULL;
	/* A refresh to the page itself fetches it again, as Reload does. */
	url = NET_CreateURLStruct(to, h && h->address && !strcmp(h->address, to)
				  ? NET_NORMAL_RELOAD : NET_DONT_RELOAD);
	XP_FREE(to);
	if (!url)
		return;
	B = b;
	load_url(url);
	b->refresh_load = url;
	b->refresh_from = h;
	b->refresh_from_id = h ? h->unique_id : 0;
	B = was;
}

/* Once a refresh has shown its page, the page that asked for it leaves the
 * session history, as HTML's navigation with "replace" does, so Back skips
 * it rather than refreshing again. */
static void refresh_replace(bwin *b)
{
	History *hist = &b->cx->hist;
	History_entry *h = b->refresh_from;

	b->refresh_load = NULL;
	b->refresh_from = NULL;
	if (!h || hist->cur_doc < 2 || SHIST_GetCurrent(hist) == h ||
	    SHIST_GetObjectNum(hist, hist->cur_doc - 1) != h ||
	    h->unique_id != b->refresh_from_id)
		return;
	XP_ListRemoveObject(hist->list_ptr, h);
	hist->cur_doc--;
	SHIST_FreeHistoryEntry(b->cx, h);
}

/* Layout's call once a page that gave a Refresh (header or META) has
 * loaded: load refresh_url after the wait, unless the page was stopped. */
void FE_SetRefreshURLTimer(MWContext *c, uint32 seconds, char *refresh_url)
{
	bwin *b = window_of(c);

	if (!b || b->cx != c || b->stopped || b->refresh_timer)
		return;
	b->refresh_to = XP_STRDUP(refresh_url);
	if (!b->refresh_to)
		return;
	/* NET_ParseRefresh keeps the wait under a day, so this fits. */
	b->refresh_timer = FE_SetTimeout(refresh_due, b, seconds * 1000);
	if (!b->refresh_timer)
		cancel_refresh(b);
}

static void url_exit(URL_Struct *url, int result, MWContext *c)
{
	bwin *b = window_of(c), *was = B;
	History_entry *h;

	if (b->nav_url == url)
		b->nav_url = NULL;
	if (b->refresh_load == url) {
		if (result >= 0 && result != MK_CHANGING_CONTEXT && b->doc_started)
			refresh_replace(b);
		b->refresh_load = NULL;
		b->refresh_from = NULL;
	}
	b->loading = 0;
	if (!any_loading())
		arrow_cursor();
	/* The load has become a download (download.c), which now owns url.
	 * The Location field goes back to the page shown. */
	if (result == MK_CHANGING_CONTEXT) {
		h = SHIST_GetCurrent(&c->hist);
		B = b;
		set_loc(h && h->address ? h->address : "");
		B = was;
		return;
	}
	if (result < 0 && url->error_msg)
		fe_alert(c, url->error_msg);
	NET_FreeURLStruct(url);
}

/* Documents saved to disk (netlib routes attachments and types nothing can
 * show here to FO_SAVE_AS): only a window's own page load is saved, not
 * the loads netlib makes for its other parts. */
static NET_StreamClass *save_converter(int format_out, void *data,
				       URL_Struct *url, MWContext *c)
{
	bwin *b;

	(void)format_out;
	(void)data;
	for (b = windows; b; b = b->next)
		if (b->cx == c)
			break;
	if (!b || (url != b->nav_url && url != b->save_url))
		return NULL;
	return DL_NewStream(url, c);
}

/* Records the element at the top of the view in the current entry, so
 * coming back to the page returns there. */
static void save_position(void)
{
	LO_Element *e;

	if (!SHIST_GetCurrent(&B->cx->hist))
		return;
	e = LO_XYToNearestElement(B->cx, 0, B->scroll_y, NULL);
	if (e)
		SHIST_SetPositionOfCurrentDoc(&B->cx->hist, e->lo_any.ele_id);
}

static void load_url(URL_Struct *url)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);

	/* Load Images lasts until the window goes to another page. */
	if (!h || !h->address || !url->address ||
	    strcmp(h->address, url->address))
		B->cx->loadImages = FALSE;
	if (B->loading)
		NET_InterruptWindow(B->cx);
	cancel_refresh(B);
	B->refresh_load = NULL;
	B->refresh_from = NULL;
	B->stopped = 0;
	qdfe_blur(B->cx);
	save_position();
	B->scroll_y = 0;
	chrome_state();
	SetControlValue(B->vbar, 0);
	page_state();
	B->loading = 1;
	B->doc_started = 0;
	B->prog_total = B->prog_read = B->prog_start = 0;
	B->prog_unknown = 0;
	busy_cursor();
	B->nav_url = url;
	NET_GetURL(url, FO_CACHE_AND_PRESENT, B->cx, url_exit);
}

/* from is the address of the page whose link or form is being followed,
 * else NULL; mkhttp.c decides how much of it the site is told. */
static void load(const char *addr, LO_FormSubmitData *sub,
		 NET_ReloadMethod how, const char *from)
{
	URL_Struct *url;

	/* There is no JavaScript: such a link or form does nothing. */
	if (NET_URL_Type(addr) == MOCHA_TYPE_URL)
		return;
	url = NET_CreateURLStruct(addr, how);
	if (!url)
		return;
	if (sub)
		NET_AddLOSubmitDataToURLStruct(sub, url);
	if (from)
		url->referer = XP_STRDUP(from);
	load_url(url);
}

static void go(const char *addr, LO_FormSubmitData *sub)
{
	load(addr, sub, NET_DONT_RELOAD, NULL);
}

/* A link or form on the current page. */
static void follow(const char *addr, LO_FormSubmitData *sub)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);

	load(addr, sub, NET_DONT_RELOAD, h ? h->address : NULL);
}

/* Reloads the current page, keeping where it was scrolled to (and, when
 * the page comes from the cache, its form contents, as Netscape did). */
static void reload(void)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);
	URL_Struct *url;

	if (!h)
		return;
	url = NET_CreateURLStruct(h->address, NET_NORMAL_RELOAD);
	if (!url)
		return;
	save_position();
	url->position_tag = h->position_tag;
	/* Hand layout the entry's saved data so it reuses it, rather than
	 * making new lists that would replace (and leak) the old ones. */
	url->savedData.FormList = h->savedData.FormList;
	url->savedData.EmbedList = h->savedData.EmbedList;
	url->savedData.Grid = h->savedData.Grid;
	load_url(url);
}

/* Lays the current page out again from the cache for a new window width,
 * keeping its scroll position and form contents. */
static void resize_reload(void)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);
	URL_Struct *url;

	if (!h)
		return;
	save_position();
	url = SHIST_CreateURLStructFromHistoryEntry(B->cx, h);
	if (!url)
		return;
	url->force_reload = NET_RESIZE_RELOAD;
	load_url(url);
}

/* View > Load Images: lays the page out again from the cache, this time
 * fetching its images, though general.always_load_images is off. */
static void load_images(void)
{
	B->cx->loadImages = TRUE;
	resize_reload();
}

/* The page View > Page Source shows the source of, or NULL. */
static const char *source_page(void)
{
	History_entry *h = B ? SHIST_GetCurrent(&B->cx->hist) : NULL;

	if (!h || !h->address ||
	    !strncasecomp(h->address, VIEW_SOURCE_URL_PREFIX,
			  sizeof VIEW_SOURCE_URL_PREFIX - 1))
		return NULL;
	return h->address;
}

/* View > Page Source: the current page's source, in this window, as a
 * typed view-source: URL shows it (from the cache when it is there). */
static void view_source(void)
{
	const char *addr = source_page();
	char *url;

	if (!addr)
		return;
	url = PR_smprintf("%s%s", VIEW_SOURCE_URL_PREFIX, addr);
	if (url) {
		go(url, NULL);
		PR_smprintf_free(url);
	}
}

/* The page File > Save Page saves, or NULL. */
static History_entry *savable_page(void)
{
	History_entry *h = B ? SHIST_GetCurrent(&B->cx->hist) : NULL;
	int type = h && h->address ? NET_URL_Type(h->address) : 0;

	return type == HTTP_TYPE_URL || type == SECURE_HTTP_TYPE_URL ? h : NULL;
}

static void save_exit(URL_Struct *url, int result, MWContext *c)
{
	bwin *b = window_of(c);

	if (b && b->save_url == url)
		b->save_url = NULL;
	/* The download has it now. */
	if (result == MK_CHANGING_CONTEXT)
		return;
	if (result < 0 && result != MK_INTERRUPTED && url->error_msg)
		fe_alert(c, url->error_msg);
	NET_FreeURLStruct(url);
}

/* File > Save Page: the current page's HTML to a file, from the cache when
 * it is there. */
static void save_page(void)
{
	History_entry *h = savable_page();
	URL_Struct *url;
	size_t n;

	if (!h || B->save_url)
		return;
	url = SHIST_CreateURLStructFromHistoryEntry(B->cx, h);
	if (!url)
		return;
	/* Saving must never send a form a second time. */
	if (url->method == URL_POST_METHOD && !NET_IsURLInMemCache(url) &&
	    !NET_IsURLInDiskCache(url)) {
		NET_FreeURLStruct(url);
		fe_note("This page was the answer to a form and is no longer "
			"in the cache, so it can't be saved.");
		return;
	}
	n = strlen(url->address);
	if (n && url->address[n - 1] == '/')
		StrAllocCopy(url->content_name, "index.html");
	B->save_url = url;
	NET_GetURL(url, FO_CACHE_AND_SAVE_AS, B->cx, save_exit);
}

/* Relays out the chrome after a size change and, if the width changed,
 * the page too. */
static void window_resized(short old_w)
{
	long max;

	chrome_state();
	InvalRect(&B->win->portRect);
	layout_chrome();
	update_bar();
	max = GetControlMaximum(B->vbar);
	if (B->scroll_y > max)
		B->scroll_y = (short)max;
	page_state();
	/* Only the width changes the layout. A page still waiting for its
	 * first data will be laid out at the new width anyway. */
	if (B->win->portRect.right - B->win->portRect.left != old_w &&
	    (!B->loading || B->doc_started))
		resize_reload();
}

static void grow_window(Point where)
{
	Rect lim;
	long size;
	short old_w = (short)(B->win->portRect.right - B->win->portRect.left);

	SetRect(&lim, MIN_W, MIN_H, qd.screenBits.bounds.right,
		qd.screenBits.bounds.bottom);
	size = GrowWindow(B->win, where, &lim);
	if (!size)
		return;
	chrome_state();
	SizeWindow(B->win, LoWord(size), HiWord(size), true);
	window_resized(old_w);
}

static void zoom_window(Point where, short part)
{
	short old_w = (short)(B->win->portRect.right - B->win->portRect.left);

	if (!TrackBox(B->win, where, part))
		return;
	chrome_state();
	EraseRect(&B->win->portRect);
	ZoomWindow(B->win, part, false);
	window_resized(old_w);
}

/* Goes to session history entry n (1 is the first). */
static void go_entry(int n)
{
	History_entry *he = SHIST_GetObjectNum(&B->cx->hist, n);
	URL_Struct *url;

	if (!he)
		return;
	url = SHIST_CreateURLStructFromHistoryEntry(B->cx, he);
	if (url)
		load_url(url);
}

/* Loads typed text; without a scheme (known or not) it is taken as an
   http: host. */
static void go_typed(const char *text)
{
	char addr[264];
	size_t n = strlen(text);

	if (!n)
		return;
	if (n > 255)
		n = 255;
	if (strstr(text, "://") || NET_URL_Type(text) || NET_HasUnknownScheme(text)) {
		memcpy(addr, text, n);
		addr[n] = '\0';
	} else {
		memcpy(addr, "http://", 7);
		memcpy(addr + 7, text, n);
		addr[n + 7] = '\0';
	}
	go(addr, NULL);
}

static void stop_load(void)
{
	cancel_refresh(B);
	if (NET_AreThereActiveConnectionsForWindow(B->cx)) {
		B->stopped = 1;
		NET_InterruptWindow(B->cx);
	}
}

/* A file: URL for a file, e.g. file:///untitled/My%20Page.html. */
static char *fsspec_url(const FSSpec *fs)
{
	char *path = fe68k_SpecPath(fs, 1), *t;

	if (!path)
		return NULL;
	t = (char *)XP_ALLOC(strlen(path) + 8);
	if (t)
		sprintf(t, "file://%s", path);
	XP_FREE(path);
	return t;
}

/* An Apple Event handler must fail if the event has required parameters
 * it didn't read. */
static OSErr got_required_params(const AppleEvent *ae)
{
	DescType type;
	Size size;
	OSErr err = AEGetAttributePtr(ae, keyMissedKeywordAttr, typeWildCard,
				      &type, NULL, 0, &size);

	if (err == errAEDescNotFound)
		return noErr;
	return err != noErr ? err : errAEParamMissed;
}

/* The URL an Apple Event asked for. The main loop loads it once the
 * handler has replied: a load can open the Save dialog at once (netlib may
 * read a kept-open connection inside NET_GetURL), and the sender would wait
 * for the reply until the dialog was closed. */
static char *pending_url;

/* Makes sure there is a window to load url in, and queues it. */
static OSErr load_later(const char *url)
{
	char *u;

	B = front_window();
	if (!B && !new_window())
		return memFullErr;
	u = XP_STRDUP(url);
	if (!u)
		return memFullErr;
	XP_FREEIF(pending_url);
	pending_url = u;
	return noErr;
}

/* Launched without documents: show the home page. */
static pascal OSErr ae_open_app(const AppleEvent *ae, AppleEvent *reply, long refcon)
{
	OSErr err = got_required_params(ae);
	char *url;

	(void)reply;
	(void)refcon;
	if (err != noErr)
		return err;
	url = PrefsDlg_StartPage();
	if (!url)
		return noErr;
	err = load_later(url);
	XP_FREE(url);
	return err;
}

/* Only the first document is shown, in the front window. */
static pascal OSErr ae_open_docs(const AppleEvent *ae, AppleEvent *reply, long refcon)
{
	AEDescList list;
	AEKeyword key;
	DescType type;
	Size size;
	FSSpec fs;
	char *url;
	OSErr err;

	(void)reply;
	(void)refcon;
	err = AEGetParamDesc(ae, keyDirectObject, typeAEList, &list);
	if (err != noErr)
		return err;
	err = got_required_params(ae);
	if (err == noErr)
		err = AEGetNthPtr(&list, 1, typeFSS, &key, &type, &fs, sizeof fs, &size);
	AEDisposeDesc(&list);
	if (err != noErr)
		return err;
	url = fsspec_url(&fs);
	if (!url)
		return memFullErr;
	err = load_later(url);
	XP_FREE(url);
	return err;
}

static pascal OSErr ae_quit(const AppleEvent *ae, AppleEvent *reply, long refcon)
{
	OSErr err = got_required_params(ae);

	(void)reply;
	(void)refcon;
	if (err != noErr)
		return err;
	quit = 1;
	return noErr;
}

/* Get URL ('GURL' 'GURL', the URL as text): loads it in the front window,
 * as Netscape's Mac versions did. */
static pascal OSErr ae_get_url(const AppleEvent *ae, AppleEvent *reply, long refcon)
{
	DescType type;
	Size size;
	char *url;
	OSErr err;

	(void)reply;
	(void)refcon;
	err = AESizeOfParam(ae, keyDirectObject, &type, &size);
	if (err != noErr)
		return err;
	url = (char *)XP_ALLOC(size + 1);
	if (!url)
		return memFullErr;
	err = AEGetParamPtr(ae, keyDirectObject, typeChar, &type, url, size, &size);
	if (err == noErr)
		err = got_required_params(ae);
	if (err == noErr && size == 0)
		err = paramErr;
	if (err == noErr) {
		url[size] = '\0';
		err = load_later(url);
	}
	XP_FREE(url);
	return err;
}

/* Print Documents has no handler: there is no printing, and
 * AEProcessAppleEvent answers errAEEventNotHandled for it. */
static OSErr install_ae_handlers(void)
{
	OSErr err;

	err = AEInstallEventHandler(kCoreEventClass, kAEOpenApplication,
				    NewAEEventHandlerUPP(ae_open_app), 0, false);
	if (err == noErr)
		err = AEInstallEventHandler(kCoreEventClass, kAEOpenDocuments,
					    NewAEEventHandlerUPP(ae_open_docs), 0, false);
	if (err == noErr)
		err = AEInstallEventHandler(kCoreEventClass, kAEQuitApplication,
					    NewAEEventHandlerUPP(ae_quit), 0, false);
	if (err == noErr)
		err = AEInstallEventHandler('GURL', 'GURL',
					    NewAEEventHandlerUPP(ae_get_url), 0, false);
	return err;
}

static void go_back(void)
{
	if (SHIST_CanGoBack(B->cx))
		go_entry(B->cx->hist.cur_doc - 1);
}

static void go_forward(void)
{
	if (SHIST_CanGoForward(B->cx))
		go_entry(B->cx->hist.cur_doc + 1);
}

/* Go > Home and the Home button: the home page, even when new windows
 * open blank. */
static void go_home(void)
{
	char *url = PrefsDlg_HomePage();

	if (!url)
		return;
	go(url, NULL);
	XP_FREE(url);
}

/* Search > an engine: the next thing typed in the Location field is what
 * to search for. */
static void start_search(int item)
{
	char msg[80];

	loc_focus(1);
	set_loc("");
	B->search = item;
	snprintf(msg, sizeof msg,
		 "Type your words and press Return to search %s.",
		 engines[item - 1].name);
	set_status(msg);
}

static void search_for(int item, char *words)
{
	unsigned char *utf8, *p;
	char *q, *url;

	/* The field is MacRoman; the engines expect UTF-8. */
	for (p = (unsigned char *)words; *p && *p < 0x80; p++)
		;
	utf8 = *p ? INTL_ConvertLineWithoutAutoDetect(CS_MAC_ROMAN, CS_UTF8,
			(unsigned char *)words, (uint32)strlen(words)) : NULL;
	q = NET_Escape(utf8 ? (char *)utf8 : words, URL_XPALPHAS);
	if (utf8 && utf8 != (unsigned char *)words)
		XP_FREE(utf8);
	if (!q)
		return;
	url = PR_smprintf("%s%s", engines[item - 1].url, q);
	XP_FREE(q);
	if (url) {
		/* As with a typed address, the field shows what is loading. */
		set_loc(url);
		go(url, NULL);
		PR_smprintf_free(url);
	}
}

static void loc_key(char c)
{
	char addr[256];
	long n;
	int search;

	if (c == 0x1B && B->search) {
		loc_focus(0);
		return;
	}
	if (c == '\r' || c == 0x03) {
		n = (**B->loc).teLength;
		if (n > 255)
			n = 255;
		memcpy(addr, *(**B->loc).hText, (size_t)n);
		addr[n] = '\0';
		search = n ? B->search : 0;
		if (search)
			B->search = 0;
		loc_focus(0);
		if (search)
			search_for(search, addr);
		else
			go_typed(addr);
		return;
	}
	if (c == '\t')
		return;
	chrome_state();
	TEKey(c, B->loc);
	page_state();
}

static void toggle_tidy(void)
{
	LO_TidyPage = !LO_TidyPage;
	if (btn_enabled(BTN_RELOAD))
		resize_reload();
}

static void toggle_styles(void)
{
		resize_reload();
}

/* Loading pictures, as in Preferences. */
static void toggle_images(void)
{
	PREF_SetBoolPref("general.always_load_images", !autoload_images());
	if (btn_enabled(BTN_RELOAD)) {
		B->cx->loadImages = FALSE; /* View > Load Images */
		resize_reload();
	}
}

static void button_action(int i)
{
	switch (i) {
	case BTN_BACK:
		go_back();
		break;
	case BTN_FORWARD:
		go_forward();
		break;
	case BTN_RELOAD:
		reload();
		break;
	case BTN_STOP:
		stop_load();
		break;
	case BTN_HOME:
		go_home();
		break;
	case BTN_TIDY:
		toggle_tidy();
		break;
	case BTN_STYLES:
		toggle_styles();
		break;
	case BTN_IMAGES:
		toggle_images();
		break;
	default:
		break;
	}
}

/* pt is in chrome coordinates. */
static void toolbar_click(Point pt, EventModifiers mods)
{
	Rect r;
	int i, in;

	if (PtInRect(pt, &B->loc_frame)) {
		if (!B->loc_active) {
			/* The first click selects the whole URL to type over. */
			loc_focus(1);
			chrome_state();
			TESetSelect(0, 32767, B->loc);
			page_state();
			return;
		}
		chrome_state();
		TEClick(pt, (mods & shiftKey) != 0, B->loc);
		page_state();
		return;
	}
	for (i = 0; i < BTN_N; i++) {
		btn_rect(i, &r);
		if (!PtInRect(pt, &r))
			continue;
		if (!btn_enabled(i))
			break;
		in = 1;
		chrome_state();
		draw_button(i, 1);
		while (StillDown()) {
			GetMouse(&pt);
			if (PtInRect(pt, &r) != in) {
				in = !in;
				draw_button(i, in);
			}
		}
		if (in)
			draw_button(i, 0);
		page_state();
		if (in)
			button_action(i);
		return;
	}
	page_state();
}

static void open_location(void)
{
	DialogPtr d;
	short item, type;
	Handle h;
	Rect r;
	Str255 p;
	char addr[256];
	GrafPtr wm;

	InitCursor();
	d = GetNewDialog(DLOG_OPEN, NULL, (WindowPtr)-1);
	if (!d) {
		if (B)
			page_state();
		return;
	}
	GetDialogItem(d, OPEN_FIELD, &type, &h, &r);
	c2p(B && SHIST_GetCurrent(&B->cx->hist) ?
	    SHIST_GetCurrent(&B->cx->hist)->address : "", p);
	SetDialogItemText(h, p);
	SelectDialogItemText(d, OPEN_FIELD, 0, 32767);
	SetDialogDefaultItem(d, ok);
	SetDialogCancelItem(d, cancel);
	do
		ModalDialog((ModalFilterUPP)fe_modal_filter, &item);
	while (item != ok && item != cancel);
	GetDialogItemText(h, p);
	DisposeDialog(d);
	fe_modal_done();
	if (B) {
		page_state();
	} else {
		/* Not left on the dialog's port now it's gone. */
		GetWMgrPort(&wm);
		SetPort(wm);
	}
	if (item != ok || !p[0])
		return;
	memcpy(addr, p + 1, p[0]);
	addr[p[0]] = '\0';
	/* With no window open, the page gets a new one. */
	if (!B && !new_window()) {
		SysBeep(10);
		return;
	}
	go_typed(addr);
}

/* The word last searched for. */
static char find_text[256];

/* Whether there is a finished page to search. */
static int findable(void)
{
	return B && !B->loading && SHIST_GetCurrent(&B->cx->hist) != NULL;
}

/* File > Save All Text: the words on the page, as a SimpleText file. */
static void save_text(void)
{
	History_entry *h;
	StandardFileReply reply;
	Str255 name;
	char *text;
	GrafPtr old;
	long len, i;
	short ref;
	OSErr err;
	int n;

	if (!findable())
		return;
	text = qdfe_page_text(B->cx);
	if (!text) {
		fe_note("There is no text to save, or not enough memory.");
		return;
	}
	if (!fe_wait_front()) {
		XP_FREE(text);
		return;
	}
	h = SHIST_GetCurrent(&B->cx->hist);
	n = h->title ? (int)strlen(h->title) : 0;
	if (n > 27)
		n = 27;
	if (n)
		memcpy(name + 1, h->title, (size_t)n);
	else
		memcpy(name + 1, "Page", (size_t)(n = 4));
	for (i = 1; i <= n; i++)
		if (name[i] == ':' || name[i] < ' ')
			name[i] = '-';
	memcpy(name + 1 + n, ".txt", 4);
	name[0] = (unsigned char)(n + 4);

	GetPort(&old);
	InitCursor();
	StandardPutFile((ConstStr255Param)"\pSave text as:", name, &reply);
	fe_modal_done();
	SetPort(old);
	if (!reply.sfGood) {
		XP_FREE(text);
		return;
	}
	len = (long)strlen(text);
	err = reply.sfReplacing ? FSpDelete(&reply.sfFile) : noErr;
	if (err == noErr)
		err = FSpCreate(&reply.sfFile, 'ttxt', 'TEXT', reply.sfScript);
	if (err == noErr) {
		err = FSpOpenDF(&reply.sfFile, fsWrPerm, &ref);
		if (err == noErr) {
			err = FSWrite(ref, &len, text);
			if (FSClose(ref) != noErr && err == noErr)
				err = ioErr;
		}
		if (err != noErr)
			FSpDelete(&reply.sfFile);
	}
	XP_FREE(text);
	if (err != noErr)
		fe_note("The text couldn't be saved. The disk may be full or "
			"locked.");
}

/* Highlights the next match after the one now highlighted, going round to
 * the top at the end of the page. */
static void find_next(void)
{
	LO_Element *start, *end;
	int32 start_pos, end_pos, x, y;
	CL_Layer *layer;
	int found;

	page_state();
	LO_GetSelectionEndpoints(B->cx, &start, &end, &start_pos, &end_pos,
				 &layer);
	found = LO_FindText(B->cx, find_text, &start, &start_pos, &end,
			    &end_pos, FALSE, TRUE);
	if (!found) {
		start = end = NULL;
		start_pos = end_pos = 0;
		found = LO_FindText(B->cx, find_text, &start, &start_pos, &end,
				    &end_pos, FALSE, TRUE);
	}
	if (!found) {
		char msg[320];

		sprintf(msg, "\322%s\323 was not found on this page.",
			find_text);
		fe_note(msg);
		return;
	}
	LO_SelectText(B->cx, start, start_pos, end, end_pos, &x, &y);
	if (y < B->scroll_y || y > B->scroll_y + page_h() - LINE_H ||
	    x < B->scroll_x || x > B->scroll_x + page_w() - LINE_H) {
		scroll_view(x < page_w() - LINE_H ? 0 : x - page_w() / 3,
			    y - page_h() / 3);
		page_state();
	}
	qdfe_invalidate(B->cx);
}

static void find_dialog(void)
{
	DialogPtr d;
	short item, type;
	Handle h;
	Rect r;
	Str255 p;

	InitCursor();
	d = GetNewDialog(DLOG_FIND, NULL, (WindowPtr)-1);
	if (!d) {
		page_state();
		return;
	}
	GetDialogItem(d, OPEN_FIELD, &type, &h, &r);
	c2p(find_text, p);
	SetDialogItemText(h, p);
	SelectDialogItemText(d, OPEN_FIELD, 0, 32767);
	SetDialogDefaultItem(d, ok);
	SetDialogCancelItem(d, cancel);
	do
		ModalDialog((ModalFilterUPP)fe_modal_filter, &item);
	while (item != ok && item != cancel);
	GetDialogItemText(h, p);
	DisposeDialog(d);
	fe_modal_done();
	page_state();
	if (item != ok || !p[0])
		return;
	memcpy(find_text, p + 1, p[0]);
	find_text[p[0]] = '\0';
	find_next();
}

/* A click on the page removes the highlight. */
static void find_clear(void)
{
	LO_Element *start, *end;
	int32 start_pos, end_pos;
	CL_Layer *layer;

	LO_GetSelectionEndpoints(B->cx, &start, &end, &start_pos, &end_pos,
				 &layer);
	if (!start)
		return;
	LO_ClearSelection(B->cx);
	qdfe_invalidate(B->cx);
}

/* The Control Guide's two columns: a control and what it does. A NULL
 * action makes a heading. */
struct control {
	const char *how, *what;
};

static const struct control guide_keys[] = {
	{ "Keyboard", NULL },
	{ "Command-N", "New window" },
	{ "Command-L", "Open location" },
	{ "Command-O", "Open file" },
	{ "Command-W", "Close window" },
	{ "Command-S", "Save page" },
	{ "Command-Q", "Quit" },
	{ "Command-Z", "Undo" },
	{ "Command-X, C, V", "Cut, copy, paste" },
	{ "Command-A", "Select all" },
	{ "Command-F", "Find on this page" },
	{ "Command-G", "Find again" },
	{ "Command-R or F5", "Reload" },
	{ "Command-period", "Stop loading" },
	{ "Command-U", "Page source" },
	{ "Command-[", "Back" },
	{ "Command-]", "Forward" },
	{ "Command-H", "Home" },
	{ "Command-D", "Add or remove bookmark" },
	{ "Up, Down, Left, Right arrows", "Scroll" },
	{ "Page Up, Page Down", "Scroll a screenful" },
	{ "Home, End", "Top, bottom of page" },
	{ "Tab, Shift-Tab", "Next, previous link or field" },
	{ "Return", "Follow link or open address" },
	{ "Space", "Tick, press or scroll down" },
	{ "Esc", "Cancel a search" },
};

static const struct control guide_mouse[] = {
	{ "Mouse", NULL },
	{ "Click a link", "Follow it" },
	{ "Hold on a link", "Copy it or new window" },
	{ "Hold on a picture", "Save Image" },
	{ "Click the address", "Select all of it" },
	{ "Shift-click in text", "Extend the selection" },
	{ "Shift-click a list", "Pick several items" },
	{ "Scroll bar", "Scroll the page" },
	{ "Click the page", "Remove Find highlight" },
	{ "Drop file on icon", "Open the file" },
};

static void draw_column(const struct control *c, int n, short x, short y,
			short gap)
{
	int i;

	for (i = 0; i < n; i++, y += 13) {
		TextFace(c[i].what ? normal : bold);
		MoveTo(x, y);
		DrawText(c[i].how, 0, (short)strlen(c[i].how));
		if (c[i].what) {
			MoveTo((short)(x + gap), y);
			DrawText(c[i].what, 0, (short)strlen(c[i].what));
		}
	}
}

static pascal void draw_guide(DialogPtr d, short i)
{
	short type, font = d->txFont, size = d->txSize;
	Handle h;
	Rect r;

	GetDialogItem(d, i, &type, &h, &r);
	TextFont(kFontIDGeneva);
	TextSize(10);
	draw_column(guide_keys,
		    (int)(sizeof guide_keys / sizeof guide_keys[0]), r.left,
		    (short)(r.top + 11), 100);
	draw_column(guide_mouse,
		    (int)(sizeof guide_mouse / sizeof guide_mouse[0]),
		    (short)(r.left + 280), (short)(r.top + 11), 115);
	TextFace(normal);
	TextFont(font);
	TextSize(size);
}

/* Help > Control Guide. */
static void control_guide(void)
{
	static UserItemUPP upp;
	DialogPtr d;
	short item, type;
	Handle h;
	Rect r;

	InitCursor();
	d = GetNewDialog(DLOG_GUIDE, NULL, (WindowPtr)-1);
	if (d) {
		if (!upp)
			upp = NewUserItemUPP(draw_guide);
		GetDialogItem(d, GUIDE_LIST, &type, &h, &r);
		SetDialogItem(d, GUIDE_LIST, type, (Handle)upp, &r);
		SetDialogDefaultItem(d, ok);
		SetDialogCancelItem(d, ok);
		do
			ModalDialog((ModalFilterUPP)fe_modal_filter, &item);
		while (item != ok);
		DisposeDialog(d);
		fe_modal_done();
	}
	page_state();
}

/* Edit > Preferences; open pages are laid out again for new fonts or
 * colours. */
static void preferences(void)
{
	History_entry *h = B ? SHIST_GetCurrent(&B->cx->hist) : NULL;
	bwin *front = B, *b;
	GrafPtr wm;
	int relayout;

	relayout = PrefsDlg_Run(h ? h->address : NULL);
	fe_modal_done();
	if (relayout) {
		for (b = windows; b; b = b->next) {
			B = b;
			page_state();
			resize_reload();
		}
		B = front;
	}
	check_home();
	for (b = windows; b; b = b->next) {
		B = b;
		update_buttons();
	}
	B = front;
	if (B) {
		page_state();
	} else {
		GetWMgrPort(&wm);
		SetPort(wm);
	}
}

static void enable(MenuHandle m, short item, int on)
{
	if (on)
		EnableItem(m, item);
	else
		DisableItem(m, item);
}

/* Appends a page to a menu, by its title cut to 40 characters. */
static void append_page(MenuHandle m, const char *name)
{
	char text[64];
	Str255 p;
	/* A leading '-' would make the item a dividing line. */
	size_t skip = *name == '-';

	text[0] = ' ';
	strncpy(text + skip, name, 41);
	text[skip + 41] = '\0';
	if (strlen(text) > 40) {
		text[40] = '\311'; /* ellipsis */
		text[41] = '\0';
	}
	/* Appended as a plain item, then named, so that characters like ;
	 * and ( in the title aren't read as menu commands. */
	AppendMenu(m, PSTR("\p "));
	c2p(text, p);
	SetMenuItemText(m, CountMenuItems(m), p);
}

/* Brings the Go menu up to date with the session history: Back and Forward,
 * then the last GO_MENU_MAX pages, the current one checked. */
static void update_go_menu(void)
{
	MenuHandle m = GetMenuHandle(MENU_GO);
	History_entry *he;
	const char *name;
	int i, n = B ? B->cx->hist.num_entries : 0;

	while (CountMenuItems(m) >= GO_FIRST_PAGE - 1)
		DeleteMenuItem(m, GO_FIRST_PAGE - 1);
	enable(m, GO_BACK, B && SHIST_CanGoBack(B->cx));
	enable(m, GO_FORWARD, B && SHIST_CanGoForward(B->cx));
	enable(m, GO_HOME, B && have_home);
	if (!n)
		return;
	AppendMenu(m, PSTR("\p(-"));
	go_first = n > GO_MENU_MAX ? n - GO_MENU_MAX + 1 : 1;
	for (i = go_first; i <= n; i++) {
		he = SHIST_GetObjectNum(&B->cx->hist, i);
		name = he && he->title && *he->title ? he->title :
		       he && he->address ? he->address : "";
		append_page(m, name);
		if (i == B->cx->hist.cur_doc)
			CheckItem(m, (short)(GO_FIRST_PAGE + i - go_first), true);
	}
}

/* The text field the Edit menu works on: the Location field when it is
 * active, otherwise the page's focused form field. */
typedef struct {
	long id; /* 0: no field; changes whenever the focus moves */
	TEHandle te;
	int multiline;
	long max; /* MAXLENGTH; 0 for none */
	int chrome; /* the Location field */
	int secret; /* a password: te holds bullets, qdfe has the text */
} edit_field;

enum { UNDO_NONE, UNDO_TYPING, UNDO_CUT, UNDO_PASTE, UNDO_CLEAR };

/* One level of Undo, as PowerPlant's LUndoer gave macfe: the field's text
 * and selection before the last change. Undo and Redo swap it with the
 * field's. It applies only while the same field keeps the focus. */
static struct {
	int kind;
	int redo;
	int typing; /* further typing extends this change */
	long id;
	Handle text;
	short ss, se;
} undo;

#define TE_MAX 32000L

static void get_field(edit_field *f)
{
	f->te = NULL;
	f->multiline = 0;
	f->max = 0;
	f->chrome = 0;
	f->secret = 0;
	if (!B) {
		f->id = 0;
		return;
	}
	if (B->loc_active) {
		f->id = -loc_gen;
		f->te = B->loc;
		f->chrome = 1;
		return;
	}
	page_state();
	f->id = qdfe_edit_field(B->cx, &f->te, &f->multiline, &f->max,
				&f->secret);
}

static void field_state(const edit_field *f)
{
	if (f->chrome)
		chrome_state();
	else
		page_state();
}

/* A copy of the field's text, and its selection. */
static Handle field_save(const edit_field *f, short *ss, short *se)
{
	Handle h;

	*ss = (**f->te).selStart;
	*se = (**f->te).selEnd;
	if (f->secret)
		return qdfe_secret_get(B->cx);
	h = (**f->te).hText;
	if (HandToHand(&h) != noErr)
		return NULL;
	return h;
}

/* True if the field's text equals h's. */
static int field_same(const edit_field *f, Handle h)
{
	Handle now;
	long n = GetHandleSize(h);
	int same;

	if (!f->secret)
		return (**f->te).teLength == n &&
		       !memcmp(*(**f->te).hText, *h, (size_t)n);
	now = qdfe_secret_get(B->cx);
	same = now && GetHandleSize(now) == n && !memcmp(*now, *h, (size_t)n);
	if (now)
		DisposeHandle(now);
	return same;
}

static void field_restore(const edit_field *f, Handle h, short ss, short se)
{
	long n = GetHandleSize(h);
	Rect r;

	HLock(h);
	if (f->secret) {
		page_state();
		TESetSelect(0, TE_MAX, f->te);
		qdfe_secret_replace(B->cx, *h, n);
		HUnlock(h);
		TESetSelect(ss, se, f->te);
		TESelView(f->te);
		qdfe_edit_redraw(B->cx);
		return;
	}
	field_state(f);
	TESetText(*h, n, f->te);
	HUnlock(h);
	qdfe_te_home(f->te, !f->multiline);
	TECalText(f->te);
	TESetSelect(ss, se, f->te);
	TESelView(f->te);
	if (f->chrome) {
		r = (**f->te).viewRect;
		EraseRect(&r);
		TEUpdate(&r, f->te);
	} else {
		qdfe_edit_redraw(B->cx);
	}
	page_state();
}

static void undo_drop(void)
{
	if (undo.text)
		DisposeHandle(undo.text);
	undo.text = NULL;
	undo.kind = UNDO_NONE;
	undo.typing = 0;
}

/* Takes h, the field's text before a change of the given kind. */
static void undo_set(const edit_field *f, int kind, Handle h, short ss,
		     short se)
{
	undo_drop();
	undo.kind = kind;
	undo.redo = 0;
	undo.typing = kind == UNDO_TYPING;
	undo.id = f->id;
	undo.text = h;
	undo.ss = ss;
	undo.se = se;
}

static void undo_swap(const edit_field *f)
{
	Handle h;
	short ss, se;

	if (!undo.kind || undo.id != f->id)
		return;
	h = field_save(f, &ss, &se);
	if (!h)
		return;
	field_restore(f, undo.text, undo.ss, undo.se);
	DisposeHandle(undo.text);
	undo.text = h;
	undo.ss = ss;
	undo.se = se;
	undo.redo = !undo.redo;
	undo.typing = 0;
}

/* After a key went to the field: h held its text and selection before. */
static void undo_typed(const edit_field *before, Handle h, short ss, short se)
{
	edit_field f;

	get_field(&f);
	if (f.id != before->id || field_same(&f, h)) {
		/* Moved the caret, or left the field (Return). */
		DisposeHandle(h);
		undo.typing = 0;
		return;
	}
	if (undo.kind == UNDO_TYPING && undo.typing && undo.id == f.id) {
		DisposeHandle(h);
		return;
	}
	undo_set(&f, UNDO_TYPING, h, ss, se);
}

static void submit(LO_FormSubmitData *sub);

/* A key for the Location field or the focused form field. */
static void field_key(char c, EventModifiers mods)
{
	edit_field f;
	Handle h = NULL;
	short ss = 0, se = 0;
	LO_FormSubmitData *sub;

	get_field(&f);
	if (f.id)
		h = field_save(&f, &ss, &se);
	if (B->loc_active) {
		loc_key(c);
	} else {
		sub = qdfe_key(B->cx, c, mods);
		if (sub)
			submit(sub);
	}
	if (h)
		undo_typed(&f, h, ss, se);
}

static void scrap_put(const edit_field *f)
{
	TEHandle te = f->te;

	if (ZeroScrap() != noErr)
		return;
	HLock((**te).hText);
	PutScrap((**te).selEnd - (**te).selStart, 'TEXT',
		 *(**te).hText + (**te).selStart);
	HUnlock((**te).hText);
}

/* The clipboard's text fitted to the field: at most room characters, and
 * line breaks only where the field takes them. NULL if there's none. */
static Handle scrap_text(const edit_field *f, long room)
{
	Handle h = NewHandle(0);
	long off, n, i, j = 0;
	char c, prev = 0;

	if (!h)
		return NULL;
	n = GetScrap(h, 'TEXT', &off);
	if (n <= 0) {
		DisposeHandle(h);
		return NULL;
	}
	for (i = 0; i < n && j < room; i++) {
		c = (*h)[i];
		if (c == '\n' && prev == '\r')
			continue;
		prev = c;
		if (c == '\n')
			c = '\r';
		if (c == '\r' || c == '\t') {
			if (!f->multiline)
				continue;
		} else if ((unsigned char)c < 0x20 || c == 0x7F) {
			continue;
		}
		(*h)[j++] = c;
	}
	SetHandleSize(h, j);
	if (!j) {
		DisposeHandle(h);
		return NULL;
	}
	return h;
}

static void edit_paste(const edit_field *f, Handle h, short ss, short se)
{
	Handle p;
	long used = GetHandleSize(h) - (se - ss), room = TE_MAX - used;

	if (f->max > 0 && f->max - used < room)
		room = f->max - used;
	p = room > 0 ? scrap_text(f, room) : NULL;
	if (!p) {
		DisposeHandle(h);
		return;
	}
	field_state(f);
	HLock(p);
	if (f->secret) {
		qdfe_secret_replace(B->cx, *p, GetHandleSize(p));
	} else {
		TEDelete(f->te);
		TEInsert(*p, GetHandleSize(p), f->te);
		TESelView(f->te);
	}
	page_state();
	DisposeHandle(p);
	undo_set(f, UNDO_PASTE, h, ss, se);
}

static void edit_command(short item)
{
	edit_field f;
	Handle h;
	short ss, se;

	get_field(&f);
	if (!f.id)
		return;
	if (item == EDIT_UNDO) {
		undo_swap(&f);
		return;
	}
	undo.typing = 0;
	if (item == EDIT_PASTE) {
		h = field_save(&f, &ss, &se);
		if (h)
			edit_paste(&f, h, ss, se);
		return;
	}
	if (item == EDIT_ALL) {
		field_state(&f);
		TESetSelect(0, TE_MAX, f.te);
		page_state();
		return;
	}
	if ((**f.te).selStart == (**f.te).selEnd)
		return;
	if (item == EDIT_COPY) {
		if (!f.secret)
			scrap_put(&f);
		return;
	}
	if (item != EDIT_CUT && item != EDIT_CLEAR)
		return;
	if (item == EDIT_CUT && f.secret)
		return;
	h = field_save(&f, &ss, &se);
	if (!h)
		return;
	if (item == EDIT_CUT)
		scrap_put(&f);
	field_state(&f);
	if (f.secret) {
		qdfe_secret_replace(B->cx, "", 0);
	} else {
		TEDelete(f.te);
		TESelView(f.te);
	}
	page_state();
	undo_set(&f, item == EDIT_CUT ? UNDO_CUT : UNDO_CLEAR, h, ss, se);
}

/* Undo's wording follows PowerPlant's (STR# 44 to 47). */
static void update_edit_menu(void)
{
	static const char *const what[] = { "", "Typing", "Cut", "Paste",
					    "Clear" };
	MenuHandle m = GetMenuHandle(MENU_EDIT);
	WindowPtr w = FrontWindow();
	edit_field f;
	char text[32];
	Str255 p;
	long off;
	short i;
	int sel;

	if (w && ((WindowPeek)w)->windowKind < 0) {
		/* A desk accessory's window: SystemEdit passes them on. */
		SetMenuItemText(m, EDIT_UNDO, PSTR("\pUndo"));
		for (i = EDIT_UNDO; i <= EDIT_CLEAR; i++)
			EnableItem(m, i);
		DisableItem(m, EDIT_ALL);
		DisableItem(m, EDIT_FIND);
		DisableItem(m, EDIT_AGAIN);
		return;
	}
	get_field(&f);
	if (undo.kind && undo.id != f.id)
		undo_drop();
	if (undo.kind)
		sprintf(text, "%s %s", undo.redo ? "Redo" : "Undo",
			what[undo.kind]);
	else
		strcpy(text, "Can't Undo");
	c2p(text, p);
	SetMenuItemText(m, EDIT_UNDO, p);
	enable(m, EDIT_UNDO, undo.kind != UNDO_NONE);
	sel = f.id && f.te && (**f.te).selStart < (**f.te).selEnd;
	enable(m, EDIT_CUT, sel && !f.secret);
	enable(m, EDIT_COPY, sel && !f.secret);
	enable(m, EDIT_PASTE, f.id && GetScrap(NULL, 'TEXT', &off) > 0);
	enable(m, EDIT_CLEAR, sel);
	enable(m, EDIT_ALL, f.id && f.te && (**f.te).teLength > 0);
	enable(m, EDIT_FIND, findable());
	enable(m, EDIT_AGAIN, findable() && find_text[0]);
}

static void update_view_menu(void)
{
	MenuHandle m = GetMenuHandle(MENU_VIEW);

	enable(m, VIEW_RELOAD, B && btn_enabled(BTN_RELOAD));
	enable(m, VIEW_STOP, B && btn_enabled(BTN_STOP));
	enable(m, VIEW_IMAGES, B && SHIST_GetCurrent(&B->cx->hist) &&
	       !B->cx->loadImages && !autoload_images());
	enable(m, VIEW_TIDY, B != NULL);
	CheckItem(m, VIEW_TIDY, LO_TidyPage);
	enable(m, VIEW_STYLES, B != NULL);
	CheckItem(m, VIEW_STYLES, style_sheets_on());
	enable(m, VIEW_SOURCE, source_page() != NULL);
}

/* The page Add Bookmark would add, or NULL. */
static History_entry *markable_page(void)
{
	History_entry *h = B ? SHIST_GetCurrent(&B->cx->hist) : NULL;

	return h && h->address && *h->address &&
	       strncmp(h->address, "about:", 6) ? h : NULL;
}

/* Add Bookmark, or Remove Bookmark on a bookmarked page, then the list. */
static void update_marks_menu(void)
{
	MenuHandle m = GetMenuHandle(MENU_MARKS);
	History_entry *h = markable_page();
	int i, marked = h && Marks_Find(h->address) >= 0;

	SetMenuItemText(m, MARKS_TOGGLE, marked ? PSTR("\pRemove Bookmark")
						: PSTR("\pAdd Bookmark"));
	SetItemCmd(m, MARKS_TOGGLE, marked ? 0 : 'D');
	enable(m, MARKS_TOGGLE, h != NULL);
	while (CountMenuItems(m) > MARKS_TOGGLE)
		DeleteMenuItem(m, MARKS_TOGGLE + 1);
	if (!Marks_Count())
		return;
	AppendMenu(m, PSTR("\p(-"));
	for (i = 0; i < Marks_Count(); i++) {
		append_page(m, Marks_Title(i));
		/* Only a menu's first 31 items can be dimmed. */
		if (MARKS_FIRST + i <= 31)
			enable(m, (short)(MARKS_FIRST + i), B != NULL);
	}
}

static void toggle_mark(void)
{
	History_entry *h = markable_page();
	int i;

	if (!h)
		return;
	i = Marks_Find(h->address);
	if (i >= 0) {
		if (!Marks_Remove(i))
			fe_note("The bookmark couldn't be removed.");
	} else if (!Marks_Add(h->address, h->title ? h->title : "")) {
		fe_note("The bookmark couldn't be added. The disk or the "
			"bookmarks file may be full.");
	}
}

/* Brings the menus up to date for the front window, which becomes B. */
static void update_menus(void)
{
	int i;

	B = front_window();
	enable(GetMenuHandle(MENU_FILE), FILE_CLOSE,
	       B != NULL || DL_IsWindow(FrontWindow()));
	enable(GetMenuHandle(MENU_FILE), FILE_SAVE, savable_page() != NULL);
	enable(GetMenuHandle(MENU_FILE), FILE_TEXT, findable());
	update_edit_menu();
	update_view_menu();
	update_go_menu();
	update_marks_menu();
	for (i = 1; i <= ENGINE_N; i++)
		enable(GetMenuHandle(MENU_SEARCH), (short)i, B != NULL);
}

static void open_file(void)
{
	FSSpec fs;
	char *url;

	if (!qdfe_choose_file(&fs))
		return;
	url = fsspec_url(&fs);
	if (url) {
		load_later(url);
		XP_FREE(url);
	}
}

static void do_menu(long choice)
{
	short menu = (short)(choice >> 16), item = (short)choice;
	Str255 name;

	undo.typing = 0;
	switch (menu) {
	case MENU_APPLE:
		if (item == 1) {
			show_about();
		} else {
			GetMenuItemText(GetMenuHandle(MENU_APPLE), item, name);
			OpenDeskAcc(name);
			if (B)
				page_state();
		}
		break;
	case MENU_FILE:
		if (item == FILE_QUIT)
			quit = 1;
		else if (item == FILE_NEW)
			new_window_home();
		else if (item == FILE_OPEN)
			open_location();
		else if (item == FILE_OPEN_FILE)
			open_file();
		else if (item == FILE_CLOSE && DL_IsWindow(FrontWindow()))
			DL_Cancel(FrontWindow());
		else if (B && item == FILE_CLOSE)
			close_window(B);
		else if (B && item == FILE_SAVE)
			save_page();
		else if (item == FILE_TEXT)
			save_text();
		break;
	case MENU_EDIT:
		if (item == EDIT_PREFS)
			preferences();
		else if (item == EDIT_FIND && findable())
			find_dialog();
		else if (item == EDIT_AGAIN && findable() && find_text[0])
			find_next();
		else if (!SystemEdit((short)(item - 1)) && B)
			edit_command(item);
		break;
	case MENU_VIEW:
		if (!B)
			break;
		if (item == VIEW_RELOAD)
			reload();
		else if (item == VIEW_STOP)
			stop_load();
		else if (item == VIEW_IMAGES)
			load_images();
		else if (item == VIEW_TIDY)
			toggle_tidy();
		else if (item == VIEW_STYLES)
			toggle_styles();
		else if (item == VIEW_SOURCE)
			view_source();
		break;
	case MENU_GO:
		if (!B)
			break;
		if (item == GO_BACK)
			go_back();
		else if (item == GO_FORWARD)
			go_forward();
		else if (item == GO_HOME)
			go_home();
		else if (item >= GO_FIRST_PAGE)
			go_entry(go_first + item - GO_FIRST_PAGE);
		break;
	case MENU_MARKS:
		if (item == MARKS_TOGGLE)
			toggle_mark();
		else if (B && item >= MARKS_FIRST &&
			 item - MARKS_FIRST < Marks_Count())
			go(Marks_URL(item - MARKS_FIRST), NULL);
		break;
	case MENU_SEARCH:
		if (B)
			start_search(item);
		break;
	case MENU_HELP:
		control_guide();
		break;
	default:
		break;
	}
	HiliteMenu(0);
}

static void submit(LO_FormSubmitData *sub)
{
	char *action;

	PA_LOCK(action, char *, sub->action);
	if (action)
		follow(action, sub);
	PA_UNLOCK(sub->action);
	LO_FreeSubmitData(sub);
}

/* Save Image: fetches the picture, from the cache when it is there, into
 * a file. */
static void save_image(const char *addr)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);
	URL_Struct *url;

	if (B->save_url)
		return;
	url = NET_CreateURLStruct(addr, NET_DONT_RELOAD);
	if (!url)
		return;
	/* Some sites refuse pictures asked for without one. */
	if (h && h->address)
		url->referer = XP_STRDUP(h->address);
	B->save_url = url;
	NET_GetURL(url, FO_CACHE_AND_SAVE_AS, B->cx, save_exit);
}

static void copy_link(const char *addr)
{
	if (ZeroScrap() == noErr)
		PutScrap((long)strlen(addr), 'TEXT', addr);
}

static void open_in_new_window(const char *addr)
{
	History_entry *h = SHIST_GetCurrent(&B->cx->hist);
	char *from = h && h->address ? XP_STRDUP(h->address) : NULL;

	if (new_window())
		load(addr, NULL, NET_DONT_RELOAD, from);
	else
		SysBeep(10);
	XP_FREEIF(from);
}

/* Holding the button on a link or a picture brings up its menu. Returns
 * whether the click was used up that way; pt is in page coordinates. */
static int hold_menu(Point pt)
{
	char *link = qdfe_link_at(B->cx, pt);
	char *img = qdfe_image_at(B->cx, pt);
	int type = img ? NET_URL_Type(img) : 0, held = 0;
	unsigned long start = TickCount();
	MenuHandle m;
	Point now, g;
	short item;

	if (link && NET_URL_Type(link) == MOCHA_TYPE_URL) {
		XP_FREE(link);
		link = NULL;
	}
	if (type != HTTP_TYPE_URL && type != SECURE_HTTP_TYPE_URL &&
	    type != FILE_TYPE_URL) {
		XP_FREEIF(img);
		img = NULL;
	}
	if (!link && !img)
		return 0;
	while (!held && StillDown()) {
		GetMouse(&now);
		if (abs(now.h - pt.h) > 4 || abs(now.v - pt.v) > 4)
			break;
		held = TickCount() - start >= HOLD_TICKS;
	}
	if (held && (m = NewMenu(HOLD_MENU_ID, (ConstStr255Param)"\p"))) {
		if (link) {
			AppendMenu(m, PSTR("\pCopy Link;Open in New Window"));
			/* A mail address has no page to open. */
			if (NET_URL_Type(link) == MAILTO_TYPE_URL)
				DisableItem(m, 2);
		}
		if (img)
			AppendMenu(m, PSTR("\pSave Image\311"));
		InsertMenu(m, hierMenu);
		/* Beside the pointer, so just letting go chooses nothing: on
		 * its left when the screen's edge would push the menu back
		 * under it. */
		g = now;
		LocalToGlobal(&g);
		CalcMenuSize(m);
		g.h += 6;
		if (g.h + (**m).menuWidth > qd.screenBits.bounds.right - 8)
			g.h = (short)(g.h - 12 - (**m).menuWidth);
		item = (short)LoWord(PopUpMenuSelect(m, g.v, g.h, 0));
		DeleteMenu(HOLD_MENU_ID);
		DisposeMenu(m);
		if (link && item == 1)
			copy_link(link);
		else if (link && item == 2)
			open_in_new_window(link);
		else if (img && item == (link ? 3 : 1))
			save_image(img);
	}
	XP_FREEIF(link);
	XP_FREEIF(img);
	return held;
}

static void content_click(EventRecord *ev)
{
	Point pt = ev->where;
	LO_FormSubmitData *sub;
	char *link;

	chrome_state();
	GlobalToLocal(&pt);
	if (pt.v < B->page.top) {
		toolbar_click(pt, ev->modifiers);
		return;
	}
	if (pt.h >= B->page.right || pt.v >= B->page.bottom) {
		bar_click(pt); /* ignores the status strip */
		return;
	}
	loc_focus(0);
	page_state();
	pt = ev->where;
	GlobalToLocal(&pt);
	find_clear();
	if (hold_menu(pt))
		return;
	sub = qdfe_click(B->cx, pt, ev->modifiers);
	if (sub) {
		submit(sub);
		return;
	}
	link = qdfe_link_at(B->cx, pt);
	if (link) {
		follow(link, NULL);
		XP_FREE(link);
	}
}

/* Whether the address field or a text field on the page has the focus. */
static int focused_field(void)
{
	edit_field f;

	get_field(&f);
	chrome_state();
	return f.id != 0;
}

/* Tab and Shift-Tab: through the page's tab stops, then to the Location
 * field and round again. */
static void tab_key(int forward)
{
	long left, top, right, bottom, x;

	undo.typing = 0;
	if (B->loc_active)
		loc_focus(0);
	page_state();
	if (!qdfe_tab(B->cx, forward, &left, &top, &right, &bottom)) {
		loc_focus(1);
		chrome_state();
		TESetSelect(0, 32767, B->loc);
		page_state();
		return;
	}
	x = B->scroll_x;
	if (right - left > page_w() || left < x)
		x = left - ARROW_STEP;
	else if (right > x + page_w())
		x = right - page_w() + ARROW_STEP;
	if (bottom - top > page_h() || top < B->scroll_y)
		scroll_view(x, top - ARROW_STEP);
	else if (bottom > B->scroll_y + page_h())
		scroll_view(x, bottom - page_h() + ARROW_STEP);
	else
		scroll_view(x, B->scroll_y);
}

/* A key for the page's focus ring; true if used. */
static int ring_key(char c)
{
	LO_FormSubmitData *sub;
	char *link;

	page_state();
	if (!qdfe_ring_key(B->cx, c, &sub, &link))
		return 0;
	if (sub)
		submit(sub);
	if (link) {
		follow(link, NULL);
		XP_FREE(link);
	}
	return 1;
}

/* The extended keyboard's scroll keys, and space (Shift-space goes up) as in
 * other browsers; true if used. */
static int scroll_key(char c, EventModifiers mods)
{
	long page = page_h() - LINE_H;

	if (c == ' ')
		c = (mods & shiftKey) ? 0x0B : 0x0C;
	switch (c) {
	case 0x01: /* Home */
		scroll_to(0);
		break;
	case 0x04: /* End */
		scroll_to(GetControlMaximum(B->vbar));
		break;
	case 0x0B: /* Page Up */
		scroll_to(B->scroll_y - page);
		break;
	case 0x0C: /* Page Down */
		scroll_to(B->scroll_y + page);
		break;
	default:
		return 0;
	}
	chrome_state();
	return 1;
}

static void do_event(EventRecord *ev)
{
	WindowPtr w;
	short part;
	char c;
	short key;
	bwin *b;
	int on;

	switch (ev->what) {
	case mouseDown:
		part = FindWindow(ev->where, &w);
		b = find_window(w);
		undo.typing = 0;
		if (part == inMenuBar) {
			update_menus();
			do_menu(MenuSelect(ev->where));
		} else if (part == inSysWindow) {
			SystemClick(ev, w);
		} else if (!b) {
			DL_Click(ev, part, w);
		} else if (part == inDrag) {
			DragWindow(w, ev->where, &qd.screenBits.bounds);
			B = b;
			page_state();
		} else if (part == inGrow) {
			B = b;
			grow_window(ev->where);
		} else if (part == inZoomIn || part == inZoomOut) {
			B = b;
			zoom_window(ev->where, part);
		} else if (part == inGoAway) {
			if (TrackGoAway(w, ev->where))
				close_window(b);
		} else if (part == inContent) {
			if (w != FrontWindow()) {
				SelectWindow(w);
			} else {
				B = b;
				content_click(ev);
			}
		}
		break;
	case keyDown:
	case autoKey:
		c = (char)(ev->message & charCodeMask);
		key = (short)((ev->message & keyCodeMask) >> 8);
		B = front_window();
		if (DL_IsWindow(FrontWindow()) && (c == 0x1B ||
		    (c == '.' && (ev->modifiers & cmdKey)))) {
			if (ev->what == keyDown)
				DL_Cancel(FrontWindow());
		} else if (ev->modifiers & cmdKey) {
			if (c == '.') {
				if (B)
					stop_load();
			} else if (ev->what == keyDown) {
				update_menus();
				do_menu(MenuKey(c));
			}
		} else if (!B) {
			break;
		} else if (key == KEY_F5) {
			if (ev->what == keyDown)
				reload();
		} else if (c == '\t') {
			tab_key(!(ev->modifiers & shiftKey));
		} else if (!focused_field() && ring_key(c)) {
			;
		} else if ((c == 0x1E || c == 0x1F) && !focused_field()) {
			scroll_to(B->scroll_y + (c == 0x1E ? -ARROW_STEP : ARROW_STEP));
		} else if ((c == 0x1C || c == 0x1D) && !focused_field()) {
			scroll_view(B->scroll_x + (c == 0x1C ? -ARROW_STEP : ARROW_STEP),
				    B->scroll_y);
		} else if (!focused_field() && scroll_key(c, ev->modifiers)) {
			;
		} else {
			field_key(c, ev->modifiers);
		}
		break;
	case updateEvt:
		w = (WindowPtr)ev->message;
		if (DL_Update(w))
			break;
		b = find_window(w);
		BeginUpdate(w);
		if (b) {
			B = b;
			chrome_state();
			DrawControls(B->win);
			draw_toolbar();
			draw_status();
			draw_grow();
			qdfe_refresh(B->cx);
		}
		EndUpdate(w);
		break;
	case kHighLevelEvent:
		AEProcessAppleEvent(ev);
		break;
	case osEvt:
		/* Switching applications; the Process Manager also sends the
		 * front window its (de)activate event. */
		if ((ev->message >> 24 & 0xFF) == suspendResumeMessage) {
			in_front = (ev->message & resumeFlag) != 0;
			if (any_loading())
				busy_cursor();
			else
				arrow_cursor();
		}
		break;
	case activateEvt:
		if (DL_Activate((WindowPtr)ev->message,
				(ev->modifiers & activeFlag) != 0))
			break;
		b = find_window((WindowPtr)ev->message);
		if (b) {
			on = (ev->modifiers & activeFlag) != 0;
			B = b;
			chrome_state();
			HiliteControl(B->vbar, on ? 0 : 255);
			HiliteControl(B->hbar, on ? 0 : 255);
			if (B->loc_active && on)
				TEActivate(B->loc);
			else if (B->loc_active)
				TEDeactivate(B->loc);
			draw_grow();
			qdfe_activate(B->cx, on);
		}
		break;
	default:
		break;
	}
}

static void make_menus(void)
{
	MenuHandle m;
	int i;

	m = NewMenu(MENU_APPLE, PSTR("\p\024"));
	AppendMenu(m, PSTR("\pAbout NetScorch\311;(-"));
	AppendResMenu(m, 'DRVR');
	InsertMenu(m, 0);
	m = NewMenu(MENU_FILE, PSTR("\pFile"));
	AppendMenu(m, PSTR("\pNew Window/N;Open Location\311/L;Open File\311/O;Close/W;Save Page\311/S;Save All Text\311;(-;Quit/Q"));
	InsertMenu(m, 0);
	m = NewMenu(MENU_EDIT, PSTR("\pEdit"));
	AppendMenu(m, PSTR("\pUndo/Z;(-;Cut/X;Copy/C;Paste/V;Clear;"
			   "Select All/A;(-;Find\311/F;Find Again/G;(-;Preferences\311"));
	InsertMenu(m, 0);
	m = NewMenu(MENU_VIEW, PSTR("\pView"));
	AppendMenu(m, PSTR("\pReload/R;Stop Loading/.;(-;Load Images;Tidy Page;Style Sheets;(-;Page Source/U"));
	InsertMenu(m, 0);
	m = NewMenu(MENU_GO, PSTR("\pGo"));
	AppendMenu(m, PSTR("\pBack/[;Forward/];Home/H"));
	InsertMenu(m, 0);
	m = NewMenu(MENU_MARKS, PSTR("\pBookmarks"));
	AppendMenu(m, PSTR("\pAdd Bookmark/D"));
	InsertMenu(m, 0);
	m = NewMenu(MENU_SEARCH, PSTR("\pSearch"));
	for (i = 0; i < ENGINE_N; i++)
		append_page(m, engines[i].name);
	InsertMenu(m, 0);
	m = NewMenu(MENU_HELP, PSTR("\pHelp"));
	AppendMenu(m, PSTR("\pControl Guide\311"));
	InsertMenu(m, 0);
	DrawMenuBar();
}

/* Places the page, scroll bar and Location field for the window's size. */
static void layout_chrome(void)
{
	Rect r = B->win->portRect;

	B->page = r;
	B->page.top += TOOL_H;
	B->page.right -= BAR_W - 1;
	chrome_state();
	MoveControl(B->vbar, (short)(r.right - BAR_W + 1), (short)(B->page.top - 1));
	SizeControl(B->vbar, BAR_W,
		    (short)(r.bottom - STATUS_H - B->page.top + 2));
	place_hbar(); /* sets page.bottom */
	chrome_state();
	SetRect(&B->loc_frame, (short)(4 + BTN_LEFT * (BTN_W + 2) + 6), 4,
		(short)(r.right - 6 - (BTN_N - BTN_LEFT) * (BTN_W + 2)), 22);
	r = B->loc_frame;
	InsetRect(&r, 3, 2);
	(**B->loc).viewRect = r;
	qdfe_te_home(B->loc, 1);
	TECalText(B->loc);
	page_state();
}

/* Makes B's window and its controls: below and right of the front
 * window, made smaller to fit the screen, or at the top left if it would
 * be smaller than a window can be sized. */
static int make_window(void)
{
	Rect b, r;
	bwin *front = front_window();
	GrafPtr old;
	Point o;

	SetRect(&b, 4, 42, 636, 476);
	if (front) {
		GetPort(&old);
		SetPort(front->win);
		o.h = o.v = 0;
		LocalToGlobal(&o);
		SetPort(old);
		/* The front window's content in global coordinates, whatever
		 * its port's origin. */
		r = front->win->portRect;
		OffsetRect(&r, (short)(o.h + STAGGER), (short)(o.v + STAGGER));
		if (r.right > qd.screenBits.bounds.right - 4)
			r.right = (short)(qd.screenBits.bounds.right - 4);
		if (r.bottom > qd.screenBits.bounds.bottom - 4)
			r.bottom = (short)(qd.screenBits.bounds.bottom - 4);
		if (r.right - r.left >= MIN_W && r.bottom - r.top >= MIN_H)
			b = r;
	}
	B->win = NewCWindow(NULL, &b, PSTR("\pNetScorch"), true, zoomDocProc,
			    (WindowPtr)-1, true, 0);
	if (!B->win)
		return 0;
	SetPort(B->win);
	SetRect(&r, 0, 0, BAR_W, BAR_W);
	B->vbar = NewControl(B->win, &r, PSTR("\p"), false, 0, 0, 0, scrollBarProc, 0);
	B->hbar = NewControl(B->win, &r, PSTR("\p"), false, 0, 0, 0, scrollBarProc, 0);
	if (!B->vbar || !B->hbar)
		return 0;
	memset(B->btn_shown, -1, sizeof B->btn_shown);
	TextFont(kFontIDGeneva);
	TextSize(10);
	B->loc = TENew(&r, &r);
	TextFont(0);
	TextSize(0);
	if (!B->loc)
		return 0;
	(**B->loc).crOnly = -1;
	TEAutoView(true, B->loc);
	layout_chrome();
	ShowControl(B->vbar);
	return 1;
}

/* Frees b and its window and context. */
static void close_window(bwin *b)
{
	bwin **p;
	GrafPtr wm;

	B = b;
	cancel_refresh(b);
	if (b->cx) {
		/* The order of CNSContext::NoMoreUsers. */
		XP_InterruptContext(b->cx);
		qdfe_blur(b->cx);
		LO_DiscardDocument(b->cx);
		SHIST_EndSession(b->cx);
		qdfe_free_context(b->cx);
	}
	if (b->loc)
		TEDispose(b->loc);
	if (b->damage)
		DisposeRgn(b->damage);
	for (p = &windows; *p; p = &(*p)->next)
		if (*p == b) {
			*p = b->next;
			break;
		}
	if (b->win) {
		/* Not left as the current port once it's gone. */
		GetWMgrPort(&wm);
		SetPort(wm);
		DisposeWindow(b->win);
	}
	XP_FREE(b);
	B = front_window();
}

/* Opens a browser window, which becomes B; NULL if there isn't the
 * memory for it. */
static bwin *new_window(void)
{
	bwin *b = XP_NEW_ZAP(bwin);
	ContextFuncs *f;

	if (!b)
		return NULL;
	B = b;
	if (!make_window()) {
		close_window(b);
		return NULL;
	}
	page_state();
	b->cx = qdfe_new_context(b->win);
	if (!b->cx) {
		close_window(b);
		return NULL;
	}
	b->cx->type = MWContextBrowser;
	b->cx->fe.newView = b;
	SHIST_InitSession(b->cx);
	/* All contexts share one table; set it up with the first. */
	f = b->cx->funcs;
	if (!layout_new_doc) {
		f->Alert = fe_alert;
		f->Confirm = fe_confirm;
		f->PromptUsernameAndPassword = fe_login;
		f->SetDocTitle = fe_set_title;
		f->GetDocPosition = fe_get_doc_position;
		layout_new_doc = f->LayoutNewDocument;
		f->LayoutNewDocument = fe_layout_new_doc;
		f->Progress = fe_progress;
		f->GraphProgressInit = fe_graph_init;
		f->GraphProgressDestroy = fe_graph_destroy;
		f->GraphProgress = fe_graph;
		f->AllConnectionsComplete = fe_all_complete;
		f->SetDocPosition = fe_set_doc_position;
	}
	b->next = windows;
	windows = b;
	return b;
}

/* File > New Window: a window showing the home page, or blank if the
 * prefs say so. */
static void new_window_home(void)
{
	char *url;

	if (!new_window()) {
		SysBeep(10);
		return;
	}
	url = PrefsDlg_StartPage();
	if (url) {
		go(url, NULL);
		XP_FREE(url);
	}
}

/* Cache flushers for the allocator: each frees the least recently used
 * image or document not in use, if there is one. */
static unsigned char flush_image(size_t size)
{
	uint32 before = IL_GetCacheSize();

	(void)size;
	return IL_ShrinkCache() < before;
}

static unsigned char flush_document(size_t size)
{
	int32 before = NET_GetMemoryCacheSize();

	(void)size;
	return NET_RemoveLastMemoryCacheObject() < before;
}

/* Netlib hands a whole network or cache read to the parser in one call, and
 * laying out a page's text is slow on a 68k (about 3 s for the 1 KB start
 * page on a IIci), so give background apps time between tags. */
static intn process_tag(void *data_object, PA_Tag *tag, intn status)
{
	intn result = LO_ProcessTag(data_object, tag, status);

	fe68k_Yield();
	return result;
}

static int start_engine(void)
{
	static PA_InitData parser_data;
	PA_Functions funcs;

	/* What macfe's uapp.cp loads from 'STR#' 210; netlib needs these for
	 * the User-Agent header and asserts that they are set. */
	XP_AppName = "Netscape";
	XP_AppCodeName = "Mozilla";
	XP_AppVersion = "5.0 [en] (Macintosh; I; 68K)";
	XP_AppLanguage = "EN";
	XP_AppPlatform = "Mac68k";
	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	/* Loads the defaults, then the user's prefs from the app's folder if
	 * the file exists; PREF_SavePrefFile writes them back at quit. */
	/* The built-in file extension table (mktypes.h), before prefs are
	 * read, as in CFrontApp::ProperStartup. */
	NET_InitFileFormatTypes(NULL, NULL);
	PREF_Init(":NetScorch Preferences");
	PrefsDlg_Apply();
	Marks_Load(":NetScorch Bookmarks");
	funcs.mem_allocate = pa_alloc;
	funcs.mem_free = pa_free;
	funcs.PA_ParsedTag = process_tag;
	if (!PA_ParserInit(&funcs))
		return 0;
	/* NET_InitNetLib opens the disk cache's index in this folder. */
	fe68k_MakeCacheFolder();
	fe68k_RandStart();
	fe68k_LoadTrusted();
	NET_InitNetLib(8192, 4);
	InstallMemoryCacheFlusher(flush_image);
	InstallMemoryCacheFlusher(flush_document);
	/* The part of NET_RegisterMIMEDecoders (cvmime.c, not built) that
	 * HTML needs: charset conversion, then the parser. */
	parser_data.output_func = process_tag;
	NET_RegisterContentTypeConverter(TEXT_HTML, FO_PRESENT, NULL,
					 INTL_ConvCharCode);
	/* XHTML is parsed as HTML too, as browsers do with text/html; the
	 * parser only honours its "/>" empty tags (pa_parse.c). */
	NET_RegisterContentTypeConverter(APPLICATION_XHTML, FO_PRESENT, NULL,
					 INTL_ConvCharCode);
	NET_RegisterContentTypeConverter(INTERNAL_PARSER, FO_PRESENT,
					 &parser_data, PA_BeginParseMDL);
	/* Plain text is shown as HTML after a <PLAINTEXT> tag (cvmime.c). */
	NET_RegisterContentTypeConverter(TEXT_PLAIN, FO_PRESENT, NULL,
					 NET_PlainTextConverter);
	/* XML and Markdown files are shown as their text. */
	NET_RegisterContentTypeConverter(TEXT_XML, FO_PRESENT, NULL,
					 NET_PlainTextConverter);
	NET_RegisterContentTypeConverter(APPLICATION_XML, FO_PRESENT, NULL,
					 NET_PlainTextConverter);
	NET_RegisterContentTypeConverter(TEXT_MARKDOWN, FO_PRESENT, NULL,
					 NET_PlainTextConverter);
	NET_RegisterContentTypeConverter(TEXT_X_MARKDOWN, FO_PRESENT, NULL,
					 NET_PlainTextConverter);
	/* News feeds (RSS, Atom and the older RDF kind), as their text. */
	NET_RegisterContentTypeConverter("application/rss+xml", FO_PRESENT,
					 NULL, NET_PlainTextConverter);
	NET_RegisterContentTypeConverter("application/atom+xml", FO_PRESENT,
					 NULL, NET_PlainTextConverter);
	NET_RegisterContentTypeConverter("application/rdf+xml", FO_PRESENT,
					 NULL, NET_PlainTextConverter);
	/* Style sheets layout fetches; one opened as a page shows as text. */
	NET_RegisterContentTypeConverter(TEXT_CSS, FO_PRESENT, NULL,
					 LO_NewCSSStream);
	/* Folder listings from file: URLs (mkfile.c) become HTML. */
	NET_RegisterContentTypeConverter(APPLICATION_HTTP_INDEX, FO_PRESENT,
					 NULL, NET_HTTPIndexFormatToHTMLConverter);
	NET_RegisterContentTypeConverter("*", FO_SAVE_AS, NULL,
					 save_converter);
	/* Inline images go to the image library (also from cvmime.c). */
	NET_RegisterContentTypeConverter(IMAGE_GIF, FO_INTERNAL_IMAGE,
					 (void *)IL_GIF, IL_NewStream);
	NET_RegisterContentTypeConverter(IMAGE_JPG, FO_INTERNAL_IMAGE,
					 (void *)IL_JPEG, IL_NewStream);
	NET_RegisterContentTypeConverter(IMAGE_PJPG, FO_INTERNAL_IMAGE,
					 (void *)IL_JPEG, IL_NewStream);
	NET_RegisterContentTypeConverter(IMAGE_PNG, FO_INTERNAL_IMAGE,
					 (void *)IL_PNG, IL_NewStream);
	NET_RegisterContentTypeConverter(IMAGE_XBM, FO_INTERNAL_IMAGE,
					 (void *)IL_XBM, IL_NewStream);
	NET_RegisterContentTypeConverter("*", FO_INTERNAL_IMAGE,
					 (void *)IL_UNKNOWN, IL_NewStream);
	/* An image loaded as a page (a link to it, or a file dropped on the
	 * app) is shown on a page of its own, as mkinit.c registered for
	 * Netscape's "internal" helpers; without these it would be saved. */
	NET_RegisterContentTypeConverter(IMAGE_GIF, FO_PRESENT, NULL,
					 IL_ViewStream);
	NET_RegisterContentTypeConverter(IMAGE_JPG, FO_PRESENT, NULL,
					 IL_ViewStream);
	NET_RegisterContentTypeConverter(IMAGE_PJPG, FO_PRESENT, NULL,
					 IL_ViewStream);
	NET_RegisterContentTypeConverter(IMAGE_PNG, FO_PRESENT, NULL,
					 IL_ViewStream);
	NET_RegisterContentTypeConverter(IMAGE_XBM, FO_PRESENT, NULL,
					 IL_ViewStream);
	/* Pages go through the memory cache too, as in Netscape, so going back
	 * to one restores its form contents rather than refetching it. */
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_PRESENT, NULL,
					 NET_CacheConverter);
	/* libimg asks for images through the cache (FO_CACHE_AND_INTERNAL_IMAGE). */
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_INTERNAL_IMAGE, NULL,
					 NET_CacheConverter);
	/* OBJECT DATA is fetched to learn its type (layobj.c, cvmime.c).
	 * With no handler the converter returns NULL, the object becomes
	 * unknown and its fallback content shows; without this netlib
	 * alerts "did not find a converter". */
	NET_RegisterContentTypeConverter("*", FO_OBJECT, NULL,
					 LO_NewObjectStream);
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_OBJECT, NULL,
					 NET_CacheConverter);
	/* view-source: URLs (mkgeturl.c) show the source coloured (cvcolor.c),
	 * HTML marked up and anything else as plain text (also from cvmime.c).
	 * HTML goes through the charset converter first, as for display, so
	 * its characters come out right. */
	NET_RegisterContentTypeConverter(TEXT_HTML, FO_VIEW_SOURCE, NULL,
					 INTL_ConvCharCode);
	NET_RegisterContentTypeConverter(APPLICATION_XHTML, FO_VIEW_SOURCE,
					 NULL, INTL_ConvCharCode);
	NET_RegisterContentTypeConverter(INTERNAL_PARSER, FO_VIEW_SOURCE,
					 TEXT_HTML, net_ColorHTMLStream);
	NET_RegisterContentTypeConverter("*", FO_VIEW_SOURCE, TEXT_PLAIN,
					 net_ColorHTMLStream);
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_VIEW_SOURCE, NULL,
					 NET_CacheConverter);
	/* Save Page. */
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_SAVE_AS, NULL,
					 NET_CacheConverter);
	/* HTTP/1.1 servers send most pages chunked (also from cvmime.c). */
	NET_RegisterUniversalEncodingConverter("chunked", NULL,
					       NET_ChunkedDecoderStream);
	/* Compressed pages (cvunzip.c). The cache keeps them compressed. */
	NET_RegisterContentDecoder(ENCODING_GZIP, ENCODING_GZIP,
				   NET_UnZipConverter);
	NET_RegisterContentDecoder(ENCODING_GZIP2, ENCODING_GZIP2,
				   NET_UnZipConverter);
	NET_RegisterContentDecoder(ENCODING_DEFLATE, ENCODING_DEFLATE,
				   NET_UnZipConverter);
	NET_RegisterContentDecoder(ENCODING_DEFLATE2, ENCODING_DEFLATE2,
				   NET_UnZipConverter);
	return 1;
}

int main(void)
{
	EventRecord ev;
	XP_Bool busy;
	Boolean got;
	bwin *b;

	InitGraf(&qd.thePort);
	InitFonts();
	InitWindows();
	InitMenus();
	TEInit();
	InitDialogs(NULL);
	InitCursor();
	FlushEvents(everyEvent, 0);
	{
		long sys;

		if (Gestalt(gestaltSystemVersion, &sys) == noErr &&
		    (sys & 0xFFFF) >= 0x0850)
			intl_macroman_set_euro(1);
	}
	make_menus();
	/* The first page comes from the Open Application or Open Documents
	 * event that the Finder sends at launch. */
	if (!start_engine() || !new_window() ||
	    install_ae_handlers() != noErr) {
		SysBeep(10);
		return 1;
	}
	check_home();
	check_prefs();
	while (!quit) {
		/* Inline images may still be loading after the page itself. */
		busy = NET_PollSockets();
		got = WaitNextEvent(everyEvent, &ev,
				    any_loading() || busy || DL_Count() ? 0 : 6,
				    NULL);
		fe68k_RandEvent(&ev);
		if (got)
			do_event(&ev);
		if (pending_url) {
			char *u = pending_url;

			pending_url = NULL;
			B = front_window();
			if (B || new_window())
				go(u, NULL);
			XP_FREE(u);
		}
		DL_Idle();
		fe68k_FireTimeouts();
		track_memory();
		for (b = windows; b; b = b->next) {
			B = b;
			update_bar();
			update_buttons();
			if (b->hover[0] && (!in_front || b != front_window() ||
					    FrontWindow() != b->win))
				set_hover(NULL);
		}
		B = front_window();
		if (in_front && B && FrontWindow() == B->win) {
			track_hover();
			if (B->loc_active) {
				chrome_state();
				TEIdle(B->loc);
				page_state();
			}
			qdfe_idle(B->cx);
		}
	}
	for (b = windows; b; b = b->next) {
		if (b->loading)
			NET_InterruptWindow(b->cx);
		qdfe_blur(b->cx);
	}
	DL_CancelAll();
	/* The Mac front end's order at quit (CFrontApp::~CFrontApp): write
	 * out and close history, delete cache files the index doesn't know,
	 * then shut netlib down, which saves cookies and writes out and closes
	 * the cache index. */
	GH_SaveGlobalHistory();
	GH_FreeGlobalHistory();
	NET_CleanupCacheDirectory("", "cache");
	fe68k_RandSave();
	NET_ShutdownNetLib();
	PREF_SavePrefFile();
	CloseOpenTransport();
	return 0;
}
