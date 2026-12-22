/* css1prop.c --- CSS1 properties: each value is checked against the
 * property's grammar (CSS1 section 5, CSS 2.2 where CSS1 is vague) and
 * stored as the text layout parses (laystyle.h names, lower-case keywords,
 * colours as #rrggbb, lengths as number and unit, absolute url()s).
 * Shorthands are expanded into the longhands, with the omitted parts set
 * to their initial values as CSS requires.
 */
#include "css1priv.h"
#include "xp_rgb.h"

typedef struct {
	css1_builder *b;
	css1_lexer *lx;
	css1_tok *t;
	int32 n, i;			/* tokens and cursor */
	XP_Bool imp;
	char *base;
	CSS1_ResolveFn resolve;
} pctx;

#define TXT(c, off)	CSS1_TEXT((c)->lx, off)
#define AT_END(c)	((c)->i >= (c)->n)

/* Value flags */
#define V_LEN		0x01	/* length, or 0 */
#define V_PCT		0x02	/* percentage */
#define V_NUM		0x04	/* plain number */
#define V_NONNEG	0x08	/* no negative numbers */
#define V_COLOR		0x10
#define V_URL		0x20

#define VBUF 256

/* The current token, NULL at the end. */
static css1_tok *
CUR(pctx *c)
{
	return c->i < c->n ? &c->t[c->i] : NULL;
}

/* ---- builder ---- */

static int32
b_puts(css1_builder *b, const char *s)
{
	int32 len = XP_STRLEN(s) + 1, off;

	if (b->slen + len > b->ssize) {
		int32 size = b->ssize ? b->ssize * 2 : 256;
		char *ns;

		while (size < b->slen + len)
			size *= 2;
		ns = (char *)XP_REALLOC(b->s, size);
		if (!ns) {
			b->oom = TRUE;
			return -1;
		}
		b->s = ns;
		b->ssize = size;
	}
	off = b->slen;
	XP_MEMCPY(b->s + off, s, len);
	b->slen += len;
	return off;
}

static void
emit(pctx *c, const char *key, const char *val)
{
	css1_builder *b = c->b;
	int32 off;

	if (b->n >= b->size) {
		int32 size = b->size ? b->size * 2 : 16;
		css1_bdecl *nd = (css1_bdecl *)XP_REALLOC(b->d, size * sizeof *nd);

		if (!nd) {
			b->oom = TRUE;
			return;
		}
		b->d = nd;
		b->size = size;
	}
	off = b_puts(b, val);
	if (off < 0)
		return;
	b->d[b->n].key = key;
	b->d[b->n].val = off;
	b->d[b->n].imp = c->imp;
	b->n++;
}

/* ---- components ---- */

static XP_Bool
is_kw(pctx *c, const char *kw)
{
	css1_tok *t = CUR(c);

	return t && t->type == CT_IDENT && !css1_strcasecmp(TXT(c, t->text), kw);
}

/* Takes an identifier from the '|'-separated list kws, lower-cased. */
static XP_Bool
get_kw(pctx *c, const char *kws, char *out)
{
	css1_tok *t = CUR(c);
	const char *k, *name;
	int32 len;

	if (!kws || !t || t->type != CT_IDENT)
		return FALSE;
	name = TXT(c, t->text);
	len = XP_STRLEN(name);
	for (k = kws; *k; ) {
		const char *e = k;
		int32 i;

		while (*e && *e != '|')
			e++;
		if (e - k == len) {
			for (i = 0; i < len; i++) {
				int ch = (unsigned char)name[i];

				if (ch >= 'A' && ch <= 'Z')
					ch += 'a' - 'A';
				if (ch != k[i])
					break;
			}
			if (i == len) {
				XP_MEMCPY(out, k, len);
				out[len] = 0;
				c->i++;
				return TRUE;
			}
		}
		k = *e ? e + 1 : e;
	}
	return FALSE;
}

static XP_Bool
num_negative(const char *num)
{
	if (*num != '-')
		return FALSE;
	for (num++; *num && *num != 'e' && *num != 'E'; num++)
		if (*num >= '1' && *num <= '9')
			return TRUE;
	return FALSE;
}

static XP_Bool
num_zero(const char *num)
{
	if (*num == '-')
		num++;
	for (; *num && *num != 'e' && *num != 'E'; num++)
		if (*num >= '1' && *num <= '9')
			return FALSE;
	return TRUE;
}

static const char *const length_units[] = {
	"px", "pt", "pc", "in", "cm", "mm", "em", "ex", NULL
};

