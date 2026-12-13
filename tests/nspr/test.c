#include <stdio.h>
#include "nspr.h"

static int counter;

static void worker(void *arg)
{
	int i;
	for (i = 0; i < 3; i++) {
		counter++;
		printf("worker %s: %d\n", (char *)arg, counter);
		PR_Sleep(PR_MillisecondsToInterval(200));
	}
}

int main(void)
{
	PRThread *t;
	PRIntervalTime a, b;

	printf("main reached\n");
	getchar();
	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	printf("NSPR on 68k: PR_Init ok\n");
	getchar();
	a = PR_IntervalNow();
	t = PR_CreateThread(PR_USER_THREAD, worker, (void *)"A", PR_PRIORITY_NORMAL,
		PR_LOCAL_THREAD, PR_JOINABLE_THREAD, 0);
	printf("thread %s\n", t ? "created" : "FAILED");
	if (t) PR_JoinThread(t);
	b = PR_IntervalNow();
	printf("joined, counter=%d, %u ms\n", counter,
		(unsigned)PR_IntervalToMilliseconds(b - a));
	printf("DONE\n");
	printf("press Return to quit\n");
	getchar();
	return 0;
}
