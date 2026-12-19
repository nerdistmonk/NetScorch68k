#ifndef PREFSDLG_H
#define PREFSDLG_H

#include <Dialogs.h>

/* Hands the front end and layout the display prefs: fonts, colours and
 * whether pages may set their own colours. Call after PREF_Init. */
void PrefsDlg_Apply(void);

/* Edit > Preferences. current_url (or NULL) is for Use Current Page.
 * Returns 1 if open pages should be laid out again for new display
 * prefs. */
int PrefsDlg_Run(const char *current_url);

/* The page a new window opens with: a string to free with XP_FREE, or
 * NULL for a blank page. */
char *PrefsDlg_StartPage(void);

/* The home page, for Go > Home: a string to free with XP_FREE, or NULL
 * if none is set. */
char *PrefsDlg_HomePage(void);

/* For the Preferences dialog and those it opens: draws other dialogs
 * and download windows for an update event and holds browser windows'
 * damage, returning 1 if ev was such an update (now a null event). */
int PrefsDlg_Update(DialogPtr d, EventRecord *ev);

/* Their modal filter: updates as above, the Helpers list, dragging by
 * the title bar and Cut, Copy, Paste and Select All in text fields. */
pascal Boolean PrefsDlg_Filter(DialogPtr d, EventRecord *ev, short *hit);

#endif