static XP_Bool
get_number(pctx *c, int flags, char *out)
{
	css1_tok *t = CUR(c);
	const char *num, *unit = NULL;
	int32 i;

	if (!t)
		return FALSE;
	num = TXT(c, t->text);
	switch (t->type) {
	case CT_DIMENSION:
		if (!(flags & V_LEN))
			return FALSE;
		for (i = 0; length_units[i]; i++)
			if (!css1_strcasecmp(TXT(c, t->unit), length_units[i]))
				break;
		if (!length_units[i])
			return FALSE;
		unit = length_units[i];
		break;
	case CT_PERCENT:
		if (!(flags & V_PCT))
			return FALSE;
		unit = "%";
		break;
	case CT_NUMBER:
		if (flags & V_NUM)
			unit = "";
		else if ((flags & V_LEN) && num_zero(num))
			unit = "px";		/* a length of 0 needs no unit */
		else
			return FALSE;
		break;
	default:
		return FALSE;
	}
	if ((flags & V_NONNEG) && num_negative(num))
		return FALSE;
	if (XP_STRLEN(num) + XP_STRLEN(unit) >= VBUF)
		return FALSE;
	XP_STRCPY(out, num);
	XP_STRCAT(out, unit);
	c->i++;
	return TRUE;
}

static int
hexval(int ch)
{
	if (ch >= '0' && ch <= '9')
		return ch - '0';
	if (ch >= 'a' && ch <= 'f')
		return ch - 'a' + 10;
	if (ch >= 'A' && ch <= 'F')
		return ch - 'A' + 10;
	return -1;
}

/* Colour names CSS has but lib/xp/xp_rgb.c's table lacks. */
static const struct { const char *name; uint8 r, g, b; } more_colors[] = {
	{ "darkgrey", 169, 169, 169 },
	{ "darkslategrey", 47, 79, 79 },
	{ "dimgrey", 105, 105, 105 },
	{ "grey", 128, 128, 128 },
	{ "lightgray", 211, 211, 211 },
	{ "lightslategrey", 119, 136, 153 },
	{ "rebeccapurple", 102, 51, 153 },
	{ "slategrey", 112, 128, 144 }
};

/* An rgb() component: a number 0-255 or a percentage, clipped. */
static XP_Bool
rgb_component(pctx *c, int pct, int *v)
{
	css1_tok *t = CUR(c);
	const char *num, *p;
	int32 whole = 0, frac = 0, fdiv = 1;
	XP_Bool neg;

	if (!t || t->type != (pct ? CT_PERCENT : CT_NUMBER))
		return FALSE;
	num = TXT(c, t->text);
	neg = *num == '-';
	for (p = neg ? num + 1 : num; *p >= '0' && *p <= '9'; p++)
		if (whole < 100000)
			whole = whole * 10 + (*p - '0');
	if (*p == '.')
		for (p++; *p >= '0' && *p <= '9'; p++)
			if (fdiv < 10000) {
				frac = frac * 10 + (*p - '0');
				fdiv *= 10;
			}
	if (*p)		/* an exponent: not worth handling */
		return FALSE;
	if (neg) {
		*v = 0;
	} else if (pct) {
		/* round(255 * value / 100) */
		int32 x = (whole * 255 * fdiv + frac * 255 + 50 * fdiv) / (100 * fdiv);

		*v = x > 255 ? 255 : (int)x;
	} else {
		/* CSS Color 4 allows fractions: rounded */
		if (frac * 2 >= fdiv)
			whole++;
		*v = whole > 255 ? 255 : (int)whole;
	}
	c->i++;
	return TRUE;
}

static XP_Bool
get_color(pctx *c, char *out)
{
	css1_tok *t = CUR(c);
	uint8 r, g, b;
	int32 i;

	if (!t)
		return FALSE;
	if (t->type == CT_HASH) {
		const char *h = TXT(c, t->text);
		int32 len = XP_STRLEN(h);
		int v[6];

		if (len != 3 && len != 6)
			return FALSE;
		for (i = 0; i < len; i++)
			if ((v[i] = hexval(h[i])) < 0)
				return FALSE;
		if (len == 3) {
			r = (uint8)(v[0] * 17);
			g = (uint8)(v[1] * 17);
			b = (uint8)(v[2] * 17);
		} else {
			r = (uint8)(v[0] * 16 + v[1]);
			g = (uint8)(v[2] * 16 + v[3]);
			b = (uint8)(v[4] * 16 + v[5]);
		}
		c->i++;
	} else if (t->type == CT_IDENT) {
		char *name = TXT(c, t->text);

		for (i = 0; i < (int32)(sizeof more_colors / sizeof more_colors[0]); i++)
			if (!css1_strcasecmp(name, more_colors[i].name))
				break;
		if (i < (int32)(sizeof more_colors / sizeof more_colors[0])) {
			r = more_colors[i].r;
			g = more_colors[i].g;
			b = more_colors[i].b;
		} else if (XP_ColorNameToRGB(name, &r, &g, &b) != 0) {
			return FALSE;
		}
		c->i++;
	} else if (t->type == CT_FUNCTION && !css1_strcasecmp(TXT(c, t->text), "rgb")) {
		int v[3], pct;
		int32 save = c->i;

		c->i++;
		pct = CUR(c) && CUR(c)->type == CT_PERCENT;
		for (i = 0; i < 3; i++) {
			if (i > 0) {
				if (!CUR(c) || CUR(c)->type != CT_COMMA)
					break;
				c->i++;
			}
			if (!rgb_component(c, pct, &v[i]))
				break;
		}
		if (i < 3 || !CUR(c) || CUR(c)->type != CT_RPAREN) {
			c->i = save;
			return FALSE;
		}
		c->i++;
		r = (uint8)v[0];
		g = (uint8)v[1];
		b = (uint8)v[2];
	} else {
		return FALSE;
	}
	sprintf(out, "#%02x%02x%02x", r, g, b);
	return TRUE;
}

