#ifndef QDFE_H
#define QDFE_H

#include <Events.h>
#include <TextEdit.h>

/* Create a context that draws into port (document coordinates; scroll with
 * SetOrigin). Returns NULL on failure. */
MWContext *qdfe_new_context(GrafPtr port);

/* Bits per pixel of the current port (1 for a black-and-white port). */
short qdfe_depth(void);

/* Document size last reported by layout. */
void qdfe_doc_size(int32 *w, int32 *h);

/* Events for the port's window. Points are local (document) coordinates.
 * qdfe_click and qdfe_key return the form data when a Submit button was
 * clicked or Return submitted a form; free it with LO_FreeSubmitData. */
LO_FormSubmitData *qdfe_click(MWContext *cx, Point pt, EventModifiers mods);
LO_FormSubmitData *qdfe_key(MWContext *cx, char c, EventModifiers mods);
/* Blink the caret; call often. */
void qdfe_idle(MWContext *cx);
/* Repaint the page area: the port rect within the clip region's bounds.
 * Layout also takes the page width from that area. */
void qdfe_refresh(MWContext *cx);
/* Ask for the page area to be repainted at the next update event. */
void qdfe_invalidate(void);
/* Drop keyboard focus, saving the field's text. Call before the document
 * is discarded. */
void qdfe_blur(MWContext *cx);
/* Edit menu support. qdfe_edit_field describes the focused text field: its
 * TextEdit record (NULL for a password field, which has no selection), whether
 * it takes line breaks, and its MAXLENGTH (0 for none). It returns 0 when no
 * field has the focus, otherwise a number that changes whenever the focus
 * moves. Call with the page's port state. */
long qdfe_edit_field(TEHandle *te, int *multiline, long *max);
/* Redraw the focused field after its TextEdit text was replaced. */
void qdfe_edit_redraw(MWContext *cx);
/* A copy of the focused password field's text, or NULL. */
Handle qdfe_secret_get(void);
/* Replace the focused password field's text with n bytes of s. */
void qdfe_secret_set(MWContext *cx, const char *s, long n);
/* The absolute URL of the link at pt, or NULL; free it with XP_FREE. */
char *qdfe_link_at(MWContext *cx, Point pt);

#endif
