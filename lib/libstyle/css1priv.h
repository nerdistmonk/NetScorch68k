/* css1priv.h --- internals shared by css1tok.c, css1prop.c and css1.c. */
#ifndef CSS1PRIV_H
#define CSS1PRIV_H

#include "css1.h"

/* Token types, as in CSS Syntax 3 section 4. */
enum {
	CT_EOF, CT_WS, CT_IDENT, CT_FUNCTION, CT_AT, CT_HASH, CT_STRING,
	CT_BADSTRING, CT_URL, CT_BADURL, CT_DELIM, CT_NUMBER, CT_PERCENT,
	CT_DIMENSION, CT_CDO, CT_CDC, CT_COLON, CT_SEMI, CT_COMMA, CT_LBRACK,
	CT_RBRACK, CT_LPAREN, CT_RPAREN, CT_LBRACE, CT_RBRACE
};

/* CT_HASH flag: the name would be a valid identifier (an ID selector). */
#define CTF_ID		1
/* CT_NUMBER/PERCENT/DIMENSION flag: an integer (no '.' or exponent). */
#define CTF_INT		2

typedef struct {
	uint8 type;
	uint8 flags;
	char delim;		/* CT_DELIM */
	int32 text;		/* arena offset of the decoded name, string or URL,
					 * or of a number's text */
	int32 unit;		/* CT_DIMENSION: arena offset of the unit */
} css1_tok;

typedef struct {
	const char *p, *end;
	char *arena;		/* token text, NUL-terminated strings */
	int32 alen, asize;
	XP_Bool oom;
	XP_Bool has_back;
	css1_tok back;
} css1_lexer;

#define CSS1_TEXT(lx, off)	((lx)->arena + (off))

extern void css1_lex_init(css1_lexer *lx, const char *buf, int32 len);
extern void css1_lex_free(css1_lexer *lx);
extern void css1_lex_next(css1_lexer *lx, css1_tok *t);
extern void css1_lex_unget(css1_lexer *lx, const css1_tok *t);
/* Forgets all token text; only when no pushed-back token has any. */
extern void css1_lex_reset_arena(css1_lexer *lx);

/* Declarations collected for one rule or style attribute. */
typedef struct {
	const char *key;	/* the name layout reads (laystyle.h) */
	int32 val;			/* offset in the builder's string buffer */
	XP_Bool imp;
} css1_bdecl;

typedef struct {
	css1_bdecl *d;
	int32 n, size;
	char *s;
	int32 slen, ssize;
	XP_Bool oom;
} css1_builder;

/* Parses one declaration's value (CT_WS tokens dropped, !important
 * already taken off) into b. FALSE, with b unchanged, if the property is
 * unknown or the value invalid.
 */
extern XP_Bool css1_declaration(css1_builder *b, css1_lexer *lx,
	const char *name, css1_tok *toks, int32 n, XP_Bool imp,
	char *base, CSS1_ResolveFn resolve);

extern int css1_strcasecmp(const char *a, const char *b);
extern int css1_strncasecmp(const char *a, const char *b, int32 n);

#endif /* CSS1PRIV_H */