/* url(x) or url("x"), resolved against the sheet's URL: "url(absolute)". */
static XP_Bool
get_url(pctx *c, char *out, char **big)
{
	css1_tok *t = CUR(c);
	char *rel, *abs;
	size_t len;
	int32 save = c->i;

	if (!t)
		return FALSE;
	if (t->type == CT_URL) {
		rel = TXT(c, t->text);
		c->i++;
	} else if (t->type == CT_FUNCTION && !css1_strcasecmp(TXT(c, t->text), "url")) {
		c->i++;
		t = CUR(c);
		if (!t || t->type != CT_STRING) {
			c->i = save;
			return FALSE;
		}
		rel = TXT(c, t->text);
		c->i++;
		t = CUR(c);
		if (!t || t->type != CT_RPAREN) {
			c->i = save;
			return FALSE;
		}
		c->i++;
	} else {
		return FALSE;
	}
	abs = c->resolve && c->base ? (*c->resolve)(c->base, rel) : rel;
	if (!abs) {
		c->i = save;
		return FALSE;
	}
	/* URLs can be long: those go in *big, which the caller frees */
	len = XP_STRLEN(abs);
	if (len + 6 > VBUF) {
		*big = (char *)XP_ALLOC(len + 6);
		if (!*big) {
			if (abs != rel)
				XP_FREE(abs);
			c->i = save;
			return FALSE;
		}
		out = *big;
	}
	XP_MEMCPY(out, "url(", 4);
	XP_MEMCPY(out + 4, abs, len);
	XP_MEMCPY(out + 4 + len, ")", 2);
	if (abs != rel)
		XP_FREE(abs);
	return TRUE;
}

/* One component of the kinds in flags, or a keyword from kws. */
static XP_Bool
get_value(pctx *c, int flags, const char *kws, char *out, char **big)
{
	if (get_kw(c, kws, out))
		return TRUE;
	if ((flags & (V_LEN | V_PCT | V_NUM)) && get_number(c, flags, out))
		return TRUE;
	if ((flags & V_COLOR) && get_color(c, out))
		return TRUE;
	if ((flags & V_URL) && get_url(c, out, big))
		return TRUE;
	return FALSE;
}

/* ---- properties ---- */

typedef struct css1_prop css1_prop;
struct css1_prop {
	const char *name;		/* CSS name, lower case */
	XP_Bool (*parse)(pctx *c, const css1_prop *p);
	const char *key;		/* layout's name for a longhand */
	int flags;
	const char *kws;
};

#define FONT_SIZE_KWS "xx-small|x-small|small|medium|large|x-large|xx-large|larger|smaller"
#define FONT_WEIGHT_KWS "normal|bold|bolder|lighter"
#define BORDER_STYLE_KWS "none|hidden|dotted|dashed|solid|double|groove|ridge|inset|outset"
#define BORDER_WIDTH_KWS "thin|medium|thick"
#define LIST_TYPE_KWS "disc|circle|square|decimal|lower-roman|upper-roman|lower-alpha|upper-alpha|none"

static const char *const margin_keys[4] = { "marginTop", "marginRight", "marginBottom", "marginLeft" };
static const char *const padding_keys[4] = { "paddingTop", "paddingRight", "paddingBottom", "paddingLeft" };
static const char *const bwidth_keys[4] = { "borderTopWidth", "borderRightWidth", "borderBottomWidth", "borderLeftWidth" };
static const char *const bstyle_keys[4] = { "borderTopStyle", "borderRightStyle", "borderBottomStyle", "borderLeftStyle" };
static const char *const bcolor_keys[4] = { "borderTopColor", "borderRightColor", "borderBottomColor", "borderLeftColor" };

