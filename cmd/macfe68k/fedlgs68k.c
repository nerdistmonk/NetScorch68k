/* Global FE_ dialog calls, made directly by netlib and libmocha (the
 * banned-port alert, POST resubmit confirms, password prompts). They pass
 * through to the context's function table, where the application installs
 * its own dialogs; stubfe's defaults there are safe no-ops. Replaces stubfe's
 * stubdlgs.c, whose versions did nothing and returned no value. File-saving
 * dialogs belong to the editor and download code, so they report "cancel". */

#include "xp_core.h"
#include "structs.h"
#include "ntypes.h"
#include "fe_proto.h"

void FE_Alert(MWContext *context, const char *msg)
{
	if (context && context->funcs && context->funcs->Alert)
		context->funcs->Alert(context, msg);
}

void FE_Message(MWContext *context, const char *msg)
{
	FE_Alert(context, msg);
}

Bool FE_Confirm(MWContext *context, const char *msg)
{
	if (context && context->funcs && context->funcs->Confirm)
		return context->funcs->Confirm(context, msg);
	return FALSE;
}

char *FE_Prompt(MWContext *context, const char *msg, const char *dflt)
{
	if (context && context->funcs && context->funcs->Prompt)
		return context->funcs->Prompt(context, msg, dflt);
	return NULL;
}

char *FE_PromptPassword(MWContext *context, const char *msg)
{
	if (context && context->funcs && context->funcs->PromptPassword)
		return context->funcs->PromptPassword(context, msg);
	return NULL;
}

char *FE_PromptMessageSubject(MWContext *context)
{
	(void)context;
	return NULL;
}

Bool FE_PromptUsernameAndPassword(MWContext *context, const char *msg,
				  char **username, char **password)
{
	if (context && context->funcs && context->funcs->PromptUsernameAndPassword)
		return context->funcs->PromptUsernameAndPassword(context, msg,
								 username,
								 password);
	return FALSE;
}

int FE_PromptForFileName(MWContext *context, const char *prompt_string,
			 const char *default_path, XP_Bool file_must_exist_p,
			 XP_Bool directories_allowed_p,
			 ReadFileNameCallbackFunction fn, void *closure)
{
	(void)context;
	(void)prompt_string;
	(void)default_path;
	(void)file_must_exist_p;
	(void)directories_allowed_p;
	(void)fn;
	(void)closure;
	return -1;
}

void FE_SaveDialogCreate(MWContext *context, int file_count,
			 ED_SaveDialogType save_type)
{
	(void)context;
	(void)file_count;
	(void)save_type;
}

void FE_SaveDialogSetFilename(MWContext *context, char *filename)
{
	(void)context;
	(void)filename;
}

void FE_SaveDialogDestroy(MWContext *context, int status, char *filename)
{
	(void)context;
	(void)status;
	(void)filename;
}

ED_SaveOption FE_SaveFileExistsDialog(MWContext *context, char *filename)
{
	(void)context;
	(void)filename;
	return ED_SAVE_CANCEL;
}

Bool FE_SaveErrorContinueDialog(MWContext *context, char *filename,
				ED_FileError error)
{
	(void)context;
	(void)filename;
	(void)error;
	return FALSE;
}
