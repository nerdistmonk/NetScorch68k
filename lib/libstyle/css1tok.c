/* css1tok.c --- the CSS tokenizer (CSS Syntax 3 section 4, which is CSS 2.2
 * section 4.1.1 made precise). Comments are dropped; \r, \f and \r\n count
 * as newlines. Decoded token text goes in the lexer's arena.
 */
#include "css1priv.h"

#define IS_NL(c)	((c) == '\n' || (c) == '\r' || (c) == '\f')
#define IS_WS(c)	((c) == ' ' || (c) == '\t' || IS_NL(c))
#define IS_DIGIT(c)	((c) >= '0' && (c) <= '9')
#define IS_HEX(c)	(IS_DIGIT(c) || ((c) >= 'a' && (c) <= 'f') || ((c) >= 'A' && (c) <= 'F'))
#define IS_LETTER(c) (((c) >= 'a' && (c) <= 'z') || ((c) >= 'A' && (c) <= 'Z'))
#define IS_NAMESTART(c) (IS_LETTER(c) || (c) == '_' || (unsigned char)(c) >= 0x80)
#define IS_NAME(c)	(IS_NAMESTART(c) || IS_DIGIT(c) || (c) == '-')

int
css1_strcasecmp(const char *a, const char *b)
{
	for (;; a++, b++) {
		int ca = (unsigned char)*a, cb = (unsigned char)*b;

		if (ca >= 'A' && ca <= 'Z')
			ca += 'a' - 'A';
		if (cb >= 'A' && cb <= 'Z')
			cb += 'a' - 'A';
		if (ca != cb)
			return ca - cb;
		if (!ca)
			return 0;
	}
}

int
css1_strncasecmp(const char *a, const char *b, int32 n)
{
	for (; n > 0; a++, b++, n--) {
		int ca = (unsigned char)*a, cb = (unsigned char)*b;

		if (ca >= 'A' && ca <= 'Z')
			ca += 'a' - 'A';
		if (cb >= 'A' && cb <= 'Z')
			cb += 'a' - 'A';
		if (ca != cb)
			return ca - cb;
		if (!ca)
			return 0;
	}
	return 0;
}

void
css1_lex_init(css1_lexer *lx, const char *buf, int32 len)
{
	XP_MEMSET(lx, 0, sizeof *lx);
	lx->p = buf;
	lx->end = buf + len;
}

void
css1_lex_free(css1_lexer *lx)
{
	XP_FREEIF(lx->arena);
	lx->arena = NULL;
	lx->alen = lx->asize = 0;
}

void
css1_lex_reset_arena(css1_lexer *lx)
{
	lx->alen = 0;
}

void
css1_lex_unget(css1_lexer *lx, const css1_tok *t)
{
	XP_ASSERT(!lx->has_back);
	lx->back = *t;
	lx->has_back = TRUE;
}

static void
lex_putc(css1_lexer *lx, int c)
{
	if (lx->alen + 1 >= lx->asize) {
		int32 size = lx->asize ? lx->asize * 2 : 256;
		char *a = (char *)XP_REALLOC(lx->arena, size);

		if (!a) {
			lx->oom = TRUE;
			return;
		}
		lx->arena = a;
		lx->asize = size;
	}
	lx->arena[lx->alen++] = (char)c;
}

/* Appends a code point: one byte below 0x80, else UTF-8. */
static void
lex_putcp(css1_lexer *lx, uint32 cp)
{
	if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
		cp = 0xFFFD;
	if (cp < 0x80) {
		lex_putc(lx, (int)cp);
	} else if (cp < 0x800) {
		lex_putc(lx, (int)(0xC0 | (cp >> 6)));
		lex_putc(lx, (int)(0x80 | (cp & 0x3F)));
	} else if (cp < 0x10000) {
		lex_putc(lx, (int)(0xE0 | (cp >> 12)));
		lex_putc(lx, (int)(0x80 | ((cp >> 6) & 0x3F)));
		lex_putc(lx, (int)(0x80 | (cp & 0x3F)));
	} else {
		lex_putc(lx, (int)(0xF0 | (cp >> 18)));
		lex_putc(lx, (int)(0x80 | ((cp >> 12) & 0x3F)));
		lex_putc(lx, (int)(0x80 | ((cp >> 6) & 0x3F)));
		lex_putc(lx, (int)(0x80 | (cp & 0x3F)));
	}
}

/* Starts a string in the arena, returning its offset. */
static int32
lex_begin(css1_lexer *lx)
{
	return lx->alen;
}

static void
lex_end(css1_lexer *lx)
{
	lex_putc(lx, 0);
}

static int
peek(css1_lexer *lx, int i)
{
	return lx->p + i < lx->end ? (unsigned char)lx->p[i] : -1;
}

static XP_Bool
valid_escape(int c1, int c2)
{
	return c1 == '\\' && c2 != -1 && !IS_NL(c2);
}

