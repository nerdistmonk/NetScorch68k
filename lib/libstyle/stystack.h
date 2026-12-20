/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * The contents of this file are subject to the Netscape Public License
 * Version 1.0 (the "NPL"); you may not use this file except in
 * compliance with the NPL.  You may obtain a copy of the NPL at
 * http://www.mozilla.org/NPL/
 *
 * Software distributed under the NPL is distributed on an "AS IS" basis,
 * WITHOUT WARRANTY OF ANY KIND, either express or implied. See the NPL
 * for the specific language governing rights and limitations under the
 * NPL.
 *
 * The Initial Developer of this code under the NPL is Netscape
 * Communications Corporation.  Portions created by Netscape are
 * Copyright (C) 1998 Netscape Communications Corporation.  All Rights
 * Reserved.
 */

#ifndef NSPR20
#include "prhash.h"
#else
#include "plhash.h"
#endif

#ifndef SML_HEADER
#define SML_HEADER

#define STYLESTACK_Init(self, context)				(*self->vtable->Init)(self,context)
#define STYLESTACK_PopTag(self,name)				(*self->vtable->PopTag)(self,name)
#define STYLESTACK_PopTagByIndex(self,name, index)		(*self->vtable->PopTagByIndex)(self,name,index)
#define STYLESTACK_PushTag(self,name,class_name,id,link_state,attrs)	(*self->vtable->PushTag)(self,name,class_name,id,link_state,attrs)
#define STYLESTACK_GetTagByIndex(self, i)			(*self->vtable->GetTagByIndex)(self, i)
#define STYLESTACK_GetTagByReverseIndex(self, i)	(*self->vtable->GetTagByReverseIndex)(self, i)
#define STYLESTACK_GetStyleByIndex(self, i)			(*self->vtable->GetStyleByIndex)(self, i)
#define STYLESTACK_GetStyleByReverseIndex(self, i)	(*self->vtable->GetStyleByReverseIndex)(self, i)
#define STYLESTACK_FreeTagStruct(self,tag)			(*self->vtable->FreeTagStruct)(self,tag)
#define STYLESTACK_NewTagStruct(self,name,class_name,id)	(*self->vtable->NewTagStruct)(self,name,class_name,id)
#define STYLESTACK_Delete(self)						(*self->vtable->Delete)(self)
#define STYLESTACK_Purge(self)						(*self->vtable->Purge)(self)
#define STYLESTACK_SetSaveOn(self, i)					(*self->vtable->SetSaveOn)(self, i)
#define STYLESTACK_IsSaveOn(self)					(*self->vtable->IsSaveOn)(self)
#define STYLESTACK_GetSiblingByIndex(self, i, n)	(*self->vtable->GetSiblingByIndex)(self, i, n)




typedef struct {

    char *name;
    char *class_name;
    char *id;
    uint8 link_state;	/* CSS1_NOT_LINK, CSS1_LINK or CSS1_VISITED */
    /* the attributes some selector tests, "name\0value\0...\0" with
     * names lower case and "" for a bare one; or NULL */
    char *attrs;

} TagStruct;

typedef enum {
PUSH_TAG_ERROR,
PUSH_TAG_SUCCESS,
PUSH_TAG_BLOCKED
} PushTagStatus;

typedef struct _StyleAndTagStackInterface StyleAndTagStackInterface;

typedef struct {
    StyleAndTagStackInterface  *vtable;
    int32                       refcount;
} StyleAndTagStack;

struct _StyleAndTagStackInterface {
	void 				(*Init)
			(StyleAndTagStack *self, MWContext *context);
	TagStruct * 		(*NewTagStruct)
			(StyleAndTagStack *self, char *name, char *class_name, char *id);
	void 				(*FreeTagStruct)
			(StyleAndTagStack *self, TagStruct *tag);
	PushTagStatus 		(*PushTag)
			(StyleAndTagStack *self, char *name, char *class_name, char *id,
			 uint8 link_state, char *attrs);
	void  				(*PopTag)
			(StyleAndTagStack *self, char *name);
	void  				(*PopTagByIndex)
			(StyleAndTagStack *self, char *name, int32 index);
	TagStruct * 		(*GetTagByIndex)	
			(StyleAndTagStack *self, int32 index);
	TagStruct * 		(*GetTagByReverseIndex)	
			(StyleAndTagStack *self, int32 index);
	StyleStruct * 		(*GetStyleByIndex)	
			(StyleAndTagStack *self, int32 index);
	StyleStruct * 		(*GetStyleByReverseIndex)	
			(StyleAndTagStack *self, int32 index);
	void 				(*Delete)	
			(StyleAndTagStack *self);
	void 				(*Purge)	
			(StyleAndTagStack *self);
	void 				(*SetSaveOn)	
			(StyleAndTagStack *self, XP_Bool on_flag);
	XP_Bool				(*IsSaveOn)	
			(StyleAndTagStack *self);
	/* The n'th element before the tag at index (0 = the top of the
	 * stack) with the same parent, counting back from 0 for the one just
	 * before it; or NULL. Popped tags are kept for this only while some
	 * style sheet has a sibling combinator (CSS1_SheetSiblings). */
	TagStruct * 		(*GetSiblingByIndex)
			(StyleAndTagStack *self, int32 index, int32 n);
};


/* initializer */
extern StyleAndTagStack * SML_StyleStack_Factory_Create(void);

/* The document's style sheets (css1.h), made when first asked for and
 * freed with the stack.
 */
struct CSS1_Sheets;
extern struct CSS1_Sheets *SML_GetSheets(StyleAndTagStack *styleStack);

#endif /* SML_HEADER */
