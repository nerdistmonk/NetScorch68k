/* css1.c --- style sheet and style attribute parsing (CSS 2.2 section 4,
 * CSS Syntax 3), CSS1 selectors, media queries, and the cascade.
 *
 * Selectors: type selectors (and *), .class, #id, attribute selectors
 * (CSS2's [a] = ~= |= and CSS3's ^= $= *=, with the i and s flags), the
 * descendant, child and sibling (+ and ~) combinators and grouping, with
 * :link and :visited.
 * :active, :hover and :focus are valid but never match. :first-line and
 * :first-letter (one colon or two) are kept for CSS1_CascadePseudo; other
 * pseudo-elements are valid but dropped. Anything else (other
 * pseudo-classes, namespaces) makes the whole rule invalid, as CSS
 * requires of selectors a browser doesn't support.
 */
#include "css1priv.h"
#include "xp_qsort.h"

/* ---- decls and selectors ---- */

typedef struct {
	const char *key;
	const char *val;
	XP_Bool imp;
} css1_decl;

/* One rule's declarations, shared by the selectors of its group; the
 * strings follow the array in the same block.
 */
typedef struct {
	int32 refs;
	int32 n;
	css1_decl d[1];
} css1_decls;

#define PC_NONE		0
#define PC_LINK		1
#define PC_VISITED	2
#define PC_NEVER	3

/* how a compound relates to the one to its left */
#define CB_DESC		0
#define CB_CHILD	1
#define CB_NEXT		2	/* '+': the element just before */
#define CB_SUB		3	/* '~': any element before */

/* a token that ends a compound selector: '>', '+' or '~' */
#define IS_COMBINATOR(t)	((t).type == CT_DELIM && \
	((t).delim == '>' || (t).delim == '+' || (t).delim == '~'))

/* attribute selector operators */
#define AO_EXISTS	'E'

typedef struct {
	const char *tag;	/* lower case, NULL for any */
	const char *id;		/* NULL for none */
	const char *cls;	/* "a\0b\0\0", or NULL */
	/* attribute selectors, each "OFname\0value\0" (O the operator, one
	 * of E = ~ | ^ $ *, F 'i' to compare the value ignoring case or 's'
	 * or '-' for the HTML default; name lower case), then a NUL; or NULL */
	const char *attrs;
	uint8 pclass;
	uint8 comb;			/* CB_*: to comp[k + 1], the one on the left */
} css1_comp;

typedef struct css1_sel css1_sel;
struct css1_sel {
	css1_sel *next;		/* in the sheet, in source order */
	css1_sel *inext;	/* in the index bucket */
	const char *ikey;	/* index key */
	css1_decls *decls;
	int32 spec;
	int32 order;
	int32 ncomp;
	int pseudo;			/* 0, or the CSS1_FIRST_* it styles */
	css1_comp comp[1];	/* comp[0] is the subject; then its ancestors */
};

#define MAX_IMPORTS 16

struct CSS1_Sheet {
	css1_sel *first, **lastp;
	int32 nimports;
	char *import_url[MAX_IMPORTS];
	CSS1_Sheet *import[MAX_IMPORTS];
};

#define NBUCKETS 128
#define IX_ID	0
#define IX_CLASS 1
#define IX_TAG	2

struct CSS1_Sheets {
	css1_sel *idx[3][NBUCKETS];
	css1_sel *any;
	int32 order;
	int pseudos;		/* the CSS1_FIRST_* bits some rule styles */
	XP_Bool siblings;	/* some selector has '+' or '~' */
	char **attr_names;	/* the attributes some selector tests */
	int32 nattrs, asize;
	CSS1_Sheet **sheets;
	int32 nsheets, ssize;
	css1_sel **match;
	int32 msize;
};

static void
decls_release(css1_decls *d)
{
	if (d && --d->refs == 0)
		XP_FREE(d);
}

static css1_decls *
decls_make(css1_builder *b)
{
	css1_decls *d;
	char *s;
	int32 i, size = sizeof(css1_decls) + (b->n - 1) * sizeof(css1_decl) + b->slen;

	d = (css1_decls *)XP_ALLOC(size);
	if (!d)
		return NULL;
	d->refs = 0;
	d->n = b->n;
	s = (char *)&d->d[b->n];
	XP_MEMCPY(s, b->s, b->slen);
	for (i = 0; i < b->n; i++) {
		d->d[i].key = b->d[i].key;
		d->d[i].val = s + b->d[i].val;
		d->d[i].imp = b->d[i].imp;
	}
	return d;
}

static void
sels_free(css1_sel *s)
{
	while (s) {
		css1_sel *next = s->next;

		decls_release(s->decls);
		XP_FREE(s);
		s = next;
	}
}

/* ---- the parser ---- */

#define MAX_NEST 64
#define MAX_MEDIA_NEST 8

typedef struct {
	css1_lexer lx;
	CSS1_Sheet *sheet;
	char *base;
	CSS1_ResolveFn resolve;
	const CSS1_Media *media;
	css1_tok *toks;		/* the collected component values */
	int32 n, size;
	css1_builder b;
	XP_Bool rules_seen;	/* no more @import */
	XP_Bool oom;
	int media_depth;
} parser;

static XP_Bool
tok_has_text(int type)
{
	switch (type) {
	case CT_IDENT: case CT_FUNCTION: case CT_AT: case CT_HASH:
	case CT_STRING: case CT_URL: case CT_NUMBER: case CT_PERCENT:
	case CT_DIMENSION:
		return TRUE;
	default:
		return FALSE;
	}
}

static void
maybe_reset_arena(parser *p)
{
	if (!p->lx.has_back || !tok_has_text(p->lx.back.type))
		css1_lex_reset_arena(&p->lx);
}

static void
collect(parser *p, const css1_tok *t)
{
	if (p->n >= p->size) {
		int32 size = p->size ? p->size * 2 : 64;
		css1_tok *nt = (css1_tok *)XP_REALLOC(p->toks, size * sizeof *nt);

		if (!nt) {
			p->oom = TRUE;
			return;
		}
		p->toks = nt;
		p->size = size;
	}
	p->toks[p->n++] = *t;
}

#define STOP_SEMI	1
#define STOP_LBRACE	2
#define STOP_RBRACE	4
#define KEEP		8	/* collect into p->toks */
#define KEEP_WS		16	/* ... white space too */

/* Reads component values up to a stop token at nesting level 0, which is
 * consumed and returned (CT_EOF at the end). *bad is set if bad strings,
 * bad urls or unmatched ')' ']' or '}' were seen.
 */
