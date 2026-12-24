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


/*
 * STYLE tag support.
 */

#include "xp.h"
#include "libmocha.h"
#include "lo_ele.h"
#include "pa_parse.h"
#include "pa_tags.h"
#include "layout.h"
#include "laylayer.h"
#include "laystyle.h"
#include "prefapi.h"
#include "css1.h"
#include "glhist.h"
#include "intl_csi.h"

#define _STYLE_GET_WIDTH  0
#define _STYLE_GET_HEIGHT 1

char *
lo_ParseStyleSheetURL(char *url_string)
{
	if(!url_string)
		return NULL;

	/* look for url() around the url and strip it off */
	if(!strncasecomp(url_string, "url(", 4))
	{
		int end;
		url_string += 4; /* skip past "url(" */
		
		end = XP_STRLEN(url_string)-1;
		/* strip the ")" */
		if(url_string[end] == ')')
			url_string[end] = '\0';
	}

	return url_string;
}

PRIVATE double
lo_get_css_scaling_factor_percentage(MWContext * context)
{
	if(context && context->fontScalingPercentage > 0.0)
		return(context->fontScalingPercentage);
    else 
		return(1.0);
}

/* converts any unit into pixels 
 * except fonts get converted to points
 */
void
LO_AdjustSSUnits(SS_Number *number, char *style_type, MWContext *context, lo_DocState *state)
{
	enum unit_type { EMS, EXS, PTS, PXS, PCS, REL, PER, INS, CMS, MMS };
	enum unit_type units;
    double scaler;
	double pixels_per_point=1.0;

	if(!number || !number->units || !style_type || !state || !context)
		return;

	XP_ASSERT(FEUNITS_X(1, context) == FEUNITS_Y(1, context));

#if (defined XP_WIN || defined XP_UNIX)
	/* mac has 72 dots per inch */
	pixels_per_point = context->YpixelsPerPoint;
#endif

#ifdef XP_WIN
	/* multiply ppp by the inverse of th LP to DP decreaser
	 * to obtain DP to LP
	 */
	if(context->type == MWContextPrint) 
		pixels_per_point *= 1000000.0/(double)FE_LPtoDPoint(context, 1000000);
#endif /* WP_WIN */

    scaler = lo_get_css_scaling_factor_percentage(context);

	if(!strncasecomp(number->units, "em", 2))
		units = EMS;
	else if(!strncasecomp(number->units, "ex", 2))
		units = EXS;
	else if(!strncasecomp(number->units, "px", 2))
		units = PXS;
	else if(!strncasecomp(number->units, "pt", 2))
		units = PTS;
	else if(!strncasecomp(number->units, "pc", 2))
		units = PCS;
	else if(!strncasecomp(number->units, "in", 2))
		units = INS;
	else if(!strncasecomp(number->units, "cm", 2))
		units = CMS;
	else if(!strncasecomp(number->units, "mm", 2))
		units = MMS;
	else if(!XP_STRCMP(number->units, "%"))
		units = PER;
	else if(!*number->units)
		units = REL;
	else
		units = PXS;

	if(units == PXS)
	{
		/* if going to a printer, adjust the pixels
		 * to look like there is 120 pixels per inch
		 * we will undo this for pixels below
		 * because layout does this too
		 */
		number->value = FEUNITS_X(number->value, context);

                /* No - we don't scale pixel values.  Pixels is pixels. */
		/* number->value *= scaler; */

	}
	else if(units == EMS || units == EXS)
	{
		int32 font_height = lo_FontHeight(context, state);

		if(units == EMS)
			number->value *= font_height;
		else 
			number->value *= font_height/2;
	}
	else if(units == PER)
	{
		/* percentage values depend on the type */
		if(!strcasecomp(style_type, LINE_HEIGHT_STYLE)
		   || !strcasecomp(style_type, FONTSIZE_STYLE))
		{
			/* line height is a percentage of the current font
			 * just like ems
			 */
			int32 font_height = lo_FontHeight(context, state);

			number->value *= ((double)font_height)/100;
		}
		else if(!strcasecomp(style_type, HEIGHT_STYLE))
		{
			int32 parent_layer_height = lo_GetEnclosingLayerHeight(state);
			number->value = ((number->value*parent_layer_height))/100;
		}
		else if(!strcasecomp(style_type, LAYER_WIDTH_STYLE))
		{
			int32 parent_layer_width = lo_GetEnclosingLayerWidth(state);
			number->value = ((number->value*parent_layer_width))/100;
		}
		else 
		{
			/* all other percentages are of the containing block's
			 * width: the space between the current margins. 5000 is
			 * the min-width pass, where it isn't known.
			 */
			int32 cb_width = state->right_margin - state->left_margin;

			/* floats narrow the line, not the containing block */
			if((state->left_margin_stack || state->right_margin_stack)
			   && state->list_stack && state->right_margin != 5000)
				cb_width = state->list_stack->old_right_margin
						   - state->list_stack->old_left_margin;

			if(cb_width <= 0 || state->right_margin >= 5000)
				cb_width = state->win_width;
			number->value = number->value * (double)cb_width / 100.0;
		}
	}
	else if(units == REL)
	{
		/* relative values depend on the type */
		if(!strcasecomp(style_type, LINE_HEIGHT_STYLE))
		{
			/* line height is a percentage of the current font
			 * just like ems
			 */
			int32 font_height = lo_FontHeight(context, state);

			number->value *= font_height;
		}
		else
		{
			/* all other relative units default to pixels */
			/* scale them as well since they are pixel units */
			number->value = FEUNITS_X(number->value, context);
        	number->value *= scaler;
		}
	}
	else if(units == PTS)
	{
		number->value *= pixels_per_point; /* now it's in pixels */
        number->value *= scaler;
	}
	else if(units == PCS)
	{
		/* 1 PCS == 12 PTS */
		number->value = number->value*12.0; /* now its in points */
		number->value *= pixels_per_point; /* now it's in pixels */
        number->value *= scaler;
	}
	else if(units == INS)
	{
		/* 1pt == 1/72in */
		number->value *= 72.0; /* now its in points */
		number->value *= pixels_per_point; /* now it's in pixels */
        number->value *= scaler;
	}
	else if(units == CMS)
	{
		/* 1in == 2.54cm  and 1in == 72 pts */
		number->value *= 72.0 / 2.54; /* now its in points */
		number->value *= pixels_per_point; /* now it's in pixels */
        number->value *= scaler;
	}
	else if(units == MMS)
	{
		/* 1in == 25.4mm  and 1in == 72 pts */
		number->value *= 72.0 / 25.4; /* now its in points */
		number->value *= pixels_per_point; /* now it's in pixels */
        number->value *= scaler;
	}
	else
	{
		XP_ASSERT(0);
	}

	/* the number has been converted to pixels now */

	XP_FREE(number->units);
	if(!strcasecomp(style_type, FONTSIZE_STYLE))
	{
		/* fonts are expressed in points not pixels
		 * convert to (or back) from pixels
		 */
		number->value /= pixels_per_point;
		number->units = XP_STRDUP("pts");
	}
	else
	{
		/* all non-font values are now scaled to
		 * the FEUNITS coordinate system.  Since
		 * layout will automaticly try to scale
		 * these values up to FEUNITS we need to
		 * down scale the values so that they
		 * are not too large.
		 *
		 * @@@ bug always X scaled not Y scaled
		 */
		number->value = number->value/(double)FEUNITS_X(1, context);
		number->units = XP_STRDUP("px");
	}
	
	return; /* conversion complete */

}
XP_Bool LO_TidyPage = FALSE;

