/* QuickDraw front end: builds an MWContext whose function table draws layout
 * output into a GrafPort. Everything not overridden here falls back to
 * cmd/stubfe's no-op handlers.
 *
 * Elements are drawn in document coordinates, so the application scrolls by
 * calling SetOrigin() on the port. Layers are not used: with no compositor
 * layout calls the FE_Display* handlers directly. */

/* Handlers must match the fixed ContextFuncs signatures. */
#pragma GCC diagnostic ignored "-Wunused-parameter"

#include "structs.h"
#include "lo_ele.h"
#include "ctxtfunc.h"
#include "libimg.h"
#include "il_util.h"
#include "MIMGCB.h"
#include "layout.h"
#include "fe_proto.h"
#include "proto.h"
#include "libmocha.h"
#include <string.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <TextUtils.h>
#include <Events.h>
#include <Menus.h>
#include <TextEdit.h>
#include <MacWindows.h>
#include <Controls.h>
#include <Dialogs.h>
#include <StandardFile.h>
#include "qdfe.h"
#include "download.h"
#include "xpfile68k.h"
#include "report.h"
#ifdef LAYOUT_REPORT
#include "shist.h"
#include <stdarg.h>
#include <stdio.h>
#endif


extern MWContext *STUBFE_CreateMWContext(void);

static ContextFuncs qdfe_funcs;
/* Each context's view, kept in its fe.view. */
typedef struct {
	GrafPtr port;
	int32 doc_w, doc_h; /* document size last reported by layout */
	LO_Color bg;
	/* The text field with the focus. A password field's focus_te holds
	 * only bullets; its text is in focus_data (secret_edit). */
	LO_FormElementData *focus_data;
	LO_FormElementStruct *focus_fe;
	TEHandle focus_te;
	/* Keyboard focus on anything but a text field shows as a ring
	 * around the tab stop; ring.ele is NULL when there is none.  It is
	 * only used once found among layout's current stops. */
	LO_TabStop ring;
	Rect ring_bounds;	/* what the ring was drawn over */
	/* The last click, where Tab goes on from.  Compared, never used. */
	LO_Element *tab_from;
	LO_AnchorData *tab_from_anchor;
} qdfe_view;

/* The view being drawn or worked on: each entry point that takes a
 * context selects it with USE_VIEW before anything below uses it. */
static qdfe_view *V;
#define USE_VIEW(cx) (V = (qdfe_view *)(cx)->fe.view)

static void set_color(const LO_Color *c, int fore)
{
	RGBColor rgb;

	rgb.red = (unsigned short)(c->red * 257);
	rgb.green = (unsigned short)(c->green * 257);
	rgb.blue = (unsigned short)(c->blue * 257);
	if (fore)
		RGBForeColor(&rgb);
	else
		RGBBackColor(&rgb);
}

short qdfe_depth(void)
{
	GrafPtr port;

	GetPort(&port);
	if (port->portBits.rowBytes & 0xC000)
		return (**((CGrafPtr)port)->portPixMap).pixelSize;
	return 1;
}

/* Fill r with colour c, then go back to black. In black and white
 * QuickDraw draws every colour but white as black, so there the fill is the
 * grey pattern closest in brightness. */
static void fill_rect(const Rect *r, const LO_Color *c)
{
	long y;

	if (qdfe_depth() > 1) {
		set_color(c, 1);
		PaintRect(r);
		ForeColor(blackColor);
		return;
	}
	y = (299L * c->red + 587L * c->green + 114L * c->blue) / 1000;
	FillRect(r, y >= 240 ? &qd.white : y >= 176 ? &qd.ltGray : y >= 112 ? &qd.gray :
		 y >= 48 ? &qd.dkGray : &qd.black);
}

/* The user's fonts, and sizes for HTML's default size 3 (Preferences). */
static short font_prop = 20, font_fixed = 22; /* Times, Courier */
static short size_prop = 14, size_fixed = 14;
static LO_Color default_bg = { 255, 255, 255 };

#define FACE_CACHE 8
static struct {
	char list[64];
	short id;
	int mono;
} face_cache[FACE_CACHE];
static int face_cache_next;

void qdfe_set_fonts(short prop, short prop_size, short fixed,
		    short fixed_size)
{
	font_prop = prop;
	size_prop = prop_size;
	font_fixed = fixed;
	size_fixed = fixed_size;
	memset(face_cache, 0, sizeof face_cache);
}

void qdfe_set_bg(unsigned char r, unsigned char g, unsigned char b)
{
	default_bg.red = r;
	default_bg.green = g;
	default_bg.blue = b;
}

/* An installed font by name, or -1. Font 0 is the system font, which
 * GetFNum also returns for a name it doesn't know. */
static short installed_font(const char *name, size_t len)
{
	Str255 p, sys;
	short id;

	if (len == 0 || len > 63)
		return -1;
	p[0] = (unsigned char)len;
	memcpy(p + 1, name, len);
	GetFNum(p, &id);
	if (id == 0) {
		GetFontName(0, sys);
		if (!EqualString(p, sys, false, false))
			return -1;
	}
	return id;
}

static int name_is(const char *name, size_t len, const char *lit)
{
	return strlen(lit) == len && !strncasecomp(name, lit, (int)len);
}

/* One font-family entry: a generic family, a metric-compatible stand-in
 * for a Windows core font, or an installed Mac font. -1 if none. */
static short family_font(const char *name, size_t len, int *mono)
{
	short id;

	*mono = 0;
	if (name_is(name, len, "serif"))
		return font_prop;
	if (name_is(name, len, "sans-serif") || name_is(name, len, "system-ui")
	    || name_is(name, len, "-apple-system")) {
		id = installed_font("Helvetica", 9);
		return id >= 0 ? id : installed_font("Geneva", 6);
	}
	if (name_is(name, len, "monospace") || name_is(name, len, "ui-monospace")) {
		*mono = 1;
		return font_fixed;
	}
	if (name_is(name, len, "cursive") || name_is(name, len, "fantasy"))
		return font_prop;
	if (name_is(name, len, "Arial"))
		return family_font("sans-serif", 10, mono);
	if (name_is(name, len, "Times New Roman"))
		return installed_font("Times", 5);
	if (name_is(name, len, "Courier New") || name_is(name, len, "Courier")) {
		*mono = 1;
		return installed_font("Courier", 7);
	}
	if (name_is(name, len, "Monaco"))
		*mono = 1;
	return installed_font(name, len);
}

/* The first usable font in a CSS font-family list (layout passes it as
 * "a,b,c" with quotes gone), or -1. GetFNum walks the font resources,
 * and text is measured constantly, so lists are cached. */

static short face_font(const char *list, int *mono)
{
	const char *p, *e;
	short id = -1;
	int i;

	for (i = 0; i < FACE_CACHE; i++)
		if (face_cache[i].list[0] && !strcmp(face_cache[i].list, list)) {
			*mono = face_cache[i].mono;
			return face_cache[i].id;
		}
	*mono = 0;
	for (p = list; *p && id < 0; p = *e ? e + 1 : e) {
		while (*p == ' ')
			p++;
		for (e = p; *e && *e != ','; e++)
			;
		{
			const char *t = e;

			while (t > p && t[-1] == ' ')
				t--;
			id = family_font(p, (size_t)(t - p), mono);
		}
	}
	if (strlen(list) < sizeof face_cache[0].list) {
		i = face_cache_next;
		face_cache_next = (face_cache_next + 1) % FACE_CACHE;
		strcpy(face_cache[i].list, list);
		face_cache[i].id = id;
		face_cache[i].mono = *mono;
	}
	return id;
}

static short sc_big, sc_small;
static int sc_on;
static short sp_letter, sp_word;

/* A line (LO_LINE_*) that isn't the colour of its text: its parent's */
static int other_line_color(const LO_TextAttr *a, int line)
{
	const LO_Color *c = &a->line_color[line];

	return (a->line_set & (1 << line)) && (c->red != a->fg.red
		|| c->green != a->fg.green || c->blue != a->fg.blue);
}

/* The size QuickDraw draws a's text at. */
static short font_size(const LO_TextAttr *a, int mono)
{
	short size;

	if (a->point_size >= 1.0)
		size = (short)(a->point_size + 0.5);
	else
		size = (short)((mono ? size_fixed : size_prop) +
			       2 * ((a->size > 0 ? a->size : 3) - 3));
	return size < 6 ? 6 : size;
}

int32 FE_GetFontSize(const LO_TextAttr *a)
{
	int mono = 0;

	if (!a->font_face || face_font(a->font_face, &mono) < 0)
		mono = (a->fontmask & LO_FONT_FIXED) != 0;
	return font_size(a, mono);
}

static void set_font(const LO_TextAttr *a)
{
	short face = 0, size, id = -1;
	int mono = 0;

	if (a->font_face)
		id = face_font(a->font_face, &mono);
	if (id < 0) {
		mono = (a->fontmask & LO_FONT_FIXED) != 0;
		id = mono ? font_fixed : font_prop;
	}
	TextFont(id);
	if (a->fontmask & LO_FONT_BOLD)
		face |= bold;
	if (a->fontmask & LO_FONT_ITALIC)
		face |= italic;
	if ((a->attrmask & LO_ATTR_UNDERLINE)
	    && !other_line_color(a, LO_LINE_UNDER))
		face |= underline;
	TextFace(face);
	size = font_size(a, mono);
	TextSize(size);
	sc_big = size;
	sc_small = (short)((size * 7 + 5) / 10);
	if (sc_small < 6)
		sc_small = 6;
	sc_on = (a->fontmask & LO_FONT_SMALLCAPS) != 0;
	sp_letter = a->letter_spacing;
	sp_word = a->word_spacing;
}

/* font-variant: small-caps. QuickDraw has none, so lowercase letters
 * are drawn as capitals at 70% size (CSS Fonts allows this synthesis).
 * A letter is lowercase if the Script Manager uppercases it. With
 * draw FALSE, only measures. Leaves the full size set. */
static short sc_run(const char *s, short start, short len, int draw)
{
	char up[128];
	short w = 0;

	if (!sc_on) {
		if (draw)
			DrawText(s, start, len);
		return TextWidth(s, start, len);
	}
	s += start;
	while (len > 0) {
		short n = len > (short)sizeof up ? (short)sizeof up : len, i = 0;

		memcpy(up, s, (size_t)n);
		UppercaseText(up, n, smSystemScript);
		while (i < n) {
			int small = up[i] != s[i];
			short j = i;

			while (j < n && (up[j] != s[j]) == small)
				j++;
			TextSize(small ? sc_small : sc_big);
			if (draw)
				DrawText(up, i, (short)(j - i));
			w = (short)(w + TextWidth(up, i, (short)(j - i)));
			i = j;
		}
		s += n;
		len = (short)(len - n);
	}
	TextSize(sc_big);
	return w;
}

static short sc_text(const char *s, short start, short len, int draw)
{
	short w;
	int spaced = sp_letter || sp_word;

	/* letter-spacing and word-spacing: QuickDraw adds them while it
	 * draws and measures. Cleared again so the window's other text
	 * (status bar, location field) isn't spaced. */
	if (spaced) {
		CharExtra((Fixed)sp_letter * 65536L);
		SpaceExtra((Fixed)sp_word * 65536L);
	}
	w = sc_run(s, start, len, draw);
	if (spaced) {
		CharExtra(0);
		SpaceExtra(0);
	}
	return w;
}

/* QuickDraw italic leans 1 pixel right per 2 rows above the baseline and
 * does not widen the advance, so an italic run overhangs the text after it.
 * Reserve the lean at mid x-height (about a quarter of the ascent). */
static short italic_extra(const LO_TextAttr *a, const FontInfo *fi)
{
	return (a->fontmask & LO_FONT_ITALIC) ? (short)((fi->ascent + 2) / 4) : 0;
}

