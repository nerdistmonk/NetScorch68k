/* Prefix header for compiling the Netscape client layers (layout, xp, network)
 * with GCC. Mirrors build/mac/NSCrossProductDefines.h and Client.Prefix.h. */
/* OpenTransport's SIGHUP enum must come before newlib's signal.h macros. */
#include <OpenTransport.h>
#include <stdlib.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <fcntl.h>

#define OLDROUTINELOCATIONS 0
#define NSPR20 1
#define _NSPR 1
#define _NO_FAST_STRING_INLINES_ 1
#define HAVE_BOOLEAN 1
#define NETSCAPE 1
#define OJI 1
#define MOCHA 1
#define MOCHAFILE 1
#define LAYERS 1
#define MOZILLA_CLIENT 1
#define DEVELOPER_DEBUG 1

/* mcom_db.h declares mkstemp(const char *), which clashes with newlib. */
#define mkstemp moz_mkstemp
typedef unsigned char boolean;
#ifndef O_BINARY
#define O_BINARY 0
#endif