static int
consume_until(parser *p, int how, XP_Bool *bad)
{
	char closers[MAX_NEST];
	int depth = 0, over = 0;
	css1_tok t;

	for (;;) {
		css1_lex_next(&p->lx, &t);
		if (t.type == CT_EOF)
			return CT_EOF;
		if (depth == 0 && !over) {
			if ((how & STOP_SEMI) && t.type == CT_SEMI)
				return CT_SEMI;
			if ((how & STOP_LBRACE) && t.type == CT_LBRACE)
				return CT_LBRACE;
			if ((how & STOP_RBRACE) && t.type == CT_RBRACE)
				return CT_RBRACE;
		}
		switch (t.type) {
		case CT_LPAREN: case CT_FUNCTION: case CT_LBRACK: case CT_LBRACE:
			if (depth < MAX_NEST)
				closers[depth++] = t.type == CT_LBRACK ? ']' : t.type == CT_LBRACE ? '}' : ')';
			else
				over++;
			break;
		case CT_RPAREN: case CT_RBRACK: case CT_RBRACE: {
			char want = t.type == CT_RPAREN ? ')' : t.type == CT_RBRACK ? ']' : '}';

			if (over)
				over--;
			else if (depth && closers[depth - 1] == want)
				depth--;
			else if (bad)
				*bad = TRUE;	/* stray: kept as a token */
			break;
		}
		case CT_BADSTRING: case CT_BADURL:
			if (bad)
				*bad = TRUE;
			break;
		default:
			break;
		}
		if ((how & KEEP) && (t.type != CT_WS || (how & KEEP_WS)))
			collect(p, &t);
	}
}

/* ---- media queries (Media Queries 4, for a screen) ---- */

static XP_Bool
mq_kw(css1_lexer *lx, const css1_tok *t, const char *kw)
{
	return t->type == CT_IDENT && !css1_strcasecmp(CSS1_TEXT(lx, t->text), kw);
}

/* A length in px; FALSE if t isn't one. */
static XP_Bool
mq_length(css1_lexer *lx, const css1_tok *t, double *px)
{
	static const struct { const char *unit; double px; } units[] = {
		{ "px", 1.0 }, { "em", 16.0 }, { "rem", 16.0 }, { "ex", 8.0 },
		{ "pt", 96.0 / 72.0 }, { "pc", 16.0 }, { "in", 96.0 },
		{ "cm", 96.0 / 2.54 }, { "mm", 96.0 / 25.4 }
	};
	double v;
	int i;

	if (t->type == CT_NUMBER) {
		if (atof(CSS1_TEXT(lx, t->text)) != 0.0)
			return FALSE;
		*px = 0.0;
		return TRUE;
	}
	if (t->type != CT_DIMENSION)
		return FALSE;
	v = atof(CSS1_TEXT(lx, t->text));
	for (i = 0; i < (int)(sizeof units / sizeof units[0]); i++)
		if (!css1_strcasecmp(CSS1_TEXT(lx, t->unit), units[i].unit)) {
			*px = v * units[i].px;
			return TRUE;
		}
	return FALSE;
}

#define OP_EQ	0
#define OP_LT	1
#define OP_LE	2
#define OP_GT	3
#define OP_GE	4

/* An operator, < <= > >= or =, at t[*i]. */
static XP_Bool
mq_op(const css1_tok *t, int32 n, int32 *i, int *op)
{
	if (*i >= n || t[*i].type != CT_DELIM)
		return FALSE;
	switch (t[*i].delim) {
	case '=':
		*op = OP_EQ;
		break;
	case '<':
		*op = OP_LT;
		break;
	case '>':
		*op = OP_GT;
		break;
	default:
		return FALSE;
	}
	(*i)++;
	if (*op != OP_EQ && *i < n && t[*i].type == CT_DELIM && t[*i].delim == '=') {
		(*op)++;
		(*i)++;
	}
	return TRUE;
}

static XP_Bool
mq_compare(double a, int op, double b)
{
	switch (op) {
	case OP_LT: return a < b;
	case OP_LE: return a <= b;
	case OP_GT: return a > b;
	case OP_GE: return a >= b;
	default: return a == b;
	}
}

static int
mq_flip(int op)
{
	switch (op) {
	case OP_LT: return OP_GT;
	case OP_LE: return OP_GE;
	case OP_GT: return OP_LT;
	case OP_GE: return OP_LE;
	default: return OP_EQ;
	}
}

static XP_Bool
has_prefix(const char *s, const char *prefix)
{
	for (; *prefix; s++, prefix++) {
		int c = (unsigned char)*s;

		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
		if (c != *prefix)
			return FALSE;
	}
	return TRUE;
}

/* The feature in t[0..n), the inside of a "( )": *ok FALSE if it isn't
 * valid (or not one we know).
 */
static XP_Bool
mq_feature(css1_lexer *lx, const css1_tok *t, int32 n, const CSS1_Media *m, XP_Bool *ok)
{
	const char *name;
	double v, size;
	int32 i = 0;
	int op;
	int pre = 0;	/* 1 for min-, 2 for max- */

	*ok = FALSE;
	if (n == 0)
		return FALSE;
	if (t[0].type != CT_IDENT) {
		/* value op feature */
		if (!mq_length(lx, &t[0], &v))
			return FALSE;
		i = 1;
		if (!mq_op(t, n, &i, &op) || i != n - 1 || t[i].type != CT_IDENT)
			return FALSE;
		name = CSS1_TEXT(lx, t[i].text);
		if (!css1_strcasecmp(name, "width"))
			size = m->width;
		else if (!css1_strcasecmp(name, "height"))
			size = m->height;
		else
			return FALSE;
		*ok = TRUE;
		return mq_compare(size, mq_flip(op), v);
	}
	name = CSS1_TEXT(lx, t[0].text);
	if (has_prefix(name, "min-")) {
		pre = 1;
		name += 4;
	} else if (has_prefix(name, "max-")) {
		pre = 2;
		name += 4;
	}
	if (!css1_strcasecmp(name, "width") || !css1_strcasecmp(name, "height")) {
		size = !css1_strcasecmp(name, "width") ? m->width : m->height;
		if (n == 1 && !pre) {
			*ok = TRUE;
			return size != 0;
		}
		i = 1;
		if (n == 3 && t[1].type == CT_COLON) {
			op = pre == 1 ? OP_GE : pre == 2 ? OP_LE : OP_EQ;
			i = 2;
		} else if (pre || !mq_op(t, n, &i, &op) || i != n - 1) {
			return FALSE;
		}
		if (!mq_length(lx, &t[i], &v))
			return FALSE;
		*ok = TRUE;
		return mq_compare(size, op, v);
	}
	if (pre)
		return FALSE;
	if (!css1_strcasecmp(name, "orientation")) {
		XP_Bool portrait = m->height >= m->width;

		if (n != 3 || t[1].type != CT_COLON)
			return FALSE;
		*ok = TRUE;
		if (mq_kw(lx, &t[2], "portrait"))
			return portrait;
		if (mq_kw(lx, &t[2], "landscape"))
			return !portrait;
		*ok = FALSE;
		return FALSE;
	}
	if (!css1_strcasecmp(name, "color") && n == 1) {
		*ok = TRUE;
		return TRUE;
	}
	if (!css1_strcasecmp(name, "prefers-color-scheme") && n == 3 && t[1].type == CT_COLON) {
		*ok = TRUE;
		return mq_kw(lx, &t[2], "light");
	}
	return FALSE;
}

/* "( feature )" at t[*i]. */
static XP_Bool
mq_paren(css1_lexer *lx, const css1_tok *t, int32 n, int32 *i, const CSS1_Media *m, XP_Bool *ok)
{
	int32 start, depth = 0;

	*ok = FALSE;
	if (*i >= n || t[*i].type != CT_LPAREN)
		return FALSE;
	start = ++*i;
	for (; *i < n; (*i)++) {
		if (t[*i].type == CT_LPAREN || t[*i].type == CT_FUNCTION)
			depth++;
		else if (t[*i].type == CT_RPAREN && depth-- == 0)
			break;
	}
	if (*i >= n)
		return FALSE;
	(*i)++;
	return mq_feature(lx, t + start, *i - 1 - start, m, ok);
}

