/* Lay out a small HTML string through the real parser and layout engine,
 * drawing with the QuickDraw front end and logging progress to the console. */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <ToolUtils.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "nspr.h"
#include "prefapi.h"
#include "libmocha.h"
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
	" <input type=password name=p value=\"pw\" size=6>",
	"<br><input type=checkbox name=m checked> Mail <input type=checkbox name=w> News",
	" <input type=radio name=r value=a checked> A <input type=radio name=r value=b> B",
	"<br><select name=c><option>Red<option selected>Green</select>",
	" <select name=l size=3 multiple><option>One<option selected>Two",
	"<option>Three<option>Four</select>",
	" <textarea name=t rows=2 cols=12 wrap=soft>A long line that wraps</textarea>",
	"<br><input type=submit> <input type=reset> <input type=button value=Go>",
	"<br><input type=file size=8 disabled></form>",
	"</body></html>", NULL
};

static WindowPtr win;

/* Print what a Submit would send instead of loading it. */
static void print_submit(LO_FormSubmitData *sub)
{
	char *action = NULL, **names = NULL, **values = NULL;
	int32 i;

	if (sub->action)
		PA_LOCK(action, char *, sub->action);
	printf("submit %s %s, %ld fields\n",
	       sub->method == FORM_METHOD_POST ? "POST" : "GET",
	       action ? action : "(no action)", (long)sub->value_cnt);
	if (sub->name_array)
		PA_LOCK(names, char **, sub->name_array);
	if (sub->value_array)
		PA_LOCK(values, char **, sub->value_array);
	for (i = 0; names && i < sub->value_cnt; i++)
		printf("  %s=%s\n", names[i] ? names[i] : "",
		       values && values[i] ? values[i] : "");
	fflush(stdout);
}

static char msg[64];

static void draw_msg(void)
{
	SetPort(win);
	MoveTo(4, 417);
	DrawText(msg, 0, (short)strlen(msg));
}

/* Form clicks and typing go to qdfe; Command-Q quits. */
static void event_loop(MWContext *cx)
{
	EventRecord ev;
	WindowPtr w;
	LO_FormSubmitData *sub;
	char c;

	for (;;) {
		if (WaitNextEvent(everyEvent, &ev, 6, NULL)) {
			switch (ev.what) {
			case mouseDown:
				if (FindWindow(ev.where, &w) == inContent &&
				    w == win) {
					SetPort(win);
					GlobalToLocal(&ev.where);
					sub = qdfe_click(cx, ev.where,
							 ev.modifiers);
					if (sub) {
						print_submit(sub);
						LO_FreeSubmitData(sub);
					}
				}
				break;
			case keyDown:
			case autoKey:
				c = (char)(ev.message & charCodeMask);
				if ((ev.modifiers & cmdKey) &&
				    (c == 'q' || c == 'Q'))
					return;
				qdfe_key(cx, c, ev.modifiers);
				break;
			case updateEvt:
				w = (WindowPtr)ev.message;
				BeginUpdate(w);
				if (w == win) {
					qdfe_refresh(cx);
					draw_msg();
				}
				EndUpdate(w);
				break;
			default:
				break;
			}
		}
		qdfe_idle(cx);
	}
}

static void *pa_alloc(unsigned int n) { return malloc(n); }
static void pa_free(void *p) { free(p); }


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
	/* With JavaScript off, ET_SendEvent runs form event closures (e.g. Reset) at once. */
	if (!PREF_Init(NULL))
		step("PREF_Init FAILED");
	PREF_SetBoolPref("javascript.enabled", FALSE);
	LM_InitMocha();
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
	sprintf(msg, "doc %ld x %ld", (long)w, (long)h);
	step(msg);
	draw_msg();
	step("Command-Q quits");
	event_loop(cx);
	qdfe_blur(cx);
	CloseOpenTransport();
	return 0;
}
