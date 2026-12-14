/* Fetch a page over NSPR sockets (HTTP/1.0 GET from the host web server at
 * 10.0.2.2:8000, Basilisk68k's slirp network) and feed the body through the
 * real parser and layout engine into the QuickDraw front end. */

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

#define HOST_IP 0x0A000202 /* 10.0.2.2 */
#define HOST_PORT 8000
#define PAGE_URL "http://10.0.2.2:8000/"
#define HEAD_MAX 2048

static void *pa_alloc(unsigned int n) { return malloc(n); }
static void pa_free(void *p) { free(p); }

/* The console window must exist before any other window: creating it with
 * another window in front hangs the guest. */
static void step(const char *what)
{
	printf("%s\n", what);
	fflush(stdout);
}

static PRFileDesc *http_get(void)
{
	static const char req[] = "GET / HTTP/1.0\r\nHost: 10.0.2.2\r\n\r\n";
	PRFileDesc *fd;
	PRNetAddr addr;

	fd = PR_NewTCPSocket();
	if (!fd)
		return NULL;
	PR_InitializeNetAddr(PR_IpAddrNull, HOST_PORT, &addr);
	addr.inet.ip = PR_htonl(HOST_IP);
	if (PR_Connect(fd, &addr, PR_INTERVAL_NO_TIMEOUT) != PR_SUCCESS ||
	    PR_Send(fd, req, (PRInt32)(sizeof req - 1), 0,
		    PR_INTERVAL_NO_TIMEOUT) != (PRInt32)(sizeof req - 1)) {
		printf("connect/send failed, err %ld\n", (long)PR_GetError());
		PR_Close(fd);
		return NULL;
	}
	return fd;
}

/* Read the response, check the status line, and pass the body to the parser
 * stream in the chunks the network delivers. Returns the body size, or -1. */
static long stream_body(PRFileDesc *fd, NET_StreamClass *stream)
{
	static char head[HEAD_MAX + 1];
	char buf[512];
	long hlen = 0, body = 0;
	PRInt32 n;
	char *end;

	while ((n = PR_Recv(fd, buf, sizeof buf, 0, PR_INTERVAL_NO_TIMEOUT)) > 0) {
		if (hlen >= 0) {
			long take = n;

			if (take > HEAD_MAX - hlen)
				take = HEAD_MAX - hlen;
			memcpy(head + hlen, buf, (size_t)take);
			hlen += take;
			head[hlen] = 0;
			end = strstr(head, "\r\n\r\n");
			if (!end) {
				if (hlen >= HEAD_MAX) {
					step("response header too long");
					return -1;
				}
				continue;
			}
			*strchr(head, '\r') = 0;
			step(head);
			if (strncmp(head, "HTTP/1.", 7) || strncmp(head + 8, " 200", 4))
				return -1;
			/* Body bytes that arrived in this chunk after the header. */
			take -= hlen - ((end + 4) - head);
			n -= (PRInt32)take;
			memmove(buf, buf + take, (size_t)n);
			hlen = -1;
		}
		if (n > 0) {
			stream->put_block(stream, buf, n);
			body += n;
		}
	}
	if (n < 0) {
		printf("recv failed, err %ld\n", (long)PR_GetError());
		return -1;
	}
	return hlen < 0 ? body : -1;
}

int main(void)
{
	WindowPtr win;
	GrafPtr port;
	MWContext *cx;
	PA_Functions funcs;
	PA_InitData init;
	URL_Struct *url;
	NET_StreamClass *stream;
	PRFileDesc *fd;
	Rect bounds;
	int32 w, h;
	long body;
	char msg[64];

	step("fetchtest start");
	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	SetRect(&bounds, 330, 45, 635, 470);
	win = NewWindow(NULL, &bounds, (ConstStr255Param)"\pPage", true,
			documentProc, (WindowPtr)-1, false, 0);
	if (!win) {
		step("NewWindow FAILED");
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
	init.output_func = LO_ProcessTag;
	url = NET_CreateURLStruct(PAGE_URL, NET_DONT_RELOAD);
	if (!url) {
		step("NET_CreateURLStruct FAILED");
		return 1;
	}
	step("GET " PAGE_URL);
	fd = http_get();
	if (!fd)
		goto out;
	stream = PA_BeginParseMDL(FO_PRESENT, &init, url, cx);
	if (!stream) {
		step("PA_BeginParseMDL FAILED");
		PR_Close(fd);
		goto out;
	}
	body = stream_body(fd, stream);
	PR_Close(fd);
	if (body < 0) {
		step("fetch FAILED");
		stream->abort(stream, -1);
		goto out;
	}
	stream->complete(stream);
	qdfe_doc_size(&w, &h);
	sprintf(msg, "%ld bytes, doc %ld x %ld", body, (long)w, (long)h);
	step(msg);
out:
	step("click to quit");
	while (!Button())
		;
	CloseOpenTransport();
	return 0;
}