/* One media query, t[0..n): FALSE (not all) if invalid. */
static XP_Bool
mq_query(css1_lexer *lx, const css1_tok *t, int32 n, const CSS1_Media *m)
{
	XP_Bool not = FALSE, result = TRUE, ok;
	int32 i = 0;

	if (n == 0)
		return FALSE;
	if (mq_kw(lx, &t[0], "not")) {
		not = TRUE;
		i++;
	} else if (mq_kw(lx, &t[0], "only")) {
		i++;
	}
	if (i < n && t[i].type == CT_IDENT) {
		if (mq_kw(lx, &t[i], "and") || mq_kw(lx, &t[i], "or") ||
			mq_kw(lx, &t[i], "not") || mq_kw(lx, &t[i], "only"))
			return FALSE;
		result = mq_kw(lx, &t[i], "all") || mq_kw(lx, &t[i], "screen");
		i++;
		if (i < n) {
			if (!mq_kw(lx, &t[i], "and"))
				return FALSE;
			i++;
			if (i >= n)
				return FALSE;
		}
	} else if (i > 0 && !not) {
		return FALSE;	/* "only" needs a type */
	} else if (not) {
		/* "not (feature)" */
		XP_Bool r = mq_paren(lx, t, n, &i, m, &ok);

		if (!ok || i != n)
			return FALSE;
		return !r;
	}
	while (i < n) {
		XP_Bool r = mq_paren(lx, t, n, &i, m, &ok);

		if (!ok)
			return FALSE;
		result = result && r;
		if (i < n) {
			if (!mq_kw(lx, &t[i], "and") || i + 1 >= n)
				return FALSE;
			i++;
		}
	}
	return not ? !result : result;
}

/* A media query list, white space dropped; empty matches. */
static XP_Bool
mq_list(css1_lexer *lx, const css1_tok *t, int32 n, const CSS1_Media *m)
{
	int32 start = 0, i, depth = 0;

	if (n == 0)
		return TRUE;
	for (i = 0; i <= n; i++) {
		if (i < n) {
			if (t[i].type == CT_LPAREN || t[i].type == CT_FUNCTION || t[i].type == CT_LBRACK)
				depth++;
			else if ((t[i].type == CT_RPAREN || t[i].type == CT_RBRACK) && depth)
				depth--;
			if (t[i].type != CT_COMMA || depth)
				continue;
		}
		if (mq_query(lx, t + start, i - start, m))
			return TRUE;
		start = i + 1;
	}
	return FALSE;
}

XP_Bool
CSS1_MediaMatches(const char *list, const CSS1_Media *media)
{
	parser p;
	XP_Bool r;

	if (!list)
		return TRUE;
	XP_MEMSET(&p, 0, sizeof p);
	css1_lex_init(&p.lx, list, XP_STRLEN(list));
	consume_until(&p, KEEP, NULL);
	r = !p.oom && !p.lx.oom ? mq_list(&p.lx, p.toks, p.n, media) : TRUE;
	XP_FREEIF(p.toks);
	css1_lex_free(&p.lx);
	return r;
}

/* ---- selectors ---- */

typedef struct {
	char *s;
	int32 len, size;
	XP_Bool oom;
} sbuf;

static int32
sb_put(sbuf *sb, const char *s, int32 len)
{
	int32 off = sb->len;

	if (sb->len + len + 1 > sb->size) {
		int32 size = sb->size ? sb->size * 2 : 128;
		char *ns;

		while (size < sb->len + len + 1)
			size *= 2;
		ns = (char *)XP_REALLOC(sb->s, size);
		if (!ns) {
			sb->oom = TRUE;
			return 0;
		}
		sb->s = ns;
		sb->size = size;
	}
	XP_MEMCPY(sb->s + off, s, len);
	sb->s[off + len] = 0;
	sb->len += len + 1;
	return off;
}

typedef struct {
	int32 tag, id, cls, attrs;	/* sbuf offsets, -1 for none */
	uint8 pclass;
	uint8 comb;			/* CB_*: to the compound on its left */
} tcomp;

/* An attribute selector at t[*i] ('['), added to *ab: FALSE if it's
 * invalid. */
static XP_Bool
parse_attr_sel(css1_lexer *lx, const css1_tok *t, int32 n, int32 *i, sbuf *ab)
{
	int32 k = *i + 1, len;
	char op = AO_EXISTS, flag = '-';
	char head[3];
	char *name;
	const char *value = "";

	while (k < n && t[k].type == CT_WS)
		k++;
	if (k >= n || t[k].type != CT_IDENT)
		return FALSE;
	name = CSS1_TEXT(lx, t[k].text);
	k++;
	while (k < n && t[k].type == CT_WS)
		k++;
	if (k < n && t[k].type == CT_DELIM) {
		char d = t[k].delim;

		if (d == '=') {
			op = '=';
			k++;
		} else if ((d == '~' || d == '|' || d == '^' || d == '$' || d == '*') &&
				   k + 1 < n && t[k + 1].type == CT_DELIM && t[k + 1].delim == '=') {
			op = d;
			k += 2;
		} else {
			return FALSE;	/* a namespace, or junk */
		}
		while (k < n && t[k].type == CT_WS)
			k++;
		if (k >= n || (t[k].type != CT_IDENT && t[k].type != CT_STRING))
			return FALSE;
		value = CSS1_TEXT(lx, t[k].text);
		k++;
		while (k < n && t[k].type == CT_WS)
			k++;
		if (k < n && t[k].type == CT_IDENT) {
			const char *f = CSS1_TEXT(lx, t[k].text);

			if (!css1_strcasecmp(f, "i"))
				flag = 'i';
			else if (!css1_strcasecmp(f, "s"))
				flag = 's';
			else
				return FALSE;
			k++;
			while (k < n && t[k].type == CT_WS)
				k++;
		}
	}
	if (k >= n || t[k].type != CT_RBRACK)
		return FALSE;
	*i = k + 1;
	len = XP_STRLEN(name);
	for (k = 0; k < len; k++)
		if (name[k] >= 'A' && name[k] <= 'Z')
			name[k] += 'a' - 'A';
	head[0] = op;
	head[1] = flag;
	head[2] = 0;
	/* sb_put ends each with a NUL: drop the one after "OF" so the name
	 * follows it */
	sb_put(ab, head, 2);
	if (!ab->oom)
		ab->len--;
	sb_put(ab, name, len);
	sb_put(ab, value, XP_STRLEN(value));
	return !ab->oom;
}

#define MAX_COMPS 32

/* A pseudo-element's name after "::": a CSS1_FIRST_* code, -1 for one
 * that's valid but not supported, 0 for none. */
static int
pseudo_element(const char *name)
{
	static const char *const known[] = {
		"before", "after", "marker", "selection", "placeholder", NULL
	};
	int i;

	if (!css1_strcasecmp(name, "first-line"))
		return CSS1_FIRST_LINE;
	if (!css1_strcasecmp(name, "first-letter"))
		return CSS1_FIRST_LETTER;
	for (i = 0; known[i]; i++)
		if (!css1_strcasecmp(name, known[i]))
			return -1;
	return 0;
}

