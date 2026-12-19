/* Default preferences for 68k. Replaces the loader in macfe's macpref.cp:
 * the default preference scripts are 'TEXT' resources in the application
 * (made by prefjs.cmake from modules/libpref/src), evaluated in macpref.cp's
 * order. macpref.cp's mailnews.js (3016) and editor.js (3017) are left
 * out: the app has neither, and they were a third of the load time.
 *
 * Compiling and running a script is one call that can't yield, and all.js
 * alone takes over 3 s on a IIci, so each script is run in pieces of about
 * CHUNK bytes, split at line ends that follow a ';' or '}' outside any
 * bracket, string or comment, with background apps given time in between.
 * The scripts are flat lists of statements, and initpref.js defines its
 * functions before using them, so the pieces run as the whole script would. */

#include <Resources.h>
#include <MacMemory.h>
#include "prefapi.h"
#include "fetimer68k.h"

int pref_InitInitialObjects(void);

#define CHUNK 512

static int eval_piece(const char *s, size_t n)
{
	fe68k_Yield();
	return !n || PREF_QuietEvaluateJSBuffer(s, n) > 0;
}

static int eval_chunked(const char *s, size_t n)
{
	size_t start = 0, i;
	int depth = 0, block = 0, line = 0;
	char quote = 0, last = 0;

	for (i = 0; i < n; i++) {
		char c = s[i], next = i + 1 < n ? s[i + 1] : 0;

		if (block) {
			if (c == '*' && next == '/') {
				block = 0;
				i++;
			}
			continue;
		}
		if (quote) {
			if (c == '\\')
				i++;
			else if (c == quote || c == '\n')
				quote = 0;
			continue;
		}
		if (line && c != '\n')
			continue;
		line = 0;
		if (c != ' ' && c != '\t' && c != '\r' && c != '\n' &&
		    !(c == '/' && (next == '*' || next == '/')))
			last = c;
		switch (c) {
		case '/':
			if (next == '*' || next == '/') {
				block = next == '*';
				line = !block;
				i++;
			}
			break;
		case '"':
		case '\'':
			quote = c;
			break;
		case '(': case '[': case '{':
			depth++;
			break;
		case ')': case ']': case '}':
			depth--;
			break;
		case '\n':
			/* Only after a statement: a function's header line ends
			 * outside any bracket, with its body still to come. */
			if (depth <= 0 && i + 1 - start >= CHUNK &&
			    (last == ';' || last == '}')) {
				if (!eval_piece(s + start, i + 1 - start))
					return 0;
				start = i + 1;
			}
			break;
		default:
			break;
		}
	}
	return eval_piece(s + start, n - start);
}

static int read_resource(short id)
{
	Handle data = GetResource('TEXT', id);
	int ok;

	if (!data)
		return 0;
	DetachResource(data);
	HLock(data);
	ok = eval_chunked(*data, (size_t)GetHandleSize(data));
	DisposeHandle(data);
	return ok;
}

int pref_InitInitialObjects(void)
{
	static const short ids[] = {
		3000,	/* initpref.js */
		3010,	/* all.js */
		3018,	/* security.js */
		3011,	/* configr.js */
		3015	/* macprefsNav.js */
	};
	unsigned i;

	for (i = 0; i < sizeof ids / sizeof ids[0]; i++) {
		if (!read_resource(ids[i]))
			return 0;
	}
	/* NetScorch's own defaults: the test server as home page until the
	 * browser has its own; a white page background as browsers now use;
	 * the fonts and sizes pages were drawn with before they were prefs. */
	PREF_SetDefaultCharPref("browser.startup.homepage",
				"http://10.0.2.2:8000/");
	PREF_SetDefaultColorPref("browser.background_color", 255, 255, 255);
	PREF_SetDefaultCharPref("browser.font.proportional", "Times");
	PREF_SetDefaultIntPref("browser.font.proportional_size", 14);
	PREF_SetDefaultCharPref("browser.font.fixed", "Courier");
	PREF_SetDefaultIntPref("browser.font.fixed_size", 14);
	/* PREF_Init then reads the user's prefs and runs the JS garbage
	 * collector without a break. */
	fe68k_Yield();
	return 1;
}
