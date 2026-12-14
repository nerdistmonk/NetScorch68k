#ifndef FETIMER68K_H
#define FETIMER68K_H

/* Run every FE_SetTimeout callback that is due. Call from the event loop. */
void fe68k_FireTimeouts(void);

#endif
