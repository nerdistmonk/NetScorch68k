#ifndef HELPERSDLG_H
#define HELPERSDLG_H

/* The Preferences dialog's Helpers panel: the mime.* table of what to do
 * with each type of file downloaded. Items are numbered from 1 after
 * the dialog's own base items. */
enum { HELP_LIST = 1, HELP_NEW, HELP_EDIT, HELP_DELETE };

/* Sets the panel up in d once its items are appended; reads the table
 * from the prefs the first time. */
void Helpers_Show(DialogPtr d, short base);

/* Takes the list down before the panel's items are removed. */
void Helpers_Hide(void);

/* A click in the list: true, with *hit the Edit button, for a double
 * click; otherwise the event is used up. */
Boolean Helpers_Click(DialogPtr d, EventRecord *ev, short *hit);

/* The panel's item i (from 1) was hit. */
void Helpers_Hit(DialogPtr d, short i);

/* Writes the table's changes to the prefs (on OK). */
void Helpers_Save(void);

/* Forgets the table (when the dialog closes). */
void Helpers_Free(void);

#endif
