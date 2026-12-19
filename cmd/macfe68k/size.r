#include "Processes.r"

/* The whole 2.6 MB program is loaded into the application heap, so the
   default 1 MB partition is too small. The HTML 3.2 spec needs about
   5.3 MB of an 8 MB partition; the minimum leaves room for real sites
   and large images, and a Mac with 16 MB of RAM can run it. Preferred
   size first, then the minimum. It runs in the background, so pages and
   downloads go on loading behind other applications. */
resource 'SIZE' (-1) {
	reserved,
	acceptSuspendResumeEvents,
	reserved,
	canBackground,
	needsActivateOnFGSwitch,
	backgroundAndForeground,
	dontGetFrontClicks,
	ignoreChildDiedEvents,
	is32BitCompatible,
	isHighLevelEventAware,
	onlyLocalHLEvents,
	notStationeryAware,
	dontUseTextEditServices,
	reserved,
	reserved,
	reserved,
	16 * 1024 * 1024,
	12 * 1024 * 1024
};
