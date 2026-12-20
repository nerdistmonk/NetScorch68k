/*
 * randhost: checks network/ssl/tlsrand.c, the random pool for TLS, with
 * the real XP_File layer (the seed file goes to $HOME/.netscape, here a
 * fresh temporary folder). Run by check.sh; prints "randhost: all N
 * checks passed" or each failure.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nethost.h"
#include "tlsrand.h"

/* For the harness's stubs.c: the pool never alerts. */
void
nethost_alert(const char *msg)
{
	printf("alert: %s\n", msg);
}

static int checks, failures;
static char seedpath[1100];

static void
check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		failures++;
		printf("randhost: FAILED: %s\n", what);
	}
}

/* Reads the seed file; its length, or -1 if there is none. */
static long
read_seed(unsigned char *buf, size_t size)
{
	FILE *f = fopen(seedpath, "rb");
	size_t n;

	if (!f)
		return -1;
	n = fread(buf, 1, size, f);
	fclose(f);
	return (long)n;
}

static void
write_seed(const void *data, size_t len)
{
	FILE *f = fopen(seedpath, "wb");

	if (!f || fwrite(data, 1, len, f) != len || fclose(f) != 0) {
		perror(seedpath);
		exit(2);
	}
}

/* Clears the pool and feeds it a fixed set of inputs worth 128 bits. */
static void
feed(const char *a, const char *b)
{
	NET_RandClear();
	NET_RandAdd(a, strlen(a), 64);
	NET_RandAdd(b, strlen(b), 64);
}

int
main(void)
{
	char dir[] = "/tmp/randhostXXXXXX";
	unsigned char x[32], y[32], z[32], s1[64], s2[64];
	char netscape[sizeof dir + 16];
	long n;

	if (!mkdtemp(dir)) {
		perror("mkdtemp");
		return 2;
	}
	snprintf(netscape, sizeof netscape, "%s/.netscape", dir);
	if (mkdir(netscape, 0700) != 0) {
		perror(netscape);
		return 2;
	}
	snprintf(seedpath, sizeof seedpath, "%s/random_seed", netscape);
	setenv("HOME", dir, 1);

	/* Credit. */
	memset(x, 0xA5, sizeof x);
	check(!NET_RandReady(), "a new pool isn't ready");
	check(!NET_RandBytes(x, sizeof x), "a new pool gives no bytes");
	memset(y, 0xA5, sizeof y);
	check(memcmp(x, y, sizeof x) == 0, "a refused request leaves out alone");
	NET_RandAdd("abc", 3, 127);
	check(!NET_RandReady(), "127 bits isn't ready");
	NET_RandAdd("d", 1, 0);
	check(!NET_RandReady(), "an uncredited input adds nothing");
	NET_RandAdd("e", 1, 1);
	check(NET_RandReady(), "128 bits is ready");
	NET_RandAdd("f", 1, (unsigned)-1);
	check(NET_RandReady(), "a huge credit doesn't wrap around");
	NET_RandClear();
	check(!NET_RandReady(), "a cleared pool isn't ready");

	/* Output depends on every input and only on the inputs: there is no
	 * other source, as on the Mac. */
	feed("mouse", "ticks");
	check(NET_RandBytes(x, sizeof x), "a ready pool gives bytes");
	check(NET_RandBytes(y, sizeof y), "and again");
	check(memcmp(x, y, sizeof x) != 0, "two requests differ");
	feed("mouse", "ticks");
	NET_RandBytes(z, sizeof z);
	check(memcmp(x, z, sizeof x) == 0, "the same inputs give the same bytes");
	feed("mouse", "tickt");
	NET_RandBytes(z, sizeof z);
	check(memcmp(x, z, sizeof x) != 0, "one changed byte changes the bytes");
	feed("mous", "eticks");
	NET_RandBytes(z, sizeof z);
	check(memcmp(x, z, sizeof x) != 0, "inputs don't run together");
	feed("mouse", "ticks");
	NET_RandAdd("late", 4, 0);
	NET_RandBytes(z, sizeof z);
	check(memcmp(x, z, sizeof x) != 0, "a later input counts");

	/* The seed file. */
	NET_RandClear();
	NET_RandLoadSeed();
	check(!NET_RandReady(), "no seed file: not ready");
	check(read_seed(s1, sizeof s1) == -1, "no seed file is made from nothing");
	NET_RandSaveSeed();
	check(read_seed(s1, sizeof s1) == -1, "an unready pool saves nothing");
	feed("mouse", "ticks");
	NET_RandSaveSeed();
	check(read_seed(s1, sizeof s1) == 32, "a ready pool saves 32 bytes");
	NET_RandClear();
	NET_RandLoadSeed();
	check(NET_RandReady(), "a whole seed file makes the pool ready");
	n = read_seed(s2, sizeof s2);
	check(n == 32 && memcmp(s1, s2, 32) != 0,
	    "loading replaces the seed file at once");
	NET_RandClear();
	write_seed(s1, 31);
	NET_RandLoadSeed();
	check(!NET_RandReady(), "a short seed file isn't trusted");
	check(read_seed(s2, sizeof s2) == 31, "and is left alone");
	NET_RandClear();
	write_seed(s1, 33);
	NET_RandLoadSeed();
	check(!NET_RandReady(), "a long seed file isn't trusted");
	NET_RandClear();
	write_seed(s1, 32);
	NET_RandLoadSeed();
	NET_RandBytes(x, sizeof x);
	NET_RandClear();
	write_seed(s1, 32);
	NET_RandLoadSeed();
	NET_RandBytes(y, sizeof y);
	check(memcmp(x, y, sizeof x) == 0, "the same seed gives the same bytes");

	unlink(seedpath);
	rmdir(netscape);
	rmdir(dir);
	NET_RandClear();
	if (failures)
		return 1;
	printf("randhost: all %d checks passed\n", checks);
	return 0;
}
