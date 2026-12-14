/* Front-end and optional-subsystem entry points the client layers call that
 * this port does not provide yet: plugins, the password cache, the history
 * and bookmark (RDF) panes, address-book directories, PNG decoding, print
 * translation and the like. Each one is a harmless no-op that reports "not
 * available". Declared only by name, so the types are loose on purpose. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *P;

/* Plugins */
int NPL_RefreshPluginList(int /*reload*/) { return 0; }
unsigned char NPL_IteratePluginFiles(P /*ref*/, P /*name*/, P /*file*/, P /*desc*/) { return 0; }
unsigned char NPL_IteratePluginTypes(P /*ref*/, P /*plugin*/, P /*type*/, P /*ext*/, P /*desc*/, P /*ft*/) { return 0; }
char *NPL_FindPluginEnabledForType(const char * /*type*/) { return NULL; }
int NPL_HandleURL(P /*cx*/, int /*fmt*/, P /*url*/, P /*exitFunc*/) { return 0; }
void NPL_SameElement(P /*embed*/) { }
void NPL_DeleteSessionData(P /*cx*/, P /*data*/) { }
void NPL_URLExit(P /*url*/, int /*status*/, P /*cx*/) { }
void NPL_EmbedURLExit(P /*url*/, int /*status*/, P /*cx*/) { }
void NPL_SetPluginWindow(P /*data*/) { }

/* Password cache */
int PC_RegisterDataInterpretFunc(char * /*module*/, P /*func*/) { return 0; }
int PC_PromptUsernameAndPassword(P /*cx*/, char * /*prompt*/, P /*user*/, P /*pass*/, P /*remember*/, int /*a*/, int /*b*/) { return 0; }
P PC_NewNameValueArray(void) { return NULL; }
int PC_AddToNameValueArray(P /*array*/, char * /*name*/, char * /*value*/) { return -1; }
char *PC_FindInNameValueArray(P /*array*/, char * /*name*/) { return NULL; }
P PC_CharToNameValueArray(char * /*data*/, long /*len*/) { return NULL; }
P PC_CheckForStoredPasswordArray(char * /*module*/, char * /*key*/) { return NULL; }
int PC_DeleteStoredPassword(char * /*module*/, char * /*key*/) { return -1; }
int PC_StorePasswordNameValueArray(char * /*module*/, char * /*key*/, P /*array*/) { return -1; }

/* Bookmarks, history and cookie panes */
void HT_AddSitemapFor(P /*pane*/, char * /*url*/, char * /*sitemap*/, char * /*name*/) { }
void HT_AddRelatedLinksFor(P /*pane*/, char * /*url*/) { }
void HT_ExitPage(P /*pane*/, char * /*url*/) { }
void RDF_AddCookieResource(char * /*name*/, char * /*path*/, char * /*host*/, char * /*expires*/) { }
void updateNewHistItem(P /*key*/, P /*data*/) { }

/* Address-book directory flags (LDAP) */
int DIR_TestFlag(P /*server*/, unsigned long /*flag*/) { return 0; }
void DIR_ForceFlag(P /*server*/, unsigned long /*flag*/, int /*on*/) { }

/* PNG decoding needs libpng */
int il_png_init(P /*ic*/) { return 0; }
int il_png_write(P /*ic*/, const unsigned char * /*buf*/, long /*len*/) { return 0; }
void il_png_complete(P /*ic*/) { }
void il_png_abort(P /*ic*/) { }

/* Print and text-mode image translation */
void XL_GetTextImage(P /*image*/) { }
void XL_DisplayTextImage(P /*cx*/, int /*where*/, P /*image*/) { }

/* Other front-end hooks */
void FE_EditPreference(int /*which*/) { }
void FE_URLEcho(P /*url*/, int /*status*/, P /*cx*/) { }
int FE_UseExternalProtocolModule(P /*cx*/, int /*fmt*/, P /*url*/, P /*exitFunc*/) { return 0; }
void FE_MochaImageGroupObserver(P /*observable*/, int /*msg*/, P /*data*/, P /*closure*/) { }
void FE_Trace(const char *msg) { fputs(msg, stderr); }
char **FE_GetSingleByteTable(short /*from*/, short /*to*/, long /*resid*/) { return NULL; }
void FE_FreeSingleByteTable(char ** /*table*/) { }
/* Only HTTP and the memory cache are built so far. */
void NET_InitHTTPProtocol(void);
void NET_InitMemCacProtocol(void);
void NET_ClientProtocolInitialize(void)
{
	NET_InitHTTPProtocol();
	NET_InitMemCacProtocol();
}
P NET_CreateMochaConverter(int /*fmt*/, P /*data*/, P /*url*/, P /*cx*/) { return NULL; }
P net_CloneWysiwygLocalFile(P /*cx*/, P /*url*/, unsigned long /*n*/, const char * /*wysiwyg*/, const char * /*base*/) { return NULL; }
char *MSG_MakeFullAddress(const char * /*name*/, const char *addr) { return addr ? strdup(addr) : NULL; }
void JMCException_Destroy(P /*exception*/) { }
unsigned long SSL_SecurityCapabilities(void) { return 0; }
void PRE_AddToList(P /*cx*/, char * /*url*/, double /*value*/) { }
void PRE_Enable(int /*enabled*/) { }
int pref_InitInitialObjects(void) { return 1; }

/* Font broker: no web fonts */
void *WF_fbu;
