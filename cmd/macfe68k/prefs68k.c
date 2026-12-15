/* Default preferences for 68k. Replaces the loader in macfe's macpref.cp:
 * the default preference scripts are 'TEXT' resources in the application
 * (made by prefjs.cmake from modules/libpref/src), evaluated in macpref.cp's
 * order. macpref.cp's mailnews.js (3016) and editor.js (3017) are left
 * out: the app has neither, and they were a third of the load time. */

#include <Resources.h>
#include <MacMemory.h>
#include "prefapi.h"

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
		if (!read_resource(ids[i]))
			return 0;
	}
	return 1;
}