static XP_Bool
starts_ident(int c1, int c2, int c3)
{
	if (c1 == '-')
		return (c2 != -1 && IS_NAMESTART(c2)) || c2 == '-' || valid_escape(c2, c3);
	if (c1 != -1 && IS_NAMESTART(c1))
		return TRUE;
	return valid_escape(c1, c2);
}

static XP_Bool
starts_number(int c1, int c2, int c3)
{
	if (c1 == '+' || c1 == '-')
		return IS_DIGIT(c2) || (c2 == '.' && IS_DIGIT(c3));
	if (c1 == '.')
		return IS_DIGIT(c2);
	return IS_DIGIT(c1);
}

/* After a backslash known to start a valid escape (p points past it). */
static uint32
consume_escape(css1_lexer *lx)
{
	uint32 cp = 0;
	int n = 0;

	if (lx->p >= lx->end)
		return 0xFFFD;
	if (!IS_HEX(*lx->p))
		return (unsigned char)*lx->p++;
	while (n < 6 && lx->p < lx->end && IS_HEX(*lx->p)) {
		int c = *lx->p++;

		cp = cp * 16 + (IS_DIGIT(c) ? c - '0' : (c | 0x20) - 'a' + 10);
		n++;
	}
	if (lx->p < lx->end && IS_WS(*lx->p)) {
		if (lx->p[0] == '\r' && lx->p + 1 < lx->end && lx->p[1] == '\n')
			lx->p++;
		lx->p++;
	}
	return cp;
}

static void
consume_name(css1_lexer *lx)
{
	while (lx->p < lx->end) {
		int c = (unsigned char)*lx->p;

		if (IS_NAME(c)) {
			lex_putc(lx, c);
			lx->p++;
		} else if (valid_escape(c, peek(lx, 1))) {
			lx->p++;
			lex_putcp(lx, consume_escape(lx));
		} else {
			break;
		}
	}
}

static void
consume_string(css1_lexer *lx, css1_tok *t, int quote)
{
	t->type = CT_STRING;
	t->text = lex_begin(lx);
	while (lx->p < lx->end) {
		int c = (unsigned char)*lx->p;

		if (c == quote) {
			lx->p++;
			break;
		}
		if (IS_NL(c)) {
			/* not consumed: it ends the bad string */
			t->type = CT_BADSTRING;
			break;
		}
		lx->p++;
		if (c == '\\') {
			if (lx->p >= lx->end)
				break;
			if (IS_NL(*lx->p)) {
				if (lx->p[0] == '\r' && lx->p + 1 < lx->end && lx->p[1] == '\n')
					lx->p++;
				lx->p++;
			} else {
				lex_putcp(lx, consume_escape(lx));
			}
			continue;
		}
		lex_putc(lx, c);
	}
	lex_end(lx);
}

static void
consume_bad_url(css1_lexer *lx)
{
	while (lx->p < lx->end) {
		int c = (unsigned char)*lx->p++;

		if (c == ')')
			return;
		if (valid_escape(c, peek(lx, 0)))
			(void)consume_escape(lx);
	}
}

/* url( with an unquoted argument: p is past the "(" and any whitespace. */
static void
consume_url(css1_lexer *lx, css1_tok *t)
{
	t->type = CT_URL;
	t->text = lex_begin(lx);
	while (lx->p < lx->end) {
		int c = (unsigned char)*lx->p++;

		if (c == ')')
			break;
		if (IS_WS(c)) {
			while (lx->p < lx->end && IS_WS(*lx->p))
				lx->p++;
			if (lx->p >= lx->end)
				break;
			if (*lx->p == ')') {
				lx->p++;
				break;
			}
			consume_bad_url(lx);
			t->type = CT_BADURL;
			break;
		}
		if (c == '"' || c == '\'' || c == '(' || c < 0x20 || c == 0x7F) {
			consume_bad_url(lx);
			t->type = CT_BADURL;
			break;
		}
		if (c == '\\') {
			if (valid_escape(c, peek(lx, 0))) {
				lex_putcp(lx, consume_escape(lx));
				continue;
			}
			consume_bad_url(lx);
			t->type = CT_BADURL;
			break;
		}
		lex_putc(lx, c);
	}
	lex_end(lx);
}

static void
consume_ident_like(css1_lexer *lx, css1_tok *t)
{
	t->type = CT_IDENT;
	t->text = lex_begin(lx);
	consume_name(lx);
	lex_end(lx);
	if (peek(lx, 0) != '(')
		return;
	lx->p++;
	t->type = CT_FUNCTION;
	if (!css1_strcasecmp(CSS1_TEXT(lx, t->text), "url")) {
		const char *q = lx->p;

		while (q < lx->end && IS_WS(*q))
			q++;
		if (q >= lx->end || (*q != '"' && *q != '\'')) {
			lx->p = q;
			consume_url(lx, t);
		}
		/* else url("...") is a function with a string argument */
	}
}

