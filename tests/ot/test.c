#include <stdio.h>
#include <string.h>
#include <OpenTransport.h>
#include <OpenTptInternet.h>

/* Fetch a page from the emulator host (slirp: 10.0.2.2) over Open Transport. */
#define HOST_IP ((10UL << 24) | (0UL << 16) | (2UL << 8) | 2UL)
#define HOST_PORT 8000

int main(void)
{
	OSStatus err;
	EndpointRef ep;
	InetAddress addr;
	TCall call;
	TEndpointInfo info;
	long n, total = 0;
	int flags;
	char buf[512];
	static const char req[] = "GET / HTTP/1.0\r\n\r\n";

	printf("Open Transport test\n");
	err = InitOpenTransport();
	printf("InitOpenTransport: %ld\n", (long)err);
	if (err != noErr) goto done;

	ep = OTOpenEndpoint(OTCreateConfiguration(kTCPName), 0, &info, &err);
	printf("OTOpenEndpoint: %ld\n", (long)err);
	if (err != noErr) goto done;

	err = OTBind(ep, NULL, NULL);
	printf("OTBind: %ld\n", (long)err);
	if (err != noErr) goto done;

	OTInitInetAddress(&addr, HOST_PORT, HOST_IP);
	memset(&call, 0, sizeof call);
	call.addr.buf = (UInt8 *)&addr;
	call.addr.len = sizeof addr;
	err = OTConnect(ep, &call, NULL);
	printf("OTConnect: %ld\n", (long)err);
	if (err != noErr) goto done;

	n = OTSnd(ep, (void *)req, sizeof req - 1, 0);
	printf("OTSnd: %ld\n", n);
	for (;;) {
		n = OTRcv(ep, buf, sizeof buf - 1, (OTFlags *)&flags);
		if (n == kOTLookErr) {
			OTResult look = OTLook(ep);
			printf("OTLook: %ld\n", (long)look);
			if (look == T_ORDREL) { OTRcvOrderlyDisconnect(ep); break; }
			if (look == T_DISCONNECT) { OTRcvDisconnect(ep, NULL); break; }
			continue; /* T_DATA, T_GODATA: just read again */
		}
		if (n <= 0) break;
		if (total == 0) { buf[n] = 0; printf("first bytes: %.60s\n", buf); }
		total += n;
	}
	printf("received %ld bytes (last result %ld)\n", total, n);
	OTCloseProvider(ep);
done:
	CloseOpenTransport();
	printf("DONE\npress Return to quit\n");
	getchar();
	return 0;
}
