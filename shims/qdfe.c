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
#include <string.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include "qdfe.h"


extern MWContext *STUBFE_CreateMWContext(void);

static ContextFuncs qdfe_funcs;
static GrafPtr qdfe_port;
static int32 qdfe_doc_width, qdfe_doc_height;
static LO_Color qdfe_bg = { 255, 255, 255 };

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

static void set_font(const LO_TextAttr *a)
{
	short face = 0, size;

	if (a->fontmask & LO_FONT_FIXED)
		TextFont(22); /* Courier */
	else
		TextFont(20); /* Times */
	if (a->fontmask & LO_FONT_BOLD)
		face |= bold;
	if (a->fontmask & LO_FONT_ITALIC)
		face |= italic;
	if (a->attrmask & LO_ATTR_UNDERLINE)
		face |= underline;
	TextFace(face);
	if (a->point_size >= 1.0)
		size = (short)(a->point_size + 0.5);
	else
		size = (short)(8 + 2 * (a->size > 0 ? a->size : 3));
	TextSize(size);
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

	if (!qdfe_port || !text->text_attr)
		return -1;
	SetPort(qdfe_port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	s = (char *)text->text;
	info->max_width = s ? TextWidth(s, 0, text->text_len) : 0;
	info->ascent = fi.ascent;
	info->descent = fi.descent;
	info->lbearing = 0;
	info->rbearing = info->max_width + italic_extra(text->text_attr, &fi);
	return 0;
}

static int qdfe_MeasureText(MWContext *cx, LO_TextStruct *text, short *locs)
{
	char *s = (char *)text->text;
	FontInfo fi;
	short extra;
	int i;

	if (!qdfe_port || !text->text_attr || !s)
		return 0;
	SetPort(qdfe_port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	extra = italic_extra(text->text_attr, &fi);
	for (i = 0; i < text->text_len; i++)
		locs[i] = TextWidth(s, 0, i);
	/* Only the run's end gets the overhang; lines that wrap mid-run end
	 * at the window edge where it doesn't matter. */
	locs[i] = TextWidth(s, 0, i) + extra;
	return 0;
}

static void draw_text(LO_TextStruct *text, int32 start, int32 end, int need_bg)
{
	FontInfo fi;
	Rect r;
	char *s = (char *)text->text;
	short x, base;

	if (!qdfe_port || !text->text_attr || !s)
		return;
	if (start < 0)
		start = 0;
	if (end >= text->text_len)
		end = text->text_len - 1;
	if (end < start)
		return;
	SetPort(qdfe_port);
	set_font(text->text_attr);
	GetFontInfo(&fi);
	x = (short)(text->x + text->x_offset + TextWidth(s, 0, (short)start));
	base = (short)(text->y + text->y_offset + fi.ascent);
	if (need_bg) {
		SetRect(&r, x, (short)(text->y + text->y_offset),
			(short)(x + TextWidth(s, (short)start,
					      (short)(end - start + 1))),
			(short)(text->y + text->y_offset + text->height));
		set_color(&text->text_attr->bg, 1);
		PaintRect(&r);
	}
	set_color(&text->text_attr->fg, 1);
	MoveTo(x, base);
	DrawText(s, (short)start, (short)(end - start + 1));
	ForeColor(blackColor);
}

static void qdfe_DisplayText(MWContext *cx, int loc, LO_TextStruct *text,
			     XP_Bool need_bg)
{
	draw_text(text, 0, text->text_len - 1, need_bg);
}

static void qdfe_DisplaySubtext(MWContext *cx, int loc, LO_TextStruct *text,
				int32 start, int32 end, XP_Bool need_bg)
{
	draw_text(text, start, end, need_bg);
}

static void qdfe_LayoutNewDocument(MWContext *cx, URL_Struct *url, int32 *w,
				   int32 *h, int32 *mw, int32 *mh)
{
	Rect r;

	r = qdfe_port->portRect;
	*w = r.right - r.left;
	*h = r.bottom - r.top;
	*mw = 8;
	*mh = 8;
	qdfe_doc_width = qdfe_doc_height = 0;
}

static void qdfe_EraseBackground(MWContext *cx, int loc, int32 x, int32 y,
				 uint32 w, uint32 h, LO_Color *bg)
{
	Rect r;

	if (!qdfe_port)
		return;
	SetPort(qdfe_port);
	SetRect(&r, (short)x, (short)y, (short)(x + w), (short)(y + h));
	set_color(bg ? bg : &qdfe_bg, 1);
	PaintRect(&r);
	ForeColor(blackColor);
}

static void qdfe_ClearView(MWContext *cx, int which)
{
	Rect r;

	if (!qdfe_port)
		return;
	SetPort(qdfe_port);
	r = qdfe_port->portRect;
	set_color(&qdfe_bg, 1);
	PaintRect(&r);
	ForeColor(blackColor);
}

static void qdfe_SetBackgroundColor(MWContext *cx, uint8 r, uint8 g, uint8 b)
{
	qdfe_bg.red = r;
	qdfe_bg.green = g;
	qdfe_bg.blue = b;
}

static void qdfe_SetDocDimension(MWContext *cx, int loc, int32 w, int32 h)
{
	qdfe_doc_width = w;
	qdfe_doc_height = h;
}

static void draw_border(const Rect *r, const short w[4], int32 style,
			const LO_Color *color);

/* A shaded rule is a 1-pixel sunken box in the page background's shades,
 * as Netscape draws it. */
static void qdfe_DisplayHR(MWContext *cx, int loc, LO_HorizRuleStruct *hr)
{
	static const short one[4] = { 1, 1, 1, 1 };
	Rect r;

	if (!qdfe_port)
		return;
	SetPort(qdfe_port);
	SetRect(&r, (short)(hr->x + hr->x_offset),
		(short)(hr->y + hr->y_offset),
		(short)(hr->x + hr->x_offset + hr->width),
		(short)(hr->y + hr->y_offset + hr->height));
	if (hr->ele_attrmask & LO_ELE_SHADED)
		draw_border(&r, one, BORDER_INSET, &qdfe_bg);
	else
		PaintRect(&r);
}

static void qdfe_DisplayBullet(MWContext *cx, int loc, LO_BulletStruct *b)
{
	Rect r;

	if (!qdfe_port)
		return;
	SetPort(qdfe_port);
	SetRect(&r, (short)(b->x + b->x_offset), (short)(b->y + b->y_offset),
		(short)(b->x + b->x_offset + b->width),
		(short)(b->y + b->y_offset + b->height));
	if (b->bullet_type == BULLET_SQUARE)
		PaintRect(&r);
	else if (b->bullet_type == BULLET_ROUND)
		FrameOval(&r);
	else
		PaintOval(&r);
}

static void qdfe_DisplayBorder(MWContext *cx, int loc, int x, int y, int w,
			       int h, int bw, LO_Color *color,
			       LO_LineStyle style)
{
	Rect r;

	if (!qdfe_port)
		return;
	SetPort(qdfe_port);
	SetRect(&r, (short)x, (short)y, (short)(x + w), (short)(y + h));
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
static void border_band(const Rect *r, short from, short n, const short w[4],
			const RGBColor *tl, const RGBColor *br)
{
	short i, d, t, l, b, rt;

	for (i = from; i < from + n; i++) {
		RGBForeColor(tl);
		if (i < w[0]) { /* top */
			l = (short)(r->left + i * w[1] / w[0]);
			rt = (short)(r->right - 1 - i * w[3] / w[0]);
			MoveTo(l, (short)(r->top + i));
			LineTo(rt, (short)(r->top + i));
		}
		if (i < w[1]) { /* left */
			t = (short)(r->top + i * w[0] / w[1]);
			b = (short)(r->bottom - 1 - i * w[2] / w[1]);
			MoveTo((short)(r->left + i), t);
			LineTo((short)(r->left + i), b);
		}
		RGBForeColor(br);
		if (i < w[2]) { /* bottom */
			d = (short)(i * w[1] / w[2]);
			l = (short)(r->left + d + 1);
			rt = (short)(r->right - 1 - i * w[3] / w[2]);
			MoveTo(l, (short)(r->bottom - 1 - i));
			LineTo(rt, (short)(r->bottom - 1 - i));
		}
		if (i < w[3]) { /* right */
			t = (short)(r->top + i * w[0] / w[3] + 1);
			b = (short)(r->bottom - 1 - i * w[2] / w[3]);
			MoveTo((short)(r->right - 1 - i), t);
			LineTo((short)(r->right - 1 - i), b);
		}
	}
}

/* Draw a CSS-style border inside r. w[] holds the top, left, bottom and
 * right widths. Dotted and dashed are drawn solid. */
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

static void qdfe_DisplayTable(MWContext *cx, int loc, LO_TableStruct *t)
{
	Rect r;
	short w[4];

	if (!qdfe_port)
		return;
	w[0] = (short)t->border_top_width;
	w[1] = (short)t->border_left_width;
	w[2] = (short)t->border_bottom_width;
	w[3] = (short)t->border_right_width;
	SetPort(qdfe_port);
	SetRect(&r, (short)(t->x + t->x_offset), (short)(t->y + t->y_offset),
		(short)(t->x + t->x_offset + t->width),
		(short)(t->y + t->y_offset + t->height));
	draw_border(&r, w, t->border_style, &t->border_color);
}

/* Cells get the inset counterpart of their table's border, in the table's
 * border colour (by default the page background). */
static void qdfe_DisplayCell(MWContext *cx, int loc, LO_CellStruct *c)
{
	lo_TableRec *table = (lo_TableRec *)c->table;
	const LO_Color *color = &qdfe_bg;
	int32 style = BORDER_INSET;
	Rect r;
	short w[4];

	if (!qdfe_port || c->border_width <= 0)
		return;
	if (table && table->table_ele) {
		color = &table->table_ele->border_color;
		if (table->table_ele->border_style == BORDER_INSET)
			style = BORDER_OUTSET;
		else if (table->table_ele->border_style != BORDER_OUTSET)
			style = table->table_ele->border_style;
	}
	w[0] = w[1] = w[2] = w[3] = (short)c->border_width;
	SetPort(qdfe_port);
	SetRect(&r, (short)(c->x + c->x_offset), (short)(c->y + c->y_offset),
		(short)(c->x + c->x_offset + c->width),
		(short)(c->y + c->y_offset + c->height));
	draw_border(&r, w, style, color);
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
	MWContext *cx = STUBFE_CreateMWContext();

	if (!cx || !port)
		return NULL;
	qdfe_port = port;
	memcpy(&qdfe_funcs, cx->funcs, sizeof qdfe_funcs);
	qdfe_funcs.LayoutNewDocument = qdfe_LayoutNewDocument;
	qdfe_funcs.GetTextInfo = qdfe_GetTextInfo;
	qdfe_funcs.MeasureText = qdfe_MeasureText;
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
	cx->funcs = &qdfe_funcs;
	cx->convertPixX = 1;
	cx->convertPixY = 1;
	if (!init_images(cx))
		return NULL;
	return cx;
}

void qdfe_doc_size(int32 *w, int32 *h)
{
	*w = qdfe_doc_width;
	*h = qdfe_doc_height;
}
