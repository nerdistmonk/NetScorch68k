/* XP_GetString: netlib's and layout's numbered messages (errors etc.).
 * The Mac build turned the ResDef() table in allxpstr.h into 'STR#'
 * resources with an MPW script; here it is compiled into lookup functions
 * the way the Unix build does it (resdef.h, XP_UNIX). Replaces stubfe's
 * stubstr.c, whose XP_GetString returned nothing. */

#include <stdio.h>
#include "xp_core.h"
#include "xpgetstr.h"

#define RESOURCE_STR
#include "resdef.h"
#undef ResDef
#define RES_START
#define BEGIN_STR(arg) static char *(arg)(int16 i) { switch (i) {
#define ResDef(name, id, msg) case (id) + RES_OFFSET: return (msg);
#define END_STR(arg) } return NULL; }
#include "allxpstr.h"

char *XP_GetBuiltinString(int16 i);

char *XP_GetBuiltinString(int16 i)
{
	static char buf[48];
	char *ret;

	i += RES_OFFSET;
	if ((ret = mcom_include_merrors_i_strings(i)) ||
	    (ret = mcom_include_secerr_i_strings(i)) ||
	    (ret = mcom_include_sec_dialog_strings(i)) ||
	    (ret = mcom_include_sslerr_i_strings(i)) ||
	    (ret = mcom_include_xp_error_i_strings(i)) ||
	    (ret = mcom_include_xp_msg_i_strings(i)))
		return ret;
	sprintf(buf, "Message %d", i - RES_OFFSET);
	return buf;
}

/* The ids are ints (xpgetstr.h); stubstr.c's int16 parameter read only the
 * high half of the caller's argument on the 68k. */
char *XP_GetString(int id)
{
	return XP_GetBuiltinString((int16)id);
}
