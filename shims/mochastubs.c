/* Script security for the 68k client. lib/libmocha/lm_taint.c implements
 * principals and origin checks on top of Java (JRI) and the signing library,
 * neither of which exists here, so every check is permissive and no signed
 * scripts are recognised. Also defines the two globals the front end owns. */

#include "lm.h"
#include "libmocha.h"

PRThread *mozilla_thread;
PREventQueue *mozilla_event_queue;

char lm_unknown_origin_str[] = "[unknown origin]";

const char *lm_GetSubjectOriginURL(JSContext * /*cx*/)
{
	return lm_unknown_origin_str;
}

const char *lm_GetObjectOriginURL(JSContext * /*cx*/, JSObject * /*object*/)
{
	return lm_unknown_origin_str;
}

JSPrincipals *lm_GetPrincipalsFromStackFrame(JSContext * /*cx*/)
{
	return NULL;
}

JSPrincipals *lm_GetCompilationPrincipals(MochaDecoder * /*decoder*/,
					  JSPrincipals *layoutPrincipals)
{
	return layoutPrincipals;
}

JSBool lm_CanAccessTarget(JSContext * /*cx*/, JSTarget /*target*/)
{
	return JS_TRUE;
}

JSBool lm_CheckPermissions(JSContext * /*cx*/, JSObject * /*obj*/, JSTarget /*target*/)
{
	return JS_TRUE;
}

JSBool lm_CheckContainerAccess(JSContext * /*cx*/, JSObject * /*obj*/,
			       MochaDecoder * /*decoder*/, JSTarget /*target*/)
{
	return JS_TRUE;
}

JSPrincipals *lm_GetInnermostPrincipals(JSContext * /*cx*/, JSObject * /*container*/,
					JSObject ** /*foundIn*/)
{
	return NULL;
}

JSBool lm_CanCaptureEvent(JSContext * /*cx*/, JSFunction * /*fun*/, JSEvent * /*event*/)
{
	return JS_TRUE;
}

void lm_SetExternalCapture(JSContext * /*cx*/, JSPrincipals * /*principals*/, JSBool /*b*/)
{
}

JSBool lm_CheckSetParentSlot(JSContext * /*cx*/, JSObject * /*obj*/, jsval /*id*/, jsval * /*vp*/)
{
	return JS_TRUE;
}

JSBool lm_SetDocumentDomain(JSContext * /*cx*/, JSPrincipals * /*principals*/,
			    const char * /*newDomain*/)
{
	return JS_TRUE;
}

void lm_InvalidateCertPrincipals(MochaDecoder * /*decoder*/, JSPrincipals * /*principals*/)
{
}

void lm_DestroyPrincipalsList(JSContext * /*cx*/, JSPrincipalsList * /*list*/)
{
}

JSBool lm_DefineTriggers(void)
{
	return JS_TRUE;
}

JSPrincipals *LM_NewJSPrincipals(URL_Struct * /*archive*/, char * /*name*/,
				 const char * /*codebase*/)
{
	return NULL;
}

JSPrincipals *LM_RegisterPrincipals(MochaDecoder * /*decoder*/,
				    JSPrincipals *principals, char * /*name*/,
				    char * /*src*/)
{
	return principals;
}

JSBool LM_SetUntransformedSource(JSPrincipals * /*principals*/, char * /*original*/,
				 char * /*transformed*/)
{
	return JS_TRUE;
}

const char *LM_SkipWysiwygURLPrefix(const char *url_string)
{
	return url_string;
}
