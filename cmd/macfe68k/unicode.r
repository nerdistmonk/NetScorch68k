/* Unicode conversion tables for libi18n (ucs2.c loads them by charset ID):
 * 'UFRM' converts from Unicode, 'UTO ' to Unicode. From the 1998 front end's
 * ufrm.r, single-byte Mac charsets only; the CJK tables (about 2 MB) are
 * left out. Without 'UFRM' 6 every entity on a page (&amp;, &lt;, &copy;)
 * came out as '?'. The tables are in lib/libi18n/unicode. */
#include "csid.h"

type 'UFRM' {
	array uint {
		unsigned integer;
	};
};

type 'UTO ' {
	array uint {
		unsigned integer;
	};
};

/* MacRoman on an Icelandic system (see isIcelandicRoman in ucs2.c). */
#define RES_CS_MAC_ICELANDIC	(CS_MAC_ROMAN | 0x1000)

resource 'UFRM' (RES_CS_MAC_ICELANDIC, purgeable) {{
#include "macicela.uf"
}};
resource 'UFRM' (CS_MAC_ROMAN, purgeable) {{
#include "macroman.uf"
}};
resource 'UFRM' (CS_MAC_CE, purgeable) {{
#include "macce.uf"
}};
resource 'UFRM' (CS_DINGBATS, purgeable) {{
#include "macdingb.uf"
}};
resource 'UFRM' (CS_SYMBOL, purgeable) {{
#include "macsymbo.uf"
}};
resource 'UFRM' (CS_MAC_CYRILLIC, purgeable) {{
#include "maccyril.uf"
}};
resource 'UFRM' (CS_MAC_GREEK, purgeable) {{
#include "macgreek.uf"
}};
resource 'UFRM' (CS_MAC_TURKISH, purgeable) {{
#include "macturki.uf"
}};

resource 'UTO ' (RES_CS_MAC_ICELANDIC, purgeable) {{
#include "macicela.ut"
}};
resource 'UTO ' (CS_MAC_ROMAN, purgeable) {{
#include "macroman.ut"
}};
resource 'UTO ' (CS_MAC_CE, purgeable) {{
#include "macce.ut"
}};
resource 'UTO ' (CS_DINGBATS, purgeable) {{
#include "macdingb.ut"
}};
resource 'UTO ' (CS_SYMBOL, purgeable) {{
#include "macsymbo.ut"
}};
/* 1998 had macdingb.ut here by mistake. */
resource 'UTO ' (CS_MAC_CYRILLIC, purgeable) {{
#include "maccyril.ut"
}};
resource 'UTO ' (CS_MAC_GREEK, purgeable) {{
#include "macgreek.ut"
}};
resource 'UTO ' (CS_MAC_TURKISH, purgeable) {{
#include "macturki.ut"
}};
