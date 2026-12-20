/* NetScorch has no JavaScript: js/src, lib/libmocha and modules/libhook
 * aren't built. These stand in for what layout, the parser and netlib
 * still call, each doing what the real one did with JavaScript off:
 * events go straight to their closures, scripts aren't run and nothing
 * is reflected into JavaScript. */

#include "xp.h"
#include "libmocha.h"
#include "libevent.h"
#include "hk_funcs.h"

char js_language_name[] = "JavaScript";
char js_content_type[] = "application/x-javascript";

JSBool LM_CanDoJS(MWContext *context)
{
	(void)context;
	return JS_FALSE;
}

JSBool LM_IsActive(MWContext *context)
{
	(void)context;
	return JS_FALSE;
}

JSBool LM_GetMochaEnabled(void)
{
	return JS_FALSE;
}

void LM_ForceJSEnabled(MWContext *cx)
{
	(void)cx;
}

/* With JavaScript off the lock is never taken: the callers check
 * LM_CanDoJS or LM_GetMochaEnabled first. */
JSBool PR_CALLBACK LM_AttemptLockJS(JSLockReleaseFunc fn, void *data)
{
	(void)fn; (void)data;
	return JS_FALSE;
}

void PR_CALLBACK LM_UnlockJS(void)
{
}

char *LM_EvaluateAttribute(MWContext *context, char *expr, uint lineno)
{
	(void)context; (void)expr; (void)lineno;
	return NULL;
}

void LM_SetActiveLayer(MWContext *context, int32 layer_id)
{
	(void)context; (void)layer_id;
}

void LM_DropSavedWindow(MWContext *context, void *window)
{
	(void)context; (void)window;
}

JSBool LM_SetDecoderStream(MWContext *context, NET_StreamClass *stream,
			   URL_Struct *url_struct, JSBool free_stream_on_close)
{
	(void)context; (void)stream; (void)url_struct; (void)free_stream_on_close;
	return JS_FALSE;
}

/* wysiwyg: URLs hold what document.write() wrote, so there are none. */
NET_StreamClass *LM_WysiwygCacheConverter(MWContext *context,
	URL_Struct *url_struct, const char *wysiwyg_url, const char *base_href)
{
	(void)context; (void)url_struct; (void)wysiwyg_url; (void)base_href;
	return NULL;
}

const char *LM_SkipWysiwygURLPrefix(const char *url_string)
{
	return url_string;
}

JSBool LM_SendOnLocate(MWContext *context, struct lo_NameList_struct *name_rec)
{
	(void)context; (void)name_rec;
	return JS_TRUE;
}

JSObject *LM_ReflectForm(MWContext *context, struct lo_FormData_struct *form_data,
			 PA_Tag *tag, int32 layer_id, uint index)
{
	(void)context; (void)form_data; (void)tag; (void)layer_id; (void)index;
	return NULL;
}

JSObject *LM_ReflectFormElement(MWContext *context, int32 layer_id,
				int32 form_id, int32 element_id, PA_Tag *tag)
{
	(void)context; (void)layer_id; (void)form_id; (void)element_id; (void)tag;
	return NULL;
}

JSObject *LM_ReflectLink(MWContext *context, LO_AnchorData *anchor_data,
			 PA_Tag *tag, int32 layer_id, uint index)
{
	(void)context; (void)anchor_data; (void)tag; (void)layer_id; (void)index;
	return NULL;
}

JSObject *LM_ReflectNamedAnchor(MWContext *context,
	struct lo_NameList_struct *name_rec, PA_Tag *tag, int32 layer_id,
	uint index)
{
	(void)context; (void)name_rec; (void)tag; (void)layer_id; (void)index;
	return NULL;
}

JSObject *LM_ReflectImage(MWContext *context, LO_ImageStruct *image_data,
			  PA_Tag *tag, int32 layer_id, uint index)
{
	(void)context; (void)image_data; (void)tag; (void)layer_id; (void)index;
	return NULL;
}

JSObject *LM_ReflectLayer(MWContext *context, int32 layer_id,
			  int32 parent_layer_id, PA_Tag *tag)
{
	(void)context; (void)layer_id; (void)parent_layer_id; (void)tag;
	return NULL;
}

JSPrincipals *LM_NewJSPrincipals(URL_Struct *archive, char *name,
				 const char *codebase)
{
	(void)archive; (void)name; (void)codebase;
	return NULL;
}

