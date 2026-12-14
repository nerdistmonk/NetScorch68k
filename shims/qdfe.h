#ifndef QDFE_H
#define QDFE_H

/* Create a context that draws into port (document coordinates; scroll with
 * SetOrigin). Returns NULL on failure. */
MWContext *qdfe_new_context(GrafPtr port);

/* Document size last reported by layout. */
void qdfe_doc_size(int32 *w, int32 *h);

#endif
