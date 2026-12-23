#include "MacWindows.r"
#include "Dialogs.r"
#include "Controls.r"
#include "Menus.r"

/* Edit > Preferences: OK, Cancel, the panel popup and a dividing line,
 * then the items of the panel shown (DITL 141 on, appended in turn). */
resource 'DLOG' (140) {
	{0, 0, 290, 440}, movableDBoxProc, invisible, noGoAway, 0x0, 140,
	"Preferences", alertPositionMainScreen
};

/* Empty colour table (seed 0, flags 0, ctSize -1): its presence alone
 * makes GetNewDialog open a colour window. Raw data because Rez rejects
 * an empty ColorSpec array. */
data 'dctb' (140) {
	$"0000 0000 0000 FFFF"
};

resource 'DITL' (140) {
	{
		{258, 350, 278, 420}, Button { enabled, "OK" };
		{258, 266, 278, 336}, Button { enabled, "Cancel" };
		{12, 20, 32, 220}, Control { enabled, 140 };
		{42, 20, 43, 420}, UserItem { disabled }
	}
};

/* The panel popup: popupMenuCDEFproc + popupFixedWidth; min is the menu. */
resource 'CNTL' (140) {
	{12, 20, 32, 220}, 0, visible, 0, 140, 1009, 0, ""
};

resource 'MENU' (140) {
	140, textMenuProc, allEnabled, enabled, "Panel",
	{
		"Navigator", noIcon, noKey, noMark, plain;
		"Appearance", noIcon, noKey, noMark, plain;
		"Images", noIcon, noKey, noMark, plain;
		"Cookies", noIcon, noKey, noMark, plain;
		"Cache", noIcon, noKey, noMark, plain;
		"Proxies", noIcon, noKey, noMark, plain;
		"Helpers", noIcon, noKey, noMark, plain
	}
};

/* Navigator. */
resource 'DITL' (141) {
	{
		{56, 20, 72, 420}, StaticText { disabled, "New windows open with:" };
		{76, 40, 94, 300}, RadioButton { enabled, "Home page" };
		{96, 40, 114, 300}, RadioButton { enabled, "Blank page" };
		{126, 20, 142, 420}, StaticText { disabled, "Home page location:" };
		{148, 23, 164, 417}, EditText { enabled, "" };
		{176, 20, 196, 160}, Button { enabled, "Use Current Page" };
		{214, 20, 230, 130}, StaticText { disabled, "Identify as:" };
		{212, 133, 232, 333}, Control { enabled, 145 }
	}
};

resource 'CNTL' (145) {
	{212, 133, 232, 333}, 0, visible, 0, 145, 1009, 0, ""
};

/* The identities, in the order of agents[] in prefsdlg.c. */
resource 'MENU' (145) {
	145, textMenuProc, allEnabled, enabled, "Identity",
	{
		"NetScorch", noIcon, noKey, noMark, plain;
		"Firefox", noIcon, noKey, noMark, plain;
		"Mobile phone", noIcon, noKey, noMark, plain;
		"Text browser", noIcon, noKey, noMark, plain
	}
};

/* Appearance: fonts (menus 141 and 142 are made at run time from the
 * installed fonts), colour buttons each with a swatch, then options. */
resource 'DITL' (142) {
	{
		{58, 20, 74, 140}, StaticText { disabled, "Proportional font:" };
		{56, 140, 76, 320}, Control { enabled, 141 };
		{56, 330, 76, 420}, Control { enabled, 143 };
		{86, 20, 102, 140}, StaticText { disabled, "Fixed font:" };
		{84, 140, 104, 320}, Control { enabled, 142 };
		{84, 330, 104, 420}, Control { enabled, 144 };
		{118, 20, 138, 140}, Button { enabled, "Text\311" };
		{118, 148, 138, 188}, UserItem { disabled };
		{144, 20, 164, 140}, Button { enabled, "Background\311" };
		{144, 148, 164, 188}, UserItem { disabled };
		{118, 232, 138, 352}, Button { enabled, "Links\311" };
		{118, 360, 138, 400}, UserItem { disabled };
		{144, 232, 164, 352}, Button { enabled, "Visited Links\311" };
		{144, 360, 164, 400}, UserItem { disabled };
		{178, 20, 196, 420}, CheckBox { enabled,
			"Always use my colours, not the page\325s" };
		{222, 20, 240, 420}, CheckBox { enabled, "Underline links" };
		{200, 20, 218, 420}, CheckBox { enabled,
			"Always use my fonts, not the page\325s" }
	}
};

resource 'CNTL' (141) {
	{56, 140, 76, 320}, 0, visible, 0, 141, 1009, 0, ""
};

resource 'CNTL' (142) {
	{84, 140, 104, 320}, 0, visible, 0, 142, 1009, 0, ""
};

resource 'CNTL' (143) {
	{56, 330, 76, 420}, 0, visible, 0, 143, 1009, 0, ""
};

resource 'CNTL' (144) {
	{84, 330, 104, 420}, 0, visible, 0, 144, 1009, 0, ""
};

resource 'MENU' (143) {
	143, textMenuProc, allEnabled, enabled, "Size",
	{
		"9", noIcon, noKey, noMark, plain;
		"10", noIcon, noKey, noMark, plain;
		"11", noIcon, noKey, noMark, plain;
		"12", noIcon, noKey, noMark, plain;
		"14", noIcon, noKey, noMark, plain;
		"16", noIcon, noKey, noMark, plain;
		"18", noIcon, noKey, noMark, plain;
		"20", noIcon, noKey, noMark, plain;
		"24", noIcon, noKey, noMark, plain
	}
};

