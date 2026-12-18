/* Force-included for cmd/stubfe/stubctxt.c: its context function table predates
 * the XP_MAC and plugin entries in mk_cx_fn.h, so the missing handlers are
 * declared here and defined in stubfe_extra.c. */
extern int STUBFE_MeasureText();
extern void STUBFE_CreateEmbedWindow();
extern void STUBFE_SaveEmbedWindow();
extern void STUBFE_RestoreEmbedWindow();
extern void STUBFE_DestroyEmbedWindow();
extern void STUBFE_InvalidateEntireTableOrCell();
struct MWContext_;
struct _XP_Rect;
extern void STUBFE_DisplayAddRowOrColBorder(struct MWContext_ *, struct _XP_Rect *, char);
extern void STUBFE_UpdateEnableStates();
extern void STUBFE_GetDefaultBackgroundColor();