/* An invisible box out of the flow, usually a closed menu. We have no
 * absolute positioning, so it would otherwise sit in the middle of the
 * page. */
static XP_Bool
lo_is_tidied_away(StyleStruct *style_struct)
{
	char *position = STYLESTRUCT_GetString(style_struct, POSITION_STYLE);
	char *visibility = STYLESTRUCT_GetString(style_struct, VISIBILITY_STYLE);
	XP_Bool rv = position && visibility &&
		(!strcasecomp(position, "absolute") || !strcasecomp(position, "fixed")) &&
		!strcasecomp(visibility, "hidden");

	XP_FREEIF(position);
	XP_FREEIF(visibility);
	return rv;
}

/* Pages hide menus, dialogs and the like for scripts to reveal. We run no
 * scripts, so nothing is hidden unless View > Tidy Page is on. Then this
 * returns TRUE for display: none, or an element Tidy Page hides.
 */
XP_Bool
LO_CheckForContentHiding(lo_DocState *state)
{
	StyleStruct *style_struct;
	char *prop;
	XP_Bool hide_content = FALSE;

	if(!LO_TidyPage || !state || !state->top_state
	   || !state->top_state->style_stack)
		return FALSE;

	/* check the current stack to see if we are currently hiding text */
	style_struct = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);

	if(style_struct)
	{
		prop = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);

		if(prop)
		{
			if(!XP_STRCMP(prop, NONE_STYLE))
				hide_content = TRUE;
	
			XP_FREE(prop);
		}
		if(lo_is_tidied_away(style_struct))
			hide_content = TRUE;
	}
	
	return hide_content;
}

#define SS_ENABLED_PREF "browser.enable_style_sheets"
Bool lo_style_sheets_enabled = TRUE;

int PR_CALLBACK
lo_ss_enabled_changed(const char *domain, void *closure)
{
    Bool rv;
    (void)domain; (void)closure;

    /* the scaling factor should increase things by 10% */
    if(!PREF_GetBoolPref(SS_ENABLED_PREF, &rv))
        lo_style_sheets_enabled = rv;
    return 0;
}

XP_Bool
LO_StyleSheetsEnabled(MWContext *context)
{
    static XP_Bool first_time = TRUE;

    if(EDT_IS_EDITOR(context))
	return FALSE;

    if(first_time)
    {
        Bool    rv;
        /* the scaling factor should increase things by 10% */
        if(!PREF_GetBoolPref(SS_ENABLED_PREF, &rv))
           lo_style_sheets_enabled = rv;

        PREF_RegisterCallback(SS_ENABLED_PREF, lo_ss_enabled_changed, NULL);

	first_time = FALSE;
    }

    return(lo_style_sheets_enabled);
}

/*
 * Whether the parser gave tag its element's own name (pa_mdl.c's
 * pa_html5_element: " ns_ss_name=" leads its data); if so and name isn't
 * NULL, *name is a copy of it, or NULL if out of memory.
 */
static XP_Bool
lo_tag_own_name(PA_Tag *tag, char **name)
{
	static const char lead[] = " "NS_STYLE_NAME_ATTR"=\"";
	char *data, *end;
	XP_Bool rv = FALSE;

	if(name)
		*name = NULL;
	if(!tag || !tag->data || tag->data_len < (int32)sizeof(lead))
		return FALSE;
	PA_LOCK(data, char *, tag->data);
	if(!XP_STRNCMP(data, lead, sizeof(lead) - 1))
	{
		rv = TRUE;
		data += sizeof(lead) - 1;
		end = XP_STRCHR(data, '"');
		if(name && end)
		{
			*name = (char *)XP_ALLOC(end - data + 1);
			if(*name)
			{
				XP_MEMCPY(*name, data, end - data);
				(*name)[end - data] = '\0';
			}
		}
	}
	PA_UNLOCK(tag->data);
	return rv;
}

PA_Tag *
LO_CreateStyleSheetDummyTag(PA_Tag *old_tag)
{
	PA_Tag *new_tag = PA_CloneMDLTag(old_tag);
	if(new_tag)
	{
		new_tag->type = P_UNKNOWN;
		/* print the tag name into an attribute to save it, unless the
		 * parser put the element's own name there already */
		if(lo_tag_own_name(old_tag, NULL))
			return(new_tag);
		XP_FREE(new_tag->data);
		new_tag->data = (PA_Block)PR_smprintf(NS_STYLE_NAME_ATTR"=\"%s\" %s", 
										pa_PrintTagToken(old_tag->type),
										old_tag->data);
		new_tag->data_len = XP_STRLEN((char*)new_tag->data);
	}

	return(new_tag);
}

