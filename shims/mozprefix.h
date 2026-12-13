/* Prefix header for compiling the Mozilla client layers (layout, xp, network)
 * with GCC. Mirrors build/mac/NSCrossProductDefines.h and Client.Prefix.h. */
#include <stdlib.h>
#include <time.h>

#define OLDROUTINELOCATIONS 0
#define NSPR20 1
#define _NSPR 1
#define _NO_FAST_STRING_INLINES_ 1
#define HAVE_BOOLEAN 1
#define NETSCAPE 1
#define OTUNIXERRORS 1
#define OJI 1
#define MOCHA 1
#define MOCHAFILE 1
#define JAVA 1
#define EDITOR 1
#define LAYERS 1
#define MOZILLA_CLIENT 1
#define DEVELOPER_DEBUG 1

/* mcom_db.h declares mkstemp(const char *), which clashes with newlib. */
#define mkstemp moz_mkstemp
