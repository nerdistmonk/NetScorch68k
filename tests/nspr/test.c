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
	{
		PRFileDesc *f;
		char rb[16] = "";
		PRInt32 w = -1, r = -1;
		printf("file: opening\n");
		f = PR_Open("nsprfile.txt", PR_RDWR | PR_CREATE_FILE | PR_TRUNCATE, 0644);
		printf("file: open %s\n", f ? "ok" : "FAILED");
		if (f) {
			w = PR_Write(f, "hello", 5);
			printf("file: wrote %d\n", (int)w);
			PR_Seek(f, 0, PR_SEEK_SET);
			printf("file: seeked\n");
			r = PR_Read(f, rb, 5);
			rb[r > 0 ? r : 0] = 0;
			printf("file: read %d \"%s\"\n", (int)r, rb);
			PR_Close(f);
			printf("file: closed\n");
		}
	}
	printf("DONE\n");
	printf("press Return to quit\n");
	getchar();
	return 0;
}