/* Builds the selector in t[0..n) (white space kept, but none at the ends):
 * FALSE if it's invalid. *out is NULL for a valid selector to drop.
 */
static XP_Bool
parse_selector(css1_lexer *lx, const css1_tok *t, int32 n, css1_sel **out)
{
	tcomp comps[MAX_COMPS];
	int32 nc = 0, i = 0, j, a = 0, b = 0, c = 0, size;
	int pseudo = 0;		/* the pseudo-element, -1 to drop */
	uint8 comb = CB_DESC;	/* the combinator before the next compound */
	sbuf sb;
	css1_sel *sel;
	char *strs;

	*out = NULL;
	XP_MEMSET(&sb, 0, sizeof sb);
	while (i < n) {
		tcomp *tc;
		XP_Bool any = FALSE;
		sbuf cls, ab;

		if (pseudo || nc >= MAX_COMPS)
			goto bad;	/* the pseudo-element wasn't last */
		tc = &comps[nc++];
		tc->tag = tc->id = tc->cls = tc->attrs = -1;
		tc->pclass = PC_NONE;
		tc->comb = comb;
		comb = CB_DESC;
		XP_MEMSET(&cls, 0, sizeof cls);
		XP_MEMSET(&ab, 0, sizeof ab);
		if (t[i].type == CT_IDENT) {
			char *name = CSS1_TEXT(lx, t[i].text);
			int32 k, len = XP_STRLEN(name);

			for (k = 0; k < len; k++)
				if (name[k] >= 'A' && name[k] <= 'Z')
					name[k] += 'a' - 'A';
			tc->tag = sb_put(&sb, name, len);
			c++;
			i++;
			any = TRUE;
		} else if (t[i].type == CT_DELIM && t[i].delim == '*') {
			i++;
			any = TRUE;
		}
		while (i < n && t[i].type != CT_WS && !IS_COMBINATOR(t[i])) {
			if (t[i].type == CT_LBRACK) {
				if (!parse_attr_sel(lx, t, n, &i, &ab)) {
					XP_FREEIF(cls.s);
					XP_FREEIF(ab.s);
					goto bad;
				}
				b++;
			} else if (t[i].type == CT_HASH && (t[i].flags & CTF_ID)) {
				const char *id = CSS1_TEXT(lx, t[i].text);

				if (tc->id < 0)
					tc->id = sb_put(&sb, id, XP_STRLEN(id));
				else if (XP_STRCMP(sb.s + tc->id, id))
					tc->pclass = PC_NEVER;
				a++;
				i++;
			} else if (t[i].type == CT_DELIM && t[i].delim == '.' &&
					   i + 1 < n && t[i + 1].type == CT_IDENT) {
				const char *name = CSS1_TEXT(lx, t[i + 1].text);

				sb_put(&cls, name, XP_STRLEN(name));
				b++;
				i += 2;
			} else if (t[i].type == CT_COLON && i + 1 < n && t[i + 1].type == CT_IDENT) {
				const char *name = CSS1_TEXT(lx, t[i + 1].text);
				uint8 pc;

				if (!css1_strcasecmp(name, "link"))
					pc = PC_LINK;
				else if (!css1_strcasecmp(name, "visited"))
					pc = PC_VISITED;
				else if (!css1_strcasecmp(name, "active") || !css1_strcasecmp(name, "hover") ||
						 !css1_strcasecmp(name, "focus"))
					pc = PC_NEVER;
				else if (!css1_strcasecmp(name, "first-line") ||
						 !css1_strcasecmp(name, "first-letter") ||
						 !css1_strcasecmp(name, "before") || !css1_strcasecmp(name, "after")) {
					/* CSS1/2 pseudo-elements, written with one colon */
					pseudo = pseudo_element(name);
					c++;
					i += 2;
					break;
				} else {
					XP_FREEIF(cls.s);
					XP_FREEIF(ab.s);
					goto bad;
				}
				if (tc->pclass != PC_NONE && tc->pclass != pc)
					pc = PC_NEVER;	/* :link:visited */
				tc->pclass = pc;
				b++;
				i += 2;
			} else if (t[i].type == CT_COLON && i + 2 < n && t[i + 1].type == CT_COLON &&
					   t[i + 2].type == CT_IDENT && pseudo_element(CSS1_TEXT(lx, t[i + 2].text))) {
				pseudo = pseudo_element(CSS1_TEXT(lx, t[i + 2].text));
				c++;
				i += 3;
				break;
			} else {
				XP_FREEIF(cls.s);
				XP_FREEIF(ab.s);
				goto bad;
			}
			any = TRUE;
		}
		if (cls.oom || ab.oom) {
			XP_FREEIF(cls.s);
			XP_FREEIF(ab.s);
			goto bad;
		}
		if (cls.len) {
			tc->cls = sb.len;
			sb_put(&sb, cls.s, cls.len);	/* with its own NULs, and one more */
		}
		if (ab.len) {
			tc->attrs = sb.len;
			sb_put(&sb, ab.s, ab.len);
		}
		XP_FREEIF(cls.s);
		XP_FREEIF(ab.s);
		if (!any)
			goto bad;
		/* the combinator: white space, one of '>', '+' and '~', or both */
		if (i < n) {
			while (i < n && t[i].type == CT_WS)
				i++;
			if (i < n && IS_COMBINATOR(t[i])) {
				comb = t[i].delim == '>' ? CB_CHILD : t[i].delim == '+' ? CB_NEXT : CB_SUB;
				i++;
				while (i < n && t[i].type == CT_WS)
					i++;
			}
			if (i >= n)
				goto bad;	/* a trailing combinator (white space is trimmed) */
		}
	}
	if (nc == 0 || sb.oom)
		goto bad;
	if (pseudo < 0) {
		XP_FREEIF(sb.s);
		return TRUE;
	}
	size = sizeof(css1_sel) + (nc - 1) * sizeof(css1_comp) + sb.len;
	sel = (css1_sel *)XP_ALLOC(size);
	if (!sel)
		goto bad;
	XP_MEMSET(sel, 0, sizeof(css1_sel) + (nc - 1) * sizeof(css1_comp));
	strs = (char *)&sel->comp[nc];
	if (sb.len)
		XP_MEMCPY(strs, sb.s, sb.len);
	sel->ncomp = nc;
	sel->pseudo = pseudo;
	sel->spec = (a > 255 ? 255 : a) << 16 | (b > 255 ? 255 : b) << 8 | (c > 255 ? 255 : c);
	/* comps were read left to right; comp[0] is the rightmost */
	for (j = 0; j < nc; j++) {
		tcomp *tc = &comps[nc - 1 - j];
		css1_comp *cc = &sel->comp[j];

		cc->tag = tc->tag >= 0 ? strs + tc->tag : NULL;
		cc->id = tc->id >= 0 ? strs + tc->id : NULL;
		cc->cls = tc->cls >= 0 ? strs + tc->cls : NULL;
		cc->attrs = tc->attrs >= 0 ? strs + tc->attrs : NULL;
		cc->pclass = tc->pclass;
		/* comp[j + 1] is tc's left neighbour; tc's own comb says how tc
		 * relates to it */
		cc->comb = tc->comb;
	}
	XP_FREEIF(sb.s);
	*out = sel;
	return TRUE;
  bad:
	XP_FREEIF(sb.s);
	return FALSE;
}