/*
 * The tag's attributes some selector tests, packed for TagStruct.attrs
 * ("name\0value\0...\0"), or NULL if it has none of them.
 */
static char *
lo_fetch_selector_attrs(StyleAndTagStack *stack, PA_Tag *tag, int16 win_csid)
{
	int32 n, k, size = 1;
	char **names = CSS1_SheetAttrNames(SML_GetSheets(stack), &n);
	char **values;
	char *packed, *p;

	if(n <= 0)
		return NULL;
	values = (char **)XP_CALLOC(n, sizeof(char *));
	if(!values)
		return NULL;
	PA_FetchRequestedNameValuesBare(tag, names, n, values, win_csid);
	for(k = 0; k < n; k++)
		if(values[k])
			size += XP_STRLEN(names[k]) + XP_STRLEN(values[k]) + 2;
	packed = size > 1 ? (char *)XP_ALLOC(size) : NULL;
	p = packed;
	for(k = 0; k < n; k++)
	{
		if(values[k] && packed)
		{
			int32 len = XP_STRLEN(names[k]) + 1;

			XP_MEMCPY(p, names[k], len);
			p += len;
			len = XP_STRLEN(values[k]) + 1;
			XP_MEMCPY(p, values[k], len);
			p += len;
		}
		XP_FREEIF(values[k]);
	}
	if(packed)
		*p = '\0';
	XP_FREE(values);
	return packed;
}

PUBLIC PushTagStatus
LO_PushTagOnStyleStack(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	char *class_name, *id_name, *style_value, *href;
	char *tag_name, *tag_name_attr;
	StyleAndTagStack *stack;
	PushTagStatus rv;
	uint8 link_state = CSS1_NOT_LINK;
	char *buf;
	XP_Bool first_letter;

	char *tableParams[] = 
	{
		NS_STYLE_NAME_ATTR,
		PARAM_CLASS,
		PARAM_ID,
		PARAM_STYLE,
		PARAM_HREF,
	};
	char *tableParamValues[5];
	const int sizeOfParamsTable = 5;
	int k;

    INTL_CharSetInfo c = LO_GetDocumentCharacterSetInfo(context);
    int16 win_csid = INTL_GetCSIWinCSID(c);

	if(!LO_StyleSheetsEnabled(context))
		return PUSH_TAG_ERROR;

	if(tag->type == P_TEXT || !state->top_state || !state->top_state->style_stack)
		return PUSH_TAG_ERROR;
	stack = state->top_state->style_stack;

	/*
	 * Until the document has a style sheet or a style attribute, tags
	 * aren't pushed at all, which saves fetching their attributes.
	 */
	if(!STYLESTACK_IsSaveOn(stack))
	{
		XP_Bool found;

		PA_LOCK(buf, char *, tag->data);
		found = buf && (XP_STRCASESTR(buf, NS_STYLE_NAME_ATTR) ||
		                XP_STRCASESTR(buf, PARAM_STYLE));
		PA_UNLOCK(tag->data);
		if(!found)
			return PUSH_TAG_ERROR;
	}

	/* we ignore unknown tags, except the ones relayout made with a
	 * hidden tag name (see above)
	 */
	if(tag->type == P_UNKNOWN && (!STYLESTACK_IsSaveOn(stack) || !state->in_relayout))
		return PUSH_TAG_ERROR;

	for( k = 0; k < sizeOfParamsTable; k++ )
		tableParamValues[k] = NULL;

    PA_FetchRequestedNameValues( tag, tableParams, sizeOfParamsTable, tableParamValues, win_csid );  

	tag_name_attr = tableParamValues[0];
	class_name = tableParamValues[1];
	id_name = tableParamValues[2];
	style_value = tableParamValues[3];
	href = tableParamValues[4];

	if(tag->type == P_UNKNOWN && !tag_name_attr)
	{
		XP_FREEIF(class_name);
		XP_FREEIF(id_name);
		XP_FREEIF(style_value);
		XP_FREEIF(href);
		return PUSH_TAG_ERROR;
	}

	/* a style attribute turns the tag stack on */
	if(style_value)
		STYLESTACK_SetSaveOn(stack, TRUE);

	/* :link and :visited */
	if(tag->type == P_ANCHOR && href)
	{
		char *url;

		lo_StripTextWhitespace(href, XP_STRLEN(href));
		url = NET_MakeAbsoluteURL(state->top_state->base_url, href);
		if(url)
		{
			link_state = GH_CheckGlobalHistory(url) != -1 ?
				CSS1_VISITED : CSS1_LINK;
			XP_FREE(url);
		}
	}
	XP_FREEIF(href);

	/* the box laytags.c makes for :first-letter */
	first_letter = tag_name_attr && !XP_STRCMP(tag_name_attr, "::first-letter");

	if(tag_name_attr)
		tag_name = tag_name_attr;
	else
		tag_name = XP_STRDUP((char*)pa_PrintTagToken((int32)tag->type));

	/* the stack takes over tag_name, class_name, id_name and the attrs */
	rv = STYLESTACK_PushTag(stack, tag_name, class_name, id_name, link_state,
		first_letter ? NULL : lo_fetch_selector_attrs(stack, tag, win_csid));

	if(rv == PUSH_TAG_SUCCESS && style_value)
		CSS1_ApplyStyleAttribute(STYLESTACK_GetStyleByIndex(stack, 0),
			style_value, (int32)XP_STRLEN(style_value),
			state->top_state->base_url, NET_MakeAbsoluteURL);
	if(rv == PUSH_TAG_SUCCESS && first_letter && state->top_state->pe_letter)
		CSS1_CopyStyle(state->top_state->pe_letter,
			STYLESTACK_GetStyleByIndex(stack, 0));
	XP_FREEIF(style_value);

	return(rv);
}

PRIVATE int compare_tag_type_and_name(TagType tag_type, char *tag_name);

