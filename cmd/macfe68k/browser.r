#include "Dialogs.r"

/* Note alert (errors, About) and caution alert (Confirm): text is ^0. */
resource 'ALRT' (128) {
	{60, 80, 190, 480}, 128,
	{ OK, visible, sound1; OK, visible, sound1;
	  OK, visible, sound1; OK, visible, sound1 },
	alertPositionMainScreen
};

resource 'DITL' (128) {
	{
		{98, 308, 118, 388}, Button { enabled, "OK" };
		{10, 70, 90, 388}, StaticText { disabled, "^0" }
	}
};

resource 'ALRT' (129) {
	{60, 80, 190, 480}, 129,
	{ OK, visible, sound1; OK, visible, sound1;
	  OK, visible, sound1; OK, visible, sound1 },
	alertPositionMainScreen
};

resource 'DITL' (129) {
	{
		{98, 308, 118, 388}, Button { enabled, "OK" };
		{98, 218, 118, 298}, Button { enabled, "Cancel" };
		{10, 70, 90, 388}, StaticText { disabled, "^0" }
	}
};

/* About: the name, credits and licence notices, then ^0 (memory). */
resource 'ALRT' (132) {
	{40, 60, 370, 500}, 132,
	{ OK, visible, sound1; OK, visible, sound1;
	  OK, visible, sound1; OK, visible, sound1 },
	alertPositionMainScreen
};

resource 'DITL' (132) {
	{
		{298, 350, 318, 420}, Button { enabled, "OK" };
		{10, 70, 28, 420}, StaticText { disabled,
			"NetScorch68k 1.0 - Web Browser for Macintosh" };
		{34, 70, 66, 420}, StaticText { disabled,
			"Designed by R.Shaklfrd (nerdistmonk) with programming "
			"by Claude." };
		{74, 70, 122, 420}, StaticText { disabled,
			"Based on Netscape\325s June 1998 source, under the Netscape "
			"Public License 1.0. Not associated with Netscape or AOL." };
		{130, 70, 146, 420}, StaticText { disabled,
			"BearSSL \251 2016 Thomas Pornin (MIT License)." };
		{154, 70, 186, 420}, StaticText { disabled,
			"This software is based in part on the work of the "
			"Independent JPEG Group." };
		{194, 70, 226, 420}, StaticText { disabled,
			"zlib \251 Jean-loup Gailly and Mark Adler. libpng \251 the "
			"PNG Reference Library Authors." };
		{234, 70, 266, 420}, StaticText { disabled,
			"dbm \251 1990-1994 The Regents of the University of "
			"California." };
		{274, 70, 290, 420}, StaticText { disabled, "^0" }
	}
};

/* Open Location: item 4 is the address field. */
resource 'DLOG' (130) {
	{0, 0, 100, 440}, dBoxProc, visible, noGoAway, 0x0, 130, "",
	alertPositionMainScreen
};

resource 'DITL' (130) {
	{
		{68, 350, 88, 420}, Button { enabled, "Open" };
		{68, 266, 88, 336}, Button { enabled, "Cancel" };
		{12, 20, 28, 420}, StaticText { disabled, "Open the location:" };
		{36, 23, 52, 417}, EditText { enabled, "" }
	}
};

/* Find: item 4 is the text to look for. */
resource 'DLOG' (133) {
	{0, 0, 100, 440}, dBoxProc, visible, noGoAway, 0x0, 133, "",
	alertPositionMainScreen
};

resource 'DITL' (133) {
	{
		{68, 350, 88, 420}, Button { enabled, "Find" };
		{68, 266, 88, 336}, Button { enabled, "Cancel" };
		{12, 20, 28, 420}, StaticText { disabled, "Find on this page:" };
		{36, 23, 52, 417}, EditText { enabled, "" }
	}
};

/* Control Guide: the program draws the list in item 2. */
resource 'DLOG' (134) {
	{0, 0, 406, 580}, dBoxProc, visible, noGoAway, 0x0, 134, "",
	alertPositionMainScreen
};

resource 'DITL' (134) {
	{
		{374, 490, 394, 560}, Button { enabled, "OK" };
		{14, 20, 362, 564}, UserItem { disabled }
	}
};

/* HTTP login: ^0 is the message, item 5 the name, item 7 the password. */
resource 'DLOG' (131) {
	{0, 0, 164, 440}, dBoxProc, visible, noGoAway, 0x0, 131, "",
	alertPositionMainScreen
};

resource 'DITL' (131) {
	{
		{132, 350, 152, 420}, Button { enabled, "OK" };
		{132, 266, 152, 336}, Button { enabled, "Cancel" };
		{12, 20, 60, 420}, StaticText { disabled, "^0" };
		{72, 20, 88, 100}, StaticText { disabled, "Name:" };
		{72, 105, 88, 417}, EditText { enabled, "" };
		{100, 20, 116, 100}, StaticText { disabled, "Password:" };
		{100, 105, 116, 417}, EditText { enabled, "" }
	}
};
