/* The Mac's entropy sources for TLS's random pool (rand68k.c). */
#ifndef RAND68K_H
#define RAND68K_H

#include <Events.h>

/* At launch: loads the seed file and mixes in the start-up state. */
extern void fe68k_RandStart(void);

/* For every event WaitNextEvent returns, null events included. */
extern void fe68k_RandEvent(const EventRecord *ev);

/* For every network read (NSPR's macsockotpt.c). */
extern void fe68k_RandNet(void);

/* At quit: writes a new seed file. */
extern void fe68k_RandSave(void);

#endif