static XP_Bool
lo_tag_is_one_of(TagStruct *tag, const TagType *types)
{
	for(; *types != P_UNKNOWN; types++)
		if(!compare_tag_type_and_name(*types, tag->name))
			return TRUE;
	return FALSE;
}

/*
 * The depth from the top of the style stack of the nearest tag of one of
 * the types in find (each list ends with P_UNKNOWN), looking no further
 * than one of the types in stop; or -1.
 */
PRIVATE int32
lo_find_open_tag(lo_DocState *state, const TagType *find, const TagType *stop)
{
	int32 index;
	TagStruct *tag;

	if(!state->top_state || !state->top_state->style_stack)
		return -1;
	for(index = 0;
		(tag = STYLESTACK_GetTagByIndex(state->top_state->style_stack, index)) != NULL;
		index++)
	{
		if(lo_tag_is_one_of(tag, find))
			return index;
		if(lo_tag_is_one_of(tag, stop))
			return -1;
	}
	return -1;
}

/* As lo_find_open_tag, for the element named name. */
PRIVATE int32
lo_find_open_name(lo_DocState *state, const char *name, const TagType *stop)
{
	int32 index;
	TagStruct *tag;

	if(!state->top_state || !state->top_state->style_stack)
		return -1;
	for(index = 0;
		(tag = STYLESTACK_GetTagByIndex(state->top_state->style_stack, index)) != NULL;
		index++)
	{
		if(tag->name && !strcasecomp(tag->name, name))
			return index;
		if(lo_tag_is_one_of(tag, stop))
			return -1;
	}
	return -1;
}

/* Pops count tags off the top of the style stack. */
PRIVATE void
lo_pop_style_tags(MWContext *context, lo_DocState **state, int32 count)
{
	while(count-- > 0)
	{
		TagStruct *top = STYLESTACK_GetTagByIndex((*state)->top_state->style_stack, 0);
		TagType type = top ? (TagType)pa_tokenize_tag(top->name) : P_UNKNOWN;

		LO_PopStyleTagByIndex(context, state, type, 0);
	}
}

static const TagType lo_list_items[] = { P_LIST_ITEM, P_UNKNOWN };
static const TagType lo_desc_items[] = { P_DESC_TITLE, P_DESC_TEXT, P_NSDT, P_UNKNOWN };
static const TagType lo_lists[] = { P_UNUM_LIST, P_NUM_LIST, P_MENU, P_DIRECTORY,
	P_TABLE, P_TABLE_DATA, P_TABLE_HEADER, P_UNKNOWN };
static const TagType lo_desc_lists[] = { P_DESC_LIST,
	P_TABLE, P_TABLE_DATA, P_TABLE_HEADER, P_UNKNOWN };
static const TagType lo_cells[] = { P_TABLE, P_TABLE_DATA, P_TABLE_HEADER, P_UNKNOWN };

/* look for implicit tag pops.  For instance the close of a TR tag
 * implicitly pops all TD tags and any other open tags
 */
PUBLIC XP_Bool
LO_ImplicitPop(MWContext *context, lo_DocState **state, PA_Tag *tag)
{
	int32 index;

	switch(tag->type) 
	{
		/* LI, DT and DD hold their content, up to the next item, their
		 * end tag or the end of the list, as in HTML. A start or end
		 * tag pops the open item and all above it; it's TRUE so that
		 * an end tag pops nothing else.
		 */
		case P_LIST_ITEM:
			index = lo_find_open_tag(*state, lo_list_items, lo_lists);
			if(index >= 0)
				lo_pop_style_tags(context, state, index + 1);
			return TRUE;

		case P_DESC_TITLE:
		case P_DESC_TEXT:
		case P_NSDT:
			index = lo_find_open_tag(*state, lo_desc_items, lo_desc_lists);
			if(index >= 0)
				lo_pop_style_tags(context, state, index + 1);
			return TRUE;

		/* a list's end closes what's still open inside it (its last
		 * item), so that the normal pop takes the list itself
		 */
		case P_UNUM_LIST:
		case P_NUM_LIST:
		case P_MENU:
		case P_DIRECTORY:
		case P_DESC_LIST:
			if(tag->is_end)
			{
				TagType list[2];

				list[0] = tag->type;
				list[1] = P_UNKNOWN;
				index = lo_find_open_tag(*state, list, lo_cells);
				if(index > 0)
					lo_pop_style_tags(context, state, index);
			}
			return FALSE;

		case P_TABLE_DATA:
			LO_PopAllTagsAbove(context, 
				   			state, 
				   			P_TABLE_DATA,
				   			P_TABLE_DATA,
							P_TABLE_ROW,
							P_TABLE);
			return TRUE;
			
		case P_TABLE_ROW:
			LO_PopAllTagsAbove(context, 
				   			state, 
				   			P_TABLE_ROW,
							P_TABLE_ROW,
							P_TABLE,
							P_UNKNOWN);
			return TRUE;

		case P_TABLE:
			/* table begins don't implicitly close tables */
			if(tag->is_end)
				LO_PopAllTagsAbove(context, 
				   				state, 
		   						P_TABLE,
		   						P_TABLE,
								P_UNKNOWN,
								P_UNKNOWN);
			return TRUE;

		/* THEAD/TBODY/TFOOT end tags are optional; a new section
		 * closes the open one and any row left open before it.
		 */
		case P_THEAD:
		case P_TBODY:
		case P_TFOOT:
			if(tag->is_end)
			{
				LO_PopAllTagsAbove(context, state, tag->type,
								P_TABLE, P_UNKNOWN, P_UNKNOWN);
				return TRUE;
			}
			LO_PopAllTagsAbove(context, state, P_THEAD,
							P_TABLE, P_UNKNOWN, P_UNKNOWN);
			LO_PopAllTagsAbove(context, state, P_TBODY,
							P_TABLE, P_UNKNOWN, P_UNKNOWN);
			LO_PopAllTagsAbove(context, state, P_TFOOT,
							P_TABLE, P_UNKNOWN, P_UNKNOWN);
			LO_PopAllTagsAbove(context, state, P_TABLE_ROW,
							P_TABLE, P_UNKNOWN, P_UNKNOWN);
			return TRUE;

		default:
			break;
	}

	/* Any other end tag closes its own element and whatever was left
	 * open inside it, as in HTML5; one with no open element (up to the
	 * enclosing cell) is ignored rather than closing something else.
	 * Relayout replays tags with hidden names, so it keeps the plain pop.
	 */
	if(tag->is_end && tag->type != P_UNKNOWN && !(*state)->in_relayout)
	{
		char *name;
		TagStruct *top = (*state)->top_state && (*state)->top_state->style_stack
			? STYLESTACK_GetTagByIndex((*state)->top_state->style_stack, 0) : NULL;

		/* the end of the box laytags.c makes for :first-letter */
		if(tag->type == P_SPAN && top && top->name
		   && !XP_STRCMP(top->name, "::first-letter"))
			return FALSE;

		if(lo_tag_own_name(tag, &name))
		{
			if(!name)
				return FALSE;
			index = lo_find_open_name(*state, name, lo_cells);
			XP_FREE(name);
		}
		else
		{
			TagType find[2];

			find[0] = tag->type;
			find[1] = P_UNKNOWN;
			index = lo_find_open_tag(*state, find, lo_cells);
		}
		if(index > 0)
			lo_pop_style_tags(context, state, index);
		return index < 0;
	}
	return FALSE;
}