/* A mouse-over is cancelled so that the caller shows the link's URL. */
JSBool ET_SendEvent(MWContext *pContext, LO_Element *pElement,
		    JSEvent *pEvent, ETClosureFunc fnClosure, void *whatever)
{
	ETEventStatus status = EVENT_OK;

	if (pEvent->type == EVENT_MOUSEOVER)
		status = EVENT_CANCEL;
	if (fnClosure)
		fnClosure(pContext, pElement, pEvent->type, whatever, status);
	XP_FREE(pEvent);
	return JS_TRUE;
}

void ET_SendLoadEvent(MWContext *pContext, int32 type, ETVoidPtrFunc fnClosure,
		      NET_StreamClass *stream, int32 layer_id, Bool resize_reload)
{
	(void)pContext; (void)type; (void)layer_id; (void)resize_reload;
	if (fnClosure)
		fnClosure(stream);
}

void ET_SendImageEvent(MWContext *pContext, LO_ImageStruct *image_data,
		       LM_ImageEvent event)
{
	(void)pContext; (void)image_data; (void)event;
}

void ET_InterruptContext(MWContext *pContext)
{
	(void)pContext;
}

void ET_EvaluateScript(MWContext *pContext, char *buffer, ETEvalStuff *stuff,
		       ETEvalAckFunc fn)
{
	(void)pContext; (void)buffer;
	fn(stuff->data, NULL, 0, NULL, NULL, JS_FALSE);
	XP_FREE(stuff);
}

void ET_ReflectObject(MWContext *pContext, void *lo_ele, void *tag,
		      int32 layer_id, uint index, ReflectedObject type)
{
	(void)pContext; (void)lo_ele; (void)tag; (void)layer_id; (void)index;
	(void)type;
}

void ET_ReflectFormElement(MWContext *pContext, void *form,
			   LO_FormElementStruct *form_element, PA_Tag *tag)
{
	(void)pContext; (void)form; (void)form_element; (void)tag;
}

void ET_ReflectWindow(MWContext *pContext,
		      PA_Block onLoad, PA_Block onUnload,
		      PA_Block onFocus, PA_Block onBlur, PA_Block onHelp,
		      PA_Block onMouseOver, PA_Block onMouseOut, PA_Block onDragDrop,
		      PA_Block onMove, PA_Block onResize,
		      PA_Block id, char *all, Bool bDelete,
		      int newline_count)
{
	(void)pContext; (void)onLoad; (void)onUnload; (void)onFocus;
	(void)onBlur; (void)onHelp; (void)onMouseOver; (void)onMouseOut;
	(void)onDragDrop; (void)onMove; (void)onResize; (void)id; (void)all;
	(void)bDelete; (void)newline_count;
}

void ET_SetActiveForm(MWContext *pContext, struct lo_FormData_struct *loElement)
{
	(void)pContext; (void)loElement;
}

void ET_SetActiveLayer(MWContext *pContext, int32 layer_id)
{
	(void)pContext; (void)layer_id;
}

void ET_SetDecoderStream(MWContext *context, NET_StreamClass *stream,
			 URL_Struct *url_struct, JSBool free_stream_on_close)
{
	(void)context; (void)stream; (void)url_struct; (void)free_stream_on_close;
}

void ET_SetNestingUrl(MWContext *context, char *szUrl)
{
	(void)context; (void)szUrl;
}

void ET_SetVersion(MWContext *context, JSVersion version)
{
	(void)context; (void)version;
}

void ET_ReleaseDocument(MWContext *pContext, JSBool resize_reload)
{
	(void)pContext; (void)resize_reload;
}

void ET_DestroyLayer(MWContext *pContext, JSObject *layer_obj)
{
	(void)pContext; (void)layer_obj;
}

void ET_DocWriteAck(MWContext *pContext, int status)
{
	(void)pContext; (void)status;
}

/* The acknowledgement is never called, as with JavaScript off. */
void ET_RestoreLayerState(MWContext *context, int32 layer_id,
			  LO_BlockInitializeStruct *param, ETRestoreAckFunc fn,
			  void *data)
{
	(void)context; (void)layer_id; (void)param; (void)fn; (void)data;
}

/* Netlib's cookie questions and alerts. */
JSBool ET_PostMessageBox(MWContext *context, char *szMessage, JSBool bConfirm)
{
	if (bConfirm)
		return (JSBool)FE_Confirm(context, szMessage);
	FE_Alert(context, szMessage);
	return JS_TRUE;
}

/* The hooks were only ever set by JavaScript. */
intn HK_IsHook(int32 hook_id, void *extra)
{
	(void)hook_id; (void)extra;
	return 0;
}

intn HK_CallHook(int32 hook_id, void *extra, int32 window_id,
		 char *hook_str, char **hook_ret)
{
	(void)hook_id; (void)extra; (void)window_id; (void)hook_str;
	if (hook_ret)
		*hook_ret = NULL;
	return 0;
}
