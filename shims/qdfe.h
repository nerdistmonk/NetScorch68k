#ifndef QDFE_H
#define QDFE_H

#include <Events.h>

/* Create a context that draws into port (document coordinates; scroll with
 * SetOrigin). Returns NULL on failure. */
MWContext *qdfe_new_context(GrafPtr port);

/* Document size last reported by layout. */
void qdfe_doc_size(int32 *w, int32 *h);

/* Events for the port's window. Points are local (document) coordinates.
 * qdfe_click returns the form data when a Submit button was clicked; free
 * it with LO_FreeSubmitData. */
LO_FormSubmitData *qdfe_click(MWContext *cx, Point pt, EventModifiers mods);
void qdfe_key(MWContext *cx, char c, EventModifiers mods);
/* Blink the caret; call often. */
void qdfe_idle(MWContext *cx);
/* Repaint the whole port (call between BeginUpdate and EndUpdate). */
void qdfe_refresh(MWContext *cx);
/* Drop keyboard focus, saving the field's text. Call before the document
 * is discarded. */
void qdfe_blur(MWContext *cx);

#endif