/*
 * position: relative (CSS 2.1 9.4.3). The box is laid out as if static,
 * then drawn shifted; the flow isn't touched. Elements get increasing
 * ids, so an element's content is the id range from its start tag to
 * its end. Each range belongs to the layout state the element opened in
 * and is applied as that state flushes a line, before it's drawn. A
 * table cell's content lives in its own state, so it moves with the
 * cell (lo_ShiftCell) and is never shifted twice.
 */
struct lo_RelRange {
	struct lo_RelRange *next;
	lo_DocState *state;
	int32 start, end;		/* ids [start, end); end is open until popped */
	int32 dx, dy;
};

#define LO_REL_OPEN	0x7fffffffL

/* the offset of one side, or FALSE for auto. Percentages of top and
 * bottom need a containing block height, which isn't known while the
 * flow is laid out, so they act as auto (CSS 2.1 9.3.2). */
static Bool
lo_rel_side(MWContext *context, lo_DocState *state, StyleStruct *style,
			char *name, Bool vertical, int32 *out)
{
	char *str = STYLESTRUCT_GetString(style, name);
	SS_Number *num;
	Bool is_auto;

	if (!str)
		return FALSE;
	is_auto = !strcasecomp(str, "auto");
	XP_FREE(str);
	if (is_auto)
		return FALSE;
	num = STYLESTRUCT_GetNumber(style, name);
	if (!num)
		return FALSE;
	if (vertical && num->units && !XP_STRCMP(num->units, "%"))
	{
		STYLESTRUCT_FreeSSNumber(style, num);
		return FALSE;
	}
	LO_AdjustSSUnits(num, name, context, state);
	*out = vertical ? FEUNITS_Y((int32)num->value, context)
					: FEUNITS_X((int32)num->value, context);
	STYLESTRUCT_FreeSSNumber(style, num);
	return TRUE;
}

void
lo_BeginRelative(MWContext *context, lo_DocState *state, StyleStruct *style)
{
	lo_TopState *top_state = state->top_state;
	struct lo_RelRange *r, *p;
	int32 dx = 0, dy = 0, v, reach;

	/* left wins over right, and top over bottom (left-to-right text) */
	if (lo_rel_side(context, state, style, LEFT_STYLE, FALSE, &v))
		dx = v;
	else if (lo_rel_side(context, state, style, RIGHT_STYLE, FALSE, &v))
		dx = -v;
	if (lo_rel_side(context, state, style, TOP_STYLE, TRUE, &v))
		dy = v;
	else if (lo_rel_side(context, state, style, BOTTOM_STYLE, TRUE, &v))
		dy = -v;

	r = XP_NEW_ZAP(struct lo_RelRange);
	if (!r)
	{
		top_state->out_of_memory = TRUE;
		return;
	}
	r->state = state;
	r->start = top_state->element_id;
	r->end = LO_REL_OPEN;
	r->dx = dx;
	r->dy = dy;

	/* nested offsets add up */
	reach = 0;
	for (p = top_state->rel_ranges; p; p = p->next)
		if (p->state == state && p->end == LO_REL_OPEN)
			reach += p->dy < 0 ? -p->dy : p->dy;
	reach += dy < 0 ? -dy : dy;
	if (reach > top_state->rel_reach)
		top_state->rel_reach = reach;
	if (dx != 0 || dy != 0)
		top_state->rel_used = TRUE;

	r->next = top_state->rel_ranges;
	top_state->rel_ranges = r;
	STYLESTRUCT_SetString(style, STYLE_NEED_TO_POP_RELATIVE, "1", 0);
}

/* close the newest open range: this state's if it has one (a box's
 * table has closed by now, so this is the state the element opened in) */
void
lo_EndRelative(lo_DocState *state)
{
	struct lo_RelRange *r, *found = NULL;

	for (r = state->top_state->rel_ranges; r; r = r->next)
	{
		if (r->end != LO_REL_OPEN)
			continue;
		if (r->state == state)
		{
			found = r;
			break;
		}
		if (!found)
			found = r;
	}
	if (found)
		found->end = state->top_state->element_id;
}

/* the offset kept on a moved element, in edit_offset (see layout.h) */
static int32
lo_rel_pack(int32 dx, int32 dy)
{
	if (dx > 32767) dx = 32767;
	if (dx < -32767) dx = -32767;
	if (dy > 32767) dy = 32767;
	if (dy < -32767) dy = -32767;
	return (int32)(((uint32)(uint16)(int16)dx << 16) | (uint16)(int16)dy);
}