/* A group of selectors in p->toks: the list of those to keep (possibly
 * none), or FALSE if the group is invalid.
 */
static XP_Bool
parse_group(parser *p, css1_sel **list)
{
	css1_tok *t = p->toks;
	int32 i, start = 0;
	css1_sel **lastp = list;

	*list = NULL;
	for (i = 0; i <= p->n; i++) {
		int32 s, e;
		css1_sel *sel;

		if (i < p->n && t[i].type != CT_COMMA)
			continue;
		for (s = start; s < i && t[s].type == CT_WS; s++)
			;
		for (e = i; e > s && t[e - 1].type == CT_WS; e--)
			;
		if (s == e || !parse_selector(&p->lx, t + s, e - s, &sel)) {
			sels_free(*list);
			*list = NULL;
			return FALSE;
		}
		if (sel) {
			*lastp = sel;
			lastp = &sel->next;
		}
		start = i + 1;
	}
	return TRUE;
}

/* ---- declarations ---- */

/* A list of declarations, up to the '}' that closes the block (in_block)
 * or the end, into p->b.
 */
static void
parse_decls(parser *p, XP_Bool in_block)
{
	css1_tok t;
	int stops = STOP_SEMI | (in_block ? STOP_RBRACE : 0);

	for (;;) {
		int end;
		int32 name;
		XP_Bool bad = FALSE, imp = FALSE;

		maybe_reset_arena(p);
		css1_lex_next(&p->lx, &t);
		if (t.type == CT_EOF || (in_block && t.type == CT_RBRACE))
			return;
		if (t.type == CT_WS || t.type == CT_SEMI)
			continue;
		if (t.type == CT_AT) {
			/* an at-rule: dropped, block and all */
			end = consume_until(p, stops | STOP_LBRACE, NULL);
			if (end == CT_LBRACE) {
				if (consume_until(p, STOP_RBRACE, NULL) == CT_EOF)
					return;
				continue;
			}
			if (end != CT_SEMI)
				return;
			continue;
		}
		if (t.type != CT_IDENT) {
			css1_lex_unget(&p->lx, &t);
			if (consume_until(p, stops, NULL) != CT_SEMI)
				return;
			continue;
		}
		name = t.text;
		do
			css1_lex_next(&p->lx, &t);
		while (t.type == CT_WS);
		if (t.type != CT_COLON) {
			css1_lex_unget(&p->lx, &t);
			if (consume_until(p, stops, NULL) != CT_SEMI)
				return;
			continue;
		}
		p->n = 0;
		end = consume_until(p, stops | KEEP, &bad);
		if (p->n >= 2 && p->toks[p->n - 2].type == CT_DELIM && p->toks[p->n - 2].delim == '!' &&
			mq_kw(&p->lx, &p->toks[p->n - 1], "important")) {
			imp = TRUE;
			p->n -= 2;
		}
		if (!bad && !p->oom)
			css1_declaration(&p->b, &p->lx, CSS1_TEXT(&p->lx, name), p->toks, p->n,
							 imp, p->base, p->resolve);
		if (end != CT_SEMI)
			return;
	}
}

/* ---- rules ---- */

static void parse_rules(parser *p, XP_Bool nested);

static void
add_rule(parser *p, css1_sel *list)
{
	css1_decls *d;
	css1_sel *s;

	if (!list)
		return;
	if (p->b.oom || p->b.n == 0 || !(d = decls_make(&p->b))) {
		if (p->b.oom)
			p->oom = TRUE;
		sels_free(list);
		return;
	}
	for (s = list; s; s = s->next) {
		s->decls = d;
		d->refs++;
		*p->sheet->lastp = s;
		p->sheet->lastp = &s->next;
	}
}

/* A qualified rule (a selector group and its block); the first token is
 * unread. FALSE when it reached the '}' of an enclosing @media block.
 */
static XP_Bool
parse_qualified(parser *p, XP_Bool nested)
{
	XP_Bool bad = FALSE;
	css1_sel *list = NULL;
	int end;

	p->n = 0;
	end = consume_until(p, STOP_LBRACE | (nested ? STOP_RBRACE : 0) | KEEP | KEEP_WS, &bad);
	if (end == CT_RBRACE)
		return FALSE;
	if (end != CT_LBRACE)
		return TRUE;	/* EOF */
	if (bad || p->oom || !parse_group(p, &list)) {
		consume_until(p, STOP_RBRACE, NULL);
		return TRUE;
	}
	maybe_reset_arena(p);
	p->b.n = 0;
	p->b.slen = 0;
	parse_decls(p, TRUE);
	if (list)
		p->rules_seen = TRUE;
	add_rule(p, list);
	return TRUE;
}

static void
parse_import(parser *p, XP_Bool nested)
{
	css1_tok *t;
	char *rel = NULL, *abs;
	int32 i = 0;
	XP_Bool bad = FALSE;
	int end;

	p->n = 0;
	end = consume_until(p, STOP_SEMI | STOP_LBRACE | (nested ? STOP_RBRACE : 0) | KEEP, &bad);
	if (end == CT_LBRACE) {
		consume_until(p, STOP_RBRACE, NULL);
		return;
	}
	if (end == CT_RBRACE) {
		css1_tok rb;

		XP_MEMSET(&rb, 0, sizeof rb);
		rb.type = CT_RBRACE;
		css1_lex_unget(&p->lx, &rb);
		return;
	}
	if (nested || p->rules_seen || bad || p->oom || p->n == 0)
		return;
	t = p->toks;
	if (t[0].type == CT_STRING || t[0].type == CT_URL) {
		rel = CSS1_TEXT(&p->lx, t[0].text);
		i = 1;
	} else if (t[0].type == CT_FUNCTION && !css1_strcasecmp(CSS1_TEXT(&p->lx, t[0].text), "url") &&
			   p->n >= 3 && t[1].type == CT_STRING && t[2].type == CT_RPAREN) {
		rel = CSS1_TEXT(&p->lx, t[1].text);
		i = 3;
	} else {
		return;
	}
	if (p->sheet->nimports >= MAX_IMPORTS || !mq_list(&p->lx, t + i, p->n - i, p->media))
		return;
	abs = p->resolve && p->base ? (*p->resolve)(p->base, rel) : XP_STRDUP(rel);
	if (!abs)
		return;
	p->sheet->import_url[p->sheet->nimports++] = abs;
}

/* An at-rule, whose name is in t. */
static void
parse_at(parser *p, const css1_tok *at, XP_Bool nested)
{
	const char *name = CSS1_TEXT(&p->lx, at->text);
	int end;
	XP_Bool bad = FALSE;

	if (!css1_strcasecmp(name, "import")) {
		parse_import(p, nested);
		return;
	}
	if (!css1_strcasecmp(name, "media")) {
		p->n = 0;
		end = consume_until(p, STOP_SEMI | STOP_LBRACE | (nested ? STOP_RBRACE : 0) | KEEP, &bad);
		if (end == CT_LBRACE) {
			if (!bad && !p->oom && p->media_depth < MAX_MEDIA_NEST &&
				mq_list(&p->lx, p->toks, p->n, p->media)) {
				p->rules_seen = TRUE;
				p->media_depth++;
				parse_rules(p, TRUE);
				p->media_depth--;
			} else {
				consume_until(p, STOP_RBRACE, NULL);
			}
			return;
		}
	} else {
		/* @charset, @font-face, @page, @keyframes...: dropped */
		end = consume_until(p, STOP_SEMI | STOP_LBRACE | (nested ? STOP_RBRACE : 0), NULL);
		if (end == CT_LBRACE) {
			consume_until(p, STOP_RBRACE, NULL);
			return;
		}
	}
	if (end == CT_RBRACE) {
		css1_tok rb;

		XP_MEMSET(&rb, 0, sizeof rb);
		rb.type = CT_RBRACE;
		css1_lex_unget(&p->lx, &rb);
	}
}

