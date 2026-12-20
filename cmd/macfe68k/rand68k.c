/* The Mac's entropy sources for TLS's random pool (network/ssl/tlsrand.h).
 *
 * Each input is the Microseconds timer at the moment, with whatever came
 * with it, and is credited with far less than it likely holds: human
 * timing measured in microseconds varies by milliseconds.
 * - Launch: the seed file (256 bits, if whole), then the clock, timers,
 *   free memory and a stack address (no credit).
 * - Clicks and key presses: 2 bits each. Auto-repeated keys get none,
 *   as the system times them.
 * - Mouse movement: 1 bit per tick in which the mouse has moved.
 * - Network reads (from NSPR): no credit, as their timing can be seen on
 *   the network; mixed in all the same.
 * A first run without a seed file needs about 13 seconds of mouse
 * movement, or 64 clicks and key presses, before https works. */

#include <Events.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Timer.h>
#include "xp_core.h"
#include "tlsrand.h"
#include "rand68k.h"

static Point last_where;
static unsigned long last_tick;

void fe68k_RandStart(void)
{
	struct {
		UnsignedWide us;
		unsigned long ticks, secs;
		long free_mem;
		void *stack;
		Point where;
	} s;

	NET_RandLoadSeed();
	Microseconds(&s.us);
	s.ticks = TickCount();
	GetDateTime(&s.secs);
	s.free_mem = FreeMem();
	s.stack = &s;
	GetMouse(&s.where);
	NET_RandAdd(&s, sizeof s, 0);
}

void fe68k_RandEvent(const EventRecord *ev)
{
	struct {
		UnsignedWide us;
		EventRecord ev;
	} s;
	unsigned bits;

	switch (ev->what) {
	case mouseDown:
	case mouseUp:
	case keyDown:
		bits = 2;
		break;
	case autoKey:
		bits = 0;
		break;
	default:
		if (ev->where.h == last_where.h &&
		    ev->where.v == last_where.v)
			return;
		last_where = ev->where;
		if ((unsigned long)ev->when == last_tick)
			return;
		last_tick = (unsigned long)ev->when;
		bits = 1;
		break;
	}
	Microseconds(&s.us);
	s.ev = *ev;
	NET_RandAdd(&s, sizeof s, bits);
}

void fe68k_RandNet(void)
{
	UnsignedWide us;

	Microseconds(&us);
	NET_RandAdd(&us, sizeof us, 0);
}

void fe68k_RandSave(void)
{
	NET_RandSaveSeed();
}
