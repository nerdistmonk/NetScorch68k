/* Front-end timeouts (FE_SetTimeout/FE_ClearTimeout) on the Tick count.
 * The application's event loop calls fe68k_FireTimeouts to run the due ones;
 * netlib uses them to keep connections moving. fe68k_Yield gives background
 * apps time during long work outside the event loop. */

#include <stdlib.h>
#include <Events.h>
#include "xp_core.h"
#include "structs.h"
#include "ntypes.h"
#include "fe_proto.h"
#include "fetimer68k.h"

typedef struct fe_timer {
	struct fe_timer *next;
	TimeoutCallbackFunction func;
	void *closure;
	unsigned long due;
} fe_timer;

static fe_timer *timers;

void *FE_SetTimeout(TimeoutCallbackFunction func, void *closure, uint32 msecs)
{
	fe_timer *t = malloc(sizeof *t);

	if (!t)
		return NULL;
	t->func = func;
	t->closure = closure;
	/* At least one tick ahead, so a callback that re-arms itself with 0 ms
	 * cannot keep fe68k_FireTimeouts looping. */
	t->due = TickCount() + 1 + msecs * 60 / 1000;
	t->next = timers;
	timers = t;
	return t;
}

void FE_ClearTimeout(void *timer_id)
{
	fe_timer **pp;

	for (pp = &timers; *pp; pp = &(*pp)->next) {
		if (*pp == timer_id) {
			fe_timer *t = *pp;

			*pp = t->next;
			free(t);
			return;
		}
	}
}

void fe68k_FireTimeouts(void)
{
	unsigned long now = TickCount();
	fe_timer **pp = &timers;

	/* A callback may add or clear timers, so unlink before calling and
	 * restart the scan afterwards. */
	while (*pp) {
		fe_timer *t = *pp;

		if ((long)(now - t->due) >= 0) {
			TimeoutCallbackFunction func = t->func;
			void *closure = t->closure;

			*pp = t->next;
			free(t);
			func(closure);
			pp = &timers;
		} else {
			pp = &t->next;
		}
	}
}

/* An empty event mask leaves every event queued for the main loop; with
 * nothing to return, WaitNextEvent lets the Process Manager run background
 * apps. At most about ten times a second, so the work isn't slowed much. */
void fe68k_Yield(void)
{
	static unsigned long last;
	EventRecord ev;

	if (TickCount() - last < 6)
		return;
	WaitNextEvent(0, &ev, 0, NULL);
	last = TickCount();
}
