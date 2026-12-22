/*
 * Page text to Mac Roman, and back for forms. Every page is shown in Mac
 * Roman, the one charset System 7's Roman fonts draw: UTF-8 and the
 * legacy single-byte charsets (windows-1252, which is what "iso-8859-1"
 * and "us-ascii" mean on the web, windows-1251, KOI8 and so on) are
 * converted as they arrive. A character Mac Roman lacks gets a stand-in
 * of at most MR_MAX_OUT bytes ("EUR" for the euro, "1/2", a base letter
 * for an accented one, "-" for a hyphen, a Latin spelling for Greek and
 * Cyrillic), invisible ones (zero-width spaces, combining marks,
 * variation selectors) are dropped, and anything else becomes '?'.
 *
 * Each converter returns the length of its output and writes it to out
 * if out isn't NULL, so a caller can size the buffer first.
 */
#ifndef MACROMAN_H
#define MACROMAN_H

#include "sbtables.h"

#define MR_MAX_OUT 3

/* 0xDB is the currency sign on System 7, the euro from Mac OS 8.5. */
void intl_macroman_set_euro(int on);

/* Mac Roman for code point u: 0 to MR_MAX_OUT bytes, put in out. */
int intl_ucs_to_macroman(unsigned long u, unsigned char *out);

/* The code point of a Mac Roman byte. */
unsigned long intl_macroman_to_ucs(unsigned char c);

/* UTF-8 (WHATWG decoding: each bad byte or cut-short sequence is one
 * U+FFFD, here '?'). *used gets how much of in was converted, which is
 * less than len only if in ends inside a character: the caller keeps
 * the rest for the next call. */
long intl_utf8_to_macroman(const unsigned char *in, long len,
	unsigned char *out, long *used);

/* windows-1252. */
long intl_cp1252_to_macroman(const unsigned char *in, long len,
	unsigned char *out);

/* A single-byte charset, set being one of sbtables.h's INTL_SB_
 * numbers. */
long intl_sb_to_macroman(int set, const unsigned char *in, long len,
	unsigned char *out);

/* For forms: Mac Roman to UTF-8, and to windows-1252 or another
 * single-byte charset, where a character it lacks is sent as a numeric
 * reference (&#8721;), as browsers do. */
long intl_macroman_to_utf8(const unsigned char *in, long len,
	unsigned char *out);
long intl_macroman_to_cp1252(const unsigned char *in, long len,
	unsigned char *out);
long intl_macroman_to_sb(int set, const unsigned char *in, long len,
	unsigned char *out);

/* 1 if in holds at least one multi-byte UTF-8 character and nothing
 * that isn't UTF-8 (a character cut off at the end is allowed). */
int intl_looks_utf8(const unsigned char *in, long len);

#endif