/* A list of rules, up to the end or (nested) the '}' that closes the
 * @media block.
 */
static void
parse_rules(parser *p, XP_Bool nested)
{
	css1_tok t;

	for (;;) {
		if (p->oom || p->lx.oom)
			return;
		maybe_reset_arena(p);
		css1_lex_next(&p->lx, &t);
		switch (t.type) {
		case CT_EOF:
			return;
		case CT_RBRACE:
			if (nested)
				return;
			break;
		case CT_WS: case CT_CDO: case CT_CDC:
			continue;
		case CT_AT:
			parse_at(p, &t, nested);
			continue;
		default:
			break;
		}
		css1_lex_unget(&p->lx, &t);
		if (!parse_qualified(p, nested))
			return;
	}
}

static void
parser_init(parser *p, const char *buf, int32 len, char *base, CSS1_ResolveFn resolve,
	const CSS1_Media *media)
{
	XP_MEMSET(p, 0, sizeof *p);
	css1_lex_init(&p->lx, buf, len);
	p->base = base;
	p->resolve = resolve;
	p->media = media;
}

static void
parser_free(parser *p)
{
	css1_lex_free(&p->lx);
	XP_FREEIF(p->toks);
	XP_FREEIF(p->b.d);
	XP_FREEIF(p->b.s);
}

CSS1_Sheet *
CSS1_ParseSheet(const char *buf, int32 len, char *base_url, CSS1_ResolveFn resolve,
	const CSS1_Media *media)
{
	parser p;
	CSS1_Sheet *sheet = XP_NEW_ZAP(CSS1_Sheet);

	if (!sheet)
		return NULL;
	sheet->lastp = &sheet->first;
	parser_init(&p, buf ? buf : "", buf ? len : 0, base_url, resolve, media);
	p.sheet = sheet;
	parse_rules(&p, FALSE);
	if (p.oom || p.lx.oom || p.b.oom) {
		CSS1_FreeSheet(sheet);
		sheet = NULL;
	}
	parser_free(&p);
	return sheet;
}

void
CSS1_FreeSheet(CSS1_Sheet *sheet)
{
	int32 i;

	if (!sheet)
		return;
	for (i = 0; i < sheet->nimports; i++) {
		XP_FREE(sheet->import_url[i]);
		CSS1_FreeSheet(sheet->import[i]);
	}
	sels_free(sheet->first);
	XP_FREE(sheet);
}

int32
CSS1_ImportCount(CSS1_Sheet *sheet)
{
	return sheet ? sheet->nimports : 0;
}

const char *
CSS1_ImportURL(CSS1_Sheet *sheet, int32 i)
{
	if (!sheet || i < 0 || i >= sheet->nimports)
		return NULL;
	return sheet->import_url[i];
}

void
CSS1_SetImport(CSS1_Sheet *sheet, int32 i, CSS1_Sheet *child)
{
	if (!sheet || i < 0 || i >= sheet->nimports) {
		CSS1_FreeSheet(child);
		return;
	}
	CSS1_FreeSheet(sheet->import[i]);
	sheet->import[i] = child;
}

/* ---- the document's sheets ---- */

static uint32
hash(const char *s, int32 len)
{
	uint32 h = 0;
	int32 i;

	for (i = 0; i < len; i++)
		h = h * 31 + (unsigned char)s[i];
	return h % NBUCKETS;
}

CSS1_Sheets *
CSS1_NewSheets(void)
{
	return XP_NEW_ZAP(CSS1_Sheets);
}

void
CSS1_FreeSheets(CSS1_Sheets *sheets)
{
	int32 i;

	if (!sheets)
		return;
	for (i = 0; i < sheets->nsheets; i++)
		CSS1_FreeSheet(sheets->sheets[i]);
	for (i = 0; i < sheets->nattrs; i++)
		XP_FREE(sheets->attr_names[i]);
	XP_FREEIF(sheets->attr_names);
	XP_FREEIF(sheets->sheets);
	XP_FREEIF(sheets->match);
	XP_FREE(sheets);
}

static void
add_attr_name(CSS1_Sheets *sheets, const char *name)
{
	int32 i;
	char *copy;

	for (i = 0; i < sheets->nattrs; i++)
		if (!XP_STRCMP(sheets->attr_names[i], name))
			return;
	if (sheets->nattrs >= sheets->asize) {
		int32 size = sheets->asize ? sheets->asize * 2 : 4;
		char **na = (char **)XP_REALLOC(sheets->attr_names, size * sizeof *na);

		if (!na)
			return;
		sheets->attr_names = na;
		sheets->asize = size;
	}
	copy = XP_STRDUP(name);
	if (copy)
		sheets->attr_names[sheets->nattrs++] = copy;
}

static void
index_sheet(CSS1_Sheets *sheets, CSS1_Sheet *sheet)
{
	css1_sel *s;
	int32 i;

	for (i = 0; i < sheet->nimports; i++)
		if (sheet->import[i])
			index_sheet(sheets, sheet->import[i]);
	for (s = sheet->first; s; s = s->next) {
		css1_comp *c = &s->comp[0];
		css1_sel **head;

		s->order = sheets->order++;
		sheets->pseudos |= s->pseudo;
		for (i = 0; i < s->ncomp; i++) {
			const char *a = s->comp[i].attrs;

			if (s->comp[i].comb == CB_NEXT || s->comp[i].comb == CB_SUB)
				sheets->siblings = TRUE;
			while (a && *a) {
				const char *value = a + 2 + XP_STRLEN(a + 2) + 1;

				add_attr_name(sheets, a + 2);
				a = value + XP_STRLEN(value) + 1;
			}
		}
		if (c->id) {
			s->ikey = c->id;
			head = &sheets->idx[IX_ID][hash(c->id, XP_STRLEN(c->id))];
		} else if (c->cls) {
			s->ikey = c->cls;
			head = &sheets->idx[IX_CLASS][hash(c->cls, XP_STRLEN(c->cls))];
		} else if (c->tag) {
			s->ikey = c->tag;
			head = &sheets->idx[IX_TAG][hash(c->tag, XP_STRLEN(c->tag))];
		} else {
			s->ikey = NULL;
			head = &sheets->any;
		}
		s->inext = *head;
		*head = s;
	}
}

