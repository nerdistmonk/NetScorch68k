/* The harness's own pieces shared between nethost.c and stubs.c. */
#ifndef NETHOST_H
#define NETHOST_H

#include "structs.h"

void nethost_alert(const char *msg);
void nethost_prefs_init(void);
/* value is a JavaScript literal: "string", true, false or a number. */
void nethost_set_pref(const char *name, const char *value);
MWContext *nethost_new_context(void);
/* Sleeps briefly when no socket is busy, as WaitNextEvent does. */
void nethost_idle(void);
void nethost_fire_timeouts(void);
/* Counts a finished load as a new session history entry, so a later load
 * is no longer the current page (as a link is in the browser), and keeps
 * whether it was secure. */
void nethost_history_add(URL_Struct *url);
/* The answer to login prompts ("user:pass"), NULL to cancel them. */
extern const char *nethost_login;
/* The time (seconds since 1970) TLS checks certificates against; 0 for the
 * real time. */
extern long long nethost_clock;
void nethost_login_reset(void);

#endif
