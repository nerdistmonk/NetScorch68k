#ifndef QDFE_H
#define QDFE_H

#include <Events.h>
#include <Files.h>
#include <TextEdit.h>

/* Create a context that draws into port (document coordinates; scroll with
 * SetOrigin). Returns NULL on failure. Each context keeps its view in
 * fe.view; all share one ContextFuncs table. */
MWContext *qdfe_new_context(GrafPtr port);
/* Free the context and its view and image context. Interrupt its loads,
 * discard its document and end its session history first. */
void qdfe_free_context(MWContext *cx);
/* Make the context's port the current port. */
void qdfe_use_port(MWContext *cx);
/* Show or hide the focused text field's selection and caret, for window
 * activation. */
void qdfe_activate(MWContext *cx, int on);

/* The fonts for proportional and fixed text, each with its size in points
 * for HTML's default size 3, and the background of pages that set none.
 * They apply to pages laid out after the call. */
void qdfe_set_fonts(short prop, short prop_size, short fixed,
		    short fixed_size);
void qdfe_set_bg(unsigned char r, unsigned char g, unsigned char b);

/* Bits per pixel of the current port (1 for a black-and-white port). */
short qdfe_depth(void);

/* Document size last reported by layout. */
void qdfe_doc_size(MWContext *cx, int32 *w, int32 *h);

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
void qdfe_invalidate(MWContext *cx);
/* The page's words, lines ending in CR, floating boxes last. NULL if there
 * are none or memory runs out; free with XP_FREE. */
char *qdfe_page_text(MWContext *cx);
/* Drop keyboard focus, saving the field's text. Call before the document
 * is discarded. */
void qdfe_blur(MWContext *cx);
/* Tab: move the keyboard focus to the next stop on the page, or the
 * previous one if !forward, setting *left to *bottom to its extent in
 * document coordinates.  0 when there is none: the focus leaves the page. */
int qdfe_tab(MWContext *cx, int forward, long *left, long *top, long *right,
	     long *bottom);
/* The Location field has taken the focus. */
void qdfe_tab_reset(MWContext *cx);
/* A key for the stop with the focus ring; true if used.  It may set *sub
 * to form data to submit or *link to a URL to follow (XP_FREE it). */
int qdfe_ring_key(MWContext *cx, char c, LO_FormSubmitData **sub,
		  char **link);
/* Edit menu support. qdfe_edit_field describes the focused text field: its
 * TextEdit record, whether it takes line breaks, its MAXLENGTH (0 for none)
 * and whether it's a password field, whose record holds only bullets. It
 * returns 0 when no field has the focus, otherwise a number that changes
 * whenever the focus moves. Call with the page's port state. */
long qdfe_edit_field(MWContext *cx, TEHandle *te, int *multiline, long *max,
		     int *secret);
/* Scroll te back to its start. A one-line field's destRect is made much
 * wider than the view: TextEdit only scrolls sideways within it. */
void qdfe_te_home(TEHandle te, int one_line);
/* Redraw the focused field after its TextEdit text was replaced. */
void qdfe_edit_redraw(MWContext *cx);
/* A copy of the focused password field's text, or NULL. */
Handle qdfe_secret_get(MWContext *cx);
/* Replace the focused password field's selection with n bytes of s. */
void qdfe_secret_replace(MWContext *cx, const char *s, long n);
/* The absolute URL of the link at pt, or NULL; free it with XP_FREE. */
char *qdfe_link_at(MWContext *cx, Point pt);
/* The URL of the picture at pt, or NULL; free it with XP_FREE. */
char *qdfe_image_at(MWContext *cx, Point pt);
int qdfe_choose_file(FSSpec *fs);
const char *qdfe_title_at(MWContext *cx, Point pt);

#endif
