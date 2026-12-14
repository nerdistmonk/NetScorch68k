/* Load a page through Mozilla's netlib (NET_GetURL from the host web server
 * at 10.0.2.2:8000, Basilisk68k's slirp network): HTTP over NSPR sockets,
 * then the charset converter, parser and layout engine, drawn by the
 * QuickDraw front end. */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <Events.h>
#include <Quickdraw.h>
#include <Windows.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "nspr.h"
#include "libi18n.h"
#include "gui.h"
#include "qdfe.h"
#include "fetimer68k.h"

extern void CloseOpenTransport(void) __asm__("CLOSEOPENTRANSPORT");

#define PAGE_URL "http://10.0.2.2:8000/"
#define TIMEOUT_TICKS (60L * 60) /* one minute */

static void *pa_alloc(unsigned int n) { return malloc(n); }
static void pa_free(void *p) { free(p); }

/* The console window must exist before any other window: creating it with
 * another window in front hangs the guest. */
static void step(const char *what)
{
	printf("%s\n", what);
	fflush(stdout);
}

static int done;
static int exit_status;

static void url_exit(URL_Struct *url, int status, MWContext *cx)
{
	(void)cx;
	exit_status = status;
	printf("exit %d, HTTP %d, %s, %ld bytes\n", status, url->server_status,
	       url->content_type ? url->content_type : "no type",
	       (long)url->content_length);
	fflush(stdout);
	NET_FreeURLStruct(url);
	done = 1;
}

int main(void)
{
	static PA_InitData parser_data;
	WindowPtr win;
	GrafPtr port;
	MWContext *cx;
	PA_Functions funcs;
	URL_Struct *url;
	Rect bounds;
	unsigned long start;
	int32 w, h;
	char msg[64];

	step("fetchtest start");
	/* What macfe's uapp.cp loads from 'STR#' 210; netlib needs these for
	 * the User-Agent header and asserts that they are set. */
	XP_AppName = "Netscape";
	XP_AppCodeName = "Mozilla";
	XP_AppVersion = "5.0 [en] (Macintosh; I; 68K)";
	XP_AppLanguage = "EN";
	XP_AppPlatform = "Mac68k";
	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	SetRect(&bounds, 330, 45, 635, 470);
	win = (WindowPtr)NewCWindow(NULL, &bounds, (ConstStr255Param)"\pPage", true,
			documentProc, (WindowPtr)-1, false, 0);
	if (!win) {
		step("NewCWindow FAILED");
		return 1;
	}
	SetPort(win);
	GetPort(&port);
	cx = qdfe_new_context(port);
	if (!cx) {
		step("qdfe_new_context FAILED");
		return 1;
	}
	cx->type = MWContextBrowser;
	funcs.mem_allocate = pa_alloc;
	funcs.mem_free = pa_free;
	funcs.PA_ParsedTag = LO_ProcessTag;
	if (!PA_ParserInit(&funcs)) {
		step("PA_ParserInit FAILED");
		return 1;
	}

	NET_InitNetLib(8192, 4);
	/* The part of NET_RegisterMIMEDecoders (cvmime.c, not built) that
	 * HTML needs: charset conversion, then the parser. */
	parser_data.output_func = LO_ProcessTag;
	NET_RegisterContentTypeConverter(TEXT_HTML, FO_PRESENT, NULL,
					 INTL_ConvCharCode);
	NET_RegisterContentTypeConverter(INTERNAL_PARSER, FO_PRESENT,
					 &parser_data, PA_BeginParseMDL);

	url = NET_CreateURLStruct(PAGE_URL, NET_DONT_RELOAD);
	if (!url) {
		step("NET_CreateURLStruct FAILED");
		return 1;
	}
	step("NET_GetURL " PAGE_URL);
	NET_GetURL(url, FO_PRESENT, cx, url_exit);
	start = TickCount();
	while (!done && TickCount() - start < TIMEOUT_TICKS) {
		NET_PollSockets();
		fe68k_FireTimeouts();
	}
	if (!done) {
		step("timed out");
		NET_InterruptWindow(cx);
	} else if (exit_status >= 0) {
		qdfe_doc_size(&w, &h);
		sprintf(msg, "doc %ld x %ld", (long)w, (long)h);
		step(msg);
	}
	step("click to quit");
	while (!Button())
		;
	CloseOpenTransport();
	return 0;
}