/* Layout (laytags.c) reads one style and colour for all four sides, by
 * these names; the all-sides shorthands set them too.
 */
#define LEGACY_BSTYLE "borderStyle"
#define LEGACY_BCOLOR "borderColor"

/* A single-component property. */
static XP_Bool
p_simple(pctx *c, const css1_prop *p)
{
	char v[VBUF], *big = NULL;

	if (!get_value(c, p->flags, p->kws, v, &big) || !AT_END(c)) {
		XP_FREEIF(big);
		return FALSE;
	}
	emit(c, p->key, big ? big : v);
	XP_FREEIF(big);
	return TRUE;
}

/* font-weight: also 100 to 900 in hundreds. */
static XP_Bool
get_weight(pctx *c, char *out)
{
	css1_tok *t = CUR(c);

	if (get_kw(c, FONT_WEIGHT_KWS, out))
		return TRUE;
	if (t && t->type == CT_NUMBER && (t->flags & CTF_INT)) {
		const char *n = TXT(c, t->text);

		if (n[0] >= '1' && n[0] <= '9' && n[1] == '0' && n[2] == '0' && !n[3]) {
			XP_STRCPY(out, n);
			c->i++;
			return TRUE;
		}
	}
	return FALSE;
}

static XP_Bool
p_weight(pctx *c, const css1_prop *p)
{
	char v[VBUF];

	if (!get_weight(c, v) || !AT_END(c))
		return FALSE;
	emit(c, p->key, v);
	return TRUE;
}

/* font-family: a comma list of quoted names or runs of identifiers,
 * stored as a FONT FACE list ("Times New Roman,serif").
 */
static XP_Bool
get_family(pctx *c, char **out)
{
	char *s = NULL;
	int32 len = 0, size = 0;
	XP_Bool need_name = TRUE, in_name = FALSE;

	for (; !AT_END(c); c->i++) {
		css1_tok *t = CUR(c);
		const char *name;
		int32 nlen, k;

		if (!t)
			break;
		if (t->type == CT_COMMA) {
			if (need_name)
				goto bad;
			need_name = TRUE;
			in_name = FALSE;
			continue;
		}
		if (t->type == CT_STRING) {
			if (!need_name)
				goto bad;
		} else if (t->type == CT_IDENT) {
			if (!need_name && !in_name)
				goto bad;
		} else {
			goto bad;
		}
		name = TXT(c, t->text);
		nlen = XP_STRLEN(name);
		if (!s || len + nlen + 2 > size) {
			char *ns;

			size = (len + nlen + 2) * 2;
			ns = (char *)XP_REALLOC(s, size);
			if (!ns)
				goto bad;
			s = ns;
		}
		if (need_name && len)
			s[len++] = ',';
		else if (in_name)
			s[len++] = ' ';
		for (k = 0; k < nlen; k++)
			if (name[k] != ',')		/* the separator in a FACE list */
				s[len++] = name[k];
		s[len] = 0;
		need_name = FALSE;
		in_name = t->type == CT_IDENT;
	}
	if (need_name)
		goto bad;
	*out = s;
	return TRUE;
  bad:
	XP_FREEIF(s);
	return FALSE;
}

static XP_Bool
p_family(pctx *c, const css1_prop *p)
{
	char *s;

	if (!get_family(c, &s))
		return FALSE;
	emit(c, p->key, s);
	XP_FREE(s);
	return TRUE;
}

/* text-decoration: none | [underline || overline || line-through || blink] */
static XP_Bool
p_decoration(pctx *c, const css1_prop *p)
{
	static const char *const kws[4] = { "underline", "overline", "line-through", "blink" };
	char v[VBUF];
	int seen = 0;

	if (is_kw(c, "none") && c->n == 1) {
		emit(c, p->key, "none");
		return TRUE;
	}
	v[0] = 0;
	for (; !AT_END(c); c->i++) {
		int k;

		for (k = 0; k < 4; k++)
			if (is_kw(c, kws[k]))
				break;
		if (k == 4 || (seen & (1 << k)))
			return FALSE;
		seen |= 1 << k;
		if (v[0])
			XP_STRCAT(v, " ");
		XP_STRCAT(v, kws[k]);
	}
	if (!seen)
		return FALSE;
	emit(c, p->key, v);
	return TRUE;
}

/* background-position: [<percentage> | <length>]{1,2} |
 * [top | center | bottom] || [left | center | right], stored as two
 * lengths or percentages, horizontal first.
 */