/* shift the line about to be flushed */
void
lo_ApplyRelative(MWContext *context, lo_DocState *state)
{
	struct lo_RelRange *r;
	LO_Element *e;
	LO_Element *first = state->line_list;
	int32 first_x, first_y;

	if (!first || !state->top_state->rel_used)
		return;
	first_x = first->lo_any.x;
	first_y = first->lo_any.y;
	for (e = state->line_list; e; e = e->lo_any.next)
	{
		int32 dx = 0, dy = 0;

		for (r = state->top_state->rel_ranges; r; r = r->next)
		{
			if (r->state == state && e->lo_any.ele_id >= r->start &&
				e->lo_any.ele_id < r->end)
			{
				dx += r->dx;
				dy += r->dy;
			}
		}
		if (dx == 0 && dy == 0)
		{
			/* a reflow: the element was moved when first laid out */
			uint32 v = (uint32)e->lo_any.edit_offset;

			if (v == 0)
				continue;
			dx = (int16)(uint16)(v >> 16);
			dy = (int16)(uint16)(v & 0xffff);
		}
		e->lo_any.x += dx;
		e->lo_any.y += dy;
		e->lo_any.edit_offset = lo_rel_pack(dx, dy);
		if (e->type == LO_CELL)
			lo_ShiftCell((LO_CellStruct *)e, dx, dy);
	}

	/* Lines are found by their first element's y (lo_PointToLine's
	 * binary search), so a line must not start with a moved element.
	 * Put an invisible LO_DIV (a dummy that drawing and hit tests skip)
	 * at the line's real position in front of it. */
	if (first->lo_any.y != first_y)
	{
		LO_Element *anchor = lo_NewElement(context, state, LO_DIV,
										   NULL, 0);

		if (anchor)
		{
			XP_BZERO(anchor, sizeof(LO_DivStruct));
			anchor->type = LO_DIV;
			anchor->lo_any.ele_id = first->lo_any.ele_id;
			anchor->lo_any.x = first_x;
			anchor->lo_any.y = first_y;
			anchor->lo_any.next = first;
			first->lo_any.prev = anchor;
			state->line_list = anchor;
		}
	}
}

/* drop the ranges of one state (it is being reset), or all of them */
void
lo_ForgetRelative(lo_TopState *top_state, lo_DocState *state)
{
	struct lo_RelRange **pp = &top_state->rel_ranges;

	while (*pp)
	{
		struct lo_RelRange *r = *pp;

		if (state == NULL || r->state == state)
		{
			*pp = r->next;
			XP_DELETE(r);
		}
		else
			pp = &r->next;
	}
}

