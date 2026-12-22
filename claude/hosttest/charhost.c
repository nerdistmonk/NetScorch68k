/*
 * charhost: checks lib/libi18n/macroman.c, which turns page text into
 * Mac Roman (and form text back). Run by check.sh; prints "charhost: all
 * N checks passed" or each failure.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "macroman.h"

static int checks, failures;

static void
show(const char *what, const unsigned char *s, long n)
{
	long i;

	printf("  %s:", what);
	for (i = 0; i < n; i++)
		printf(" %02X", s[i]);
	printf("\n");
}

static void
same(const char *what, const unsigned char *got, long gotlen,
	const char *want)
{
	long wantlen = (long)strlen(want);

	checks++;
	if (gotlen != wantlen || memcmp(got, want, (size_t)wantlen) != 0) {
		failures++;
		printf("charhost: FAILED: %s\n", what);
		show("got ", got, gotlen);
		show("want", (const unsigned char *)want, wantlen);
	}
}

static void
check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		failures++;
		printf("charhost: FAILED: %s\n", what);
	}
}

/* UTF-8 in one piece: the counting pass must agree with the output. */
static void
utf8(const char *in, const char *want)
{
	unsigned char out[256];
	long len = (long)strlen(in), used, n, n2;

	n = intl_utf8_to_macroman((const unsigned char *)in, len, NULL, &used);
	n2 = intl_utf8_to_macroman((const unsigned char *)in, len, out, &used);
	check(n == n2, in);
	same(in, out, n2, want);
}

/* UTF-8 fed in two pieces, cut at every point, keeping what a call
 * leaves over as the converter in fe_ccc.c does. */
static void
utf8_split(const char *in, const char *want)
{
	unsigned char buf[256], out[512];
	long len = (long)strlen(in), cut, held, used, n, total;
	char what[300];

	for (cut = 0; cut <= len; cut++) {
		memcpy(buf, in, (size_t)cut);
		n = intl_utf8_to_macroman(buf, cut, out, &used);
		held = cut - used;
		memmove(buf, buf + used, (size_t)held);
		memcpy(buf + held, in + cut, (size_t)(len - cut));
		total = n + intl_utf8_to_macroman(buf, held + len - cut,
			out + n, &used);
		snprintf(what, sizeof what, "split at %ld: %s", cut, in);
		same(what, out, total, want);
	}
}

static void
cp1252(const char *in, const char *want)
{
	unsigned char out[256];
	long len = (long)strlen(in), n;

	n = intl_cp1252_to_macroman((const unsigned char *)in, len, out);
	check(n == intl_cp1252_to_macroman((const unsigned char *)in, len,
		NULL), in);
	same(in, out, n, want);
}

static void
sb(int set, const char *in, const char *want)
{
	unsigned char out[256];
	long len = (long)strlen(in), n;

	n = intl_sb_to_macroman(set, (const unsigned char *)in, len, out);
	check(n == intl_sb_to_macroman(set, (const unsigned char *)in, len,
		NULL), in);
	same(in, out, n, want);
}

static void
to_sb(int set, const char *in, const char *want)
{
	unsigned char out[256];
	long len = (long)strlen(in), n;

	n = intl_macroman_to_sb(set, (const unsigned char *)in, len, out);
	check(n == intl_macroman_to_sb(set, (const unsigned char *)in, len,
		NULL), in);
	same(in, out, n, want);
}

static void
to_utf8(const char *in, const char *want)
{
	unsigned char out[256];
	long len = (long)strlen(in), n;

	n = intl_macroman_to_utf8((const unsigned char *)in, len, out);
	check(n == intl_macroman_to_utf8((const unsigned char *)in, len,
		NULL), in);
	same(in, out, n, want);
}

static void
to_cp1252(const char *in, const char *want)
{
	unsigned char out[256];
	long len = (long)strlen(in), n;

	n = intl_macroman_to_cp1252((const unsigned char *)in, len, out);
	check(n == intl_macroman_to_cp1252((const unsigned char *)in, len,
		NULL), in);
	same(in, out, n, want);
}

