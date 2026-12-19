#include <stdlib.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <fcntl.h>
#define NSPR20 1
#define _NSPR 1
#define HAVE_BOOLEAN 1
#define NETSCAPE 1
#define MOZILLA_CLIENT 1
#define MOCHA 1
#define LAYERS 1
#define mkstemp moz_mkstemp
int moz_mkstemp(char *path);
/* glibc's strcasestr is declared nonnull, which would let GCC drop
   xp_str.c's NULL check; declare glibc's first, then rename ours. */
#include <string.h>
#define strcasestr moz_strcasestr
typedef unsigned char boolean;
#ifndef O_BINARY
#define O_BINARY 0
#endif
/* net.h uses PRFileDesc; on the Mac the prefix headers pulled prio.h in. */
#include "prio.h"