static XP_Bool
get_position(pctx *c, char *out)
{
	char v[2][VBUF];
	int axis[2];		/* 0 either, 1 horizontal, 2 vertical, 3 a length */
	int n, i;

	for (n = 0; n < 2 && !AT_END(c); n++) {
		if (get_kw(c, "left", v[n])) {
			XP_STRCPY(v[n], "0%");
			axis[n] = 1;
		} else if (get_kw(c, "right", v[n])) {
			XP_STRCPY(v[n], "100%");
			axis[n] = 1;
		} else if (get_kw(c, "top", v[n])) {
			XP_STRCPY(v[n], "0%");
			axis[n] = 2;
		} else if (get_kw(c, "bottom", v[n])) {
			XP_STRCPY(v[n], "100%");
			axis[n] = 2;
		} else if (get_kw(c, "center", v[n])) {
			XP_STRCPY(v[n], "50%");
			axis[n] = 0;
		} else if (get_number(c, V_LEN | V_PCT, v[n])) {
			axis[n] = 3;
		} else {
			break;
		}
	}
	if (n == 0)
		return FALSE;
	if (n == 1) {
		XP_STRCPY(v[1], "50%");
		axis[1] = 0;
		if (axis[0] == 2) {
			XP_STRCPY(v[1], v[0]);
			XP_STRCPY(v[0], "50%");
		}
	} else if (axis[0] == 3 || axis[1] == 3) {
		/* with a length, the first value is horizontal */
		if (axis[0] == 2 || axis[1] == 1)
			return FALSE;
	} else {
		if (axis[0] && axis[0] == axis[1])
			return FALSE;
		if (axis[0] == 2 || axis[1] == 1) {
			char tmp[VBUF];

			XP_STRCPY(tmp, v[0]);
			XP_STRCPY(v[0], v[1]);
			XP_STRCPY(v[1], tmp);
		}
	}
	i = XP_STRLEN(v[0]);
	XP_STRCPY(out, v[0]);
	out[i] = ' ';
	XP_STRCPY(out + i + 1, v[1]);
	return TRUE;
}

static XP_Bool
p_position(pctx *c, const css1_prop *p)
{
	char v[2 * VBUF + 1];

	if (!get_position(c, v) || !AT_END(c))
		return FALSE;
	emit(c, p->key, v);
	return TRUE;
}

/* margin, padding, border-width, border-color, border-style: one to four
 * values for top, right, bottom and left.
 */
static XP_Bool
four_sides(pctx *c, const css1_prop *p, const char *const keys[4], const char *legacy)
{
	char v[4][VBUF];
	int n;

	for (n = 0; n < 4 && !AT_END(c); n++)
		if (!get_value(c, p->flags, p->kws, v[n], NULL))
			return FALSE;
	if (n == 0 || !AT_END(c))
		return FALSE;
	if (n < 2)
		XP_STRCPY(v[1], v[0]);
	if (n < 3)
		XP_STRCPY(v[2], v[0]);
	if (n < 4)
		XP_STRCPY(v[3], v[1]);
	for (n = 0; n < 4; n++)
		emit(c, keys[n], v[n]);
	if (legacy)
		emit(c, legacy, v[0]);
	return TRUE;
}

static XP_Bool
p_margin(pctx *c, const css1_prop *p)
{
	return four_sides(c, p, margin_keys, NULL);
}

static XP_Bool
p_padding(pctx *c, const css1_prop *p)
{
	return four_sides(c, p, padding_keys, NULL);
}

static XP_Bool
p_bwidth(pctx *c, const css1_prop *p)
{
	return four_sides(c, p, bwidth_keys, NULL);
}

static XP_Bool
p_bcolor(pctx *c, const css1_prop *p)
{
	return four_sides(c, p, bcolor_keys, LEGACY_BCOLOR);
}

static XP_Bool
p_bstyle(pctx *c, const css1_prop *p)
{
	return four_sides(c, p, bstyle_keys, LEGACY_BSTYLE);
}

/* border, border-top etc.: <width> || <style> || <color>. p->flags is the
 * side (0-3), or 4 for all of them.
 */
static XP_Bool
p_border(pctx *c, const css1_prop *p)
{
	char w[VBUF], s[VBUF], col[VBUF];
	XP_Bool hw = FALSE, hs = FALSE, hc = FALSE;
	int side;

	while (!AT_END(c)) {
		if (!hw && (get_kw(c, BORDER_WIDTH_KWS, w) || get_number(c, V_LEN | V_NONNEG, w)))
			hw = TRUE;
		else if (!hs && get_kw(c, BORDER_STYLE_KWS, s))
			hs = TRUE;
		else if (!hc && get_color(c, col))
			hc = TRUE;
		else
			return FALSE;
	}
	if (!hw && !hs && !hc)
		return FALSE;
	if (!hw)
		XP_STRCPY(w, "medium");
	if (!hs)
		XP_STRCPY(s, "none");
	for (side = 0; side < 4; side++) {
		if (p->flags != 4 && p->flags != side)
			continue;
		emit(c, bwidth_keys[side], w);
		emit(c, bstyle_keys[side], s);
		/* an omitted colour is the element's 'color', which is what
		 * layout uses when there's none */
		if (hc)
			emit(c, bcolor_keys[side], col);
	}
	if (p->flags == 4) {
		emit(c, LEGACY_BSTYLE, s);
		if (hc)
			emit(c, LEGACY_BCOLOR, col);
	}
	return TRUE;
}

