/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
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

/*   stubrgn.c --- stub functions dealing with front-end */

#include "fe_rgn.h"

FE_Region
FE_CreateRegion()
{
	return NULL;
}

FE_Region
FE_CreateRectRegion(XP_Rect *rect)
{
	(void)rect;
	return NULL;
}

void
FE_DestroyRegion(FE_Region region)
{
	(void)region;
}

FE_Region
FE_CopyRegion(FE_Region src,
	      FE_Region dst)
{
	(void)src; (void)dst;
	return NULL;
}

FE_Region 
FE_SetRectRegion(FE_Region region, 
		 XP_Rect *rect)
{
	(void)region; (void)rect;
	return NULL;
}

void 
FE_IntersectRegion(FE_Region src1, 
		   FE_Region src2, 
		   FE_Region dst)
{
	(void)src1; (void)src2; (void)dst;
}

void 
FE_UnionRegion(FE_Region src1, 
	       FE_Region src2, 
	       FE_Region dst)
{
	(void)src1; (void)src2; (void)dst;
}

void 
FE_SubtractRegion(FE_Region src1, 
		  FE_Region src2, 
		  FE_Region dst)
{
	(void)src1; (void)src2; (void)dst;
}

XP_Bool 
FE_IsEmptyRegion(FE_Region region)
{
	(void)region;
	return TRUE;
}

void 
FE_GetRegionBoundingBox(FE_Region region, 
			XP_Rect *bbox)
{
	(void)region; (void)bbox;
}

XP_Bool 
FE_IsEqualRegion(FE_Region rgn1, 
		 FE_Region rgn2)
{
	(void)rgn1; (void)rgn2;
	return FALSE;
}

void 
FE_OffsetRegion(FE_Region region, 
		int32 xOffset, 
		int32 yOffset)
{
	(void)region; (void)xOffset; (void)yOffset;
}

XP_Bool 
FE_RectInRegion(FE_Region region, 
		XP_Rect *rect)
{
	(void)region; (void)rect;
	return FALSE;
}

/* For each rectangle that makes up this region, call the func */
void 
FE_ForEachRectInRegion(FE_Region region, 
		       FE_RectInRegionFunc func,
		       void * closure)
{
	(void)region; (void)func; (void)closure;
}

#ifdef DEBUG
void 
FE_HighlightRect(void *context, 
		 XP_Rect *rect, 
		 int how_much)
{
	(void)context; (void)rect; (void)how_much;
}

void 
FE_HighlightRegion(void *context, 
		   FE_Region region, 
		   int how_much)
{
	(void)context; (void)region; (void)how_much;
}
#endif /* DEBUG */