static void
consume_numeric(css1_lexer *lx, css1_tok *t)
{
	t->type = CT_NUMBER;
	t->flags = CTF_INT;
	t->text = lex_begin(lx);
	if (*lx->p == '+')
		lx->p++;
	else if (*lx->p == '-')
		lex_putc(lx, *lx->p++);
	while (lx->p < lx->end && IS_DIGIT(*lx->p))
		lex_putc(lx, *lx->p++);
	if (peek(lx, 0) == '.' && IS_DIGIT(peek(lx, 1))) {
		t->flags = 0;
		lex_putc(lx, *lx->p++);
		while (lx->p < lx->end && IS_DIGIT(*lx->p))
			lex_putc(lx, *lx->p++);
	}
	if ((peek(lx, 0) == 'e' || peek(lx, 0) == 'E') &&
		(IS_DIGIT(peek(lx, 1)) ||
		 ((peek(lx, 1) == '+' || peek(lx, 1) == '-') && IS_DIGIT(peek(lx, 2))))) {
		t->flags = 0;
		lex_putc(lx, *lx->p++);
		lex_putc(lx, *lx->p++);
		while (lx->p < lx->end && IS_DIGIT(*lx->p))
			lex_putc(lx, *lx->p++);
	}
	lex_end(lx);
	if (starts_ident(peek(lx, 0), peek(lx, 1), peek(lx, 2))) {
		t->type = CT_DIMENSION;
		t->unit = lex_begin(lx);
		consume_name(lx);
		lex_end(lx);
	} else if (peek(lx, 0) == '%') {
		lx->p++;
		t->type = CT_PERCENT;
	}
}

void
css1_lex_next(css1_lexer *lx, css1_tok *t)
{
	int c;

	if (lx->has_back) {
		*t = lx->back;
		lx->has_back = FALSE;
		return;
	}
	XP_MEMSET(t, 0, sizeof *t);

	/* comments */
	while (peek(lx, 0) == '/' && peek(lx, 1) == '*') {
		const char *q = lx->p + 2;

		while (q + 1 < lx->end && !(q[0] == '*' && q[1] == '/'))
			q++;
		lx->p = q + 1 < lx->end ? q + 2 : lx->end;
	}

	if (lx->p >= lx->end) {
		t->type = CT_EOF;
		return;
	}
	c = (unsigned char)*lx->p;

	if (IS_WS(c)) {
		while (lx->p < lx->end && IS_WS(*lx->p))
			lx->p++;
		t->type = CT_WS;
		return;
	}
	if (c == '"' || c == '\'') {
		lx->p++;
		consume_string(lx, t, c);
		return;
	}
	if (IS_DIGIT(c) || ((c == '+' || c == '.') && starts_number(c, peek(lx, 1), peek(lx, 2)))) {
		consume_numeric(lx, t);
		return;
	}
	if (c == '-') {
		if (starts_number(c, peek(lx, 1), peek(lx, 2))) {
			consume_numeric(lx, t);
			return;
		}
		if (peek(lx, 1) == '-' && peek(lx, 2) == '>') {
			lx->p += 3;
			t->type = CT_CDC;
			return;
		}
		if (starts_ident(c, peek(lx, 1), peek(lx, 2))) {
			consume_ident_like(lx, t);
			return;
		}
	}
	if (IS_NAMESTART(c) || valid_escape(c, peek(lx, 1))) {
		consume_ident_like(lx, t);
		return;
	}
	if (c == '#' && (IS_NAME(peek(lx, 1)) || valid_escape(peek(lx, 1), peek(lx, 2)))) {
		lx->p++;
		t->type = CT_HASH;
		if (starts_ident(peek(lx, 0), peek(lx, 1), peek(lx, 2)))
			t->flags = CTF_ID;
		t->text = lex_begin(lx);
		consume_name(lx);
		lex_end(lx);
		return;
	}
	if (c == '@' && starts_ident(peek(lx, 1), peek(lx, 2), peek(lx, 3))) {
		lx->p++;
		t->type = CT_AT;
		t->text = lex_begin(lx);
		consume_name(lx);
		lex_end(lx);
		return;
	}
	if (c == '<' && peek(lx, 1) == '!' && peek(lx, 2) == '-' && peek(lx, 3) == '-') {
		lx->p += 4;
		t->type = CT_CDO;
		return;
	}
	lx->p++;
	switch (c) {
	case ':': t->type = CT_COLON; break;
	case ';': t->type = CT_SEMI; break;
	case ',': t->type = CT_COMMA; break;
	case '[': t->type = CT_LBRACK; break;
	case ']': t->type = CT_RBRACK; break;
	case '(': t->type = CT_LPAREN; break;
	case ')': t->type = CT_RPAREN; break;
	case '{': t->type = CT_LBRACE; break;
	case '}': t->type = CT_RBRACE; break;
	default:
		t->type = CT_DELIM;
		t->delim = (char)c;
		break;
	}
}