/* background: <color> || <image> || <repeat> || <attachment> || <position> */
static XP_Bool
p_background(pctx *c, const css1_prop *p)
{
	char col[VBUF], img[VBUF], rep[VBUF], att[VBUF], pos[2 * VBUF + 1];
	char *big = NULL;
	XP_Bool hc = FALSE, hi = FALSE, hr = FALSE, ha = FALSE, hp = FALSE;
	(void)p;

	while (!AT_END(c)) {
		if (!hc && (get_kw(c, "transparent", col) || get_color(c, col)))
			hc = TRUE;
		else if (!hi && (get_kw(c, "none", img) || get_url(c, img, &big)))
			hi = TRUE;
		else if (!hr && get_kw(c, "repeat|repeat-x|repeat-y|no-repeat", rep))
			hr = TRUE;
		else if (!ha && get_kw(c, "scroll|fixed", att))
			ha = TRUE;
		else if (!hp && get_position(c, pos))
			hp = TRUE;
		else {
			XP_FREEIF(big);
			return FALSE;
		}
	}
	if (!hc && !hi && !hr && !ha && !hp)
		return FALSE;
	emit(c, "backgroundColor", hc ? col : "transparent");
	emit(c, "backgroundImage", big ? big : hi ? img : "none");
	emit(c, "backgroundRepeat", hr ? rep : "repeat");
	emit(c, "backgroundAttachment", ha ? att : "scroll");
	emit(c, "backgroundPosition", hp ? pos : "0% 0%");
	XP_FREEIF(big);
	return TRUE;
}

/* font: [ <style> || <variant> || <weight> ]? <size> [ / <line-height> ]?
 * <family>
 */
static XP_Bool
p_font(pctx *c, const css1_prop *p)
{
	char st[VBUF], var[VBUF], wt[VBUF], sz[VBUF], lh[VBUF], tmp[VBUF];
	char *fam;
	XP_Bool hs = FALSE, hv = FALSE, hw = FALSE;
	int k;
	(void)p;

	for (k = 0; k < 3 && !AT_END(c); k++) {
		if (get_kw(c, "normal", tmp))
			continue;	/* any of the three */
		if (!hs && get_kw(c, "italic|oblique", st))
			hs = TRUE;
		else if (!hv && get_kw(c, "small-caps", var))
			hv = TRUE;
		else if (!hw && get_weight(c, wt))
			hw = TRUE;
		else
			break;
	}
	if (!get_kw(c, FONT_SIZE_KWS, sz) && !get_number(c, V_LEN | V_PCT | V_NONNEG, sz))
		return FALSE;
	XP_STRCPY(lh, "normal");
	if (CUR(c) && CUR(c)->type == CT_DELIM && CUR(c)->delim == '/') {
		c->i++;
		if (!get_kw(c, "normal", lh) && !get_number(c, V_NUM | V_LEN | V_PCT | V_NONNEG, lh))
			return FALSE;
	}
	if (!get_family(c, &fam))
		return FALSE;
	emit(c, "fontStyle", hs ? st : "normal");
	emit(c, "fontVariant", hv ? var : "normal");
	emit(c, "fontWeight", hw ? wt : "normal");
	emit(c, "fontSize", sz);
	emit(c, "lineHeight", lh);
	emit(c, "fontFamily", fam);
	XP_FREE(fam);
	return TRUE;
}

/* list-style: <type> || <position> || <image> */
static XP_Bool
p_list_style(pctx *c, const css1_prop *p)
{
	char ty[VBUF], pos[VBUF], img[VBUF];
	char *big = NULL;
	XP_Bool ht = FALSE, hp = FALSE, hi = FALSE;
	int nones = 0;
	(void)p;

	while (!AT_END(c)) {
		if (is_kw(c, "none")) {
			nones++;
			c->i++;
		} else if (!ht && get_kw(c, LIST_TYPE_KWS, ty)) {
			ht = TRUE;
		} else if (!hp && get_kw(c, "inside|outside", pos)) {
			hp = TRUE;
		} else if (!hi && get_url(c, img, &big)) {
			hi = TRUE;
		} else {
			XP_FREEIF(big);
			return FALSE;
		}
	}
	/* none sets whichever of type and image isn't given */
	if (nones > (!ht) + (!hi) || (!ht && !hp && !hi && !nones)) {
		XP_FREEIF(big);
		return FALSE;
	}
	if (!ht)
		XP_STRCPY(ty, nones ? "none" : "disc");
	if (!hi)
		XP_STRCPY(img, "none");
	emit(c, "listStyleType", ty);
	emit(c, "listStylePosition", hp ? pos : "outside");
	emit(c, "listStyleImage", big ? big : img);
	XP_FREEIF(big);
	return TRUE;
}

