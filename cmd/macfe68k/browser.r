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