void
CSS1_AddSheet(CSS1_Sheets *sheets, CSS1_Sheet *sheet)
{
	if (!sheet)
		return;
	if (!sheets) {
		CSS1_FreeSheet(sheet);
		return;
	}
	if (sheets->nsheets >= sheets->ssize) {
		int32 size = sheets->ssize ? sheets->ssize * 2 : 4;
		CSS1_Sheet **ns = (CSS1_Sheet **)XP_REALLOC(sheets->sheets, size * sizeof *ns);

		if (!ns) {
			CSS1_FreeSheet(sheet);
			return;
		}
		sheets->sheets = ns;
		sheets->ssize = size;
	}
	sheets->sheets[sheets->nsheets++] = sheet;
	index_sheet(sheets, sheet);
}

/* ---- the cascade ---- */

#define IS_SPACE(c)	((c) == ' ' || (c) == '\t' || (c) == '\n' || (c) == '\r' || (c) == '\f')

/* HTML 4 attributes whose values are compared ignoring case, as the HTML
 * spec's list says, for [a=v] without a flag */
static const char *const ci_attrs[] = {
	"accept", "accept-charset", "align", "alink", "axis", "bgcolor", "charset",
	"checked", "clear", "codetype", "color", "compact", "declare", "defer",
	"dir", "direction", "disabled", "enctype", "face", "frame", "hreflang",
	"http-equiv", "lang", "language", "link", "media", "method", "multiple",
	"nohref", "noresize", "noshade", "nowrap", "readonly", "rel", "rev",
	"rules", "scope", "scrolling", "selected", "shape", "target", "text",
	"type", "valign", "valuetype", "vlink", NULL
};

static XP_Bool
value_eq(const char *a, const char *b, int32 len, XP_Bool ci)
{
	return ci ? !css1_strncasecmp(a, b, len) : !XP_STRNCMP(a, b, len);
}

/* An attribute selector (op, flag, name, value) against a tag's
 * "name\0value\0...\0" list. */
static XP_Bool
attr_matches(char op, char flag, const char *name, const char *value, const char *attrs)
{
	const char *v = NULL;
	int32 vlen, len;
	XP_Bool ci = flag == 'i';

	while (attrs && *attrs) {
		const char *av = attrs + XP_STRLEN(attrs) + 1;

		if (!XP_STRCMP(attrs, name)) {
			v = av;
			break;
		}
		attrs = av + XP_STRLEN(av) + 1;
	}
	if (!v)
		return FALSE;
	if (op == AO_EXISTS)
		return TRUE;
	if (flag == '-') {
		const char *const *p;

		for (p = ci_attrs; *p; p++)
			if (!XP_STRCMP(*p, name)) {
				ci = TRUE;
				break;
			}
	}
	vlen = XP_STRLEN(v);
	len = XP_STRLEN(value);
	switch (op) {
	case '=':
		return vlen == len && value_eq(v, value, len, ci);
	case '|':
		return vlen >= len && value_eq(v, value, len, ci) && (vlen == len || v[len] == '-');
	case '^':
		return len && vlen >= len && value_eq(v, value, len, ci);
	case '$':
		return len && vlen >= len && value_eq(v + vlen - len, value, len, ci);
	case '*':
		if (!len)
			return FALSE;
		for (; vlen >= len; v++, vlen--)
			if (value_eq(v, value, len, ci))
				return TRUE;
		return FALSE;
	case '~':
		if (!len)
			return FALSE;
		for (;;) {
			const char *e;
			int32 k;

			while (IS_SPACE(*v))
				v++;
			if (!*v)
				return FALSE;
			for (e = v; *e && !IS_SPACE(*e); e++)
				;
			if (e - v == len && value_eq(v, value, len, ci))
				return TRUE;
			/* a space in the value can't match a single word */
			for (k = 0; k < len; k++)
				if (IS_SPACE(value[k]))
					return FALSE;
			v = e;
		}
	default:
		return FALSE;
	}
}

static XP_Bool
has_class(const char *list, const char *cls)
{
	int32 len = XP_STRLEN(cls);

	if (!list)
		return FALSE;
	for (;;) {
		const char *e;

		while (IS_SPACE(*list))
			list++;
		if (!*list)
			return FALSE;
		for (e = list; *e && !IS_SPACE(*e); e++)
			;
		if (e - list == len && !XP_STRNCMP(list, cls, len))
			return TRUE;
		list = e;
	}
}

static XP_Bool
comp_matches(const css1_comp *c, const TagStruct *tag)
{
	const char *cls;

	if (c->tag && (!tag->name || css1_strcasecmp(c->tag, tag->name)))
		return FALSE;
	if (c->id && (!tag->id || XP_STRCMP(c->id, tag->id)))
		return FALSE;
	switch (c->pclass) {
	case PC_LINK:
		if (tag->link_state != CSS1_LINK)
			return FALSE;
		break;
	case PC_VISITED:
		if (tag->link_state != CSS1_VISITED)
			return FALSE;
		break;
	case PC_NEVER:
		return FALSE;
	default:
		break;
	}
	if (c->cls)
		for (cls = c->cls; *cls; cls += XP_STRLEN(cls) + 1)
			if (!has_class(tag->class_name, cls))
				return FALSE;
	if (c->attrs) {
		const char *a = c->attrs;

		while (*a) {
			const char *name = a + 2, *value = name + XP_STRLEN(name) + 1;

			if (!attr_matches(a[0], a[1], name, value, tag->attrs))
				return FALSE;
			a = value + XP_STRLEN(value) + 1;
		}
	}
	return TRUE;
}

/* The element at a place in the tree: the tag at level of the stack
 * (0 = the top) when sib < 0, else the sib'th element before it with
 * the same parent (0 = the one just before). */
static TagStruct *
tag_at(StyleAndTagStack *stack, int32 level, int32 sib)
{
	return sib < 0 ? STYLESTACK_GetTagByIndex(stack, level) :
		STYLESTACK_GetSiblingByIndex(stack, level, sib);
}

/* comp[k], already matched by the element at (level, sib) (see tag_at),
 * and the compounds left of it. Descendant and '~' combinators try each
 * candidate in turn, backtracking if the rest fails. An earlier
 * sibling's ancestors are those of the stack's tag at level. */
static XP_Bool
match_from(const css1_sel *s, int32 k, StyleAndTagStack *stack, int32 level, int32 sib)
{
	for (;;) {
		TagStruct *t;
		uint8 comb;

		if (k + 1 >= s->ncomp)
			return TRUE;
		comb = s->comp[k].comb;
		if (comb == CB_DESC || comb == CB_SUB) {
			for (;;) {
				if (comb == CB_DESC) {
					level++;
					sib = -1;
				} else {
					sib++;
				}
				t = tag_at(stack, level, sib);
				if (!t)
					return FALSE;
				if (comp_matches(&s->comp[k + 1], t) && match_from(s, k + 1, stack, level, sib))
					return TRUE;
			}
		}
		if (comb == CB_CHILD) {
			level++;
			sib = -1;
		} else {
			sib++;	/* CB_NEXT */
		}
		t = tag_at(stack, level, sib);
		if (!t || !comp_matches(&s->comp[k + 1], t))
			return FALSE;
		k++;
	}
}

static XP_Bool
sel_matches(const css1_sel *s, StyleAndTagStack *stack, const TagStruct *tag)
{
	return comp_matches(&s->comp[0], tag) && match_from(s, 0, stack, 0, -1);
}