/* Sorted by name for the binary search. */
static const css1_prop props[] = {
	{ "background", p_background, NULL, 0, NULL },
	{ "background-attachment", p_simple, "backgroundAttachment", 0, "scroll|fixed" },
	{ "background-color", p_simple, "backgroundColor", V_COLOR, "transparent" },
	{ "background-image", p_simple, "backgroundImage", V_URL, "none" },
	{ "background-position", p_position, "backgroundPosition", 0, NULL },
	{ "background-repeat", p_simple, "backgroundRepeat", 0, "repeat|repeat-x|repeat-y|no-repeat" },
	{ "border", p_border, NULL, 4, NULL },
	{ "border-bottom", p_border, NULL, 2, NULL },
	{ "border-bottom-color", p_simple, "borderBottomColor", V_COLOR, NULL },
	{ "border-bottom-style", p_simple, "borderBottomStyle", 0, BORDER_STYLE_KWS },
	{ "border-bottom-width", p_simple, "borderBottomWidth", V_LEN | V_NONNEG, BORDER_WIDTH_KWS },
	{ "border-color", p_bcolor, NULL, V_COLOR, NULL },
	{ "border-left", p_border, NULL, 3, NULL },
	{ "border-left-color", p_simple, "borderLeftColor", V_COLOR, NULL },
	{ "border-left-style", p_simple, "borderLeftStyle", 0, BORDER_STYLE_KWS },
	{ "border-left-width", p_simple, "borderLeftWidth", V_LEN | V_NONNEG, BORDER_WIDTH_KWS },
	{ "border-right", p_border, NULL, 1, NULL },
	{ "border-right-color", p_simple, "borderRightColor", V_COLOR, NULL },
	{ "border-right-style", p_simple, "borderRightStyle", 0, BORDER_STYLE_KWS },
	{ "border-right-width", p_simple, "borderRightWidth", V_LEN | V_NONNEG, BORDER_WIDTH_KWS },
	{ "border-style", p_bstyle, NULL, 0, BORDER_STYLE_KWS },
	{ "border-top", p_border, NULL, 0, NULL },
	{ "border-top-color", p_simple, "borderTopColor", V_COLOR, NULL },
	{ "border-top-style", p_simple, "borderTopStyle", 0, BORDER_STYLE_KWS },
	{ "border-top-width", p_simple, "borderTopWidth", V_LEN | V_NONNEG, BORDER_WIDTH_KWS },
	{ "border-width", p_bwidth, NULL, V_LEN | V_NONNEG, BORDER_WIDTH_KWS },
	{ "bottom", p_simple, "bottom", V_LEN | V_PCT, "auto" },
	{ "clear", p_simple, "clear", 0, "none|left|right|both" },
	{ "color", p_simple, "color", V_COLOR, NULL },
	{ "display", p_simple, "display", 0, "block|inline|inline-block|list-item|none" },
	{ "float", p_simple, "align", 0, "left|right|none" },
	{ "font", p_font, NULL, 0, NULL },
	{ "font-family", p_family, "fontFamily", 0, NULL },
	{ "font-size", p_simple, "fontSize", V_LEN | V_PCT | V_NONNEG, FONT_SIZE_KWS },
	{ "font-style", p_simple, "fontStyle", 0, "normal|italic|oblique" },
	{ "font-variant", p_simple, "fontVariant", 0, "normal|small-caps" },
	{ "font-weight", p_weight, "fontWeight", 0, NULL },
	{ "height", p_simple, "height", V_LEN | V_PCT | V_NONNEG, "auto" },
	{ "left", p_simple, "left", V_LEN | V_PCT, "auto" },
	{ "letter-spacing", p_simple, "letterSpacing", V_LEN, "normal" },
	{ "line-height", p_simple, "lineHeight", V_NUM | V_LEN | V_PCT | V_NONNEG, "normal" },
	{ "list-style", p_list_style, NULL, 0, NULL },
	{ "list-style-image", p_simple, "listStyleImage", V_URL, "none" },
	{ "list-style-position", p_simple, "listStylePosition", 0, "inside|outside" },
	{ "list-style-type", p_simple, "listStyleType", 0, LIST_TYPE_KWS },
	{ "margin", p_margin, NULL, V_LEN | V_PCT, "auto" },
	{ "margin-bottom", p_simple, "marginBottom", V_LEN | V_PCT, "auto" },
	{ "margin-left", p_simple, "marginLeft", V_LEN | V_PCT, "auto" },
	{ "margin-right", p_simple, "marginRight", V_LEN | V_PCT, "auto" },
	{ "margin-top", p_simple, "marginTop", V_LEN | V_PCT, "auto" },
	{ "padding", p_padding, NULL, V_LEN | V_PCT | V_NONNEG, NULL },
	{ "padding-bottom", p_simple, "paddingBottom", V_LEN | V_PCT | V_NONNEG, NULL },
	{ "padding-left", p_simple, "paddingLeft", V_LEN | V_PCT | V_NONNEG, NULL },
	{ "padding-right", p_simple, "paddingRight", V_LEN | V_PCT | V_NONNEG, NULL },
	{ "padding-top", p_simple, "paddingTop", V_LEN | V_PCT | V_NONNEG, NULL },
	{ "position", p_simple, "position", 0, "static|relative|absolute|fixed" },
	{ "right", p_simple, "right", V_LEN | V_PCT, "auto" },
	{ "text-align", p_simple, "textAlign", 0, "left|right|center|justify" },
	{ "text-decoration", p_decoration, "textDecoration", 0, NULL },
	{ "text-indent", p_simple, "textIndent", V_LEN | V_PCT, NULL },
	{ "text-transform", p_simple, "textTransform", 0, "capitalize|uppercase|lowercase|none" },
	{ "top", p_simple, "top", V_LEN | V_PCT, "auto" },
	{ "vertical-align", p_simple, "verticalAlign", V_LEN | V_PCT,
		"baseline|sub|super|top|text-top|middle|bottom|text-bottom" },
	{ "visibility", p_simple, "visibility", 0, "visible|hidden|collapse" },
	{ "white-space", p_simple, "whiteSpace", 0, "normal|pre|nowrap" },
	{ "width", p_simple, "width", V_LEN | V_PCT | V_NONNEG, "auto" },
	{ "word-spacing", p_simple, "wordSpacing", V_LEN, "normal" }
};