PUBLIC void
LO_PopStyleTagByIndex(MWContext *context, lo_DocState **state, 
					  TagType tag_type, int32 index)
 {
	StyleStruct * top_style;
	char *property, *page_break_property;
    SS_Number *bottom_margin; 
    SS_Number *bottom_padding; 
	SS_Number *pop_table;
	XP_Bool is_inline = FALSE;
	XP_Bool is_float;
	XP_Bool row_part = (tag_type == P_TABLE_ROW || tag_type == P_THEAD
						|| tag_type == P_TBODY || tag_type == P_TFOOT
						|| tag_type == P_COLGROUP || tag_type == P_COL);

	if(!(*state) || !context || !(*state)->top_state->style_stack || index < 0)
		return;

	top_style = STYLESTACK_GetStyleByIndex((*state)->top_state->style_stack,index);

	if(!top_style)
		return;

	page_break_property = STYLESTRUCT_GetString(top_style, PAGE_BREAK_AFTER_STYLE);
	if (page_break_property)
	{
		if(!strcasecomp(page_break_property, "auto"))
		{
			/* not currently supported */
		}
		else if(!strcasecomp(page_break_property, "always"))
		{
			/* not currently supported */
		}
		else if(!strcasecomp(page_break_property, "left"))
		{
			/* not currently supported */
		}
		else if(!strcasecomp(page_break_property, "right"))
		{
			/* not currently supported */
		}
		XP_FREE(page_break_property);
	}

	/* calculate the bottom margin here since we need the original font
	 * information before closing the table, but don't apply it until
	 * after the table is closed
	 */
	if((property = STYLESTRUCT_GetString(top_style, STYLE_END_INLINE_BOX)) != NULL)
	{
		lo_EndInlineBox(context, *state, property);
		XP_FREE(property);
	}

	/* an inline element has no bottom margin or padding of its own */
	if((property = STYLESTRUCT_GetString(top_style, STYLE_IS_INLINE)) != NULL)
	{
		is_inline = TRUE;
		XP_FREE(property);
	}

	/* a float's bottom margin is in the space it keeps clear
	 * (lo_EndTable), not added below the line */
	property = STYLESTRUCT_GetString(top_style, HORIZONTAL_ALIGN_STYLE);
	is_float = !is_inline && property && strcasecomp(property, "none");
	bottom_margin = (is_inline || is_float)
					? NULL
					: STYLESTRUCT_GetNumber(top_style, BOTTOMMARGIN_STYLE);
	XP_FREEIF(property);
	LO_AdjustSSUnits(bottom_margin, BOTTOMMARGIN_STYLE, context, *state);

	if((property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_PRE)) != NULL)
	{
		(*state)->preformatted = PRE_TEXT_NO;
		FE_EndPreSection(context);
		XP_FREE(property);
	}
	else if((property = STYLESTRUCT_GetString(top_style, 
											  STYLE_NEED_TO_RESET_PRE)) != NULL)
	{
		/* @@@ hack
		 * use this stack to reset pre if we exited from it
		 * via a whiteSpace: normal directive
		 */
		(*state)->preformatted = PRE_TEXT_YES;
		FE_BeginPreSection(context);
		XP_FREE(property);
	}

	if((property = STYLESTRUCT_GetString(top_style,
										 STYLE_NEED_TO_RESET_WRAP)) != NULL)
	{
		(*state)->breakable = (*property == '1');
		XP_FREE(property);
	}

	/* pop any necessary stacks */
	if((pop_table = STYLESTRUCT_GetNumber(top_style, STYLE_NEED_TO_POP_TABLE)) != NULL)
	{
		lo_TopState *top_state;
		int32 doc_id;

		if(pop_table->value)
		{
			/* the box's last margin goes below it */
			int32 inner = 0;
			Bool blank = FALSE;

			property = STYLESTRUCT_GetString(top_style, STYLE_BOX_OPEN_BOTTOM);
			if(property)
			{
				XP_FREE(property);
				inner = lo_TrailingMargin(*state);
				blank = (*state)->linefeed_state >= 2;
				if(inner > 0)
					lo_AddStyleMark(context, *state, LO_MARK_TRIM_MARGIN, 0, 0);
			}

			/* unset the property to prevent reentrancy from popping the
			 * table twice 
			 */
			STYLESTRUCT_SetString(top_style, 
								  STYLE_NEED_TO_POP_TABLE, 
								  "0", 
								  MAX_STYLESTRUCT_PRIORITY);
			lo_CloseTable(context, *state);

			/* get the new current state */
			doc_id = XP_DOCID(context);
			top_state = lo_FetchTopState(doc_id);
			*state = lo_TopSubState(top_state);
			if(inner > 0)
				lo_AddStyleMark(context, *state, LO_MARK_BOX_MARGIN, inner,
								blank);
		}

		STYLESTRUCT_FreeSSNumber(top_style, pop_table);
	}
	else
	{

    	/* add bottom padding */
    	bottom_padding = is_inline ? NULL
						 : STYLESTRUCT_GetNumber(top_style, BOTTOMPADDING_STYLE);
		LO_AdjustSSUnits(bottom_padding, BOTTOMPADDING_STYLE, context, *state);
    	if(bottom_padding && bottom_padding->value > 0
		   && !row_part && tag_type != P_TABLE)
			lo_AddStyleMark(context, *state, LO_MARK_ADD_Y,
				FEUNITS_Y((int32)bottom_padding->value, context), 0);
		STYLESTRUCT_FreeSSNumber(top_style, bottom_padding);
		property = STYLESTRUCT_GetString(top_style, STYLE_CELL_BOTTOM_BORDER);
		if(property)
		{
			lo_AddStyleMark(context, *state, LO_MARK_ADD_Y,
				XP_ATOI(property), 0);
			XP_FREE(property);
		}
	}
		
	/* a block's last line ends with it, before its alignment and line
	 * height do */
	if(!is_inline && !is_float && !row_part && !(*state)->at_begin_line)
	{
		XP_Bool ends_line = FALSE;

		property = STYLESTRUCT_GetString(top_style, DISPLAY_STYLE);
		if(property && (!strcasecomp(property, BLOCK_STYLE)
						|| !strcasecomp(property, LIST_ITEM_STYLE)))
			ends_line = TRUE;
		XP_FREEIF(property);
		property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_ALIGNMENT);
		if(property)
			ends_line = TRUE;
		XP_FREEIF(property);
		property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_LINE_HEIGHT);
		if(property)
			ends_line = TRUE;
		XP_FREEIF(property);
		if(ends_line)
			lo_AddStyleMark(context, *state, LO_MARK_BREAK, 0, 0);
	}

	property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_ALIGNMENT);
	if(property)
	{
		XP_FREE(property);
		lo_AddStyleMark(context, *state, LO_MARK_POP_ALIGN, 0, 0);
	}

	property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_LINE_HEIGHT);
	if(property)
	{
		XP_FREE(property);
		lo_AddStyleMark(context, *state, LO_MARK_POP_LEADING, 0, 0);
	}

	/* a float after content on its line leaves that line open */
	if((property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_MARGINS)) != NULL)
	{
		XP_FREE(property);
		lo_AddStyleMark(context, *state, LO_MARK_POP_MARGINS, is_float, 0);
	}

	if((property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_LIST)) != NULL)
	{
		XP_FREE(property);

		lo_TeardownList(context, *state, NULL, FALSE);
	}

	/* apply bottom margins */
	if(bottom_margin && (int32)bottom_margin->value != 0 && !row_part)
		lo_AddStyleMark(context, *state, LO_MARK_ADD_Y,
			FEUNITS_Y((int32)bottom_margin->value, context), 1);
	STYLESTRUCT_FreeSSNumber(top_style, bottom_margin);

	/* pop layers last since they get pushed first */
	property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_LAYER);
	if(property)
	{
		lo_EndLayer(context, *state, PR_TRUE);
	}
	
	if((property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_FONT)) != NULL)
	{
		lo_PopStyleFont(*state, tag_type, XP_ATOI(property));
		XP_FREE(property);
	}

	/* after the box's table has closed, so the cell moves with it */
	if((property = STYLESTRUCT_GetString(top_style, STYLE_NEED_TO_POP_RELATIVE)) != NULL)
	{
		XP_FREE(property);
		lo_EndRelative(*state);
	}

	if((property = STYLESTRUCT_GetString(top_style, 
					    				STYLE_NEED_TO_POP_CONTENT_HIDING)) != NULL)
	{
		XP_FREE(property);
		(*state)->hide_content = FALSE;
	}

	STYLESTACK_PopTagByIndex((*state)->top_state->style_stack,(char*)pa_PrintTagToken((int32)tag_type), index);

}

PUBLIC void
LO_PopStyleTag(MWContext *context, lo_DocState **state, PA_Tag *tag)
{
	/* look for tags that need to be implicitly pop'd */
	if(!LO_ImplicitPop(context, state, tag))
		LO_PopStyleTagByIndex(context, state, tag->type, 0);

}

PRIVATE int 
compare_tag_type_and_name(TagType tag_type, char *tag_name)
{
	return strcasecomp((char *)pa_PrintTagToken((int32)tag_type), tag_name);
}