static void
add_match(CSS1_Sheets *sheets, int32 *n, css1_sel *s)
{
	if (*n >= sheets->msize) {
		int32 size = sheets->msize ? sheets->msize * 2 : 32;
		css1_sel **nm = (css1_sel **)XP_REALLOC(sheets->match, size * sizeof *nm);

		if (!nm)
			return;
		sheets->match = nm;
		sheets->msize = size;
	}
	sheets->match[(*n)++] = s;
}

static void
try_bucket(CSS1_Sheets *sheets, int32 *n, css1_sel *s, const char *key, int32 len,
	StyleAndTagStack *stack, const TagStruct *tag, int pseudo)
{
	for (; s; s = s->inext)
		if (s->pseudo == pseudo &&
			(!key || ((int32)XP_STRLEN(s->ikey) == len && !XP_STRNCMP(s->ikey, key, len))) &&
			sel_matches(s, stack, tag))
			add_match(sheets, n, s);
}

static int
by_order(const void *a, const void *b)
{
	int32 x = (*(css1_sel *const *)a)->order, y = (*(css1_sel *const *)b)->order;

	return x < y ? -1 : x > y;
}

/* Finds the rules for pseudo-element pseudo (0 for the element itself)
 * of the tag on top of stack, in sheets->match in cascade order: the
 * count. */
static int32
find_matches(CSS1_Sheets *sheets, StyleAndTagStack *stack, const TagStruct *tag, int pseudo)
{
	int32 n = 0, i;

	if (tag->id)
		try_bucket(sheets, &n, sheets->idx[IX_ID][hash(tag->id, XP_STRLEN(tag->id))],
				   tag->id, XP_STRLEN(tag->id), stack, tag, pseudo);
	if (tag->class_name) {
		const char *c = tag->class_name;

		for (;;) {
			const char *e;

			while (IS_SPACE(*c))
				c++;
			if (!*c)
				break;
			for (e = c; *e && !IS_SPACE(*e); e++)
				;
			try_bucket(sheets, &n, sheets->idx[IX_CLASS][hash(c, e - c)], c, e - c, stack, tag,
					   pseudo);
			c = e;
		}
	}
	if (tag->name) {
		char lower[32];
		int32 len = XP_STRLEN(tag->name);

		if (len < (int32)sizeof lower) {
			for (i = 0; i <= len; i++) {
				char ch = tag->name[i];

				lower[i] = ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
			}
			try_bucket(sheets, &n, sheets->idx[IX_TAG][hash(lower, len)], lower, len, stack, tag,
					   pseudo);
		}
	}
	try_bucket(sheets, &n, sheets->any, NULL, 0, stack, tag, pseudo);
	if (n > 1)
		XP_QSORT(sheets->match, n, sizeof *sheets->match, by_order);
	return n;
}

/* The properties CSS 2.2 sections 5.12.1 and 5.12.2 allow on
 * :first-line; :first-letter also takes float, margins, padding and
 * borders. */
static XP_Bool
pseudo_allows(int pseudo, const char *key)
{
	static const char *const line_keys[] = {
		"backgroundAttachment", "backgroundColor", "backgroundImage",
		"backgroundPosition", "backgroundRepeat", "clear", "color", "fontFamily",
		"fontSize", "fontStyle", "fontVariant", "fontWeight", "letterSpacing",
		"lineHeight", "textDecoration", "textTransform", "verticalAlign",
		"wordSpacing", NULL
	};
	int i;

	for (i = 0; line_keys[i]; i++)
		if (!XP_STRCMP(key, line_keys[i]))
			return TRUE;
	return pseudo == CSS1_FIRST_LETTER &&
		(!XP_STRCMP(key, "align") || !XP_STRNCMP(key, "margin", 6) ||
		 !XP_STRNCMP(key, "padding", 7) || !XP_STRNCMP(key, "border", 6));
}

static void
apply_matches(CSS1_Sheets *sheets, int32 n, StyleStruct *style, int pseudo)
{
	int32 i, j;

	for (i = 0; i < n; i++) {
		css1_sel *s = sheets->match[i];

		if (i > 0 && s == sheets->match[i - 1])
			continue;	/* found under two classes */
		for (j = 0; j < s->decls->n; j++) {
			css1_decl *d = &s->decls->d[j];

			if (pseudo && !pseudo_allows(pseudo, d->key))
				continue;
			STYLESTRUCT_SetString(style, (char *)d->key, (char *)d->val,
								  s->spec | (d->imp ? CSS1_PRIO_IMPORTANT : 0));
		}
	}
}

void
CSS1_Cascade(CSS1_Sheets *sheets, StyleAndTagStack *stack)
{
	TagStruct *tag;
	StyleStruct *style;
	int32 n;

	if (!sheets || !stack || !(tag = STYLESTACK_GetTagByIndex(stack, 0)) ||
		!(style = STYLESTACK_GetStyleByIndex(stack, 0)))
		return;
	/* a pseudo-element's box (named "::..."): styled by CSS1_CascadePseudo */
	if (tag->name && tag->name[0] == ':')
		return;
	n = find_matches(sheets, stack, tag, 0);
	apply_matches(sheets, n, style, 0);
}

char **
CSS1_SheetAttrNames(CSS1_Sheets *sheets, int32 *n)
{
	*n = sheets ? sheets->nattrs : 0;
	return sheets ? sheets->attr_names : NULL;
}

int
CSS1_SheetPseudos(CSS1_Sheets *sheets)
{
	return sheets ? sheets->pseudos : 0;
}

XP_Bool
CSS1_SheetSiblings(CSS1_Sheets *sheets)
{
	return sheets ? sheets->siblings : FALSE;
}

XP_Bool
CSS1_CascadePseudo(CSS1_Sheets *sheets, StyleAndTagStack *stack, int pseudo, StyleStruct *style)
{
	TagStruct *tag;
	int32 n;

	if (!sheets || !(sheets->pseudos & pseudo) || !stack || !style ||
		!(tag = STYLESTACK_GetTagByIndex(stack, 0)))
		return FALSE;
	n = find_matches(sheets, stack, tag, pseudo);
	apply_matches(sheets, n, style, pseudo);
	return STYLESTRUCT_Count(style) != 0;
}

void
CSS1_CopyStyle(StyleStruct *from, StyleStruct *to)
{
	const char *key;
	int32 i;

	if (!from || !to)
		return;
	for (i = 0; (key = CSS1_KeyName(i)) != NULL; i++) {
		char *v = STYLESTRUCT_GetString(from, (char *)key);

		if (v) {
			STYLESTRUCT_SetString(to, (char *)key, v, CSS1_PRIO_IMPORTANT);
			XP_FREE(v);
		}
	}
}

void
CSS1_ApplyStyleAttribute(StyleStruct *style, const char *buf, int32 len, char *base_url,
	CSS1_ResolveFn resolve)
{
	parser p;
	int32 i;

	if (!style || !buf)
		return;
	parser_init(&p, buf, len, base_url, resolve, NULL);
	parse_decls(&p, FALSE);
	if (!p.b.oom)
		for (i = 0; i < p.b.n; i++)
			STYLESTRUCT_SetString(style, (char *)p.b.d[i].key, p.b.s + p.b.d[i].val,
								  CSS1_PRIO_STYLEATTR | (p.b.d[i].imp ? CSS1_PRIO_IMPORTANT : 0));
	parser_free(&p);
}