#define NPROPS ((int32)(sizeof props / sizeof props[0]))

/* Every name the table can store, for CSS1_KeyName. */
static const char *const all_keys[] = {
	"align", "backgroundAttachment", "backgroundColor", "backgroundImage",
	"backgroundPosition", "backgroundRepeat",
	LEGACY_BCOLOR, LEGACY_BSTYLE,
	"borderBottomColor", "borderBottomStyle", "borderBottomWidth",
	"borderLeftColor", "borderLeftStyle", "borderLeftWidth",
	"borderRightColor", "borderRightStyle", "borderRightWidth",
	"borderTopColor", "borderTopStyle", "borderTopWidth", "bottom",
	"clear", "color", "display", "fontFamily", "fontSize", "fontStyle",
	"fontVariant", "fontWeight", "height", "left", "letterSpacing", "lineHeight",
	"listStyleImage", "listStylePosition", "listStyleType",
	"marginBottom", "marginLeft", "marginRight", "marginTop",
	"paddingBottom", "paddingLeft", "paddingRight", "paddingTop",
	"position", "right",
	"textAlign", "textDecoration", "textIndent", "textTransform", "top",
	"verticalAlign", "visibility", "whiteSpace", "width", "wordSpacing", NULL
};

const char *
CSS1_KeyName(int32 i)
{
	if (i < 0 || i >= (int32)(sizeof all_keys / sizeof all_keys[0]))
		return NULL;
	return all_keys[i];
}

XP_Bool
css1_declaration(css1_builder *b, css1_lexer *lx, const char *name,
	css1_tok *toks, int32 n, XP_Bool imp, char *base, CSS1_ResolveFn resolve)
{
	int32 lo = 0, hi = NPROPS - 1, n0 = b->n, s0 = b->slen;
	pctx c;

	while (lo <= hi) {
		int32 mid = (lo + hi) / 2;
		int cmp = css1_strcasecmp(name, props[mid].name);

		if (cmp == 0) {
			c.b = b;
			c.lx = lx;
			c.t = toks;
			c.n = n;
			c.i = 0;
			c.imp = imp;
			c.base = base;
			c.resolve = resolve;
			if (n > 0 && (*props[mid].parse)(&c, &props[mid]) && !b->oom)
				return TRUE;
			b->n = n0;
			b->slen = s0;
			return FALSE;
		}
		if (cmp < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return FALSE;
}