/* pops all the tags in the stack above the type specified.
 *
 * the not_below_this argument if non P_UNKNOWN specifies a tag type to
 * halt the search on.  By default this will search to the
 * bottom of the stack.
 *
 * for instance to pop all tags above TR but not below TABLE
 *  LO_PopAllTagsAbove(context, state, P_TR, P_TABLE, P_UNKNOWN, P_UNKNOWN)
 *
 * This function pops the tag of the specified type. (so TR would NOT still 
 * be on the stack)
 *
 * returns TRUE if tag_type was found and popped.
 * returns FALSE if tag_type not found or error
 */
PUBLIC XP_Bool
LO_PopAllTagsAbove(MWContext *context, 
				   lo_DocState **state,
				   TagType tag_type, 
				   TagType not_below_this,
				   TagType or_this,
				   TagType or_this_either)
{
	TagStruct * top_tag;
	int32 index = 0;

	if(!(*state) || !context || !(*state)->top_state->style_stack || index < 0)
		return FALSE;

	top_tag = STYLESTACK_GetTagByIndex((*state)->top_state->style_stack,index);

	while(top_tag)
	{
		if(!compare_tag_type_and_name(tag_type, top_tag->name))
		{
			/* found it */

			/* pop it and all tags above in stack order */
			for(; index > -1; index--)
				LO_PopStyleTagByIndex(context, state, tag_type, 0);
				
			return TRUE;
		}
 
		if(   (not_below_this != P_UNKNOWN
		       && !compare_tag_type_and_name(not_below_this, top_tag->name))
		   || (or_this != P_UNKNOWN
		       && !compare_tag_type_and_name(or_this, top_tag->name))
		   || (or_this_either != P_UNKNOWN
		       && !compare_tag_type_and_name(or_this_either, top_tag->name)))
			return FALSE; /* not found */

		index++;
		top_tag = STYLESTACK_GetTagByIndex((*state)->top_state->style_stack, index);
	}

	return FALSE;
}

/* A keyword (auto, inherit, fit-content...) parses as 0 with the
 * keyword as its units, so tell it from a length such as "0px".
 */
PUBLIC XP_Bool
LO_SSNumberIsKeyword(SS_Number *number)
{
	const char *u;
	size_t n = 0;

	if(!number || !number->units || number->value != 0
	   || !XP_IS_ALPHA(*number->units))
		return FALSE;
	u = number->units;
	while(XP_IS_ALPHA(u[n]))
		n++;
	return n != 2 || (strncasecomp(u, "px", 2) && strncasecomp(u, "em", 2)
		&& strncasecomp(u, "ex", 2) && strncasecomp(u, "pt", 2)
		&& strncasecomp(u, "pc", 2) && strncasecomp(u, "in", 2)
		&& strncasecomp(u, "cm", 2) && strncasecomp(u, "mm", 2));
}

PRIVATE int32
lo_get_width_or_height_from_style_sheet(MWContext *context, 
					lo_DocState *state, 
					int type)
{
	StyleStruct *top_style;
	SS_Number *ss_val;
	int32 val=0;

	/* get the most current style struct */
    if ( ! state->top_state->style_stack )
        return 0;
    top_style = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);

	if(!top_style)
		return 0;

	/* get the property */
	if(type == _STYLE_GET_WIDTH)
	{
		ss_val = STYLESTRUCT_GetNumber(top_style, WIDTH_STYLE);
	}
	else if(type == _STYLE_GET_HEIGHT)
	{
		ss_val = STYLESTRUCT_GetNumber(top_style, HEIGHT_STYLE);
	}
	else
	{
		XP_ASSERT(0);
		return 0;
	}

	/* a keyword sets no fixed size, so the image keeps its HTML or
	 * natural one rather than being clamped to 1 pixel */
	if(ss_val && LO_SSNumberIsKeyword(ss_val))
	{
		STYLESTRUCT_FreeSSNumber(top_style, ss_val);
		return 0;
	}

	if(ss_val)
	{
		/* do unit conversions here */
		LO_AdjustSSUnits(ss_val, WIDTH_STYLE, context, state);

		/* convert to fe units */
		if(type == _STYLE_GET_WIDTH)
			val = FEUNITS_X((int32)ss_val->value, context);
		else if(type == _STYLE_GET_HEIGHT)
			val = FEUNITS_Y((int32)ss_val->value, context);
		
		if(val < 1)
			val = 1;

		STYLESTRUCT_FreeSSNumber(top_style, ss_val);
		return val;
	}

	return 0;
}

PUBLIC int32
LO_GetWidthFromStyleSheet(MWContext *context, lo_DocState *state)
{
	return lo_get_width_or_height_from_style_sheet(context, 
												   state, 
												   _STYLE_GET_WIDTH);
}

/* The width as a percentage, 0 if it isn't one */
int32
lo_GetPercentWidthFromStyleSheet(lo_DocState *state)
{
	StyleStruct *style;
	SS_Number *width;
	int32 val = 0;

	if(!state->top_state->style_stack)
		return 0;
	style = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);
	if(!style)
		return 0;
	width = STYLESTRUCT_GetNumber(style, WIDTH_STYLE);
	if(!width)
		return 0;
	if(width->units && !XP_STRCMP(width->units, "%") && width->value > 0)
		val = width->value < 1 ? 1 : (int32)(width->value + 0.5);
	STYLESTRUCT_FreeSSNumber(style, width);
	return val;
}

PUBLIC int32
LO_GetHeightFromStyleSheet(MWContext *context, lo_DocState *state)
{
	return lo_get_width_or_height_from_style_sheet(context, 
												   state, 
												   _STYLE_GET_HEIGHT);
}

#if 0
static XP_Bool
IsJSS(MWContext *context, PA_Tag *tag)
{
	PA_Block    buff;
	char       *str;
	XP_Bool     bResult = FALSE;

	/* See if it's JavaScript style sheets or something else like CSS */
	buff = lo_FetchParamValue(context, tag, PARAM_TYPE);
	
	if (buff != NULL) {
		PA_LOCK(str, char *, buff);

		if (XP_STRCASECMP(str, "text/javascript") == 0)
			bResult = TRUE;

			PA_UNLOCK(buff);
			PA_FREE(buff);
		}

	return bResult;
}
#endif /* 0 */

