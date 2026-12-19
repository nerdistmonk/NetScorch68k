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
#include "xp_core.h"
#include "xp_mcom.h"
#include "ntypes.h"
#include "structs.h"
#include "pa_tags.h"
#include "proto.h"

#ifdef XP_MAC
int32 hk_NumKnownTags(void);
char *hk_TagIndexToFunctionString(int32 indx);
char *hk_TagFunctionString(const char *func_name, void *extra);
int32 hk_TagStringToIndex(char *tag_str);
#endif

/*
 * No need for everyone to include pa_tags.h
 */
int32
hk_NumKnownTags(void)
{
	return(P_MAX);
}


char *
hk_TagIndexToFunctionString(int32 tag_indx)
{
	char *total_name;

	total_name = NULL;
	if (tag_indx == P_TEXT)
	{
		total_name = XP_STRDUP("TEXT_hook");
	}
	else if (tag_indx == P_UNKNOWN)
	{
		total_name = NULL;
	}
	else if (tag_indx >= P_MAX)
	{
		total_name = NULL;
	}
	else
	{
		const char *tag_name;

		tag_name = PA_TagString(tag_indx);
		if (tag_name == NULL)
		{
			total_name = NULL;
		}
		else
		{
			size_t name_len;

			name_len = XP_STRLEN(tag_name);
			total_name = XP_ALLOC(name_len + sizeof("_hook"));
			if (total_name != NULL)
			{
				XP_MEMCPY(total_name, tag_name, name_len);
				XP_MEMCPY(total_name + name_len, "_hook", sizeof("_hook"));
			}
		}
	}
	return(total_name);
}


/*
 * Unlike hk_TagIndexToFunctionString (above) this function is passed
 * a PA_Tag inside extra, so it can even make the dynamic hook
 * name for UNKNOWN HTML tags.
 */
char *
hk_TagFunctionString(const char *func_name, void *extra)
{
	PA_Tag *tag;
	const char *tag_text;
	size_t text_len, func_len;
	char *total_name;

	tag = (PA_Tag *)extra;

	if ((tag == NULL)||(func_name == NULL))
	{
		return NULL;
	}

	tag_text = "UNKNOWN";
	text_len = sizeof("UNKNOWN") - 1;
	if (tag->type == P_TEXT)
	{
		tag_text = "TEXT";
		text_len = sizeof("TEXT") - 1;
	}
	else if (tag->type == P_UNKNOWN)
	{
		char *tptr;
		int32 cnt;

		tptr = (char *)tag->data;
		cnt = 0;
		while ((cnt < tag->data_len)&&(*tptr != '>')&&
			(!XP_IS_SPACE(*tptr)))
		{
			tptr++;
			cnt++;
		}
		if ((cnt > 0)&&(cnt < tag->data_len))
		{
			tag_text = (const char *)tag->data;
			text_len = (size_t)cnt;
		}
	}
	else
	{
		const char *tag_name;

		tag_name = PA_TagString((int32)tag->type);
		if (tag_name != NULL)
		{
			tag_text = tag_name;
			text_len = XP_STRLEN(tag_name);
		}
	}

	func_len = XP_STRLEN(func_name);
	total_name = XP_ALLOC(text_len + func_len + 1);
	if (total_name != NULL)
	{
		XP_MEMCPY(total_name, tag_text, text_len);
		XP_MEMCPY(total_name + text_len, func_name, func_len + 1);
	}
	return total_name;
}


int32
hk_TagStringToIndex(char *tag_str)
{
	return(PA_TagIndex(tag_str));
}

