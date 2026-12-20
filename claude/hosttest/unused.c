/* Entry points netlib links to but a plain fetch should never reach:
 * plugins, images, HTML dialogs and the like. Each aborts with its name, so a test that wanders
 * into one fails loudly instead of quietly doing nothing. No headers, as
 * their real prototypes pull in JavaScript and image library types; the
 * arguments are never looked at. A few that netlib calls on ordinary
 * loads, where doing nothing is what the Mac build does too, return.
 */
#include <stdio.h>
#include <stdlib.h>

static void unexpected(const char *name)
{
	fprintf(stderr, "nethost: unexpected call to %s\n", name);
	abort();
}

#define UNUSED(name) \
	void *name(void); \
	void *name(void) { unexpected(#name); return NULL; }

UNUSED(FE_PromptForFileName)
UNUSED(IL_PreferredStream)
UNUSED(JS_ValueToInt32)
UNUSED(LM_SendOnHelp)
UNUSED(LM_WysiwygCacheConverter)
UNUSED(NET_ExtConverterConverter)
UNUSED(NET_ExtViewerConverter)
UNUSED(STUBFE_GetFormElementInfo)
UNUSED(STUBFE_GetFormElementValue)
UNUSED(STUBFE_ResetFormElement)
UNUSED(STUBFE_SetFormElementToggle)
UNUSED(XP_HandleHTMLDialog)
UNUSED(XP_HandleHTMLPanel)

/* Called on ordinary loads; nothing to do without JavaScript, images,
 * plugins or the password cache. These return what cmd/macfe68k/fe68k.c
 * returns. */
#define NOOP(name) \
	void *name(void); \
	void *name(void) { return NULL; }

NOOP(IL_InterruptContext)
NOOP(IL_SetCacheSize)
NOOP(INTL_CCCReportMetaCharsetTag)
NOOP(LM_IsActive)
NOOP(NPL_HandleURL)
NOOP(NPL_URLExit)
NOOP(PC_CharToNameValueArray)
NOOP(PC_CheckForStoredPasswordArray)
NOOP(PC_FindInNameValueArray)
NOOP(PC_NewNameValueArray)
NOOP(PC_PromptUsernameAndPassword)
NOOP(PC_RegisterDataInterpretFunc)
NOOP(PRE_Enable)
NOOP(RDF_AddCookieResource)

#define FAILS(name) \
	int name(void); \
	int name(void) { return -1; }

FAILS(PC_AddToNameValueArray)
FAILS(PC_DeleteStoredPassword)
FAILS(PC_StorePasswordNameValueArray)
