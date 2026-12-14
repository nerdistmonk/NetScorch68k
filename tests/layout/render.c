/* Lay out a small HTML string through the real parser and layout engine,
 * drawing with the QuickDraw front end and logging progress to the console. */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <Quickdraw.h>
#include <Windows.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "nspr.h"
#include "qdfe.h"

extern void CloseOpenTransport(void) __asm__("CLOSEOPENTRANSPORT");

static const char *const chunks[] = {
	"<html>", "<head>", "<title>Hello</title>", "</head>",
	"<body bgcolor=\"#ffffff\">", "<h1>NetScorch</h1>",
	"<p>Mozilla layout running on a 68k Mac.</p>",
	"<ul><li>one<li>two</ul>", "<hr>",
	"<table border=2 bgcolor=\"#ffff00\">",
	"<tr><td bgcolor=\"#00ffff\">A1</td><td>B1</td></tr>",
	"<tr bgcolor=\"#ff8080\"><td>A2</td><td>wider cell</td></tr></table>", "<hr noshade>", "<hr size=6>",
	"<form>Name <input name=n value=\"Ann\" size=10>",
	" <input type=password value=\"pw\" size=6>",
	"<br><input type=checkbox checked> Mail <input type=checkbox> News",
	" <input type=radio name=r checked> A <input type=radio name=r> B",
	"<br><select><option>Red<option selected>Green</select>",
	" <select size=3 multiple><option>One<option selected>Two",
	"<option>Three<option>Four</select>",
	" <textarea rows=2 cols=12 wrap=soft>A long line that wraps</textarea>",
	"<br><input type=submit> <input type=reset> <input type=button value=Go>",
	"<br><input type=file size=8 disabled></form>",
	"</body></html>", NULL
};

static void *pa_alloc(unsigned int n) { return malloc(n); }
static void pa_free(void *p) { free(p); }

static WindowPtr win;

/* The console window must exist before any other window: creating it with
 * another window in front hangs the guest. */
static void step(const char *what)
{
	printf("%s\n", what);
	fflush(stdout);
}

int main(void)
{
	GrafPtr port;
	MWContext *cx;
	PA_Functions funcs;
	PA_InitData init;
	URL_Struct *url;
	NET_StreamClass *stream;
	int32 w, h;
	int i;

	Rect bounds;

	step("layouttest start");
	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	SetRect(&bounds, 330, 45, 630, 470);
	win = (WindowPtr)NewCWindow(NULL, &bounds, (ConstStr255Param)"\pPage", true, documentProc, (WindowPtr)-1, false, 0);
	if (!win) {
		step("NewCWindow FAILED");
		return 1;
	}
	SetPort(win);
	GetPort(&port);
	step("PR_Init ok, window made; creating context");
	cx = qdfe_new_context(port);
	if (!cx) {
		step("qdfe_new_context FAILED");
		return 1;
	}
	cx->type = MWContextBrowser;
	step("context ok; PA_ParserInit");
	funcs.mem_allocate = pa_alloc;
	funcs.mem_free = pa_free;
	funcs.PA_ParsedTag = LO_ProcessTag;
	step(PA_ParserInit(&funcs) ? "PA_ParserInit ok" : "PA_ParserInit failed");
	init.output_func = LO_ProcessTag;
	step("creating URL struct");
	url = NET_CreateURLStruct("file:///test.html", NET_DONT_RELOAD);
	if (!url) {
		step("NET_CreateURLStruct FAILED");
		return 1;
	}
	step("PA_BeginParseMDL");
	stream = PA_BeginParseMDL(FO_PRESENT, &init, url, cx);
	if (!stream) {
		step("PA_BeginParseMDL FAILED");
		return 1;
	}
	for (i = 0; chunks[i]; i++) {
		step(chunks[i]);
		stream->put_block(stream, chunks[i], (int32)strlen(chunks[i]));
	}
	step("PA_MDLComplete");
	stream->complete(stream);
	qdfe_doc_size(&w, &h);
	{
		char msg[64];

		sprintf(msg, "doc %ld x %ld", (long)w, (long)h);
		step(msg);
		SetPort(win);
		MoveTo(4, 417);
		DrawText(msg, 0, (short)strlen(msg));
	}
	while (!Button())
		;
	CloseOpenTransport();
	return 0;
}