resource 'MENU' (144) {
	144, textMenuProc, allEnabled, enabled, "Size",
	{
		"9", noIcon, noKey, noMark, plain;
		"10", noIcon, noKey, noMark, plain;
		"11", noIcon, noKey, noMark, plain;
		"12", noIcon, noKey, noMark, plain;
		"14", noIcon, noKey, noMark, plain;
		"16", noIcon, noKey, noMark, plain;
		"18", noIcon, noKey, noMark, plain;
		"20", noIcon, noKey, noMark, plain;
		"24", noIcon, noKey, noMark, plain
	}
};

/* Images. */
resource 'DITL' (143) {
	{
		{56, 20, 74, 420}, CheckBox { enabled, "Load images automatically" }
	}
};

/* Cookies. */
resource 'DITL' (144) {
	{
		{56, 20, 74, 420}, RadioButton { enabled, "Accept all cookies" };
		{76, 20, 94, 420}, RadioButton { enabled,
			"Accept only cookies from the page\325s own server" };
		{96, 20, 114, 420}, RadioButton { enabled, "Do not accept cookies" };
		{126, 20, 144, 420}, CheckBox { enabled,
			"Ask me before accepting a cookie" };
		{158, 20, 178, 180}, Button { enabled, "Delete All Cookies" };
		{198, 20, 216, 420}, CheckBox { enabled,
			"Don\325t tell sites which page I came from" }
	}
};

/* Cache. */
resource 'DITL' (145) {
	{
		{58, 20, 74, 130}, StaticText { disabled, "Memory cache:" };
		{58, 133, 74, 193}, EditText { enabled, "" };
		{58, 200, 74, 230}, StaticText { disabled, "KB" };
		{56, 250, 76, 420}, Button { enabled, "Clear Memory Cache" };
		{88, 20, 104, 130}, StaticText { disabled, "Disk cache:" };
		{88, 133, 104, 193}, EditText { enabled, "" };
		{88, 200, 104, 230}, StaticText { disabled, "KB" };
		{86, 250, 106, 420}, Button { enabled, "Clear Disk Cache" };
		{120, 20, 136, 420}, StaticText { disabled,
			"Check whether a cached page has changed:" };
		{140, 40, 158, 300}, RadioButton { enabled, "Once per session" };
		{160, 40, 178, 300}, RadioButton { enabled, "Every time" };
		{180, 40, 198, 300}, RadioButton { enabled, "Never" }
	}
};

/* Proxies. */
resource 'DITL' (146) {
	{
		{56, 20, 74, 420}, RadioButton { enabled,
			"Direct connection to the Internet" };
		{76, 20, 94, 420}, RadioButton { enabled,
			"Manual proxy configuration" };
		{106, 40, 122, 130}, StaticText { disabled, "HTTP proxy:" };
		{106, 133, 122, 313}, EditText { enabled, "" };
		{106, 325, 122, 360}, StaticText { disabled, "Port:" };
		{106, 365, 122, 417}, EditText { enabled, "" };
		{130, 40, 146, 130}, StaticText { disabled, "HTTPS proxy:" };
		{130, 133, 146, 313}, EditText { enabled, "" };
		{130, 325, 146, 360}, StaticText { disabled, "Port:" };
		{130, 365, 146, 417}, EditText { enabled, "" };
		{160, 40, 176, 130}, StaticText { disabled, "No proxy for:" };
		{160, 133, 176, 417}, EditText { enabled, "" };
		{184, 133, 216, 417}, StaticText { disabled,
			"Host names or domains, separated by commas, "
			"e.g. example.com, .local" }
	}
};

/* Helpers: the list (a List Manager list in the user item), then its
 * buttons. */
resource 'DITL' (147) {
	{
		{52, 20, 216, 420}, UserItem { disabled };
		{226, 20, 246, 100}, Button { enabled, "New\311" };
		{226, 110, 246, 190}, Button { enabled, "Edit\311" };
		{226, 200, 246, 280}, Button { enabled, "Delete" }
	}
};

/* A helper, from the Helpers panel's New and Edit buttons. */
resource 'DLOG' (150) {
	{0, 0, 236, 400}, movableDBoxProc, invisible, noGoAway, 0x0, 150,
	"Helper", alertPositionMainScreen
};

resource 'DITL' (150) {
	{
		{204, 310, 224, 380}, Button { enabled, "OK" };
		{204, 226, 224, 296}, Button { enabled, "Cancel" };
		{14, 20, 30, 120}, StaticText { disabled, "MIME type:" };
		{14, 123, 30, 377}, EditText { enabled, "" };
		{42, 20, 58, 120}, StaticText { disabled, "Extensions:" };
		{42, 123, 58, 377}, EditText { enabled, "" };
		{62, 123, 78, 380}, StaticText { disabled,
			"Separated by commas, e.g. jpg, jpeg" };
		{90, 20, 106, 120}, StaticText { disabled, "File type:" };
		{90, 123, 106, 163}, EditText { enabled, "" };
		{120, 20, 138, 380}, RadioButton { enabled, "Save to disk" };
		{140, 20, 158, 130}, RadioButton { enabled, "Open with:" };
		{141, 133, 157, 280}, StaticText { disabled, "" };
		{138, 290, 158, 380}, Button { enabled, "Choose\311" };
		{166, 20, 198, 380}, StaticText { disabled,
			"NetScorch shows this type itself; these settings are "
			"for files of it sent as downloads." }
	}
};
