/* Default preferences for 68k. Replaces the loader in macfe's macpref.cp:
 * the default preference scripts are 'TEXT' resources in the application
 * (made by prefjs.cmake from modules/libpref/src), read in macpref.cp's
 * order by prefapi.c's preference script reader. macpref.cp's mailnews.js
 * (3016) and editor.js (3017) are left out: the app has neither. */

#include <Resources.h>
#include <MacMemory.h>
#include "prefapi.h"
#include "fetimer68k.h"

int pref_InitInitialObjects(void);

static int read_resource(short id)
{
	Handle data = GetResource('TEXT', id);
	int ok;

	if (!data)
		return 0;
	DetachResource(data);
	HLock(data);
	ok = PREF_QuietEvaluateJSBuffer(*data, (size_t)GetHandleSize(data)) > 0;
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
		fe68k_Yield();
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
	/* PREF_Init then reads the user's prefs without a break. */
	fe68k_Yield();
	return 1;
}