static int qdfe_GetTextInfo(MWContext *cx, LO_TextStruct *text,
			    LO_TextInfo *info)
{
	FontInfo fi;
	char *s;

	USE_VIEW(cx);
	if (!V->port || !text->text_attr)
		return -1;
	SetPort(V->port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	s = (char *)text->text;
	info->max_width = s ? sc_text(s, 0, (short)text->text_len, 0) : 0;
	info->ascent = fi.ascent;
	info->descent = fi.descent;
	info->lbearing = 0;
	info->rbearing = info->max_width + italic_extra(text->text_attr, &fi);
	return 0;
}

/* The box of characters start..end of a text element, in document
 * coordinates. Layout uses it to check that a failed image's ALT text fits
 * its placeholder. */
static void qdfe_GetTextFrame(MWContext *cx, LO_TextStruct *text, int32 start,
			      int32 end, XP_Rect *frame)
{
	char *s = (char *)text->text;
	FontInfo fi;
	short left = 0, width = 0;

	USE_VIEW(cx);
	frame->left = frame->right = text->x + text->x_offset;
	frame->top = frame->bottom = text->y + text->y_offset;
	if (!V->port || !text->text_attr)
		return;
	SetPort(V->port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	if (s && start >= 0 && start <= end && end < text->text_len) {
		left = sc_text(s, 0, (short)start, 0);
		width = sc_text(s, (short)start, (short)(end - start + 1), 0);
	}
	frame->left += left;
	frame->right = frame->left + width;
	frame->bottom = frame->top + fi.ascent + fi.descent;
}

static int qdfe_MeasureText(MWContext *cx, LO_TextStruct *text, short *locs)
{
	char *s = (char *)text->text;
	FontInfo fi;
	short extra;
	int i;

	USE_VIEW(cx);
	if (!V->port || !text->text_attr || !s)
		return 0;
	SetPort(V->port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	extra = italic_extra(text->text_attr, &fi);
	for (i = 0; i < text->text_len; i++)
		locs[i] = sc_text(s, 0, (short)i, 0);
	/* Only the run's end gets the overhang; lines that wrap mid-run end
	 * at the window edge where it doesn't matter. */
	locs[i] = sc_text(s, 0, (short)i, 0) + extra;
	return 0;
}

static void draw_border(const Rect *r, const short w[4], int32 style,
			const LO_Color *color);

static void draw_side_borders(const Rect *r, const short w[4],
			      const int32 style[4], const LO_Color *color[4]);

/* A CSS inline box round one piece of its text (r): the padding filled
 * with the background, then the border. The left and right sides go
 * only on the box's first and last text. */
static void draw_inline_box(LO_TextStruct *text, const Rect *r,
			    int from_start, int to_end, int need_bg)
{
	LO_TextAttr *a = text->text_attr;
	int left = from_start && (text->ele_attrmask & LO_ELE_BOX_FIRST);
	int right = to_end && (text->ele_attrmask & LO_ELE_BOX_LAST);
	static const short order[4] = { 0, 3, 2, 1 };
	Rect p = *r, o;
	short w[4], i;
	int32 style[4];
	const LO_Color *color[4];

	p.top = (short)(p.top - a->box_pad[0]);
	p.bottom = (short)(p.bottom + a->box_pad[2]);
	if (left)
		p.left = (short)(p.left - a->box_pad[3]);
	if (right)
		p.right = (short)(p.right + a->box_pad[1]);
	else if (to_end && text->next && text->next->type == LO_TEXT
		 && text->next->lo_text.text_attr
		 && LO_ATTR_HAS_BOX(text->next->lo_text.text_attr)
		 && text->next->lo_text.y == text->y
		 && text->next->lo_text.x + text->next->lo_text.x_offset
			> p.right) {
		/* span the space before the box's next piece on this line */
		p.right = (short)(text->next->lo_text.x
				  + text->next->lo_text.x_offset);
	}
	if (!a->no_background)
		fill_rect(&p, &a->bg);
	else if (need_bg)
		fill_rect(r, &a->bg);
	w[0] = a->box_border[0];
	w[1] = (short)(left ? a->box_border[3] : 0);
	w[2] = a->box_border[2];
	w[3] = (short)(right ? a->box_border[1] : 0);
	o = p;
	o.top = (short)(o.top - w[0]);
	o.left = (short)(o.left - w[1]);
	o.bottom = (short)(o.bottom + w[2]);
	o.right = (short)(o.right + w[3]);
	/* the attributes' sides in w[] order: top, left, bottom, right */
	for (i = 0; i < 4; i++) {
		style[i] = a->box_style[order[i]];
		color[i] = &a->box_color[order[i]];
	}
	draw_side_borders(&o, w, style, color);
}

/* One line of a text decoration, at y */
static void draw_line(const LO_TextAttr *a, int line, short x, short w, short y)
{
	set_color((a->line_set & (1 << line)) ? &a->line_color[line] : &a->fg, 1);
	MoveTo(x, y);
	LineTo((short)(x + w - 1), y);
}

static void draw_text(LO_TextStruct *text, int32 start, int32 end, int need_bg)
{
	FontInfo fi;
	Rect r;
	char *s = (char *)text->text;
	short x, base, run;

	if (!V->port || !text->text_attr || !s)
		return;
	if (start < 0)
		start = 0;
	if (end >= text->text_len)
		end = text->text_len - 1;
	if (end < start)
		return;
	SetPort(V->port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	x = (short)(text->x + text->x_offset + sc_text(s, 0, (short)start, 0));
	base = (short)(text->y + text->y_offset + fi.ascent);
	SetRect(&r, x, (short)(text->y + text->y_offset),
		(short)(x + sc_text(s, (short)start, (short)(end - start + 1), 0)),
		(short)(text->y + text->y_offset + text->height));
	REPORT("TEXT %d %d %d %d size=%d face=%d color=%02x%02x%02x "
	       "bg=%02x%02x%02x%s attr=%lx \"%.*s\"\n",
	       r.left, r.top, r.right - r.left, r.bottom - r.top,
	       V->port->txSize, V->port->txFace,
	       text->text_attr->fg.red, text->text_attr->fg.green,
	       text->text_attr->fg.blue, text->text_attr->bg.red,
	       text->text_attr->bg.green, text->text_attr->bg.blue,
	       need_bg || !text->text_attr->no_background ? "" : "(none)",
	       (unsigned long)text->text_attr->attrmask,
	       (int)(end - start + 1), s + start);
	if (LO_ATTR_HAS_BOX(text->text_attr))
		draw_inline_box(text, &r, start == 0, end == text->text_len - 1,
				need_bg);
	/* !no_background: a CSS background-color on an inline element */
	else if (need_bg || !text->text_attr->no_background)
		fill_rect(&r, &text->text_attr->bg);
	/* Selected text arrives with its colours swapped, so the background
	 * must be painted even where it normally isn't. */
	if ((text->ele_attrmask & LO_ELE_SELECTED) &&
	    start >= text->sel_start && end <= text->sel_end)
		fill_rect(&r, &text->text_attr->bg);
	set_color(&text->text_attr->fg, 1);
	MoveTo(x, base);
	(void)sc_text(s, (short)start, (short)(end - start + 1), 1);
	/* QuickDraw underlines text only in its own colour, and has no
	 * strikeout style: rule through the middle of the lowercase letters,
	 * about a third of the ascent up. */
	run = (short)(r.right - r.left);
	if ((text->text_attr->attrmask & LO_ATTR_UNDERLINE)
	    && other_line_color(text->text_attr, LO_LINE_UNDER))
		draw_line(text->text_attr, LO_LINE_UNDER, x, run, (short)(base + 1));
	if (text->text_attr->attrmask & LO_ATTR_STRIKEOUT)
		draw_line(text->text_attr, LO_LINE_THROUGH, x, run,
			  (short)(base - (fi.ascent + 1) / 3));
	if (text->text_attr->attrmask & LO_ATTR_OVERLINE)
		draw_line(text->text_attr, LO_LINE_OVER, x, run,
			  (short)(base - fi.ascent));
	ForeColor(blackColor);
}

static void qdfe_DisplayText(MWContext *cx, int loc, LO_TextStruct *text,
			     XP_Bool need_bg)
{
	USE_VIEW(cx);
	draw_text(text, 0, text->text_len - 1, need_bg);
}

static void qdfe_DisplaySubtext(MWContext *cx, int loc, LO_TextStruct *text,
				int32 start, int32 end, XP_Bool need_bg)
{
	USE_VIEW(cx);
	draw_text(text, start, end, need_bg);
}

/* The page area: the port rect, narrowed by the clip region so an
 * application can keep scroll bars outside it. */
static void view_rect(Rect *r)
{
	Rect c = (**V->port->clipRgn).rgnBBox;

	if (!SectRect(&V->port->portRect, &c, r))
		*r = V->port->portRect;
}

static void qdfe_LayoutNewDocument(MWContext *cx, URL_Struct *url, int32 *w,
				   int32 *h, int32 *mw, int32 *mh)
{
	Rect r;

	USE_VIEW(cx);
	view_rect(&r);
	*w = r.right - r.left;
	*h = r.bottom - r.top;
	*mw = 8;
	*mh = 8;
	V->doc_w = V->doc_h = 0;
	V->ring.ele = NULL;
	V->tab_from = NULL;
	V->tab_from_anchor = NULL;
	/* Layout doesn't clear the view for a new document. */
	V->bg = default_bg;
	SetPort(V->port);
	fill_rect(&r, &V->bg);
}

/* libi18n has already converted page text to the display charset. */
static char *qdfe_TranslateISOText(MWContext *cx, int charset, char *s)
{
	return s;
}

/* The page background (r is in document coordinates). */
static void paint_page(MWContext *cx, const Rect *r)
{
	if (cx)
		LO_DrawPageBackground(cx, &V->bg, V->doc_h, r->left, r->top,
				      (uint32)(r->right - r->left),
				      (uint32)(r->bottom - r->top));
	else
		fill_rect(r, &V->bg);
}

static void qdfe_EraseBackground(MWContext *cx, int loc, int32 x, int32 y,
				 uint32 w, uint32 h, LO_Color *bg)
{
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return;
	SetPort(V->port);
	SetRect(&r, (short)x, (short)y, (short)(x + w), (short)(y + h));
	REPORT("FILL %ld %ld %lu %lu color=%06lx\n", (long)x, (long)y,
	       (unsigned long)w, (unsigned long)h,
	       bg ? (unsigned long)bg->red << 16 | bg->green << 8 | bg->blue
		  : 0x1000000UL);	/* the page background */
	if (bg)
		fill_rect(&r, bg);
	else
		paint_page(cx, &r);
}

static void qdfe_ClearView(MWContext *cx, int which)
{
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return;
	SetPort(V->port);
	r = V->port->portRect;
	paint_page(cx, &r);
}

static void qdfe_SetBackgroundColor(MWContext *cx, uint8 r, uint8 g, uint8 b)
{
	USE_VIEW(cx);
	if (V->bg.red == r && V->bg.green == g && V->bg.blue == b)
		return;
	V->bg.red = r;
	V->bg.green = g;
	V->bg.blue = b;
	qdfe_invalidate(cx);
}

static void qdfe_SetDocDimension(MWContext *cx, int loc, int32 w, int32 h)
{
	USE_VIEW(cx);
	V->doc_w = w;
	V->doc_h = h;
}

static void draw_border(const Rect *r, const short w[4], int32 style,
			const LO_Color *color);

/* A shaded rule is a 1-pixel sunken box in the page background's shades,
 * as Netscape draws it. */
static void qdfe_DisplayHR(MWContext *cx, int loc, LO_HorizRuleStruct *hr)
{
	static const short one[4] = { 1, 1, 1, 1 };
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return;
	SetPort(V->port);
	SetRect(&r, (short)(hr->x + hr->x_offset),
		(short)(hr->y + hr->y_offset),
		(short)(hr->x + hr->x_offset + hr->width),
		(short)(hr->y + hr->y_offset + hr->height));
	REPORT("HR %d %d %d %d\n", r.left, r.top, r.right - r.left,
	       r.bottom - r.top);
	if (hr->ele_attrmask & LO_ELE_SHADED)
		draw_border(&r, one, BORDER_INSET, &V->bg);
	else
		PaintRect(&r);
}

static void qdfe_DisplayBullet(MWContext *cx, int loc, LO_BulletStruct *b)
{
	Rect r;

	USE_VIEW(cx);
	if (!V->port || b->bullet_type == BULLET_NONE)
		return;
	SetPort(V->port);
	SetRect(&r, (short)(b->x + b->x_offset), (short)(b->y + b->y_offset),
		(short)(b->x + b->x_offset + b->width),
		(short)(b->y + b->y_offset + b->height));
	REPORT("BULLET %d %d %d %d type=%d\n", r.left, r.top,
	       r.right - r.left, r.bottom - r.top, (int)b->bullet_type);
	if (b->text_attr)
		set_color(&b->text_attr->fg, 1);
	if (b->bullet_type == BULLET_SQUARE)
		PaintRect(&r);
	else if (b->bullet_type == BULLET_ROUND)
		FrameOval(&r);
	else
		PaintOval(&r);
	ForeColor(blackColor);
}

static void draw_border(const Rect *r, const short w[4], int32 style,
			const LO_Color *color);

/* LO_BEVEL (the frame layout draws round a failed image's icon and ALT
 * text) is drawn raised, as in Netscape's Mac front end. */
static void qdfe_DisplayBorder(MWContext *cx, int loc, int x, int y, int w,
			       int h, int bw, LO_Color *color,
			       LO_LineStyle style)
{
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return;
	SetPort(V->port);
	SetRect(&r, (short)x, (short)y, (short)(x + w), (short)(y + h));
	if (style == LO_BEVEL) {
		short widths[4];

		widths[0] = widths[1] = widths[2] = widths[3] = (short)bw;
		draw_border(&r, widths, BORDER_OUTSET, color);
		return;
	}
	set_color(color, 1);
	PenSize((short)bw, (short)bw);
	FrameRect(&r);
	PenNormal();
	ForeColor(blackColor);
}

/* Bevel shades of a border colour: half way to white for the lit side, half
 * way to black for the shadow. A near-white colour has no lighter shade, so
 * it is darkened by a quarter instead, keeping the lit side visible. */
static void shade(const LO_Color *c, int light, RGBColor *out)
{
	unsigned short r = (unsigned short)(c->red * 257);
	unsigned short g = (unsigned short)(c->green * 257);
	unsigned short b = (unsigned short)(c->blue * 257);

	if (!light) {
		r /= 2;
		g /= 2;
		b /= 2;
	} else if (c->red >= 0xF0 && c->green >= 0xF0 && c->blue >= 0xF0) {
		r -= r / 4;
		g -= g / 4;
		b -= b / 4;
	} else {
		r += (unsigned short)((0xFFFF - r) / 2);
		g += (unsigned short)((0xFFFF - g) / 2);
		b += (unsigned short)((0xFFFF - b) / 2);
	}
	out->red = r;
	out->green = g;
	out->blue = b;
}

/* One band of a border: lines i = 0..n-1 inward from the edge of r, starting
 * at inset `from`. The ends of each line step inward with the neighbouring
 * sides' widths so the corners meet on a diagonal. */
/* The sides border_band draws, as bits of w[] (1 top, 2 left, 4 bottom,
 * 8 right), so each side of a box can have its own style and colour. */
static short band_sides = 0xF;

static void border_band(const Rect *r, short from, short n, const short w[4],
			const RGBColor *tl, const RGBColor *br)
{
	short i, d, t, l, b, rt;

	for (i = from; i < from + n; i++) {
		RGBForeColor(tl);
		if (i < w[0] && (band_sides & 1)) { /* top */
			l = (short)(r->left + i * w[1] / w[0]);
			rt = (short)(r->right - 1 - i * w[3] / w[0]);
			MoveTo(l, (short)(r->top + i));
			LineTo(rt, (short)(r->top + i));
		}
		if (i < w[1] && (band_sides & 2)) { /* left */
			t = (short)(r->top + i * w[0] / w[1]);
			b = (short)(r->bottom - 1 - i * w[2] / w[1]);
			MoveTo((short)(r->left + i), t);
			LineTo((short)(r->left + i), b);
		}
		RGBForeColor(br);
		if (i < w[2] && (band_sides & 4)) { /* bottom */
			/* the corner pixel is the left side's, if it has one */
			d = (short)(i * w[1] / w[2]);
			l = (short)(r->left + d + (w[1] ? 1 : 0));
			rt = (short)(r->right - 1 - i * w[3] / w[2]);
			MoveTo(l, (short)(r->bottom - 1 - i));
			LineTo(rt, (short)(r->bottom - 1 - i));
		}
		if (i < w[3] && (band_sides & 8)) { /* right */
			t = (short)(r->top + i * w[0] / w[3] + (w[0] ? 1 : 0));
			b = (short)(r->bottom - 1 - i * w[2] / w[3]);
			MoveTo((short)(r->right - 1 - i), t);
			LineTo((short)(r->right - 1 - i), b);
		}
	}
}

/* One side of a dotted or dashed border, `across` if it runs left to
 * right: the first and last segments at its ends, the gaps evened out.
 * Dots wider than 2 pixels are round. */
static void dash_side(short left, short top, short length, short thick,
		      int across, int dotted)
{
	short seg = (short)(dotted ? thick : thick * 3);
	short gap = (short)(dotted ? thick : thick * 2);
	long n, i, at;
	Rect d;

	if (length <= 0 || thick <= 0)
		return;
	if (seg > length)
		seg = length;
	n = (length + gap) / (seg + gap);
	if (n < 1)
		n = 1;
	for (i = 0; i < n; i++) {
		at = n > 1 ? i * (long)(length - seg) / (n - 1) : 0;
		if (across)
			SetRect(&d, (short)(left + at), top,
				(short)(left + at + seg), (short)(top + thick));
		else
			SetRect(&d, left, (short)(top + at),
				(short)(left + thick), (short)(top + at + seg));
		if (dotted && thick > 2)
			PaintOval(&d);
		else
			PaintRect(&d);
	}
}

/* A dotted or dashed border: the top and bottom run the full width,
 * the left and right fill between them. */
static void dash_border(const Rect *r, const short w[4], int dotted,
			const RGBColor *c)
{
	short inner = (short)(r->bottom - r->top - w[0] - w[2]);

	RGBForeColor(c);
	if (band_sides & 1)
		dash_side(r->left, r->top, (short)(r->right - r->left), w[0],
			  1, dotted);
	if (band_sides & 4)
		dash_side(r->left, (short)(r->bottom - w[2]),
			  (short)(r->right - r->left), w[2], 1, dotted);
	if (band_sides & 2)
		dash_side(r->left, (short)(r->top + w[0]), inner, w[1], 0,
			  dotted);
	if (band_sides & 8)
		dash_side((short)(r->right - w[3]), (short)(r->top + w[0]),
			  inner, w[3], 0, dotted);
}

/* Draw a CSS-style border inside r. w[] holds the top, left, bottom and
 * right widths. */
static void draw_border(const Rect *r, const short w[4], int32 style,
			const LO_Color *color)
{
	RGBColor base, light, dark;
	short max = 0, i, half, third;

	for (i = 0; i < 4; i++)
		if (w[i] > max)
			max = w[i];
	if (max <= 0 || style == BORDER_NONE)
		return;
	base.red = (unsigned short)(color->red * 257);
	base.green = (unsigned short)(color->green * 257);
	base.blue = (unsigned short)(color->blue * 257);
	shade(color, 1, &light);
	shade(color, 0, &dark);
	PenNormal();
	switch (style) {
	case BORDER_DOTTED:
	case BORDER_DASHED:
		dash_border(r, w, style == BORDER_DOTTED, &base);
		break;
	case BORDER_INSET:
		border_band(r, 0, max, w, &dark, &light);
		break;
	case BORDER_OUTSET:
		border_band(r, 0, max, w, &light, &dark);
		break;
	case BORDER_GROOVE:
	case BORDER_RIDGE:
		half = (short)((max + 1) / 2);
		if (style == BORDER_GROOVE) {
			border_band(r, 0, half, w, &dark, &light);
			border_band(r, half, (short)(max - half), w, &light, &dark);
		} else {
			border_band(r, 0, half, w, &light, &dark);
			border_band(r, half, (short)(max - half), w, &dark, &light);
		}
		break;
	case BORDER_DOUBLE:
		if (max >= 3) {
			third = (short)((max + 1) / 3);
			border_band(r, 0, third, w, &base, &base);
			border_band(r, (short)(max - third), third, w, &base,
				    &base);
			break;
		}
		/* too thin for two lines: draw solid */
		border_band(r, 0, max, w, &base, &base);
		break;
	default:
		border_band(r, 0, max, w, &base, &base);
		break;
	}
	ForeColor(blackColor);
}

/* A border whose sides may differ: style[] and color[] in w[] order
 * (top, left, bottom, right). */
static void draw_side_borders(const Rect *r, const short w[4],
			      const int32 style[4], const LO_Color *color[4])
{
	short i;

	for (i = 1; i < 4; i++)
		if (style[i] != style[0] || color[i]->red != color[0]->red ||
		    color[i]->green != color[0]->green ||
		    color[i]->blue != color[0]->blue)
			break;
	if (i == 4) {
		draw_border(r, w, style[0], color[0]);
		return;
	}
	for (i = 0; i < 4; i++) {
		if (!w[i])
			continue;
		band_sides = (short)(1 << i);
		draw_border(r, w, style[i], color[i]);
	}
	band_sides = 0xF;
}

static void qdfe_DisplayTable(MWContext *cx, int loc, LO_TableStruct *t)
{
	static const short order[4] = { 0, 3, 2, 1 };
	Rect r;
	short w[4], i;
	int32 style[4];
	const LO_Color *color[4];

	USE_VIEW(cx);
	if (!V->port)
		return;
	w[0] = (short)t->border_top_width;
	w[1] = (short)t->border_left_width;
	w[2] = (short)t->border_bottom_width;
	w[3] = (short)t->border_right_width;
	SetPort(V->port);
	SetRect(&r, (short)(t->x + t->x_offset), (short)(t->y + t->y_offset),
		(short)(t->x + t->x_offset + t->width),
		(short)(t->y + t->y_offset + t->height));
	/* the table's sides in w[] order: top, left, bottom, right */
	for (i = 0; i < 4; i++) {
		style[i] = t->border_side_style[order[i]];
		color[i] = &t->border_side_color[order[i]];
	}
	REPORT("TABLE %d %d %d %d border=%d,%d,%d,%d\n", r.left, r.top,
	       r.right - r.left, r.bottom - r.top, w[0], w[3], w[2], w[1]);
	draw_side_borders(&r, w, style, color);
}

/* Cells get the inset counterpart of their table's border, in the table's
 * border colour (by default the page background). */
static void qdfe_DisplayCell(MWContext *cx, int loc, LO_CellStruct *c)
{
	lo_TableRec *table = (lo_TableRec *)c->table;
	const LO_Color *color = &V->bg;
	int32 style = BORDER_INSET;
	Rect r;
	short w[4], i;

	USE_VIEW(cx);
	if (!V->port)
		return;
	REPORT("CELL %ld %ld %ld %ld border=%ld css=%d,%d,%d,%d\n",
	       (long)(c->x + c->x_offset), (long)(c->y + c->y_offset),
	       (long)c->width, (long)c->height, (long)c->border_width,
	       (int)c->backdrop.css_border[0], (int)c->backdrop.css_border[1],
	       (int)c->backdrop.css_border[2], (int)c->backdrop.css_border[3]);
	if (c->backdrop.css_border[0] || c->backdrop.css_border[1] ||
	    c->backdrop.css_border[2] || c->backdrop.css_border[3]) {
		static const short order[4] = { 0, 3, 2, 1 };
		int32 styles[4];
		const LO_Color *colors[4];

		for (i = 0; i < 4; i++) {
			w[i] = c->backdrop.css_border[order[i]];
			styles[i] = c->backdrop.css_border_style[order[i]];
			colors[i] = &c->backdrop.css_border_color[order[i]];
		}
		SetPort(V->port);
		SetRect(&r, (short)(c->x + c->x_offset),
			(short)(c->y + c->y_offset),
			(short)(c->x + c->x_offset + c->width),
			(short)(c->y + c->y_offset + c->height));
		draw_side_borders(&r, w, styles, colors);
		return;
	}
	if (c->border_width <= 0)
		return;
	if (table && table->table_ele) {
		color = &table->table_ele->border_color;
		if (table->table_ele->border_style == BORDER_INSET)
			style = BORDER_OUTSET;
		else if (table->table_ele->border_style != BORDER_OUTSET)
			style = table->table_ele->border_style;
	}
	w[0] = w[1] = w[2] = w[3] = (short)c->border_width;
	if (c->border_hidden & LO_CELL_HIDE_TOP)
		w[0] = 0;
	if (c->border_hidden & LO_CELL_HIDE_LEFT)
		w[1] = 0;
	if (c->border_hidden & LO_CELL_HIDE_BOTTOM)
		w[2] = 0;
	if (c->border_hidden & LO_CELL_HIDE_RIGHT)
		w[3] = 0;
	SetPort(V->port);
	SetRect(&r, (short)(c->x + c->x_offset), (short)(c->y + c->y_offset),
		(short)(c->x + c->x_offset + c->width),
		(short)(c->y + c->y_offset + c->height));
	draw_border(&r, w, style, color);
}

/* Form elements are drawn, not real Toolbox controls: there is no event
 * handling yet. Buttons, pop-ups and lists use the system font; text fields
 * and textareas use Monaco 9 so SIZE and COLS count fixed character cells. */
#define FIELD_INSET 4  /* 1-pixel frame + 3-pixel margin */
#define BUTTON_PAD 12
#define TOGGLE_SIZE 12
#define POPUP_ARROW 11
#define FILE_GAP 6

static const char browse_label[] = "Browse\311"; /* MacRoman ellipsis */

typedef struct {
	short w, h, base;
} ctl_box;

static void use_font(int field)
{
	TextFont(field ? kFontIDMonaco : systemFont);
	TextFace(0);
	TextSize(field ? 9 : 12);
}

static void ink(int disabled)
{
	static const RGBColor grey = { 0x8080, 0x8080, 0x8080 };

	if (disabled)
		RGBForeColor(&grey);
	else
		ForeColor(blackColor);
}

static void fill_white(const Rect *r)
{
	ForeColor(whiteColor);
	PaintRect(r);
	ForeColor(blackColor);
}

static char *lock_str(PA_Block b)
{
	char *s = NULL;

	if (b)
		PA_LOCK(s, char *, b);
	return s;
}

static void unlock_str(PA_Block b)
{
	if (b) {
		PA_UNLOCK(b);
	}
}

static short str_width(PA_Block b)
{
	char *s = lock_str(b);
	short w = s ? TextWidth(s, 0, (short)strlen(s)) : 0;

	unlock_str(b);
	return w;
}

static PA_Block dup_block(PA_Block b)
{
	char *s = lock_str(b), *d;
	PA_Block n = NULL;

	if (s) {
		n = PA_ALLOC(strlen(s) + 1);
		if (n) {
			PA_LOCK(d, char *, n);
			strcpy(d, s);
			PA_UNLOCK(n);
		}
	}
	unlock_str(b);
	return n;
}

/* Intersect the clip with r; returns the old clip for pop_clip. */
static RgnHandle push_clip(const Rect *r)
{
	RgnHandle old = NewRgn(), rgn = NewRgn();

	if (!old || !rgn) {
		if (old)
			DisposeRgn(old);
		if (rgn)
			DisposeRgn(rgn);
		return NULL;
	}
	GetClip(old);
	RectRgn(rgn, r);
	SectRgn(rgn, old, rgn);
	SetClip(rgn);
	DisposeRgn(rgn);
	return old;
}

static void pop_clip(RgnHandle old)
{
	if (old) {
		SetClip(old);
		DisposeRgn(old);
	}
}

static ctl_box field_box(short cols, short rows)
{
	FontInfo fi;
	ctl_box b;
	short line;

	use_font(1);
	GetFontInfo(&fi);
	line = (short)(fi.ascent + fi.descent + fi.leading);
	b.w = (short)(cols * CharWidth('0') + 2 * FIELD_INSET);
	b.h = (short)(rows * line - fi.leading + 2 * FIELD_INSET);
	b.base = (short)(FIELD_INSET + (rows - 1) * line + fi.ascent);
	return b;
}

static ctl_box button_box(short text_w)
{
	FontInfo fi;
	ctl_box b;

	use_font(0);
	GetFontInfo(&fi);
	b.w = (short)(text_w + 2 * BUTTON_PAD);
	b.h = (short)(fi.ascent + fi.descent + 5);
	b.base = (short)((b.h - fi.ascent - fi.descent) / 2 + fi.ascent);
	return b;
}

/* OPTGROUP: options in a group are indented under its label, which is
 * bold and takes a row (list) or a disabled item (pop-up) of its own
 * before the group's first option. */
static short group_indent(void)
{
	return (short)(2 * CharWidth(' '));
}

static int32 opt_rows(lo_FormElementOptionData *opt, int32 cnt)
{
	int32 k, n = cnt;

	for (k = 0; k < cnt; k++)
		if (opt[k].group_label)
			n++;
	return n;
}

/* The option at a row, setting *label if the row is its group's label. */
static int32 row_option(lo_FormElementOptionData *opt, int32 cnt, int32 row,
			int *label)
{
	int32 k, r = 0;

	*label = 0;
	for (k = 0; k < cnt; k++) {
		if (opt[k].group_label) {
			if (r++ == row) {
				*label = 1;
				return k;
			}
		}
		if (r++ == row) {
			*label = 0;
			return k;
		}
	}
	return -1;
}

static short options_width(lo_FormElementSelectData *sel)
{
	lo_FormElementOptionData *opt;
	short w = 0, ow;
	int32 i;

	if (!sel->options_valid || !sel->options)
		return 0;
	PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
	for (i = 0; i < sel->option_cnt; i++) {
		ow = str_width(opt[i].text_value);
		if (opt[i].in_group)
			ow = (short)(ow + group_indent());
		if (ow > w)
			w = ow;
		if (opt[i].group_label) {
			TextFace(bold);
			ow = str_width(opt[i].group_label);
			TextFace(0);
			if (ow > w)
				w = ow;
		}
	}
	PA_UNLOCK(sel->options);
	return w;
}

/* Pop-up: frame with a 1-pixel drop shadow and a down arrow at the right. */
static ctl_box popup_box(lo_FormElementSelectData *sel)
{
	FontInfo fi;
	ctl_box b;
	short tw;

	use_font(0);
	tw = options_width(sel);
	GetFontInfo(&fi);
	b.w = (short)(1 + 6 + tw + 6 + POPUP_ARROW + 6 + 1 + 1);
	b.h = (short)(fi.ascent + fi.descent + 4 + 1);
	b.base = (short)(2 + fi.ascent);
	return b;
}

/* Lists with more options than rows get a vertical scroll bar at the right;
 * its frame shares the list frame's right, top and bottom lines. The top
 * visible row is kept in the select's FE_Data, which layout never uses. */
#define SCROLL_W 16

static short list_rows(lo_FormElementSelectData *sel)
{
	return (short)(sel->size > 0 ? sel->size : 1);
}

static int32 list_max_top(lo_FormElementSelectData *sel)
{
	lo_FormElementOptionData *opt;
	int32 n;

	if (!sel->options_valid || !sel->options)
		return 0;
	PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
	n = opt_rows(opt, sel->option_cnt);
	PA_UNLOCK(sel->options);
	return n <= list_rows(sel) ? 0 : n - list_rows(sel);
}

static int32 list_top(lo_FormElementSelectData *sel)
{
	int32 top = (int32)(long)sel->FE_Data, max = list_max_top(sel);

	return top < 0 ? 0 : top > max ? max : top;
}

static ctl_box list_box(lo_FormElementSelectData *sel)
{
	FontInfo fi;
	ctl_box b;
	short line, rows = list_rows(sel);

	use_font(0);
	b.w = (short)(options_width(sel) + 2 * FIELD_INSET);
	if (list_max_top(sel) > 0)
		b.w += SCROLL_W - 1;
	GetFontInfo(&fi);
	line = (short)(fi.ascent + fi.descent + fi.leading);
	b.h = (short)(rows * line + 4);
	b.base = (short)(2 + (rows - 1) * line + fi.ascent);
	return b;
}

/* FILE is a text field and a button sharing a baseline. */
static ctl_box file_box(short cols, ctl_box *field, ctl_box *button)
{
	ctl_box b;
	short below_f, below_b;

	*field = field_box(cols, 1);
	use_font(0);
	*button = button_box(TextWidth(browse_label, 0,
				       (short)(sizeof browse_label - 1)));
	b.w = (short)(field->w + FILE_GAP + button->w);
	b.base = field->base > button->base ? field->base : button->base;
	below_f = (short)(field->h - field->base);
	below_b = (short)(button->h - button->base);
	b.h = (short)(b.base + (below_f > below_b ? below_f : below_b));
	return b;
}

static ctl_box form_box(LO_FormElementData *d)
{
	ctl_box b = { 0, 0, 0 }, f, bt;

	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
		b = field_box((short)d->ele_text.size, 1);
		break;
	case FORM_TYPE_FILE:
		b = file_box((short)d->ele_text.size, &f, &bt);
		break;
	case FORM_TYPE_TEXTAREA:
		b = field_box((short)d->ele_textarea.cols,
			      (short)d->ele_textarea.rows);
		break;
	case FORM_TYPE_SUBMIT:
	case FORM_TYPE_RESET:
	case FORM_TYPE_BUTTON:
		use_font(0);
		b = button_box(str_width(d->ele_minimal.value));
		break;
	case FORM_TYPE_RADIO:
	case FORM_TYPE_CHECKBOX:
		b.w = b.h = TOGGLE_SIZE;
		b.base = TOGGLE_SIZE - 1;
		break;
	case FORM_TYPE_SELECT_ONE:
		b = popup_box(&d->ele_select);
		break;
	case FORM_TYPE_SELECT_MULT:
		b = list_box(&d->ele_select);
		break;
	default: /* hidden, object, ...: nothing to show */
		break;
	}
	return b;
}

/* The front end owns text values and option selection: start them from
 * the defaults layout parsed. Called again on relayout, so only fill in
 * what is unset. */
static void init_value(LO_FormElementData *d)
{
	lo_FormElementOptionData *opt;
	int32 i, any = 0;

	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
	case FORM_TYPE_FILE:
		if (!d->ele_text.current_text)
			d->ele_text.current_text =
				dup_block(d->ele_text.default_text);
		break;
	case FORM_TYPE_TEXTAREA:
		if (!d->ele_textarea.current_text)
			d->ele_textarea.current_text =
				dup_block(d->ele_textarea.default_text);
		break;
	case FORM_TYPE_SELECT_ONE:
	case FORM_TYPE_SELECT_MULT:
		if (!d->ele_select.options_valid || !d->ele_select.options)
			break;
		PA_LOCK(opt, lo_FormElementOptionData *, d->ele_select.options);
		for (i = 0; i < d->ele_select.option_cnt; i++)
			any |= opt[i].selected;
		if (!any)
			for (i = 0; i < d->ele_select.option_cnt; i++)
				opt[i].selected = opt[i].def_selected;
		PA_UNLOCK(d->ele_select.options);
		break;
	default:
		break;
	}
}

static void qdfe_GetFormElementInfo(MWContext *cx, LO_FormElementStruct *fe)
{
	ctl_box b;

	USE_VIEW(cx);
	if (!V->port || !fe->element_data)
		return;
	SetPort(V->port);
	init_value(fe->element_data);
	b = form_box(fe->element_data);
	fe->width = b.w;
	fe->height = b.h;
	fe->baseline = b.base;
}

/* How draw_field shows its text, on the baseline base pixels below the
 * top of r (-1: just inside the frame). A file field holds the chosen file's
 * path and shows only its name. */
enum { FIELD_PLAIN, FIELD_PASSWORD, FIELD_FILE };

/* Grey for an empty field's placeholder; dark enough to stay black on a
 * black-and-white screen. */
static void hint_ink(void)
{
	static const RGBColor grey = { 0x7070, 0x7070, 0x7070 };

	RGBForeColor(&grey);
}

/* hint is drawn if the field is empty; NULL for none. */
static void draw_field(const Rect *r, short base, PA_Block text,
		       PA_Block hint, int mode, int disabled)
{
	FontInfo fi;
	RgnHandle clip;
	Rect in = *r;
	char *s;
	short i, n;
	int hinting = 0;

	fill_white(r);
	FrameRect(r);
	InsetRect(&in, FIELD_INSET, FIELD_INSET);
	use_font(1);
	GetFontInfo(&fi);
	s = lock_str(text);
	if (hint && (!s || !*s)) {
		unlock_str(text);
		text = hint;
		s = lock_str(text);
		hinting = 1;
		mode = FIELD_PLAIN;
	}
	if (s && mode == FIELD_FILE && strrchr(s, '/'))
		s = strrchr(s, '/') + 1;
	if (s && *s) {
		clip = push_clip(&in);
		if (hinting)
			hint_ink();
		else
			ink(disabled);
		MoveTo(in.left, (short)(base < 0 ? in.top + fi.ascent :
					r->top + base));
		n = (short)strlen(s);
		if (mode == FIELD_PASSWORD)
			for (i = 0; i < n; i++)
				DrawChar('\245'); /* MacRoman bullet */
		else
			DrawText(s, 0, n);
		ForeColor(blackColor);
		pop_clip(clip);
	}
	unlock_str(text);
}

/* Soft and hard wrap break long lines at COLS characters, at the last
 * space when there is one. */
static void draw_textarea(const Rect *r, lo_FormElementTextareaData *ta,
			  PA_Block hint)
{
	FontInfo fi;
	RgnHandle clip;
	Rect in = *r;
	PA_Block text = ta->current_text;
	char *s, *p, *end;
	short y, line, len, cut, cols = (short)ta->cols;
	int hinting = 0;

	fill_white(r);
	FrameRect(r);
	InsetRect(&in, FIELD_INSET, FIELD_INSET);
	use_font(1);
	GetFontInfo(&fi);
	line = (short)(fi.ascent + fi.descent + fi.leading);
	s = lock_str(text);
	if (hint && (!s || !*s)) {
		unlock_str(text);
		text = hint;
		s = lock_str(text);
		hinting = 1;
	}
	if (s) {
		clip = push_clip(&in);
		if (hinting)
			hint_ink();
		else
			ink(ta->disabled);
		y = (short)(in.top + fi.ascent);
		p = s;
		while (*p && y - fi.ascent < in.bottom) {
			end = p;
			while (*end && *end != '\n' && *end != '\r')
				end++;
			len = (short)(end - p);
			cut = len;
			if (ta->auto_wrap != TEXTAREA_WRAP_OFF && cols > 0 &&
			    len > cols) {
				for (cut = cols; cut > 0 && p[cut] != ' '; cut--)
					;
				if (cut == 0)
					cut = cols;
			}
			MoveTo(in.left, y);
			DrawText(p, 0, cut);
			y = (short)(y + line);
			p += cut;
			if (cut < len) {
				if (*p == ' ')
					p++;
			} else if (*p == '\r' && p[1] == '\n') {
				p += 2;
			} else if (*p) {
				p++;
			}
		}
		ForeColor(blackColor);
		pop_clip(clip);
	}
	unlock_str(text);
}

static void draw_button(const Rect *r, const char *s, short base,
			int disabled)
{
	short oval = (short)(r->bottom - r->top < 16 ? r->bottom - r->top : 16);
	short n;

	ForeColor(whiteColor);
	PaintRoundRect(r, oval, oval);
	ForeColor(blackColor);
	FrameRoundRect(r, oval, oval);
	use_font(0);
	if (s) {
		n = (short)strlen(s);
		ink(disabled);
		MoveTo((short)((r->left + r->right - TextWidth(s, 0, n)) / 2),
		       (short)(r->top + base));
		DrawText(s, 0, n);
		ForeColor(blackColor);
	}
}

static void draw_toggle(const Rect *r, lo_FormElementToggleData *t)
{
	Rect dot = *r;

	ink(t->disabled);
	if (t->type == FORM_TYPE_RADIO) {
		ForeColor(whiteColor);
		PaintOval(r);
		ink(t->disabled);
		FrameOval(r);
		if (t->toggled) {
			InsetRect(&dot, 3, 3);
			PaintOval(&dot);
		}
	} else {
		fill_white(r);
		ink(t->disabled);
		FrameRect(r);
		if (t->toggled) {
			MoveTo(r->left, r->top);
			LineTo((short)(r->right - 1), (short)(r->bottom - 1));
			MoveTo((short)(r->right - 1), r->top);
			LineTo(r->left, (short)(r->bottom - 1));
		}
	}
	ForeColor(blackColor);
}

static void draw_popup(const Rect *r, lo_FormElementSelectData *sel,
		       short base)
{
	lo_FormElementOptionData *opt;
	Rect f = *r;
	RgnHandle clip;
	char *s;
	short ax, ay, i;
	int32 k, pick = 0;

	f.right--;
	f.bottom--;
	fill_white(&f);
	FrameRect(&f);
	MoveTo((short)(f.left + 3), f.bottom);
	LineTo(f.right, f.bottom);
	LineTo(f.right, (short)(f.top + 3));
	ax = (short)(f.right - 1 - 6 - POPUP_ARROW);
	ay = (short)(f.top + (f.bottom - f.top - 6) / 2);
	ink(sel->disabled);
	for (i = 0; i < 6; i++) {
		MoveTo((short)(ax + i), (short)(ay + i));
		LineTo((short)(ax + POPUP_ARROW - 1 - i), (short)(ay + i));
	}
	if (sel->options_valid && sel->options && sel->option_cnt > 0) {
		PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
		for (k = 0; k < sel->option_cnt; k++)
			if (opt[k].selected) {
				pick = k;
				break;
			}
		use_font(0);
		f.right = (short)(ax - 6);
		clip = push_clip(&f);
		s = lock_str(opt[pick].text_value);
		if (s) {
			MoveTo((short)(f.left + 1 + 6), (short)(r->top + base));
			DrawText(s, 0, (short)strlen(s));
		}
		unlock_str(opt[pick].text_value);
		pop_clip(clip);
		PA_UNLOCK(sel->options);
	}
	ForeColor(blackColor);
}

/* Scroll bar parts (System 7, black and white). */
enum { BAR_NONE, BAR_UP, BAR_DOWN, BAR_PAGE_UP, BAR_PAGE_DOWN, BAR_THUMB };

typedef struct {
	Rect bar, up, down, track, thumb;
	short travel; /* thumb positions - 1; negative: no room for a thumb */
} bar_geom;

static short list_hot; /* arrow drawn pressed while tracking */

static void bar_layout(const Rect *r, lo_FormElementSelectData *sel,
		       bar_geom *g)
{
	short h, arrow;
	int32 max = list_max_top(sel);

	g->bar = *r;
	g->bar.left = (short)(r->right - SCROLL_W);
	h = (short)(r->bottom - r->top);
	arrow = (short)(h >= 2 * SCROLL_W - 1 ? SCROLL_W : (h + 1) / 2);
	g->up = g->bar;
	g->up.bottom = (short)(r->top + arrow);
	g->down = g->bar;
	g->down.top = (short)(r->bottom - arrow);
	g->track = g->bar;
	g->track.top = (short)(g->up.bottom - 1);
	g->track.bottom = (short)(g->down.top + 1);
	g->travel = (short)(g->track.bottom - g->track.top - SCROLL_W);
	g->thumb = g->track;
	if (g->travel >= 0 && max > 0) {
		g->thumb.top = (short)(g->track.top +
			(g->travel * list_top(sel) + max / 2) / max);
		g->thumb.bottom = (short)(g->thumb.top + SCROLL_W);
	} else {
		g->travel = -1;
		g->thumb.bottom = g->thumb.top;
	}
}

static int bar_hit(const bar_geom *g, Point pt)
{
	if (PtInRect(pt, &g->up))
		return BAR_UP;
	if (PtInRect(pt, &g->down))
		return BAR_DOWN;
	if (g->travel < 0 || !PtInRect(pt, &g->track))
		return BAR_NONE;
	if (PtInRect(pt, &g->thumb))
		return BAR_THUMB;
	return pt.v < g->thumb.top ? BAR_PAGE_UP : BAR_PAGE_DOWN;
}

/* Outlined arrow, filled while pressed; drawn centred in its box. */
static void draw_arrow(const Rect *box, int up, int pressed)
{
	static const short px[] = { 8, 13, 10, 10, 6, 6, 3, 8 };
	static const short py[] = { 4, 9, 9, 12, 12, 9, 9, 4 };
	PolyHandle poly;
	RgnHandle clip;
	Rect in = *box;
	short x0 = box->left, y0, i;

	y0 = (short)(box->top + (box->bottom - box->top - SCROLL_W) / 2);
	InsetRect(&in, 1, 1);
	clip = push_clip(&in);
	poly = OpenPoly();
	for (i = 0; i < 8; i++) {
		short y = (short)(up ? py[i] : SCROLL_W - 1 - py[i]);

		if (i == 0)
			MoveTo((short)(x0 + px[i]), (short)(y0 + y));
		else
			LineTo((short)(x0 + px[i]), (short)(y0 + y));
	}
	ClosePoly();
	if (poly) {
		if (pressed)
			PaintPoly(poly);
		FramePoly(poly);
		KillPoly(poly);
	}
	pop_clip(clip);
}

static void draw_bar(const Rect *r, lo_FormElementSelectData *sel)
{
	bar_geom g;
	Rect in;

	bar_layout(r, sel, &g);
	fill_white(&g.bar);
	FrameRect(&g.bar);
	if (sel->disabled)
		return; /* inactive: an empty frame */
	FrameRect(&g.up);
	FrameRect(&g.down);
	draw_arrow(&g.up, 1, list_hot == BAR_UP);
	draw_arrow(&g.down, 0, list_hot == BAR_DOWN);
	if (g.travel < 0)
		return;
	in = g.track;
	InsetRect(&in, 1, 1);
	FillRect(&in, &qd.gray);
	fill_white(&g.thumb);
	FrameRect(&g.thumb);
}

/* Shows SIZE options from the scrolled-to row; selected rows are drawn
 * inverted. */
static void draw_list(const Rect *r, lo_FormElementSelectData *sel)
{
	lo_FormElementOptionData *opt;
	FontInfo fi;
	RgnHandle clip;
	Rect in = *r, row;
	char *s;
	short line, x;
	int32 k, top, n, rw;
	int label;

	fill_white(r);
	FrameRect(r);
	if (list_max_top(sel) > 0) {
		in.right = (short)(r->right - SCROLL_W + 1);
		draw_bar(r, sel);
	}
	InsetRect(&in, 1, 2);
	if (!sel->options_valid || !sel->options)
		return;
	use_font(0);
	GetFontInfo(&fi);
	line = (short)(fi.ascent + fi.descent + fi.leading);
	top = list_top(sel);
	clip = push_clip(&in);
	PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
	n = opt_rows(opt, sel->option_cnt);
	for (rw = top; rw < n; rw++) {
		row = in;
		row.top = (short)(in.top + (rw - top) * line);
		row.bottom = (short)(row.top + line);
		if (row.top >= in.bottom)
			break;
		k = row_option(opt, sel->option_cnt, rw, &label);
		if (k < 0)
			break;
		x = (short)(r->left + FIELD_INSET);
		if (label) {
			ink(sel->disabled);
			TextFace(bold);
			s = lock_str(opt[k].group_label);
			if (s) {
				MoveTo(x, (short)(row.top + fi.ascent));
				DrawText(s, 0, (short)strlen(s));
			}
			unlock_str(opt[k].group_label);
			TextFace(0);
			continue;
		}
		if (opt[k].in_group)
			x = (short)(x + group_indent());
		if (opt[k].selected) {
			ink(sel->disabled);
			PaintRect(&row);
			ForeColor(whiteColor);
		} else {
			ink(sel->disabled || opt[k].disabled);
		}
		s = lock_str(opt[k].text_value);
		if (s) {
			MoveTo(x, (short)(row.top + fi.ascent));
			DrawText(s, 0, (short)strlen(s));
		}
		unlock_str(opt[k].text_value);
	}
	PA_UNLOCK(sel->options);
	pop_clip(clip);
	ForeColor(blackColor);
}

/* The text field with keyboard focus (in the view). It edits through a
 * TextEdit record. focus_gen is shared by all views, so a field's number is
 * unique to it. */
static long focus_gen; /* bumped each time a field takes the focus */

static void draw_focus(const Rect *r);

/* Element box in document coordinates; false if it has nothing to show. */
static int form_rect(LO_FormElementStruct *fe, ctl_box *b, Rect *r)
{
	short x, y, w, h;
	int32 type;

	*b = form_box(fe->element_data);
	if (b->w <= 0 || b->h <= 0)
		return 0;
	/* Layout may have put a CSS size over b (lo_form_apply_css_size); a
	 * single-line control's text then stays centred, as layout's
	 * baseline does. */
	w = fe->width > 0 ? (short)fe->width : b->w;
	h = fe->height > 0 ? (short)fe->height : b->h;
	type = fe->element_data->type;
	if (h != b->h && type != FORM_TYPE_TEXTAREA &&
	    type != FORM_TYPE_SELECT_MULT && type != FORM_TYPE_FILE &&
	    type != FORM_TYPE_RADIO && type != FORM_TYPE_CHECKBOX)
		b->base = (short)(b->base + (h - b->h) / 2);
	b->w = w;
	b->h = h;
	x = (short)(fe->x + fe->x_offset + fe->border_horiz_space);
	y = (short)(fe->y + fe->y_offset + fe->border_vert_space);
	SetRect(r, x, y, (short)(x + w), (short)(y + h));
	return 1;
}

/* A file input's field and Browse button, from its box r. */
static void file_rects(LO_FormElementData *d, const Rect *r, Rect *field,
		       Rect *button, ctl_box *bt)
{
	ctl_box b, f;

	b = file_box((short)d->ele_text.size, &f, bt);
	SetRect(field, r->left, (short)(r->top + b.base - f.base),
		(short)(r->left + f.w), (short)(r->top + b.base - f.base + f.h));
	SetRect(button, (short)(field->right + FILE_GAP),
		(short)(r->top + b.base - bt->base),
		(short)(field->right + FILE_GAP + bt->w),
		(short)(r->top + b.base - bt->base + bt->h));
}

static void qdfe_DisplayFormElement(MWContext *cx, int loc,
				    LO_FormElementStruct *fe)
{
	LO_FormElementData *d = fe->element_data;
	ctl_box b, bt;
	Rect r, fr, br;

	USE_VIEW(cx);
	if (!V->port || !d || (fe->ele_attrmask & LO_ELE_HIDDEN))
		return;
	SetPort(V->port);
	PenNormal();
	if (!form_rect(fe, &b, &r))
		return;
	REPORT("FORM %d %d %d %d type=%d\n", r.left, r.top, r.right - r.left,
	       r.bottom - r.top, (int)d->type);
	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
		draw_field(&r, b.base, d->ele_text.current_text,
			   d == V->focus_data ? NULL : d->ele_text.placeholder,
			   d->type == FORM_TYPE_PASSWORD ? FIELD_PASSWORD :
			   FIELD_PLAIN, d->ele_text.disabled);
		break;
	case FORM_TYPE_FILE:
		file_rects(d, &r, &fr, &br, &bt);
		draw_field(&fr, -1, d->ele_text.current_text, NULL, FIELD_FILE,
			   d->ele_text.disabled);
		draw_button(&br, browse_label, bt.base, d->ele_text.disabled);
		break;
	case FORM_TYPE_TEXTAREA:
		draw_textarea(&r, &d->ele_textarea, d == V->focus_data ? NULL :
			      d->ele_textarea.placeholder);
		break;
	case FORM_TYPE_SUBMIT:
	case FORM_TYPE_RESET:
	case FORM_TYPE_BUTTON:
		draw_button(&r, lock_str(d->ele_minimal.value), b.base,
			    d->ele_minimal.disabled);
		unlock_str(d->ele_minimal.value);
		break;
	case FORM_TYPE_RADIO:
	case FORM_TYPE_CHECKBOX:
		draw_toggle(&r, &d->ele_toggle);
		break;
	case FORM_TYPE_SELECT_ONE:
		draw_popup(&r, &d->ele_select, b.base);
		break;
	case FORM_TYPE_SELECT_MULT:
		draw_list(&r, &d->ele_select);
		break;
	default:
		break;
	}
	if (d == V->focus_data) {
		V->focus_fe = fe;
		draw_focus(&r);
	}
}

/* Copies a focused field's TextEdit text into current_text; hiding has no
 * widget to remove. */
static void te_store(void);
static void te_load(void);

static void qdfe_GetFormElementValue(MWContext *cx, LO_FormElementStruct *fe,
				     XP_Bool hide)
{
	USE_VIEW(cx);
	if (!fe->element_data)
		return;
	if (fe->element_data == V->focus_data)
		te_store();
	init_value(fe->element_data);
}

static void qdfe_ResetFormElement(MWContext *cx, LO_FormElementStruct *fe)
{
	LO_FormElementData *d = fe->element_data;
	lo_FormElementOptionData *opt;
	int32 i;

	USE_VIEW(cx);
	if (!d)
		return;
	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
	case FORM_TYPE_FILE:
		if (d->ele_text.current_text)
			PA_FREE(d->ele_text.current_text);
		d->ele_text.current_text = NULL;
		break;
	case FORM_TYPE_TEXTAREA:
		if (d->ele_textarea.current_text)
			PA_FREE(d->ele_textarea.current_text);
		d->ele_textarea.current_text = NULL;
		break;
	case FORM_TYPE_RADIO:
	case FORM_TYPE_CHECKBOX:
		d->ele_toggle.toggled = d->ele_toggle.default_toggle;
		break;
	case FORM_TYPE_SELECT_ONE:
	case FORM_TYPE_SELECT_MULT:
		if (!d->ele_select.options_valid || !d->ele_select.options)
			break;
		PA_LOCK(opt, lo_FormElementOptionData *, d->ele_select.options);
		for (i = 0; i < d->ele_select.option_cnt; i++)
			opt[i].selected = opt[i].def_selected;
		PA_UNLOCK(d->ele_select.options);
		break;
	default:
		return;
	}
	init_value(d);
	if (d == V->focus_data)
		te_load();
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

static void qdfe_SetFormElementToggle(MWContext *cx, LO_FormElementStruct *fe,
				      XP_Bool toggle)
{
	USE_VIEW(cx);
	if (!fe->element_data)
		return;
	fe->element_data->ele_toggle.toggled = toggle;
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

/* --- Interaction --- */

#define POPUP_MENU_ID 230

static int focus_multiline(void)
{
	return V->focus_data && V->focus_data->type == FORM_TYPE_TEXTAREA;
}

static int focus_secret(void)
{
	return V->focus_data && V->focus_data->type == FORM_TYPE_PASSWORD;
}

static PA_Block *focus_text(void)
{
	if (!V->focus_data)
		return NULL;
	if (V->focus_data->type == FORM_TYPE_TEXTAREA)
		return &V->focus_data->ele_textarea.current_text;
	return &V->focus_data->ele_text.current_text;
}

void qdfe_te_home(TEHandle te, int one_line)
{
	(**te).destRect = (**te).viewRect;
	if (one_line)
		(**te).destRect.right = (short)((**te).destRect.left + 20000);
}

/* TextEdit breaks lines with CR; layout's Mac LINEBREAK is LF. */
static void te_load(void)
{
	PA_Block *text = focus_text();
	char *s, *buf;
	long i, n;

	if (!V->focus_te || !text)
		return;
	qdfe_te_home(V->focus_te, !focus_multiline());
	s = lock_str(*text);
	n = s ? (long)strlen(s) : 0;
	buf = n ? (char *)NewPtr(n) : NULL;
	if (buf) {
		for (i = 0; i < n; i++)
			buf[i] = focus_secret() ? '\245' :
				 s[i] == '\n' ? '\r' : s[i];
		TESetText(buf, n, V->focus_te);
		DisposePtr(buf);
	} else {
		TESetText("", 0, V->focus_te);
	}
	unlock_str(*text);
	TESetSelect(n, n, V->focus_te);
}

static void te_store(void)
{
	PA_Block *text = focus_text(), n;
	char *d, *src;
	long i, len;

	if (!V->focus_te || !text || focus_secret())
		return;
	len = (**V->focus_te).teLength;
	n = PA_ALLOC(len + 1);
	if (!n)
		return;
	PA_LOCK(d, char *, n);
	HLock((**V->focus_te).hText);
	src = *(**V->focus_te).hText;
	for (i = 0; i < len; i++)
		d[i] = src[i] == '\r' ? '\n' : src[i];
	d[len] = '\0';
	HUnlock((**V->focus_te).hText);
	PA_UNLOCK(n);
	if (*text)
		PA_FREE(*text);
	*text = n;
}

/* Replaces the focused password field's characters a to b with the n at s,
 * in its text and, as bullets, in focus_te; the caret ends after them. */
static void secret_edit(long a, long b, const char *s, long n)
{
	PA_Block *text = focus_text(), block;
	char *old, *d, *dots = NULL;
	long len = (**V->focus_te).teLength, i;

	if (!text)
		return;
	if (n) {
		dots = (char *)NewPtr(n);
		if (!dots)
			return;
		for (i = 0; i < n; i++)
			dots[i] = '\245';
	}
	block = PA_ALLOC(len - (b - a) + n + 1);
	if (!block) {
		if (dots)
			DisposePtr(dots);
		return;
	}
	old = lock_str(*text);
	PA_LOCK(d, char *, block);
	if (a)
		memcpy(d, old, (size_t)a);
	if (n)
		memcpy(d + a, s, (size_t)n);
	if (len > b)
		memcpy(d + a + n, old + b, (size_t)(len - b));
	d[len - (b - a) + n] = '\0';
	PA_UNLOCK(block);
	unlock_str(*text);
	if (*text)
		PA_FREE(*text);
	*text = block;
	TESetSelect(a, b, V->focus_te);
	if (b > a)
		TEDelete(V->focus_te);
	if (n) {
		TEInsert(dots, n, V->focus_te);
		DisposePtr(dots);
	}
	TESelView(V->focus_te);
}

/* Where fe's text is edited, inside its frame r: a single-line field's
 * line sits on its baseline, which a CSS height moves (form_rect). */
static void field_inner(LO_FormElementStruct *fe, const Rect *r, Rect *in)
{
	FontInfo fi;
	ctl_box b;
	Rect fr;

	*in = *r;
	InsetRect(in, FIELD_INSET, FIELD_INSET);
	if (!fe || !fe->element_data ||
	    fe->element_data->type == FORM_TYPE_TEXTAREA ||
	    !form_rect(fe, &b, &fr))
		return;
	use_font(1);
	GetFontInfo(&fi);
	in->top = (short)(r->top + b.base - fi.ascent);
	if (in->bottom < in->top + fi.ascent + fi.descent)
		in->bottom = (short)(in->top + fi.ascent + fi.descent);
}

static void draw_focus(const Rect *r)
{
	Rect in, old;

	field_inner(V->focus_fe, r, &in);
	if (!V->focus_te)
		return;
	/* Follow the element if layout moved it. */
	old = (**V->focus_te).viewRect;
	if (old.left != in.left || old.top != in.top) {
		OffsetRect(&(**V->focus_te).destRect,
			   (short)(in.left - old.left),
			   (short)(in.top - old.top));
		(**V->focus_te).viewRect = in;
	}
	fill_white(&in);
	TEUpdate(&in, V->focus_te);
}

static void redraw_focus(MWContext *cx)
{
	if (V->focus_fe)
		qdfe_DisplayFormElement(cx, FE_VIEW, V->focus_fe);
}

void qdfe_blur(MWContext *cx)
{
	LO_FormElementStruct *fe;

	USE_VIEW(cx);
	fe = V->focus_fe;
	if (!V->focus_data)
		return;
	SetPort(V->port);
	if (V->focus_te) {
		te_store();
		TEDispose(V->focus_te);
		V->focus_te = NULL;
	}
	V->focus_data = NULL;
	V->focus_fe = NULL;
	if (fe)
		qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

/* Give fe the focus. pt is the click in it, or NULL (a LABEL click) to
 * leave the caret at the end, or where it was if fe already has the
 * focus. */
static void focus_field(MWContext *cx, LO_FormElementStruct *fe,
			const Rect *r, const Point *pt, EventModifiers mods)
{
	LO_FormElementData *d = fe->element_data;
	Rect in, dest;

	if (d == V->focus_data) {
		if (V->focus_te && pt)
			TEClick(*pt, (mods & shiftKey) != 0, V->focus_te);
		return;
	}
	qdfe_blur(cx);
	V->focus_data = d;
	V->focus_fe = fe;
	focus_gen++;
	field_inner(fe, r, &in);
	dest = in;
	use_font(1);
	V->focus_te = TENew(&dest, &in);
	if (!V->focus_te) {
		V->focus_data = NULL;
		V->focus_fe = NULL;
		return;
	}
	if (d->type != FORM_TYPE_TEXTAREA ||
	    d->ele_textarea.auto_wrap == TEXTAREA_WRAP_OFF)
		(**V->focus_te).crOnly = -1;
	TEAutoView(true, V->focus_te);
	te_load();
	TEActivate(V->focus_te);
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
	if (V->focus_te && pt)
		TEClick(*pt, false, V->focus_te);
}

/* Follow the mouse until release; buttons show inverted while the mouse is
 * inside. True if released inside r. */
static int track(const Rect *r, int button, Point pt)
{
	short oval = (short)(r->bottom - r->top < 16 ? r->bottom - r->top : 16);
	int in = 1, now;

	if (button)
		InvertRoundRect(r, oval, oval);
	while (StillDown()) {
		GetMouse(&pt);
		now = PtInRect(pt, r);
		if (button && now != in)
			InvertRoundRect(r, oval, oval);
		in = now;
	}
	if (button && in)
		InvertRoundRect(r, oval, oval);
	return PtInRect(pt, r);
}

static void c2pstr_copy(const char *s, Str255 p)
{
	size_t n = s ? strlen(s) : 0;

	if (n > 255)
		n = 255;
	p[0] = (unsigned char)n;
	if (n)
		memcpy(p + 1, s, n);
}

static void popup_click(MWContext *cx, LO_FormElementStruct *fe,
			const Rect *r)
{
	lo_FormElementSelectData *sel = &fe->element_data->ele_select;
	lo_FormElementOptionData *opt;
	MenuHandle menu;
	Str255 item;
	Point g;
	long choice;
	int32 k, cur = 0, pick = -1;
	short n = 0, map[256];

	if (!sel->options_valid || !sel->options || sel->option_cnt <= 0)
		return;
	menu = NewMenu(POPUP_MENU_ID, (ConstStr255Param)"\p");
	if (!menu)
		return;
	PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
	for (k = 0; k < sel->option_cnt && n < 254; k++) {
		/* AppendMenu parses metacharacters; set the text separately. */
		if (opt[k].group_label) {
			AppendMenu(menu, (ConstStr255Param)"\p ");
			n++;
			c2pstr_copy(lock_str(opt[k].group_label), item);
			unlock_str(opt[k].group_label);
			SetMenuItemText(menu, n, item);
			SetItemStyle(menu, n, bold);
			DisableItem(menu, n);
			map[n] = -1;
		}
		AppendMenu(menu, (ConstStr255Param)"\p ");
		n++;
		c2pstr_copy(lock_str(opt[k].text_value), item);
		unlock_str(opt[k].text_value);
		if (opt[k].in_group && item[0] <= 253) {
			memmove(item + 3, item + 1, item[0]);
			item[1] = item[2] = ' ';
			item[0] = (unsigned char)(item[0] + 2);
		}
		SetMenuItemText(menu, n, item);
		if (opt[k].disabled)
			DisableItem(menu, n);
		map[n] = (short)k;
		if (opt[k].selected) {
			CheckItem(menu, n, true);
			if (!cur)
				cur = n;
		}
	}
	InsertMenu(menu, hierMenu);
	g.h = (short)(r->left + 1);
	g.v = (short)(r->top + 1);
	LocalToGlobal(&g);
	choice = PopUpMenuSelect(menu, g.v, g.h, (short)(cur ? cur : 1));
	DeleteMenu(POPUP_MENU_ID);
	DisposeMenu(menu);
	if ((choice & 0xFFFF) > 0 && (choice & 0xFFFF) <= n)
		pick = map[choice & 0xFFFF];
	if (pick >= 0)
		for (k = 0; k < sel->option_cnt; k++)
			opt[k].selected = (k == pick);
	PA_UNLOCK(sel->options);
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

static void set_list_top(MWContext *cx, LO_FormElementStruct *fe, int32 top)
{
	lo_FormElementSelectData *sel = &fe->element_data->ele_select;
	int32 max = list_max_top(sel);

	if (top < 0)
		top = 0;
	if (top > max)
		top = max;
	if (top == list_top(sel))
		return;
	sel->FE_Data = (void *)(long)top;
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

/* Arrows scroll a row and page areas a list-full less one row, repeating
 * while the button is held: once at once, again after 12 ticks, then every
 * 3 ticks. The thumb drags as a grey outline (DragGrayRgn). */
static void bar_click(MWContext *cx, LO_FormElementStruct *fe,
		      const Rect *r, Point pt)
{
	lo_FormElementSelectData *sel = &fe->element_data->ele_select;
	bar_geom g;
	RgnHandle rgn;
	Rect limit, slop;
	unsigned long next = 0;
	long moved;
	int32 page = list_rows(sel) > 1 ? list_rows(sel) - 1 : 1, step;
	int part, now, first = 1;
	short pos;

	bar_layout(r, sel, &g);
	part = bar_hit(&g, pt);
	if (part == BAR_NONE)
		return;
	if (part == BAR_THUMB) {
		rgn = NewRgn();
		if (!rgn)
			return;
		RectRgn(rgn, &g.thumb);
		limit = g.bar;
		limit.top = (short)(g.track.top + (pt.v - g.thumb.top));
		limit.bottom = (short)(limit.top + g.travel + 1);
		slop = g.bar;
		InsetRect(&slop, -24, -24);
		moved = DragGrayRgn(rgn, pt, &limit, &slop, vAxisOnly, NULL);
		DisposeRgn(rgn);
		if ((unsigned long)moved == 0x80008000UL || g.travel <= 0)
			return;
		pos = (short)(g.thumb.top - g.track.top + (short)(moved >> 16));
		set_list_top(cx, fe, (pos * list_max_top(sel) + g.travel / 2) /
					     g.travel);
		return;
	}
	step = part == BAR_UP ? -1 : part == BAR_DOWN ? 1 :
	       part == BAR_PAGE_UP ? -page : page;
	do {
		GetMouse(&pt);
		bar_layout(r, sel, &g);
		now = bar_hit(&g, pt) == part;
		if ((part == BAR_UP || part == BAR_DOWN) &&
		    list_hot != (now ? part : BAR_NONE)) {
			list_hot = (short)(now ? part : BAR_NONE);
			qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		}
		if (now && TickCount() >= next) {
			set_list_top(cx, fe, list_top(sel) + step);
			next = TickCount() + (first ? 12 : 3);
			first = 0;
		}
	} while (StillDown());
	if (list_hot != BAR_NONE) {
		list_hot = BAR_NONE;
		qdfe_DisplayFormElement(cx, FE_VIEW, fe);
	}
}

/* A click selects one row; in a MULTIPLE list, Command- or Shift-click
 * toggles a row. */
static void list_click(MWContext *cx, LO_FormElementStruct *fe,
		       const Rect *r, Point pt, EventModifiers mods)
{
	lo_FormElementSelectData *sel = &fe->element_data->ele_select;
	lo_FormElementOptionData *opt;
	FontInfo fi;
	short line;
	int32 row, k;
	int label;

	if (!sel->options_valid || !sel->options)
		return;
	if (list_max_top(sel) > 0 && pt.h >= r->right - SCROLL_W) {
		bar_click(cx, fe, r, pt);
		return;
	}
	use_font(0);
	GetFontInfo(&fi);
	line = (short)(fi.ascent + fi.descent + fi.leading);
	row = (pt.v - (r->top + 2)) / line;
	if (pt.v < r->top + 2 || row >= list_rows(sel))
		return;
	row += list_top(sel);
	PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
	k = row_option(opt, sel->option_cnt, row, &label);
	if (k < 0 || label || opt[k].disabled) {
		PA_UNLOCK(sel->options);
		return;
	}
	row = k;
	if (sel->multiple && (mods & (cmdKey | shiftKey)))
		opt[row].selected = !opt[row].selected;
	else
		for (k = 0; k < sel->option_cnt; k++)
			opt[k].selected = (k == row);
	PA_UNLOCK(sel->options);
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

/* Box of a text or image element in document coordinates. */
static int ele_rect(LO_Element *ele, Rect *r)
{
	LO_Any *a = &ele->lo_any;
	long w = a->width, h = a->height;

	if (ele->type == LO_IMAGE) {
		w += 2 * ele->lo_image.border_width;
		h += 2 * ele->lo_image.border_width;
	} else if (ele->type != LO_TEXT) {
		return 0;
	}
	SetRect(r, (short)(a->x + a->x_offset), (short)(a->y + a->y_offset),
		(short)(a->x + a->x_offset + w), (short)(a->y + a->y_offset + h));
	return 1;
}

/* A click on a LABEL acts on its control as a click on the control would,
 * without the press-and-release tracking. */
static LO_FormSubmitData *label_click(MWContext *cx, LO_FormElementStruct *fe)
{
	LO_FormElementData *d = fe->element_data;
	int hidden = (fe->ele_attrmask & LO_ELE_HIDDEN) != 0;
	ctl_box b;
	Rect r;

	/* A display:none control has no box: it can still be toggled or
	 * pressed, but not focused. */
	if (!d || (!hidden && !form_rect(fe, &b, &r))) {
		qdfe_blur(cx);
		return NULL;
	}
	if (!hidden)
		V->tab_from = (LO_Element *)fe;
	V->tab_from_anchor = NULL;
	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
		if (hidden || d->ele_text.disabled || d->ele_text.read_only)
			break;
		focus_field(cx, fe, &r, NULL, 0);
		return NULL;
	case FORM_TYPE_TEXTAREA:
		if (hidden || d->ele_textarea.disabled ||
		    d->ele_textarea.read_only)
			break;
		focus_field(cx, fe, &r, NULL, 0);
		return NULL;
	case FORM_TYPE_SUBMIT:
		qdfe_blur(cx);
		return d->ele_minimal.disabled ? NULL : LO_SubmitForm(cx, fe);
	case FORM_TYPE_RESET:
		qdfe_blur(cx);
		if (!d->ele_minimal.disabled)
			LO_ResetForm(cx, fe);
		return NULL;
	case FORM_TYPE_CHECKBOX:
		qdfe_blur(cx);
		if (d->ele_toggle.disabled)
			break;
		d->ele_toggle.toggled = !d->ele_toggle.toggled;
		qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		return NULL;
	case FORM_TYPE_RADIO:
		qdfe_blur(cx);
		if (d->ele_toggle.disabled)
			break;
		LO_FormRadioSet(cx, fe);
		qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		return NULL;
	default:
		break;
	}
	qdfe_blur(cx);
	return NULL;
}

/* Updates during the Open dialog, as in download.c's put_filter. */
static pascal Boolean get_filter(DialogPtr dlg, EventRecord *ev, short *item,
				 void *data)
{
	WindowPtr w;

	(void)item;
	(void)data;
	if (ev->what == updateEvt && (w = (WindowPtr)ev->message) != dlg &&
	    ((WindowPeek)w)->windowKind != dialogKind) {
		if (!DL_Update(w))
			fe_hold_update(w);
		ev->what = nullEvent;
	}
	return false;
}

/* The system's Open dialog, for any kind of file; false if cancelled. */
int qdfe_choose_file(FSSpec *fs)
{
	StandardFileReply reply;
	ModalFilterYDUPP filter;
	Point where;
	GrafPtr old;

	GetPort(&old);
	where.h = where.v = -1;
	filter = NewModalFilterYDUPP(get_filter);
	InitCursor();
	CustomGetFile(NULL, -1, NULL, &reply, sfGetDialogID, where, NULL,
		      filter, NULL, NULL, NULL);
	DisposeModalFilterYDUPP(filter);
	fe_modal_done();
	SetPort(old);
	if (!reply.sfGood)
		return 0;
	*fs = reply.sfFile;
	return 1;
}

/* Browse...: the chosen file's path ("/Volume/folder/file") becomes the
 * input's value, which netlib reads when the form is sent as
 * multipart/form-data. */
static void choose_file(MWContext *cx, LO_FormElementStruct *fe)
{
	LO_FormElementData *d = fe->element_data;
	FSSpec fs;
	PA_Block b;
	char *path, *t;

	if (!qdfe_choose_file(&fs))
		return;
	path = fe68k_SpecPath(&fs, 0);
	if (!path)
		return;
	b = PA_ALLOC(strlen(path) + 1);
	if (b) {
		PA_LOCK(t, char *, b);
		strcpy(t, path);
		PA_UNLOCK(b);
		if (d->ele_text.current_text)
			PA_FREE(d->ele_text.current_text);
		d->ele_text.current_text = b;
	}
	XP_FREE(path);
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

static void ring_hide(void);
static void ring_draw(MWContext *cx);

LO_FormSubmitData *qdfe_click(MWContext *cx, Point pt, EventModifiers mods)
{
	LO_Element *ele;
	LO_FormElementStruct *fe;
	LO_FormElementData *d;
	ctl_box b;
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return NULL;
	SetPort(V->port);
	ele = LO_XYToElement(cx, pt.h, pt.v, NULL);
	/* A click moves the keyboard focus: Tab goes on from what was
	 * clicked. */
	ring_hide();
	V->tab_from = NULL;
	V->tab_from_anchor = NULL;
	if (ele && ele->type == LO_FORM_ELE) {
		V->tab_from = ele;
	} else if (ele && ele_rect(ele, &r) && PtInRect(pt, &r)) {
		V->tab_from = ele;
		if (ele->type == LO_TEXT)
			V->tab_from_anchor = ele->lo_text.anchor_href;
		else if (ele->type == LO_IMAGE && ele->lo_image.image_attr &&
			 ele->lo_image.image_attr->usemap_name)
			V->tab_from_anchor = LO_MapXYToAreaAnchor(cx,
				&ele->lo_image,
				pt.h - (r.left + ele->lo_image.border_width),
				pt.v - (r.top + ele->lo_image.border_width));
		else if (ele->type == LO_IMAGE)
			V->tab_from_anchor = ele->lo_image.anchor_href;
	}
	/* <INPUT TYPE=IMAGE> is laid out as an image: submit with the click
	 * point inside it, not counting the border (CHTMLView.cp). */
	if (ele && ele->type == LO_IMAGE && ele->lo_image.image_attr &&
	    (ele->lo_image.image_attr->attrmask & LO_ATTR_ISFORM)) {
		LO_ImageStruct *im = &ele->lo_image;

		qdfe_blur(cx);
		return LO_SubmitImageForm(cx, im,
			pt.h - (im->x + im->x_offset + im->border_width),
			pt.v - (im->y + im->y_offset + im->border_width));
	}
	/* A link inside a label is followed, not passed to the control. The
	 * hit test gives the nearest element on the line, so the click must
	 * be inside the label's own box. */
	if (ele && ele->type != LO_FORM_ELE &&
	    !(ele->type == LO_TEXT && ele->lo_text.anchor_href) &&
	    !(ele->type == LO_IMAGE && ele->lo_image.anchor_href) &&
	    ele_rect(ele, &r) && PtInRect(pt, &r)) {
		fe = LO_LabelControl(cx, ele);
		if (fe)
			return label_click(cx, fe);
	}
	if (!ele || ele->type != LO_FORM_ELE ||
	    !ele->lo_form.element_data ||
	    !form_rect(&ele->lo_form, &b, &r) || !PtInRect(pt, &r)) {
		qdfe_blur(cx);
		return NULL;
	}
	fe = &ele->lo_form;
	d = fe->element_data;
	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
		if (d->ele_text.disabled || d->ele_text.read_only)
			break;
		focus_field(cx, fe, &r, &pt, mods);
		break;
	case FORM_TYPE_TEXTAREA:
		if (d->ele_textarea.disabled || d->ele_textarea.read_only)
			break;
		focus_field(cx, fe, &r, &pt, mods);
		break;
	case FORM_TYPE_FILE: {
		Rect fr, br;
		ctl_box bt;

		if (d->ele_text.disabled)
			break;
		/* The field opens the dialog too, as in browsers; it can't
		 * be typed in, so a page can't name a file itself. */
		file_rects(d, &r, &fr, &br, &bt);
		if (PtInRect(pt, &br) ? track(&br, 1, pt) : PtInRect(pt, &fr))
			choose_file(cx, fe);
		break;
	}
	case FORM_TYPE_SUBMIT:
	case FORM_TYPE_RESET:
	case FORM_TYPE_BUTTON:
		if (d->ele_minimal.disabled || !track(&r, 1, pt))
			break;
		if (d->type == FORM_TYPE_SUBMIT)
			return LO_SubmitForm(cx, fe);
		if (d->type == FORM_TYPE_RESET)
			LO_ResetForm(cx, fe);
		break;
	case FORM_TYPE_CHECKBOX:
		if (d->ele_toggle.disabled || !track(&r, 0, pt))
			break;
		d->ele_toggle.toggled = !d->ele_toggle.toggled;
		qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		break;
	case FORM_TYPE_RADIO:
		if (d->ele_toggle.disabled || !track(&r, 0, pt))
			break;
		LO_FormRadioSet(cx, fe);
		qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		break;
	case FORM_TYPE_SELECT_ONE:
		if (!d->ele_select.disabled)
			popup_click(cx, fe, &r);
		break;
	case FORM_TYPE_SELECT_MULT:
		if (!d->ele_select.disabled)
			list_click(cx, fe, &r, pt, mods);
		break;
	default:
		break;
	}
	return NULL;
}

/* Return or Enter in a one-line field: WHATWG implicit submission. Image
 * inputs aren't in the form's element list, so they are never the default
 * button. */
static LO_FormSubmitData *implicit_submit(MWContext *cx,
					  LO_FormElementStruct *from)
{
	lo_FormData *form;
	LO_Element **ele;
	LO_FormElementStruct *fe, *button = NULL;
	int32 i, fields = 0;
	int type;

	if (!from)
		return NULL;
	form = LO_GetFormDataByID(cx, from->layer_id, from->form_id);
	if (!form || !form->form_elements)
		return NULL;
	PA_LOCK(ele, LO_Element **, form->form_elements);
	for (i = 0; i < form->form_ele_cnt; i++) {
		fe = (LO_FormElementStruct *)ele[i];
		if (!fe || !fe->element_data)
			continue;
		type = fe->element_data->type;
		if (type == FORM_TYPE_SUBMIT && !button)
			button = fe;
		else if (type == FORM_TYPE_TEXT || type == FORM_TYPE_PASSWORD)
			fields++;
	}
	PA_UNLOCK(form->form_elements);
	/* The default button is the first Submit; a disabled one blocks it. */
	if (button)
		return button->element_data->ele_minimal.disabled ?
			NULL : LO_SubmitForm(cx, button);
	return fields == 1 ? LO_SubmitForm(cx, from) : NULL;
}

/* Keyboard focus.  Tab and Shift-Tab step through layout's tab stops;
 * a text field takes the caret, anything else gets a dotted ring. */

/* Index of the stop matching e (with area, or the link anchor a), or -1. */
static int32 tab_match(MWContext *cx, LO_TabStop *s, int32 n, LO_Element *e,
		       int32 area, LO_AnchorData *a)
{
	int32 i;

	if (!e)
		return -1;
	for (i = 0; i < n; i++)
		if (s[i].ele == e && s[i].area == area)
			return i;
	if (a)
		for (i = 0; i < n; i++)
			if (LO_TabStopAnchor(cx, &s[i]) == a)
				return i;
	return -1;
}

static void ring_hide(void)
{
	if (!V->ring.ele)
		return;
	V->ring.ele = NULL;
	SetPort(V->port);
	InvalRect(&V->ring_bounds);
}

/* Rectangles of the ring around stop s, each one pixel outside it. */
#define RING_MAX 16
static int ring_rects(MWContext *cx, LO_TabStop *s, Rect *out)
{
	LO_TabRect r[RING_MAX];
	ctl_box b;
	int32 n, i, j;
	int merged;

	if (s->ele->type == LO_FORM_ELE) {
		if (!form_rect(&s->ele->lo_form, &b, &out[0]))
			return 0;
		InsetRect(&out[0], -2, -2);
		return 1;
	}
	n = LO_TabStopRects(cx, s, r, RING_MAX);
	/* The pieces of a link on one line make one box. */
	do {
		merged = 0;
		for (i = 0; i < n; i++)
			for (j = i + 1; j < n; j++) {
				if (r[i].top >= r[j].bottom ||
				    r[j].top >= r[i].bottom ||
				    r[i].left > r[j].right + 4 ||
				    r[j].left > r[i].right + 4)
					continue;
				if (r[j].left < r[i].left)
					r[i].left = r[j].left;
				if (r[j].right > r[i].right)
					r[i].right = r[j].right;
				if (r[j].top < r[i].top)
					r[i].top = r[j].top;
				if (r[j].bottom > r[i].bottom)
					r[i].bottom = r[j].bottom;
				r[j] = r[--n];
				merged = 1;
				j--;
			}
	} while (merged);
	for (i = 0; i < n; i++) {
		SetRect(&out[i], (short)r[i].left, (short)r[i].top,
			(short)r[i].right, (short)r[i].bottom);
		InsetRect(&out[i], -1, -1);
	}
	return (int)n;
}

/* Draw the ring, dropping it if layout no longer has its stop. */
static void ring_draw(MWContext *cx)
{
	LO_TabStop *s;
	Rect r[RING_MAX];
	int32 n;
	int k, i;

	if (!V->ring.ele)
		return;
	n = LO_TabStops(cx, &s);
	if (tab_match(cx, s, n, V->ring.ele, V->ring.area, NULL) < 0) {
		V->ring.ele = NULL;
		XP_FREEIF(s);
		return;
	}
	XP_FREEIF(s);
	k = ring_rects(cx, &V->ring, r);
	if (!k) {
		V->ring.ele = NULL;
		return;
	}
	SetPort(V->port);
	PenNormal();
	PenPat(&qd.gray);
	V->ring_bounds = r[0];
	for (i = 0; i < k; i++) {
		FrameRect(&r[i]);
		UnionRect(&V->ring_bounds, &r[i], &V->ring_bounds);
	}
	PenNormal();
}

/* Forget where Tab was: the Location field has the focus. */
void qdfe_tab_reset(MWContext *cx)
{
	USE_VIEW(cx);
	ring_hide();
	V->tab_from = NULL;
	V->tab_from_anchor = NULL;
}

static int text_stop(LO_FormElementStruct *fe)
{
	LO_FormElementData *d = fe->element_data;

	switch (d->type) {
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
		return !d->ele_text.read_only;
	case FORM_TYPE_TEXTAREA:
		return !d->ele_textarea.read_only;
	default:
		return 0;
	}
}

int qdfe_tab(MWContext *cx, int forward, long *left, long *top, long *right,
	     long *bottom)
{
	LO_TabStop *s, stop;
	Rect r[RING_MAX], fr;
	ctl_box b;
	int32 n, i;
	int k;
	LO_FormElementStruct *fe;

	USE_VIEW(cx);
	if (!V->port)
		return 0;
	SetPort(V->port);
	n = LO_TabStops(cx, &s);
	if (V->focus_fe)
		i = tab_match(cx, s, n, (LO_Element *)V->focus_fe, 0, NULL);
	else if (V->ring.ele)
		i = tab_match(cx, s, n, V->ring.ele, V->ring.area, NULL);
	else
		i = tab_match(cx, s, n, V->tab_from, 0, V->tab_from_anchor);
	if (i < 0)
		i = forward ? 0 : n - 1;
	else
		i += forward ? 1 : -1;
	ring_hide();
	V->tab_from = NULL;
	V->tab_from_anchor = NULL;
	if (i < 0 || i >= n) {
		qdfe_blur(cx);
		XP_FREEIF(s);
		return 0;
	}
	stop = s[i];
	XP_FREE(s);
	fe = stop.ele->type == LO_FORM_ELE ? &stop.ele->lo_form : NULL;
	if (fe && text_stop(fe) && form_rect(fe, &b, &fr)) {
		focus_field(cx, fe, &fr, NULL, 0);
		if (V->focus_te)
			TESetSelect(0, 32767, V->focus_te);
		r[0] = fr;
		k = 1;
	} else {
		qdfe_blur(cx);
		V->ring = stop;
		ring_draw(cx);
		k = ring_rects(cx, &stop, r);
	}
	V->tab_from = stop.ele;
	*left = k ? r[0].left : 0;
	*right = k ? r[0].right : 0;
	*top = k ? r[0].top : 0;
	*bottom = k ? r[0].bottom : 0;
	for (i = 1; i < k; i++) {
		if (r[i].left < *left)
			*left = r[i].left;
		if (r[i].right > *right)
			*right = r[i].right;
		if (r[i].top < *top)
			*top = r[i].top;
		if (r[i].bottom > *bottom)
			*bottom = r[i].bottom;
	}
	return 1;
}

static int same_radio_group(LO_FormElementStruct *a, LO_FormElementStruct *b)
{
	char *n1, *n2;
	int same;

	if (a->form_id != b->form_id || a->layer_id != b->layer_id ||
	    !a->element_data->ele_toggle.name ||
	    !b->element_data->ele_toggle.name)
		return 0;
	n1 = lock_str(a->element_data->ele_toggle.name);
	n2 = lock_str(b->element_data->ele_toggle.name);
	same = strcmp(n1, n2) == 0;
	unlock_str(b->element_data->ele_toggle.name);
	unlock_str(a->element_data->ele_toggle.name);
	return same;
}

/* Arrows in a radio group check the next or previous button, wrapping. */
static void radio_step(MWContext *cx, LO_FormElementStruct *fe, int dir)
{
	lo_FormData *form;
	LO_Element **ele;
	LO_FormElementStruct *o, *to = NULL;
	int32 i, j, n, at = -1;

	form = LO_GetFormDataByID(cx, fe->layer_id, fe->form_id);
	if (!form || !form->form_elements)
		return;
	n = form->form_ele_cnt;
	PA_LOCK(ele, LO_Element **, form->form_elements);
	for (i = 0; i < n; i++)
		if (ele[i] == (LO_Element *)fe)
			at = i;
	for (i = 1; at >= 0 && i < n && !to; i++) {
		j = ((at + dir * i) % n + n) % n;
		o = (LO_FormElementStruct *)ele[j];
		if (o && o->element_data &&
		    o->element_data->type == FORM_TYPE_RADIO &&
		    !o->element_data->ele_toggle.disabled &&
		    !(o->ele_attrmask & LO_ELE_HIDDEN) &&
		    same_radio_group(fe, o))
			to = o;
	}
	PA_UNLOCK(form->form_elements);
	if (!to)
		return;
	ring_hide();
	LO_FormRadioSet(cx, to);
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
	qdfe_DisplayFormElement(cx, FE_VIEW, to);
	V->ring.ele = (LO_Element *)to;
	V->ring.area = 0;
	ring_draw(cx);
}

/* Up and Down select the option above or below the selected one. */
static void select_step(MWContext *cx, LO_FormElementStruct *fe, int dir)
{
	lo_FormElementSelectData *sel = &fe->element_data->ele_select;
	lo_FormElementOptionData *opt;
	int32 k, cur = -1, row, top;

	if (!sel->options_valid || !sel->options || sel->option_cnt <= 0)
		return;
	PA_LOCK(opt, lo_FormElementOptionData *, sel->options);
	for (k = 0; k < sel->option_cnt; k++)
		if (opt[k].selected) {
			cur = k;
			if (dir < 0)
				break;
		}
	k = cur >= 0 ? cur + dir : dir > 0 ? 0 : sel->option_cnt - 1;
	while (k >= 0 && k < sel->option_cnt && opt[k].disabled)
		k += dir;
	if (k < 0 || k >= sel->option_cnt) {
		PA_UNLOCK(sel->options);
		return;
	}
	for (row = 0; row < sel->option_cnt; row++)
		opt[row].selected = (row == k);
	row = k;
	for (cur = 0; cur <= k; cur++)
		if (opt[cur].group_label)
			row++;
	PA_UNLOCK(sel->options);
	if (fe->element_data->type == FORM_TYPE_SELECT_MULT) {
		top = list_top(sel);
		if (row < top)
			set_list_top(cx, fe, row);
		else if (row >= top + list_rows(sel))
			set_list_top(cx, fe, row - list_rows(sel) + 1);
	}
	qdfe_DisplayFormElement(cx, FE_VIEW, fe);
}

/* A key for the stop with the ring.  Return or Enter follows a link,
 * Space or Return presses a button, Space checks a box, arrows move in a
 * radio group or a list.  True if the key was used. */
int qdfe_ring_key(MWContext *cx, char c, LO_FormSubmitData **sub,
		  char **link)
{
	LO_TabStop *s;
	LO_Element *e;
	LO_FormElementStruct *fe;
	LO_FormElementData *d;
	LO_AnchorData *a;
	ctl_box b;
	Rect r;
	int32 n;
	int ret = c == '\r' || c == 0x03, space = c == ' ';
	int up = c == 0x1C || c == 0x1E, down = c == 0x1D || c == 0x1F;
	char *t;

	USE_VIEW(cx);
	*sub = NULL;
	*link = NULL;
	if (!V->ring.ele || !V->port)
		return 0;
	n = LO_TabStops(cx, &s);
	if (tab_match(cx, s, n, V->ring.ele, V->ring.area, NULL) < 0) {
		XP_FREEIF(s);
		V->ring.ele = NULL;
		return 0;
	}
	XP_FREEIF(s);
	SetPort(V->port);
	e = V->ring.ele;
	if (e->type != LO_FORM_ELE) {
		if (e->type == LO_IMAGE && e->lo_image.image_attr &&
		    (e->lo_image.image_attr->attrmask & LO_ATTR_ISFORM)) {
			if (!ret && !space)
				return 0;
			*sub = LO_SubmitImageForm(cx, &e->lo_image, 0, 0);
			return 1;
		}
		if (!ret)
			return 0;
		a = LO_TabStopAnchor(cx, &V->ring);
		if (a && a->anchor) {
			t = lock_str(a->anchor);
			if (t)
				*link = XP_STRDUP(t);
			unlock_str(a->anchor);
		}
		return 1;
	}
	fe = &e->lo_form;
	d = fe->element_data;
	switch (d->type) {
	case FORM_TYPE_SUBMIT:
		if (!ret && !space)
			return 0;
		*sub = LO_SubmitForm(cx, fe);
		return 1;
	case FORM_TYPE_RESET:
		if (!ret && !space)
			return 0;
		LO_ResetForm(cx, fe);
		return 1;
	case FORM_TYPE_BUTTON:
		return ret || space;
	case FORM_TYPE_CHECKBOX:
		if (space) {
			d->ele_toggle.toggled = !d->ele_toggle.toggled;
			qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		} else if (ret) {
			*sub = implicit_submit(cx, fe);
		} else {
			return 0;
		}
		return 1;
	case FORM_TYPE_RADIO:
		if (space) {
			LO_FormRadioSet(cx, fe);
			qdfe_DisplayFormElement(cx, FE_VIEW, fe);
		} else if (ret) {
			*sub = implicit_submit(cx, fe);
		} else if (up || down) {
			radio_step(cx, fe, down ? 1 : -1);
		} else {
			return 0;
		}
		return 1;
	case FORM_TYPE_SELECT_ONE:
		if ((ret || space) && form_rect(fe, &b, &r))
			popup_click(cx, fe, &r);
		else if (c == 0x1E || c == 0x1F)
			select_step(cx, fe, c == 0x1F ? 1 : -1);
		else
			return 0;
		return 1;
	case FORM_TYPE_SELECT_MULT:
		if (c != 0x1E && c != 0x1F)
			return 0;
		select_step(cx, fe, c == 0x1F ? 1 : -1);
		return 1;
	case FORM_TYPE_FILE:
		if (!ret && !space)
			return 0;
		choose_file(cx, fe);
		return 1;
	case FORM_TYPE_TEXT:
	case FORM_TYPE_PASSWORD:
		/* Read-only: Return still submits. */
		if (!ret)
			return 0;
		*sub = implicit_submit(cx, fe);
		return 1;
	default:
		return 0;
	}
}

LO_FormSubmitData *qdfe_key(MWContext *cx, char c, EventModifiers mods)
{
	long used, a, b;
	int printable = (unsigned char)c >= 0x20 && c != 0x7F;

	USE_VIEW(cx);
	if (!V->focus_data || (mods & cmdKey))
		return NULL;
	SetPort(V->port);
	if (!focus_multiline() && (c == '\r' || c == 0x03))
		return implicit_submit(cx, V->focus_fe);
	if (!focus_multiline() && c == '\t')
		return NULL;
	if (!V->focus_te)
		return NULL;
	a = (**V->focus_te).selStart;
	b = (**V->focus_te).selEnd;
	used = (**V->focus_te).teLength - (b - a);
	if (printable && V->focus_data->type != FORM_TYPE_TEXTAREA &&
	    V->focus_data->ele_text.max_size > 0 &&
	    used >= V->focus_data->ele_text.max_size)
		return NULL;
	if (!focus_secret())
		TEKey(c, V->focus_te);
	else if (c == 0x08)
		secret_edit(a == b && a ? a - 1 : a, b, NULL, 0);
	else if (printable)
		secret_edit(a, b, &c, 1);
	else if (c >= 0x1C && c <= 0x1F) /* arrows */
		TEKey(c, V->focus_te);
	return NULL;
}

#ifdef LAYOUT_REPORT
static FILE *report_file;
static MWContext *report_due;

void report_line(const char *fmt, ...)
{
	va_list ap;

	if (!report_file)
		return;
	va_start(ap, fmt);
	vfprintf(report_file, fmt, ap);
	va_end(ap);
}

void report_page_done(MWContext *cx)
{
	report_due = cx;
}

static void write_report(MWContext *cx)
{
	History_entry *he = SHIST_GetCurrent(&cx->hist);

	report_file = fopen("layout.txt", "w");
	if (!report_file)
		return;
	report_line("PAGE %ld %ld %s\n", (long)V->doc_w, (long)V->doc_h,
		    he && he->address ? he->address : "");
	/* everything, on screen or not: QuickDraw clips what isn't */
	LO_RefreshArea(cx, 0, 0, (uint32)V->doc_w, (uint32)V->doc_h);
	report_line("END\n");
	fclose(report_file);
	report_file = NULL;
}
#endif

typedef struct {
	char *p;
	size_t len, size;
	int breaks; /* line ends at the end of p */
	int failed;
} page_text;

static void text_add(page_text *t, const char *s, size_t n)
{
	if (t->failed)
		return;
	if (t->len + n + 1 > t->size) {
		size_t size = (t->len + n + 1) * 2;
		char *p = t->p ? XP_REALLOC(t->p, size) : XP_ALLOC(size);

		if (!p) {
			t->failed = 1;
			return;
		}
		t->p = p;
		t->size = size;
	}
	memcpy(t->p + t->len, s, n);
	t->len += n;
	t->p[t->len] = '\0';
}

/* Tables and boxes are cells, each holding its own list. */
static void text_walk(page_text *t, LO_Element *e)
{
	for (; e; e = e->lo_any.next) {
		if (e->type == LO_TEXT && e->lo_text.text &&
		    e->lo_text.text_len > 0) {
			char *s;

			PA_LOCK(s, char *, e->lo_text.text);
			text_add(t, s, (size_t)e->lo_text.text_len);
			PA_UNLOCK(e->lo_text.text);
			t->breaks = 0;
		} else if (e->type == LO_LINEFEED) {
			/* No blank first line, and never two blank lines. */
			if (t->len && t->breaks < 2) {
				text_add(t, "\r", 1);
				t->breaks++;
			}
		} else if (e->type == LO_CELL) {
			text_walk(t, e->lo_cell.cell_list);
			text_walk(t, e->lo_cell.cell_float_list);
		}
	}
}

char *qdfe_page_text(MWContext *cx)
{
	lo_TopState *top = lo_FetchTopState(XP_DOCID(cx));
	lo_DocState *state = top ? top->doc_state : NULL;
	page_text t = { NULL, 0, 0, 0, 0 };
	LO_Element **lines;

	if (!state)
		return NULL;
	XP_LOCK_BLOCK(lines, LO_Element **, state->line_array);
	if (lines && state->line_num > 1)
		text_walk(&t, lines[0]);
	XP_UNLOCK_BLOCK(state->line_array);
	text_walk(&t, state->float_list);
	if (t.failed && t.p) {
		XP_FREE(t.p);
		t.p = NULL;
	}
	return t.p;
}

void qdfe_idle(MWContext *cx)
{
	USE_VIEW(cx);
#ifdef LAYOUT_REPORT
	if (report_due == cx && V->port) {
		report_due = NULL;
		SetPort(V->port);
		write_report(cx);
	}
#endif
	if (V->focus_te) {
		SetPort(V->port);
		TEIdle(V->focus_te);
	}
}

long qdfe_edit_field(MWContext *cx, TEHandle *te, int *multiline, long *max,
		     int *secret)
{
	USE_VIEW(cx);
	if (!V->focus_data)
		return 0;
	*te = V->focus_te;
	*multiline = focus_multiline();
	*max = focus_multiline() ? 0 : V->focus_data->ele_text.max_size;
	*secret = focus_secret();
	return focus_gen;
}

void qdfe_edit_redraw(MWContext *cx)
{
	USE_VIEW(cx);
	redraw_focus(cx);
}

Handle qdfe_secret_get(MWContext *cx)
{
	PA_Block *text;
	char *s;
	Handle h;
	long n;

	USE_VIEW(cx);
	text = focus_text();
	if (!text || !focus_secret())
		return NULL;
	s = lock_str(*text);
	n = s ? (long)strlen(s) : 0;
	h = NewHandle(n);
	if (h && n)
		memcpy(*h, s, (size_t)n);
	unlock_str(*text);
	return h;
}

void qdfe_secret_replace(MWContext *cx, const char *s, long n)
{
	USE_VIEW(cx);
	if (!focus_secret() || !V->focus_te)
		return;
	SetPort(V->port);
	secret_edit((**V->focus_te).selStart, (**V->focus_te).selEnd, s, n);
	redraw_focus(cx);
}

void qdfe_refresh(MWContext *cx)
{
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return;
	SetPort(V->port);
	view_rect(&r);
	paint_page(cx, &r);
	LO_RefreshArea(cx, r.left, r.top, (uint32)(r.right - r.left),
		       (uint32)(r.bottom - r.top));
	ring_draw(cx);
}

void qdfe_invalidate(MWContext *cx)
{
	GrafPtr save;
	Rect r;

	USE_VIEW(cx);
	if (!V->port)
		return;
	GetPort(&save);
	SetPort(V->port);
	view_rect(&r);
	InvalRect(&r);
	SetPort(save);
}

char *qdfe_link_at(MWContext *cx, Point pt)
{
	LO_Element *ele;
	LO_AnchorData *a = NULL;
	char *s, *copy = NULL;
	int32 ix = 0, iy = 0;
	int ismap = 0;

	ele = LO_XYToElement(cx, pt.h, pt.v, NULL);
	if (!ele)
		return NULL;
	if (ele->type == LO_TEXT)
		a = ele->lo_text.anchor_href;
	else if (ele->type == LO_IMAGE) {
		LO_ImageStruct *im = &ele->lo_image;

		/* Point inside the image, not counting the border. */
		ix = pt.h - (im->x + im->x_offset + im->border_width);
		iy = pt.v - (im->y + im->y_offset + im->border_width);
		if (im->image_attr && im->image_attr->usemap_name) {
			/* A client-side map decides on its own: a point
			 * outside every area (or in a NOHREF one) is no
			 * link, whatever A the image is in. */
			if (ix < 0 || iy < 0 || ix >= im->width ||
			    iy >= im->height)
				return NULL;
			a = LO_MapXYToAreaAnchor(cx, im, ix, iy);
		} else {
			a = im->anchor_href;
			ismap = im->image_attr &&
				(im->image_attr->attrmask & LO_ATTR_ISMAP);
		}
	}
	if (!a || !a->anchor)
		return NULL;
	PA_LOCK(s, char *, a->anchor);
	if (s && ismap) {
		/* Server-side map: the click point goes in the query. */
		if (ix < 0)
			ix = 0;
		if (iy < 0)
			iy = 0;
		copy = XP_ALLOC(XP_STRLEN(s) + 24);
		if (copy)
			sprintf(copy, "%s?%ld,%ld", s, (long)ix, (long)iy);
	} else if (s)
		copy = XP_STRDUP(s);
	PA_UNLOCK(a->anchor);
	return copy;
}

char *qdfe_image_at(MWContext *cx, Point pt)
{
	LO_Element *ele = LO_XYToElement(cx, pt.h, pt.v, NULL);
	LO_ImageStruct *im;
	char *s, *copy = NULL;
	int32 ix, iy;

	if (!ele || ele->type != LO_IMAGE || !ele->lo_image.image_url)
		return NULL;
	im = &ele->lo_image;
	ix = pt.h - (im->x + im->x_offset + im->border_width);
	iy = pt.v - (im->y + im->y_offset + im->border_width);
	if (ix < 0 || iy < 0 || ix >= im->width || iy >= im->height)
		return NULL;
	PA_LOCK(s, char *, im->image_url);
	if (s)
		copy = XP_STRDUP(s);
	PA_UNLOCK(im->image_url);
	return copy;
}

/* The TITLE of what is under pt, or NULL.  The text belongs to layout
 * and lasts only until the next call into it. */
const char *qdfe_title_at(MWContext *cx, Point pt)
{
	LO_Element *ele;
	LO_Any *any;
	int32 left, top;
	const char *t;

	ele = LO_XYToElement(cx, pt.h, pt.v, NULL);
	if (!ele)
		return NULL;
	/* LO_XYToElement gives the nearest element on the line, but a
	 * title only applies over the element itself. */
	any = &ele->lo_any;
	left = any->x + any->x_offset;
	top = any->y + any->y_offset;
	if (pt.h < left || pt.v < top || pt.h >= left + any->width ||
	    pt.v >= top + any->height)
		return NULL;
	if (ele->type == LO_IMAGE) {
		LO_ImageStruct *im = &ele->lo_image;

		if (im->image_attr && im->image_attr->usemap_name) {
			t = LO_MapXYToAreaTitle(cx, im,
				pt.h - (left + im->border_width),
				pt.v - (top + im->border_width));
			if (t)
				return t;
		}
	}
	return LO_ElementTitle(cx, ele);
}

static int init_images(MWContext *cx)
{
	IL_RGBBits rgb;
	JMCException *exc = NULL;
	IMGCB *cb;

	rgb.red_bits = 5;
	rgb.red_shift = 10;
	rgb.green_bits = 5;
	rgb.green_shift = 5;
	rgb.blue_bits = 5;
	rgb.blue_shift = 0;
	cx->color_space = IL_CreateTrueColorSpace(&rgb, 16);
	if (!cx->color_space)
		return 0;
	cb = IMGCBFactory_Create(&exc);
	if (exc || !cb)
		return 0;
	cx->img_cx = IL_NewGroupContext((void *)cx, (IMGCBIF *)cb);
	return cx->img_cx != NULL;
}

MWContext *qdfe_new_context(GrafPtr port)
{
	MWContext *cx;
	qdfe_view *v;

	if (!port)
		return NULL;
	v = XP_NEW_ZAP(qdfe_view);
	if (!v)
		return NULL;
	cx = STUBFE_CreateMWContext();
	if (!cx) {
		XP_FREE(v);
		return NULL;
	}
	v->port = port;
	v->bg = default_bg;
	cx->fe.view = v;
	/* All contexts share the table, which the application may change
	 * further, so it is filled in once. */
	if (!qdfe_funcs.DisplayText) {
		memcpy(&qdfe_funcs, cx->funcs, sizeof qdfe_funcs);
		qdfe_funcs.LayoutNewDocument = qdfe_LayoutNewDocument;
		qdfe_funcs.TranslateISOText = qdfe_TranslateISOText;
		qdfe_funcs.GetTextInfo = qdfe_GetTextInfo;
		qdfe_funcs.MeasureText = qdfe_MeasureText;
		qdfe_funcs.GetTextFrame = qdfe_GetTextFrame;
		qdfe_funcs.DisplayText = qdfe_DisplayText;
		qdfe_funcs.DisplaySubtext = qdfe_DisplaySubtext;
		qdfe_funcs.EraseBackground = qdfe_EraseBackground;
		qdfe_funcs.ClearView = qdfe_ClearView;
		qdfe_funcs.SetBackgroundColor = qdfe_SetBackgroundColor;
		qdfe_funcs.SetDocDimension = qdfe_SetDocDimension;
		qdfe_funcs.DisplayHR = qdfe_DisplayHR;
		qdfe_funcs.DisplayBullet = qdfe_DisplayBullet;
		qdfe_funcs.DisplayBorder = qdfe_DisplayBorder;
		qdfe_funcs.DisplayTable = qdfe_DisplayTable;
		qdfe_funcs.DisplayCell = qdfe_DisplayCell;
		qdfe_funcs.GetFormElementInfo = qdfe_GetFormElementInfo;
		qdfe_funcs.GetFormElementValue = qdfe_GetFormElementValue;
		qdfe_funcs.ResetFormElement = qdfe_ResetFormElement;
		qdfe_funcs.SetFormElementToggle = qdfe_SetFormElementToggle;
		qdfe_funcs.DisplayFormElement = qdfe_DisplayFormElement;
	}
	cx->funcs = &qdfe_funcs;
	cx->convertPixX = 1;
	cx->convertPixY = 1;
	if (!init_images(cx)) {
		qdfe_free_context(cx);
		return NULL;
	}
	return cx;
}

void qdfe_free_context(MWContext *cx)
{
	qdfe_view *v = (qdfe_view *)cx->fe.view;

	if (v && v->focus_te)
		TEDispose(v->focus_te);
	if (cx->img_cx)
		IL_DestroyGroupContext(cx->img_cx);
	if (cx->color_space)
		IL_ReleaseColorSpace(cx->color_space);
	XP_FREEIF(v);
	if (V == v)
		V = NULL;
	XP_FREEIF(cx->title);
	XP_DeleteContext(cx);
}

void qdfe_use_port(MWContext *cx)
{
	USE_VIEW(cx);
	SetPort(V->port);
}

void qdfe_activate(MWContext *cx, int on)
{
	USE_VIEW(cx);
	if (!V->focus_te)
		return;
	SetPort(V->port);
	if (on)
		TEActivate(V->focus_te);
	else
		TEDeactivate(V->focus_te);
}

void qdfe_doc_size(MWContext *cx, int32 *w, int32 *h)
{
	USE_VIEW(cx);
	*w = V->doc_w;
	*h = V->doc_h;
}
