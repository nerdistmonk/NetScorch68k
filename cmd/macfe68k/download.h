/* download: saving a document to disk, with a progress window for each
 * file while browsing goes on (as cmd/macfe/central/msv2dsk.cp). */
#ifndef DOWNLOAD_H
#define DOWNLOAD_H

#include <Events.h>
#include <Dialogs.h>
#include "net.h"

/* Asks where to save url's document (loading in cx), creates the file,
 * moves the load to a download context of its own with a progress window,
 * and returns the stream that writes the file. If the Save dialog is
 * cancelled or the file can't be made, the stream stops the load. NULL
 * only when out of memory. */
NET_StreamClass *DL_NewStream(URL_Struct *url, MWContext *cx);

/* Whether w is a download's progress window. */
int DL_IsWindow(WindowPtr w);

/* Events for a progress window: a click (part from FindWindow), an
 * update, an (de)activate. Each returns whether w was one. */
int DL_Click(EventRecord *ev, short part, WindowPtr w);
int DL_Update(WindowPtr w);
int DL_Activate(WindowPtr w, int on);

/* Cancels the download whose window is w (its close box, File > Close,
 * Command-period or Escape). */
void DL_Cancel(WindowPtr w);

/* Closes the windows of downloads that have finished; call from the event
 * loop. */
void DL_Idle(void);

/* How many downloads are in progress. */
int DL_Count(void);

/* Stops every download (at quit); their part-saved files are deleted. */
void DL_CancelAll(void);

/* From browser.c: a note alert; taking an update event for a browser
 * window during a modal dialog, keeping its damage; and redrawing the
 * damage kept, after the dialog. */
void fe_note(const char *msg);
void fe_hold_update(WindowPtr w);
void fe_modal_done(void);
/* Before a dialog the user didn't ask for: waits, with a notification,
 * while NetScorch is behind another application. Returns 0 if the dialog
 * should be skipped (a Quit came meanwhile). */
int fe_wait_front(void);
/* The filter for modal dialogs and alerts: other windows' updates are
 * held for fe_modal_done, download windows are drawn, and the standard
 * filter does the rest. */
pascal Boolean fe_modal_filter(DialogPtr d, EventRecord *ev, short *item);

#endif