int
main(void)
{
	unsigned char b[MR_MAX_OUT];
	int c, k, ok;
	long used;

	/* ASCII and line ends pass unchanged */
	utf8("<p>Hello,\r\nworld</p>\n", "<p>Hello,\r\nworld</p>\n");
	/* Latin-1 letters, punctuation, no-break space */
	utf8("caf\xC3\xA9 na\xC3\xAFve \xC3\x9C" "ber", "caf\x8E na\x95ve \x86" "ber");
	utf8("\xE2\x80\x9CHi\xE2\x80\x9D \xE2\x80\x98x\xE2\x80\x99 a\xE2\x80\x93z \xE2\x80\x94 \xE2\x80\xA6",
		"\xD2Hi\xD3 \xD4x\xD5 a\xD0z \xD1 \xC9");
	utf8("Welcome\xC2\xA0to", "Welcome\xCAto");
	utf8("\xC2\xA9 \xE2\x84\xA2 \xC2\xB0 \xE2\x80\xA2", "\xA9 \xAA \xA1 \xA5");
	/* stand-ins */
	utf8("\xE2\x82\xAC" "5", "EUR5");
	utf8("\xC2\xBD \xC3\x97 \xC2\xB2", "1/2 x 2");
	utf8("\xE2\x86\x92 \xE2\x88\x92" "1", "-> -1");
	utf8("\xC5\x91 \xC5\x82 \xE1\xBA\xA7 \xC8\x99", "o l \x89 s");
	utf8("\xEF\xBC\xA1\xEF\xBD\x82", "Ab");		/* fullwidth */
	utf8("\xCE\xA9 \xCE\xBC", "\xBD \xB5");		/* Greek Mac Roman has */
	/* dropped: BOM, combining accent, zero-width space, soft hyphen,
	 * variation selector, zero-width joiner */
	utf8("\xEF\xBB\xBFx", "x");
	utf8("e\xCC\x81 a\xE2\x80\x8B" "b c\xC2\xAD" "d", "e ab cd");
	utf8("\xE2\x9D\xA4\xEF\xB8\x8F \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9",
		"? ??");
	/* no stand-in: CJK, emoji */
	utf8("\xD6\xB0\xD7\x90 \xE4\xB8\xAD \xF0\x9F\x98\x80", "?? ? ?");
	/* Greek and Cyrillic in Latin letters: "Москва, щука, объект" */
	utf8("\xD0\x9C\xD0\xBE\xD1\x81\xD0\xBA\xD0\xB2\xD0\xB0, \xD1\x89\xD1\x83\xD0\xBA\xD0\xB0, \xD0\xBE\xD0\xB1\xD1\x8A\xD0\xB5\xD0\xBA\xD1\x82",
		"Moskva, schuka, obekt");
	/* "Ωμέγα πι": Mac Roman's symbols are spelt inside Greek words */
	utf8("\xCE\xA9\xCE\xBC\xCE\xAD\xCE\xB3\xCE\xB1 \xCF\x80\xCE\xB9",
		"Omega pi");

	/* legacy single-byte charsets */
	sb(INTL_SB_CP1251, "\xCF\xF0\xE8\xE2\xE5\xF2 \xB9" "1", "Privet No1");
	sb(INTL_SB_KOI8_R, "\xF0\xD2\xC9\xD7\xC5\xD4", "Privet");
	sb(INTL_SB_CP1253, "\xD9\xEC\xDD\xE3\xE1 \xB5", "Omega \xB5");
	sb(INTL_SB_CP1250, "Za\xBF\xF3\xB3\xE6 g\xEA\x9Cl\xB9", "Za\x7A\x97lc gesla");
	sb(INTL_SB_LATIN2, "\xA9\xEDp", "S\x92p");
	sb(INTL_SB_CP1254, "\xDD\xF0\xFD", "Ig\xF5");
	to_sb(INTL_SB_CP1251, "\x8E? EUR", "&#233;? EUR");
	to_sb(INTL_SB_CP1250, "\x8E\xD2", "\xE9\x93");
	/* capitals after a capital: "ЩИ Щи" */
	utf8("\xD0\xA9\xD0\x98 \xD0\xA9\xD0\xB8", "SchI Schi");
	utf8("\xD0\x98\xD0\xA9\xD0\xA3", "ISCHU");
	/* errors as WHATWG: one '?' per bad byte or cut-short sequence */
	utf8("a\xC0\x80" "b", "a??b");
	utf8("\xED\xA0\x80", "???");			/* surrogate */
	utf8("\xF4\x90\x80\x80", "????");		/* above U+10FFFF */
	utf8("\xE0\x80\xAF", "???");			/* overlong */
	utf8("\xE2\x82" "A", "?A");
	utf8("\xF0\x9F\x98" "!", "?!");
	utf8("\xFF\xFE", "??");
	/* a character cut off at the end is kept for the next call */
	check(intl_utf8_to_macroman((const unsigned char *)"ab\xE2\x82",
		4, NULL, &used) == 2 && used == 2, "held at the end");
	check(intl_utf8_to_macroman((const unsigned char *)"ab\xE2\x28",
		4, NULL, &used) == 4 && used == 4, "bad, not held");
	utf8_split("caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80 \xE2\x80\x9Cq\xE2\x80\x9D",
		"caf\x8E EUR ? \xD2q\xD3");
	utf8_split("x\xE2\x82" "A\xC3", "x?A");

	/* windows-1252, as "iso-8859-1" pages are read */
	cp1252("caf\xE9 \x93q\x94 \x80 \x85 \x96", "caf\x8E \xD2q\xD3 EUR \xC9 \xD0");
	cp1252("\xBD\xD7\xA0\xAD|\x81", "1/2x\xCA|?");

	/* the euro: System 7 has the currency sign at 0xDB, 8.5 the euro */
	utf8("\xC2\xA4", "\xDB");
	to_utf8("\xDB", "\xC2\xA4");
	intl_macroman_set_euro(1);
	utf8("\xE2\x82\xAC\xC2\xA4", "\xDB?");
	to_utf8("\xDB", "\xE2\x82\xAC");
	to_cp1252("\xDB", "\x80");
	intl_macroman_set_euro(0);

	/* forms: back to UTF-8 and windows-1252 */
	to_utf8("caf\x8E \xD2q\xD3 \xF0", "caf\xC3\xA9 \xE2\x80\x9Cq\xE2\x80\x9D \xEF\xA3\xBF");
	to_cp1252("caf\x8E \xD2q\xD3 \xC9", "caf\xE9 \x93q\x94 \x85");
	to_cp1252("\xB7 \xB9", "&#8721; &#960;");

	/* every Mac Roman character maps back to itself */
	ok = 1;
	for (c = 0; c < 256; c++) {
		k = intl_ucs_to_macroman(intl_macroman_to_ucs((unsigned char)c), b);
		if (k != 1 || b[0] != c)
			ok = 0;
	}
	check(ok, "Mac Roman round trip");

	/* sniffing unlabelled pages */
	check(!intl_looks_utf8((const unsigned char *)"plain", 5), "ASCII isn't UTF-8");
	check(intl_looks_utf8((const unsigned char *)"caf\xC3\xA9", 5), "UTF-8");
	check(!intl_looks_utf8((const unsigned char *)"caf\xE9 x", 6), "Latin-1");
	check(!intl_looks_utf8((const unsigned char *)"caf\xC3", 4), "only a cut-off character");
	check(intl_looks_utf8((const unsigned char *)"\xC3\xA9 \xE2\x82", 5), "cut off after one");
	check(!intl_looks_utf8((const unsigned char *)"\xC3\xA9 \xED\xA0\x80", 6), "surrogate");

	if (failures == 0)
		printf("charhost: all %d checks passed\n", checks);
	return failures ? 1 : 0;
}
