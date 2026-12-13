#include <stdio.h>
#include <string.h>
#include "nspr.h"

extern void CloseOpenTransport(void) __asm__("CLOSEOPENTRANSPORT");

int main(void)
{
	PRFileDesc *fd;
	PRNetAddr addr;
	char buf[512];
	PRInt32 n, total = 0;
	const char *req = "GET / HTTP/1.0\r\n\r\n";

	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	printf("PR_Init ok\n");
	getchar();
	fd = PR_NewTCPSocket();
	printf("socket %s\n", fd ? "ok" : "FAILED");
	if (!fd) goto done;
	getchar();
	PR_InitializeNetAddr(PR_IpAddrNull, 8000, &addr);
	addr.inet.ip = PR_htonl(0x0A000202);
	if (PR_Connect(fd, &addr, PR_INTERVAL_NO_TIMEOUT) != PR_SUCCESS) {
		printf("connect FAILED err=%d os=%d\n", (int)PR_GetError(), (int)PR_GetOSError());
		goto done;
	}
	printf("connected\n");
	n = PR_Send(fd, req, (PRInt32)strlen(req), 0, PR_INTERVAL_NO_TIMEOUT);
	printf("sent %d\n", (int)n);
	while ((n = PR_Recv(fd, buf, sizeof buf - 1, 0, PR_INTERVAL_NO_TIMEOUT)) > 0) {
		buf[n] = 0;
		total += n;
		printf("%s", buf);
	}
	printf("\nrecv total %d (last %d, err %d)\n", (int)total, (int)n, (int)PR_GetError());
	printf("closing\n");
	getchar();
	PR_Close(fd);
	printf("closed\n");
done:
	printf("DONE, press Return\n");
	getchar();
	printf("calling CloseOpenTransport\n");
	getchar();
	CloseOpenTransport();
	printf("OT closed\n");
	getchar();
	printf("exiting\n");
	return 0;
}
