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


#include "xp.h"
#include "pa_parse.h"
#include "layout.h"
#include "laylayer.h"
#include "glhist.h"
#ifdef JAVA
#include "java.h"
#endif
#include "libi18n.h"
#include "edt.h"
#include "laystyle.h"
#include "prefapi.h"
#include "xp_ncent.h"
#include "prefetch.h"
#include "np.h"

/* style sheet tag stack and style struct */
#include "stystack.h"
#include "stystruc.h"
#include "css1.h"

#include "libmocha.h"
#include "libevent.h"

#include "intl_csi.h"
/* WEBFONTS are defined only in laytags.c and layout.c */
#define WEBFONTS

#ifdef WEBFONTS
#include "nf.h"
#include "Mnffbu.h"
#endif /* WEBFONTS */	

#ifdef XP_WIN16
#define SIZE_LIMIT 32000
#endif

/* RDF is currently only in Mac & Windows builds */
#if defined(XP_MAC) || defined(XP_WIN)
#include "htrdf.h"
#endif

#define	LIST_MARGIN_INC		(FEUNITS_X(40, context))
#define MQUOTE_MARGIN_INC   (LIST_MARGIN_INC / 3)

#if 0
/* cmanske: Moved to layout.h so Composer can use them */
#define MIN_FONT_SIZE		1
#define MAX_FONT_SIZE		7

#define DEFAULT_BASE_POINT_SIZE     12
#define MIN_POINT_SIZE		1
#define MAX_POINT_SIZE		1600
#endif

#define DEFAULT_BASE_FONT_WEIGHT  	400
#define MIN_FONT_WEIGHT				100
#define MAX_FONT_WEIGHT				900

#define	HYPE_ANCHOR		"about:hype"
#define	HYPE_TAG_BECOMES	"SRC=internal-gopher-sound BORDER=0>"

/* Added to encapsulate code that was previously in six different places in LO_LayoutTag()! */
static void lo_ProcessFontTag( lo_DocState *state, PA_Tag *tag, int32 fontSpecifier, int32 attrSpecifier );

/* Underlines, strikes or overlines text in the colour it has now, which
 * the line keeps in any child. */
static void
lo_add_line(LO_TextAttr *attr, int32 line)
{
	int i = line == LO_ATTR_UNDERLINE ? LO_LINE_UNDER :
			line == LO_ATTR_STRIKEOUT ? LO_LINE_THROUGH : LO_LINE_OVER;

	attr->attrmask |= line;
	attr->line_set |= (uint8)(1 << i);
	attr->line_color[i] = attr->fg;
}

static XP_Bool lo_in_rtl_override(lo_DocState *state);

/* Takes the first refresh of <meta http-equiv="refresh" content="...">, as
 * HTML's shared declarative refresh steps do (content parsed by
 * NET_ParseRefresh, relative to the document's base URL); lo_FinishLayout
 * starts it once the page has loaded. Returns FALSE if it isn't a refresh. */
static Bool
lo_MetaRefresh(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	PA_Block buff;
	char *s, *url = NULL;
	uint32 seconds;
	Bool is_refresh;

	buff = lo_FetchParamValue(context, tag, PARAM_HTTP_EQUIV);
	if (buff == NULL)
		return FALSE;
	PA_LOCK(s, char *, buff);
	is_refresh = !strcasecomp(XP_StripLine(s), "refresh");
	PA_UNLOCK(buff);
	PA_FREE(buff);
	if (!is_refresh)
		return FALSE;
	if (top_state->refresh_seen || EDT_IS_EDITOR(context))
		return TRUE;
	buff = lo_FetchParamValue(context, tag, PARAM_CONTENT);
	if (buff == NULL)
		return TRUE;
	PA_LOCK(s, char *, buff);
	if (NET_ParseRefresh(s, top_state->base_url ? top_state->base_url :
			     top_state->url, &seconds, &url))
	{
		top_state->refresh_url = url;
		top_state->refresh = seconds;
		top_state->refresh_seen = TRUE;
	}
	PA_UNLOCK(buff);
	PA_FREE(buff);
	return TRUE;
}
PRIVATE void lo_SetStyleSheetFontProperties(MWContext *context,
	lo_DocState *state, StyleStruct *style_struct, PA_Tag *tag,
	XP_Bool use_background_color);

#ifdef OJI
#define JAVA_PLUGIN_MIMETYPE "application/x-java-vm"
static void lo_AddParam(PA_Tag* tag, char* aName, char* aValue);
#endif

/*************************************
 * Function: LO_ChangeFontSize
 *
 * Description: Utility function to change a size field based on a
 *	string which is either a new absolute value, or a relative
 *	change prefaced with + or -.  Also sanifies the result
 *	to a valid font size.
 *
 * Params: Original size, and change string.
 *
 * Returns: New size.
 *************************************/
PRIVATE
intn
LO_ChangeFontOrPointSize(intn size, 
						 char *size_str, 
						 intn lower_bound, 
						 intn upper_bound)
{
	intn new_size;

	if ((size_str == NULL)||(*size_str == '\0'))
	{
		return(size);
	}

	if (*size_str == '+')
	{
		new_size = size + XP_ATOI((size_str + 1));
	}
	else if (*size_str == '-')
	{
		new_size = size - XP_ATOI((size_str + 1));
	}
	else
	{
		new_size = XP_ATOI(size_str);
	}

	if (new_size < lower_bound)
	{
		new_size = lower_bound;
	}
	if (new_size > upper_bound)
	{
		new_size = upper_bound;
	}

	return(new_size);
}

intn
LO_ChangeFontSize(intn size, char *size_str)
{
	return LO_ChangeFontOrPointSize(size, size_str, MIN_FONT_SIZE, MAX_FONT_SIZE);
}

PRIVATE
intn
LO_ChangePointSize(intn size, char *size_str)
{
	return LO_ChangeFontOrPointSize(size, size_str, MIN_POINT_SIZE, MAX_POINT_SIZE);
}

/*
 * Filter out tags we should ignore based on current state.
 * Return FALSE for tags we should ignore, and TRUE for
 * tags we should keep.
 */
Bool
lo_FilterTag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state;

	top_state = state->top_state;
	if (top_state == NULL)
	{
		return(FALSE);
	}

	if ((tag->data != NULL) && (tag->newline_count != LO_IGNORE_TAG_MARKER) &&
        (state->in_relayout == FALSE) &&
        (lo_IsTagInSourcedLayer(state, tag) == FALSE))
	{
		top_state->layout_bytes += tag->true_len;
	}

	/*
	 * If we are in a GRID, all non-grid tags are discarded
	 * If we are in a NOGRIDS, all tags except its end are discarded.
	 */
	if (top_state->is_grid != FALSE)
	{
		if (tag->type == P_NOGRIDS)
		{
			if (tag->is_end == FALSE)
			{
				top_state->in_nogrids = TRUE;
			}
			else
			{
				top_state->in_nogrids = FALSE;
			}
			return(FALSE);
		}
		else if (top_state->in_nogrids != FALSE)
		{
			return(FALSE);
		}
		else if ((tag->type != P_GRID)&&
			 (tag->type != P_GRID_CELL))
		{
			return(FALSE);
		}
		return(TRUE);
	}

    /*
     * For the LAYER tag, a SUPPRESS attribute means that all content
     * till the corresponding </LAYER> should be ignored. To figure
     * out which is the corresponding </LAYER> tag, we maintain a
     * nesting count of LAYER tags.
     */
    if ((tag->type == P_LAYER) || (tag->type == P_ILAYER)) {
        /*
         * If we're inside a <LAYER SUPPRESS> and this is a </LAYER>
         * tag, then decrement the layer nesting count. If it goes
         * down to 0, then this is the ending of the suppress tag
         * and we decrement the ignore_tag_nest_level count.
         */
        if (top_state->ignore_layer_nest_level && tag->is_end) {
            if ((--top_state->ignore_layer_nest_level == 0) &&
                (top_state->ignore_tag_nest_level > 0)) {
                top_state->ignore_tag_nest_level--;
                /* We throw away this </LAYER> tag */
                return FALSE;
            }
        }
        /* 
         * If we're inside a <LAYER SUPPRESS> and this is a <LAYER>
         * tag, then just increment the layer nesting count.
         */
        else if (top_state->ignore_tag_nest_level > 0) {
            top_state->ignore_layer_nest_level++;
        }
        /* Otherwise, just check for the SUPPRESS attribute */
        else {
            char *buff;
            
            buff = (char*) lo_FetchParamValue(context, tag, PARAM_SUPPRESS);
            if (buff) {
                top_state->ignore_tag_nest_level++;
                top_state->ignore_layer_nest_level++;
                XP_FREE(buff);
            }
        }
    }
    
/* Not all UNIXes can do embed yet, so display the NOEMBED stuff */
#if defined(XP_UNIX) && !defined(UNIX_EMBED)
    #define SUPPRESS_NOEMBED_CONTENTS  0
#else
    #define SUPPRESS_NOEMBED_CONTENTS  1
#endif

    /*
     * Handle NOSCRIPT, NOEMBED and NOLAYER.
     */
	if (((tag->type == P_NOSCRIPT) && LM_CanDoJS(context)) ||
        ((tag->type == P_NOLAYER)) ||
        ((tag->type == P_NOEMBED) && SUPPRESS_NOEMBED_CONTENTS && LO_TidyPage))
    {
		if (!tag->is_end)
            top_state->ignore_tag_nest_level++;
		else if (top_state->ignore_tag_nest_level > 0)
            top_state->ignore_tag_nest_level--;
	}

	/* Inside NOEMBED, NOSCRIPT, or NOLAYER ignore everything
	 * except the closing tag.
	 */
    if (top_state->ignore_tag_nest_level > 0)
        return FALSE;

    /*
     * If we're inside an object, check to see whether we
     * should be filtering the contents or not:
     *
     * + If we know how to handle the object, we should filter
     *	 (except for PARAMs and nested OBJECTs, which we let
     *	 pass the filter so the code in lo_LayoutTag can keep
     *	 track of which parameters go with which object).
     *
     * + If we don't know how to handle the object (type is
     *	 LO_UNKNOWN), or don't yet know if we know how to
     *	 handle the object (type is LO_NONE), we don't filter.
     *
     * To determine if we're in a known object, we need to
     * look up the whole object stack for a known object at
     * any level.
     * 
     * Also adding P_JAVA_APPLET to the list - support for applet redirect to obj tag
     */
    if (top_state->object_stack != NULL &&
	    tag->type != P_PARAM && tag->type != P_OBJECT
#ifdef OJI
	    && tag->type != P_JAVA_APPLET
#endif
	    )
	{
		/* Check for a known object anywhere on the stack */
		lo_ObjectStack* top = top_state->object_stack;
		while (top != NULL)
		{
			if (top->object != NULL &&
				top->object->lo_element.lo_plugin.type != LO_NONE &&
				top->object->lo_element.lo_plugin.type != LO_UNKNOWN)
			{
				/* The object was known, so filter out its contents */
				return FALSE;
			}
			top = top->next;
		}
	}
	
#ifdef JAVA
	/*
	 * If the user has disabled Java, act like we don't understand
	 * the APPLET tag.
	 *
	 * Warren sez: I factored the LJ_GetJavaEnabled() test into the two 
	 * if statements here because it was pretty inefficient the way it
	 * was written -- LJ_GetJavaEnabled() at one point was going all the
	 * way out to the prefs for this info, and this routine is called
	 * for each line.
	 */
	/*
	 * APPLETs can appear anywhere.  Check for them and
	 * maintain proper in_applet state.
	 */
	if (tag->type == P_JAVA_APPLET && LJ_GetJavaEnabled())
	{
		if (tag->is_end == FALSE)
		{
			top_state->in_applet = TRUE;
#ifndef M12N                    /* XXXM12N Fix me, this has gone away. Sets
                                   cx->colorSpace->install_colormap_forbidden*/
			IL_UseDefaultColormapThisPage(context);
#endif /* M12N */
		}
		else
		{
			top_state->in_applet = FALSE;
		}
		return(TRUE);
	}
	
	/*
	 * Inside applet ignore everything except param and
	 * closing applets.
	 */
	if (top_state->in_applet != FALSE && LJ_GetJavaEnabled())
	{
		if (tag->type != P_PARAM)
		{
			return(FALSE);
		}
		return(TRUE);
	}
#endif /* JAVA */

	return(TRUE);
}

/* returns the index to the first P in the stack starting
 * from the index passed in
 */
static int32
lo_find_P_tag_in_style_stack(StyleAndTagStack *style_stack, int32 index)
{
	TagStruct *tag;

	if(!style_stack)
		return -1;

	while((tag = STYLESTACK_GetTagByIndex(style_stack, index)) != NULL)
	{
		if(tag && !strcasecomp(tag->name, "P"))
			return index;
		index++;
	}

	return -1;
}

/* TRUE if the P that lo_CloseParagraph is about to close is a table box.
 * A P on top of the stack is the new one doing the closing. */
static Bool
lo_open_paragraph_is_box(lo_DocState *state)
{
	StyleAndTagStack *stack = state->top_state->style_stack;
	StyleStruct *ss;
	char *flag;
	int32 index;

	if(!stack)
		return FALSE;
	index = lo_find_P_tag_in_style_stack(stack, 0);
	if(index == 0)
		index = lo_find_P_tag_in_style_stack(stack, 1);
	if(index < 0)
		return FALSE;
	ss = STYLESTACK_GetStyleByIndex(stack, index);
	flag = ss ? STYLESTRUCT_GetString(ss, STYLE_NEED_TO_POP_TABLE) : NULL;
	if(!flag)
		return FALSE;
	XP_FREE(flag);
	return TRUE;
}

static void
lo_pop_paragraph_from_style_stack(lo_DocState **state, 
				  MWContext *context, 
				  XP_Bool is_end_tag)
{
	int32 index=0;

	/* the paragraph can be multiple levels down into
	 * the stylestack. 
	 *
	 * @@@ should I only pop the paragraph or should I pop every
	 * thing above it exept the top one?
	 */
	if(!(*state)->top_state || !(*state)->top_state->style_stack)
		return;

	index = lo_find_P_tag_in_style_stack((*state)->top_state->style_stack, 0);

	if(index < 0)
	{
		/* we must have mistakenly popped the paragraph during this
	 	 * end tag since the paragraph was at the top of the stack
		 * when this end tag was encountered
		 *
  		 * so we need to pop the top tag
		 */
		if(is_end_tag)
			LO_PopStyleTagByIndex(context, state, P_PARAGRAPH, 0);
		return;
	}

	if(index == 0)
	{
		/* we can only pop the top P tag if a close tag is
	 	 * causing us to pop. Pop the next previous P tag
		 */
		if(!is_end_tag)
		{
			index = lo_find_P_tag_in_style_stack((*state)->top_state->style_stack, 1);

			if(index < 0)
				return;
		}

#ifndef M12N                    /* XXXM12N Fix me, this has gone away. Sets
                                   cx->colorSpace->install_colormap_forbidden*/
		IL_UseDefaultColormapThisPage(context);
#endif /* M12N */
	}
	
	LO_PopStyleTagByIndex(context, state, P_PARAGRAPH, index);
}

void
lo_ProcessParagraphElement(MWContext *context,
						   lo_DocState **state,
						   LO_ParagraphStruct *paragraph,
						   XP_Bool in_relayout)
{
  if (!paragraph->is_end)
    {
      if (paragraph->alignment_set)
		lo_PushAlignment(*state, P_PARAGRAPH, paragraph->alignment);
	  
      (*state)->in_paragraph = TRUE;
    }
  else
    {
	  if (paragraph->implicit_end && !in_relayout)
		lo_pop_paragraph_from_style_stack(state, context, !paragraph->implicit_end);

      (*state)->in_paragraph = FALSE;
	  
      if (((*state)->align_stack != NULL)&&
		  ((*state)->align_stack->type == P_PARAGRAPH))
		{
		  lo_AlignStack *aptr;
		  
		  lo_SetLineBreakState(context, *state, FALSE,
							   LO_LINEFEED_BREAK_SOFT, 1, in_relayout);
		  
		  aptr = lo_PopAlignment(*state);
		  if (aptr != NULL)
			{
			  XP_DELETE(aptr);
			}
		}
    }
}

/*
 * DIR on a block with no ALIGN of its own (HTML 4.01 8.2): rtl starts
 * lines at the right, ltr at the left.  Returns FALSE if DIR is absent
 * or not one of those.  Text is not reordered (no bidi algorithm).
 */
static Bool
lo_dir_alignment(MWContext *context, PA_Tag *tag, int32 *alignment)
{
	PA_Block buff;
	char *str;
	Bool found = FALSE;

	buff = lo_FetchParamValue(context, tag, PARAM_DIR);
	if (buff != NULL)
	{
		PA_LOCK(str, char *, buff);
		if (pa_TagEqual("rtl", str))
		{
			*alignment = LO_ALIGN_RIGHT;
			found = TRUE;
		}
		else if (pa_TagEqual("ltr", str))
		{
			*alignment = LO_ALIGN_LEFT;
			found = TRUE;
		}
		PA_UNLOCK(buff);
		PA_FREE(buff);
	}
	return found;
}

static void
lo_OpenParagraph(MWContext *context, lo_DocState **state, PA_Tag *tag, intn blank_lines)
{
	PA_Block buff;
	char *str;
	LO_ParagraphStruct *paragraph;

	paragraph = (LO_ParagraphStruct*)lo_NewElement(context, *state, LO_PARAGRAPH, NULL, 0);

	XP_ASSERT(paragraph);
	if (!paragraph) return;

	paragraph->lo_any.type = LO_PARAGRAPH;

	/* 
	 * Need to initialize these because implicit_end gets
	 * checked in lo_ProcessParagraphElement and pops the
	 * style stack for an open paragraph tag which causes
	 * a crash in lo_LayoutTags 
	 */
	paragraph->is_end = FALSE;
	paragraph->implicit_end = FALSE;
	paragraph->alignment_set = FALSE;
	paragraph->blank_lines = blank_lines;

	buff = lo_FetchParamValue(context, tag, PARAM_ALIGN);
	if (buff != NULL)
	{
		PA_LOCK(str, char *, buff);
		paragraph->alignment_set = TRUE;
		paragraph->alignment =
		  (int32)lo_EvalDivisionAlignParam(str);
		PA_UNLOCK(buff);
		PA_FREE(buff);
	}
	else if (lo_dir_alignment(context, tag, &paragraph->alignment))
	{
		paragraph->alignment_set = TRUE;
	}

	lo_SetLineBreakState(context, *state, FALSE,
						 LO_LINEFEED_BREAK_PARAGRAPH, paragraph->blank_lines, FALSE);

	paragraph->lo_any.x = (*state)->x;
	paragraph->lo_any.y = (*state)->y;
	paragraph->lo_any.x_offset = 0;
	paragraph->lo_any.y_offset = 0;
	paragraph->lo_any.width = 0;
	paragraph->lo_any.height = 0;
	paragraph->lo_any.line_height = 0;
	paragraph->lo_any.ele_id = (*state)->top_state->element_id++; /*NEXT_ELEMENT doesn't work with *state */
	
	lo_AppendToLineList(context, *state, (LO_Element*)paragraph, 0);

	lo_ProcessParagraphElement(context, state, paragraph, FALSE);
}

void
lo_CloseParagraph(MWContext *context, lo_DocState **state, PA_Tag *tag, intn blank_lines)
{
	/*
	 * If we are want to close a paragraph we are out of
	 * the HEAD section of the HTML and into the BODY
	 *
	 * With the exception of TITLE which can be in head, but tries to
	 * close paragraphs in case it was erroneously placed within body.
	 * This is taken care of in lo_process_title_tag()
	 */
	(*state)->top_state->in_head = FALSE;
	(*state)->top_state->in_body = TRUE;

	if ((*state)->in_paragraph != FALSE)
	{
	  LO_ParagraphStruct *paragraph;
	  lo_DocState *inner = *state;
	  intn gap = blank_lines;

	  /* the space below a P that is a box goes outside the box */
	  if (tag && !(tag->type == P_PARAGRAPH && tag->is_end)
		  && lo_open_paragraph_is_box(*state))
		blank_lines = 1;

	  paragraph = (LO_ParagraphStruct*)lo_NewElement(context, *state, LO_PARAGRAPH, NULL, 0);
	  XP_ASSERT(paragraph);
	  if (!paragraph) return;

	  paragraph->lo_any.type = LO_PARAGRAPH;	  
	  /* don't pop the style stack if this is an end paragraph tag 
	   * since we already did it 
	   */
	  paragraph->implicit_end = (tag && !(tag->type == P_PARAGRAPH && tag->is_end));

	  paragraph->blank_lines = blank_lines;
	  paragraph->is_end = TRUE;
	  lo_SetLineBreakState(context, *state, FALSE,
						   LO_LINEFEED_BREAK_PARAGRAPH, paragraph->blank_lines, FALSE);

	  paragraph->lo_any.x = (*state)->x;
	  paragraph->lo_any.y = (*state)->y;
	  paragraph->lo_any.x_offset = 0;
	  paragraph->lo_any.y_offset = 0;
	  paragraph->lo_any.width = 0;
	  paragraph->lo_any.height = 0;
	  paragraph->lo_any.line_height = 0;
	  paragraph->lo_any.ele_id = (*state)->top_state->element_id++; /*NEXT_ELEMENT doesn't work with *state */

	  lo_AppendToLineList(context, *state, (LO_Element*)paragraph, 0);

	  lo_ProcessParagraphElement(context, state, paragraph, FALSE);
	  if (*state != inner && gap > blank_lines)
		lo_SetLineBreakState(context, *state, FALSE,
							 LO_LINEFEED_BREAK_PARAGRAPH, gap, FALSE);
	}
}


static void
lo_OpenHeader(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	PA_Block buff;
	char *str;

	buff = lo_FetchParamValue(context, tag, PARAM_ALIGN);
	if (buff != NULL)
	{
		int32 alignment;

		PA_LOCK(str, char *, buff);
		alignment = (int32)lo_EvalDivisionAlignParam(str);
		PA_UNLOCK(buff);
		PA_FREE(buff);

		lo_AddStyleMark(context, state, LO_MARK_PUSH_ALIGN,
			tag->type, alignment);
	}
	else
	{
		int32 alignment;

		if (lo_dir_alignment(context, tag, &alignment))
			lo_AddStyleMark(context, state, LO_MARK_PUSH_ALIGN,
			tag->type, alignment);
	}
}


static void
lo_CloseHeader(MWContext *context, lo_DocState *state)
{
	Bool aligned_header;

	/*
	 * Check the top of the alignment stack to see if we are closing
	 * a header that explicitly set an alignment.
	 */
	aligned_header = FALSE;
	if (state->align_stack != NULL)
	{
		intn type;

		type = state->align_stack->type;
		if ((type == P_HEADER_1)||(type == P_HEADER_2)||
		    (type == P_HEADER_3)||(type == P_HEADER_4)||
		    (type == P_HEADER_5)||(type == P_HEADER_6))
		{
			aligned_header = TRUE;
		}
	}

	lo_SetLineBreakState ( context, state, FALSE, LO_LINEFEED_BREAK_HARD, 1, FALSE);

	if (aligned_header != FALSE)
		lo_AddStyleMark(context, state, LO_MARK_POP_ALIGN, 0, 0);
	
	/*
	 * Now that we are on the line after the header, we
	 * don't want the next blank line to be the height of the probably
	 * large header, so reset it to the default here.
	 */
	state->line_height = state->default_line_height;
}

/*
 * :first-line and :first-letter. A block's start tag looks their rules
 * up; what it finds waits in the top state for the block's first text
 * (a block inside it with none of its own passes them on). That text
 * starts the first line, whose font goes over the font stack until
 * lo_FlushLineList ends the line, and its first letter is laid out in a
 * SPAN of its own, named "::first-letter", that LO_PushTagOnStyleStack
 * gives the letter's style.
 */
void
lo_ClearPseudoElements(lo_TopState *top_state)
{
	if (top_state == NULL)
		return;
	if (top_state->pe_line != NULL)
		STYLESTRUCT_Delete(top_state->pe_line);
	if (top_state->pe_letter != NULL)
		STYLESTRUCT_Delete(top_state->pe_letter);
	top_state->pe_line = NULL;
	top_state->pe_letter = NULL;
	if (top_state->fl_state != NULL)
		lo_EndFirstLine(top_state->fl_state);
	if (top_state->fl_style != NULL)
		STYLESTRUCT_Delete(top_state->fl_style);
	top_state->fl_style = NULL;
	top_state->fl_state = NULL;
}

/* A block's first line and first letter can be in it */
static Bool
lo_pe_block(StyleStruct *style_struct, PA_Tag *tag)
{
	char *display;

	if (style_struct != NULL &&
		(display = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE)) != NULL)
	{
		Bool rv = !strcasecomp(display, "block") ||
				  !strcasecomp(display, "list-item") ||
				  !strcasecomp(display, "table-cell") ||
				  !strcasecomp(display, "table-caption");

		XP_FREE(display);
		return rv;
	}
	switch (tag->type)
	{
		case P_PARAGRAPH: case P_DIVISION: case P_HEADER_1:
		case P_HEADER_2: case P_HEADER_3: case P_HEADER_4:
		case P_HEADER_5: case P_HEADER_6: case P_UNUM_LIST:
		case P_NUM_LIST: case P_MENU: case P_DIRECTORY:
		case P_DESC_LIST: case P_PREFORMAT: case P_LISTING_TEXT:
		case P_PLAIN_TEXT: case P_BLOCKQUOTE: case P_FORM:
		case P_ADDRESS: case P_CENTER: case P_FIELDSET:
		case P_MULTICOLUMN: case P_LIST_ITEM: case P_DESC_TITLE:
		case P_DESC_TEXT: case P_TABLE_DATA: case P_TABLE_HEADER:
		case P_CAPTION: case P_BODY:
			return TRUE;
		default:
			return FALSE;
	}
}

/* style is the pending pseudo-element style *pending now, if it has any
 * rules */
static void
lo_pe_lookup(lo_DocState *state, int pseudo, StyleStruct **pending)
{
	StyleAndTagStack *stack = state->top_state->style_stack;
	StyleStruct *style;

	style = STYLESTRUCT_Factory_Create();
	if (style == NULL)
		return;
	if (CSS1_CascadePseudo(SML_GetSheets(stack), stack, pseudo, style))
	{
		if (*pending != NULL)
			STYLESTRUCT_Delete((*pending));
		*pending = style;
	}
	else
	{
		STYLESTRUCT_Delete(style);
	}
}

/* For each tag laid out: what it does to the pending pseudo-elements */
static void
lo_pe_tag(lo_DocState *state, PA_Tag *tag, StyleStruct *style_struct,
		  Bool inline_box)
{
	lo_TopState *top_state = state->top_state;
	Bool line, letter;
	int pseudos;

	if (tag->type == P_TEXT || tag->type == P_UNKNOWN)
		return;
	switch (tag->type)
	{
		/* the block starts with something not text, or with an empty line */
		case P_TABLE: case P_HRULE: case P_LINEBREAK:
			line = letter = TRUE;
			break;
		/* things on the line before the text: first-line may still apply */
		case P_IMAGE: case P_NEW_IMAGE: case P_INPUT: case P_SELECT:
		case P_TEXTAREA: case P_EMBED: case P_OBJECT: case P_JAVA_APPLET:
		case P_BUTTON: case P_KEYGEN: case P_IFRAME:
			line = FALSE;
			letter = !tag->is_end;
			break;
		default:
			line = letter = (tag->is_end && lo_pe_block(NULL, tag));
			break;
	}
	if (line && top_state->pe_line != NULL)
	{
		STYLESTRUCT_Delete(top_state->pe_line);
		top_state->pe_line = NULL;
	}
	if (letter && top_state->pe_letter != NULL)
	{
		STYLESTRUCT_Delete(top_state->pe_letter);
		top_state->pe_letter = NULL;
	}

	if (tag->is_end || style_struct == NULL || inline_box ||
		!lo_pe_block(style_struct, tag) ||
		top_state->style_stack == NULL ||
		(pseudos = CSS1_SheetPseudos(SML_GetSheets(top_state->style_stack))) == 0)
	{
		return;
	}
	if (pseudos & CSS1_FIRST_LINE)
		lo_pe_lookup(state, CSS1_FIRST_LINE, &top_state->pe_line);
	if (pseudos & CSS1_FIRST_LETTER)
		lo_pe_lookup(state, CSS1_FIRST_LETTER, &top_state->pe_letter);
}

/* The first line starts: its font goes on top of the font stack */
static void
lo_start_first_line(MWContext *context, lo_DocState *state)
{
	lo_TopState *top_state = state->top_state;
	lo_FontStack *old_top, *fptr;
	PA_Tag fake_tag;

	if (top_state->fl_state != NULL)
		lo_EndFirstLine(top_state->fl_state);
	if (top_state->fl_style != NULL)
		STYLESTRUCT_Delete(top_state->fl_style);
	top_state->fl_style = top_state->pe_line;
	top_state->pe_line = NULL;
	lo_AddStyleMark(context, state, LO_MARK_FIRST_LINE, 0, 0);
	top_state->fl_state = state;

	XP_MEMSET(&fake_tag, 0, sizeof(fake_tag));
	fake_tag.type = P_SPAN;
	old_top = state->font_stack;
	lo_SetStyleSheetFontProperties(context, state, top_state->fl_style,
								   &fake_tag, TRUE);
	for (fptr = state->font_stack; fptr != NULL && fptr != old_top;
		 fptr = fptr->next)
	{
		fptr->tag_type = LO_FIRST_LINE_FONT;
	}
}

static void
lo_pe_text(MWContext *context, lo_DocState *state, char *text, int32 len)
{
	char *copy;

	if (len <= 0 || (copy = (char *)XP_ALLOC(len + 1)) == NULL)
		return;
	XP_BCOPY(text, copy, len);
	copy[len] = '\0';
	if (state->cur_ele_type != LO_TEXT)
	{
		lo_FreshText(state);
		state->cur_ele_type = LO_TEXT;
	}
	if (state->preformatted != PRE_TEXT_NO)
		lo_PreformatedText(context, state, copy);
	else
		lo_FormatText(context, state, copy);
	XP_FREE(copy);
}

#ifdef XP_MAC
#define LO_PE_NBSP	0x07
#else
#define LO_PE_NBSP	0xA0
#endif

/* Punctuation, which :first-letter takes with the letter (Mac Roman) */
static Bool
lo_pe_punct(unsigned char c)
{
	if (c < 0x80)
		return (c > ' ' && c < 0x7F && !XP_IS_ALPHA(c) && !XP_IS_DIGIT(c) &&
				XP_STRCHR("$+<=>^`|~", c) == NULL);
	switch (c)
	{
		case 0xA0: case 0xA4: case 0xA5: case 0xA6: case 0xC0: case 0xC1:
		case 0xC7: case 0xC8: case 0xC9: case 0xD0: case 0xD1: case 0xD2:
		case 0xD3: case 0xD4: case 0xD5: case 0xDC: case 0xDD: case 0xE0:
		case 0xE1: case 0xE2: case 0xE3: case 0xE4:
			return TRUE;
		default:
			return FALSE;
	}
}

static PA_Tag *
lo_pe_span_tag(Bool is_end)
{
	static char span_data[] = NS_STYLE_NAME_ATTR "=\"::first-letter\">";
	PA_Tag *tag = XP_NEW_ZAP(PA_Tag);

	if (tag == NULL)
		return(NULL);
	tag->type = P_SPAN;
	tag->is_end = is_end;
	tag->data = (PA_Block)XP_STRDUP(is_end ? ">" : span_data);
	if (tag->data == NULL)
	{
		XP_DELETE(tag);
		return(NULL);
	}
	tag->data_len = (int32)XP_STRLEN((char *)tag->data);
	tag->true_len = tag->data_len;
	return(tag);
}

/*
 * The text of a text tag, about to be laid out: if it's a block's first,
 * start its first line, and lay out its first letter in its own box.
 * TRUE if the text was laid out here.
 */
static Bool
lo_pe_first_text(MWContext *context, lo_DocState *state, char *text)
{
	lo_TopState *top_state = state->top_state;
	char *start, *ptr;
	int16 charset;
	PA_Tag *span;

	if (top_state->pe_line == NULL && top_state->pe_letter == NULL)
		return FALSE;
	for (ptr = text; *ptr != '\0' && XP_IS_SPACE(*ptr); ptr++)
		;
	if (*ptr == '\0')
		return FALSE;
	if (top_state->pe_line != NULL)
		lo_start_first_line(context, state);
	if (top_state->pe_letter == NULL)
		return FALSE;

	/* blank space before the letter (all of it in PRE) is laid out first */
	start = (state->preformatted != PRE_TEXT_NO) ? text : ptr;
	while (*ptr != '\0' && (XP_IS_SPACE(*ptr) ||
		   (unsigned char)*ptr == LO_PE_NBSP))
	{
		ptr++;
	}
	lo_pe_text(context, state, start, (int32)(ptr - start));
	state = lo_TopSubState(top_state);

	start = ptr;
	charset = state->font_stack->text_attr->charset;
	while (*ptr != '\0' && lo_pe_punct((unsigned char)*ptr))
		ptr++;
	if (*ptr != '\0' && !XP_IS_SPACE(*ptr))
	{
		if (INTL_CharSetType(charset) != SINGLEBYTE)
		{
			int32 n = (int32)INTL_CharLen(charset, (unsigned char *)ptr);

			while (n-- > 0 && *ptr != '\0')
				ptr++;
		}
		else
		{
			ptr++;
		}
		while (*ptr != '\0' && lo_pe_punct((unsigned char)*ptr))
			ptr++;
	}

	if ((span = lo_pe_span_tag(FALSE)) != NULL)
	{
		lo_LayoutTag(context, state, span);
		PA_FreeTag(span);
	}
	state = lo_TopSubState(top_state);
	lo_pe_text(context, state, start, (int32)(ptr - start));
	state = lo_TopSubState(top_state);
	if ((span = lo_pe_span_tag(TRUE)) != NULL)
	{
		lo_LayoutTag(context, state, span);
		PA_FreeTag(span);
	}
	if (top_state->pe_letter != NULL)
		STYLESTRUCT_Delete(top_state->pe_letter);
	top_state->pe_letter = NULL;
	state = lo_TopSubState(top_state);
	lo_pe_text(context, state, ptr, (int32)XP_STRLEN(ptr));
	return TRUE;
}

static void
lo_process_text_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	char *tptr;
	char *tptr2;
	char *rev;

	/*
	 * This is normal text, formatted or preformatted.
	 */
	if ((state->text_divert == P_UNKNOWN)||(state->text_divert == P_TEXT))
	{
		/*
		 * If you don't have a current text element
		 * to add this text to, make one here.
		 */
		if (state->cur_ele_type != LO_TEXT)
		{
			lo_FreshText(state);
			state->cur_ele_type = LO_TEXT;
		}

		PA_LOCK (tptr, char *, tag->data);

		/*
		 * If we are processing non-head-data text, and it is
		 * not just white space, then we are out of
		 * the HEAD section of the HTML.
		 *
		 * If the text is inside an unknown element in the HEAD
		 * we can assume this is content we should ignore.
		 */
		if (state->top_state->in_head != FALSE)
		{
			char *cptr;
			Bool real_text;

			real_text = FALSE;
			cptr = tptr;
			while (*cptr != '\0')
			{
				if (!XP_IS_SPACE(*cptr))
				{
					real_text = TRUE;
					break;
				}
				cptr++;
			}
			if (real_text != FALSE)
			{
				if (state->top_state->unknown_head_tag != NULL)
				{
#ifdef DEBUG
XP_TRACE(("Toss out content in unknown HEAD (%s)\n", tptr));
#endif /* DEBUG */
					return;
				}
				/*
				 * If the content isnot ignore, we have left
				 * the HEAD and are in the BODY.
				 */
				state->top_state->in_head = FALSE;
				state->top_state->in_body = TRUE;
			}
		}

		if (!lo_in_rtl_override(state) &&
			lo_pe_first_text(context, state, tptr))
		{
			PA_UNLOCK(tag->data);
			return;
		}

		rev = NULL;
		if (lo_in_rtl_override(state))
		{
			/* reverse a copy; the tag is reused on relayout */
			rev = XP_STRDUP(tptr);
			if (rev != NULL)
			{
				int32 i = 0;
				int32 j = (int32)XP_STRLEN(rev) - 1;

				for (; i < j; i++, j--)
				{
					char ch = rev[i];

					rev[i] = rev[j];
					rev[j] = ch;
				}
				tptr = rev;
			}
		}
		if (state->preformatted != PRE_TEXT_NO)
		{
			lo_PreformatedText(context, state, tptr);
		}
		else
		{
			lo_FormatText(context, state, tptr);
		}
		if (rev != NULL)
			XP_FREE(rev);
		PA_UNLOCK(tag->data);
	}
	/*
	 * These tags just capture the text flow as is.
	 */
	else if ((state->text_divert == P_TITLE)||
		(state->text_divert == P_TEXTAREA)||
		(state->text_divert == P_OPTION)||
		(state->text_divert == P_BUTTON)||
		(state->text_divert == P_CERTIFICATE)||
		(state->text_divert == P_SCRIPT) ||
		(state->text_divert == P_STYLE))
	{
		int32 copy_len;

		if ((state->line_buf_len + tag->data_len + 1) >
			state->line_buf_size)
		{
			int32 new_size;

			new_size = state->line_buf_size +
				tag->data_len + LINE_BUF_INC;
#ifdef XP_WIN16
			if (new_size > SIZE_LIMIT)
			{
				new_size = SIZE_LIMIT;
			}
#endif /* XP_WIN16 */
			state->line_buf = PA_REALLOC(state->line_buf, new_size);
			if (state->line_buf == NULL)
			{
				state->top_state->out_of_memory = TRUE;
				return;
			}
			state->line_buf_size = new_size;
		}

		copy_len = tag->data_len;
#ifdef XP_WIN16
		if ((state->line_buf_len + copy_len) >
			(state->line_buf_size - 1))
		{
			copy_len = state->line_buf_size - 1 -
				state->line_buf_len;
		}
#endif /* XP_WIN16 */

		PA_LOCK(tptr, char *, tag->data);
		PA_LOCK(tptr2, char *, state->line_buf);
		XP_BCOPY(tptr, (char *)(tptr2 + state->line_buf_len),
			(copy_len + 1));
		state->line_buf_len += copy_len;
#ifdef XP_WIN16
		tptr2[state->line_buf_len] = '\0';
#endif /* XP_WIN16 */
		PA_UNLOCK(state->line_buf);
		PA_UNLOCK(tag->data);
	}
	else /* Just ignore this text, it shouldn't be here */
	{
	}
}


static void
lo_process_title_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	Bool tmp_in_head;
	Bool tmp_in_body;

	/*
	 * Don't let closing a paragraph before a title change the
	 * in_head or in_body state.
	 */
	tmp_in_head = state->top_state->in_head;
	tmp_in_body = state->top_state->in_body;
	if (state->in_paragraph != FALSE)
	{
		lo_CloseParagraph(context, &state, tag, 2);
	}
	state->top_state->in_head = tmp_in_head;
	state->top_state->in_body = tmp_in_body;

	if (tag->is_end == FALSE)
	{
		/*
		 * Flush the line buffer so we can
		 * start storing the title text there.
		 */
		lo_FlushTextBlock(context, state);

		state->line_buf_len = 0;
		state->text_divert = tag->type;
	}
	else
	{
	    /*
	     * Only if we captured some title text
	     */
	    if (state->line_buf_len != 0)
	    {
		char *tptr2;

		PA_LOCK(tptr2, char *, state->line_buf);
		/*
		 * Title text is cleaned up before passing
		 * to the front-end.
		 */
		lo_CleanTextWhitespace(tptr2, state->line_buf_len);
		/*
		 * Subdocs can't have titles.
		 */
		if ((state->is_a_subdoc == SUBDOC_NOT)&&
			(state->top_state->have_title == FALSE))
		{
			int16 charset;

			charset = state->font_stack->text_attr->charset;
			tptr2 = FE_TranslateISOText(context, charset, tptr2);
#ifdef MAXTITLESIZE
			if ((XP_STRLEN(tptr2) > MAXTITLESIZE)&&
			    (MAXTITLESIZE >= 0))
			{
				tptr2[MAXTITLESIZE] = '\0';
			}
#endif
			FE_SetDocTitle(context, tptr2);
			state->top_state->have_title = TRUE;
		}
		PA_UNLOCK(state->line_buf);
	    }
	    state->line_buf_len = 0;
	    state->text_divert = P_UNKNOWN;
	}
}

void
lo_ProcessCenterElement(MWContext *context, lo_DocState **state, LO_CenterStruct *center,
						XP_Bool in_relayout)
{
	if ((*state)->in_paragraph != FALSE)
	{
		lo_CloseParagraph(context, state, NULL, 2);
	}

	lo_SetLineBreakState(context, *state, FALSE,
						 LO_LINEFEED_BREAK_SOFT, 1, in_relayout);

	if (center->is_end == FALSE)
	{
		lo_PushAlignment(*state, P_CENTER, LO_ALIGN_CENTER);
	}
	else
	{
		lo_AlignStack *aptr;
		aptr = lo_PopAlignment(*state);
		if (aptr != NULL)
		{
			XP_DELETE(aptr);
		}
	}
}

static void
lo_process_center_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
  LO_CenterStruct *center;

  center = (LO_CenterStruct*)lo_NewElement(context, state, LO_CENTER, NULL, 0);

  center->lo_any.type = LO_CENTER;
  center->is_end = tag->is_end;

  center->lo_any.ele_id = NEXT_ELEMENT;
  
  center->lo_any.x = state->x;
  center->lo_any.y = state->y;
  center->lo_any.x_offset = 0;
  center->lo_any.y_offset = 0;
  center->lo_any.width = 0;
  center->lo_any.height = 0;
  center->lo_any.line_height = 0;

  lo_AppendToLineList(context, state, (LO_Element*)center, 0);

  lo_ProcessCenterElement(context, &state, center, FALSE);
}

void
lo_ProcessMulticolumnElement(MWContext *context,
			     lo_DocState **state,
			     LO_MulticolumnStruct *multicolumn)
{
	/*
	 * The start of a multicol infers the end of
	 * the HEAD section of the HTML and starts the BODY
	 */
	(*state)->top_state->in_head = FALSE;
	(*state)->top_state->in_body = TRUE;

	

	if (multicolumn->is_end == FALSE)
	{
		lo_AppendMultiColToLineList( context, (*state), multicolumn);
		lo_BeginMulticolumn(context, (*state), multicolumn->tag, multicolumn);
	}
	else
	{
		if ((*state)->current_multicol != NULL)
		{			
			lo_EndMulticolumn(context, (*state), multicolumn->tag,
				(*state)->current_multicol, FALSE);
		}
		lo_AppendMultiColToLineList( context, (*state), multicolumn);
	}
}

void
lo_ProcessDescTitleElement(MWContext *context,
						   lo_DocState *state,
						   LO_DescTitleStruct *title,
						   XP_Bool in_relayout)
{
  (void)title;
  /*
   * Undent to the left for a title if necessary.
   */
  if ((state->list_stack->level != 0)&&
	  (state->list_stack->type == P_DESC_LIST)&&
	  (state->list_stack->value > 1))
	{
	  state->list_stack->old_left_margin -=
		LIST_MARGIN_INC;
	  state->list_stack->value = 1;
	}
  
  if (state->linefeed_state >= 1)
	{
	  lo_FindLineMargins(context, state, TRUE);
	}
  else
	{
	  lo_SetLineBreakState(context, state, FALSE,
						   LO_LINEFEED_BREAK_SOFT, 1, in_relayout);
	}
  state->x = state->left_margin;
}

void
lo_ProcessDescTextElement(MWContext *context,
						  lo_DocState *state,
						  LO_DescTextStruct *text,
						  XP_Bool in_relayout)
{
  (void)text;
  /*
   * Indent from the title if necessary.
   */
  if ((state->list_stack->type == P_DESC_LIST)&&
	  (state->list_stack->value == 1))
	{
	  state->list_stack->old_left_margin +=
		LIST_MARGIN_INC;
	  state->list_stack->value = 2;
	}
  
  if (state->list_stack->compact == FALSE)
	{
	  if (state->linefeed_state >= 1)
		{
		  lo_FindLineMargins(context, state, TRUE);
		}
	  else
		{
		  lo_SetLineBreakState(context, state, FALSE,
							   LO_LINEFEED_BREAK_SOFT, 1, in_relayout);
		}
	}
  else
	{
	  if (state->x >=
		  state->list_stack->old_left_margin)
		{
		  if (state->linefeed_state >= 1)
			{
			  lo_FindLineMargins(context,
								 state, TRUE);
			}
		  else
			{
			  lo_SetLineBreakState(context, state, FALSE,
								   LO_LINEFEED_BREAK_SOFT, 1, in_relayout);
			}
		}
	  else
		{
		  lo_FindLineMargins(context,
							 state, TRUE);
		  state->x = state->left_margin;
		}
	}
  state->x = state->left_margin;
  
  /*
   * Bug compatibility for <dd> outside a <dl>
   */
  if (state->list_stack->type != P_DESC_LIST)
	{
	  state->x += LIST_MARGIN_INC;
	}
}

void
lo_ProcessBlockQuoteElement(MWContext *context,
							lo_DocState *state,
							LO_BlockQuoteStruct *quote,
							XP_Bool in_relayout)
{
  if (quote->is_end == FALSE)
	{
	  lo_SetLineBreakState(context, state, FALSE,
						   LO_LINEFEED_BREAK_SOFT, 2, in_relayout);
	  
	  /* THIS BREAKS FLOATING IMAGES IN BLOCKQUOTES
		 state->list_stack->old_left_margin =
		 state->left_margin;
		 state->list_stack->old_right_margin =
		 state->right_margin;
	  */
	  lo_PushList(state, quote->tag, quote->quote_type);
	  if (quote->quote_type == QUOTE_MQUOTE)
		{
		  state->left_margin += MQUOTE_MARGIN_INC;
		  state->right_margin -= MQUOTE_MARGIN_INC;
		}
	  else if ((quote->quote_type == QUOTE_JWZ)||
			   (quote->quote_type == QUOTE_CITE))
		{
		  state->left_margin += MQUOTE_MARGIN_INC;
		}
	  else
		{
		  state->left_margin += LIST_MARGIN_INC;
		  state->right_margin -= LIST_MARGIN_INC;
		}
	  state->x = state->left_margin;
	  state->list_stack->old_left_margin =
		state->left_margin;
	  state->list_stack->old_right_margin =
		state->right_margin;
	  
	  if ((quote->quote_type == QUOTE_JWZ)||
		  (quote->quote_type == QUOTE_CITE))
		{
		  lo_PlaceQuoteMarker(context, state,
							  state->list_stack);
		}
	}
  else
	{
	  lo_ListStack *lptr;
	  int8 quote_type;
	  Bool mquote = FALSE;
	  int32 mquote_line_num = 0;
	  int32 mquote_x = 0;
	  
	  quote_type = QUOTE_NONE;
	  lptr = lo_PopList(state, quote->tag);
	  if (lptr != NULL)
		{
		  quote_type = lptr->quote_type;
		  if (lptr->quote_type == QUOTE_MQUOTE) {
			mquote = TRUE;
		  }
		  mquote_line_num = lptr->mquote_line_num;
		  mquote_x = lptr->mquote_x;
		  XP_DELETE(lptr);
		}
	  state->left_margin =
		state->list_stack->old_left_margin;
	  state->right_margin =
		state->list_stack->old_right_margin;
	  
	  /*
	   * Reset the margins properly in case
	   * there is a right-aligned image here.
	   */
	  lo_FindLineMargins(context, state, TRUE);
	  if (state->linefeed_state >= 2)
		{
		  lo_FindLineMargins(context, state, TRUE);
		  /*
		   * If we just popped a citation
		   * blockquote, there should be a
		   * bullet at the end of the
		   * current line list we
		   * need to remove.
		   */
		  if ((quote_type == QUOTE_JWZ)||
			  (quote_type == QUOTE_CITE))
			{
			  LO_Element *line_ptr;
			  
			  line_ptr = state->line_list;
			  while ((line_ptr != NULL)&&
					 (line_ptr->lo_any.next != NULL))
				{
				  line_ptr = line_ptr->lo_any.next;
				}
			  if (line_ptr != NULL)
				{
				  if (line_ptr->lo_any.prev != NULL)
					{
					  line_ptr->lo_any.prev->lo_any.next = NULL;
					}
				  if (line_ptr == state->line_list)
					{
					  state->line_list = NULL;
					}
				  lo_FreeElement(context,
								 line_ptr,
								 FALSE);
				}
			}
		}
	  else
		{
		  lo_SetLineBreakState(context, state, FALSE,
							   LO_LINEFEED_BREAK_SOFT, 2, in_relayout);
		}
	  
	  state->x = state->left_margin;
	  
	  /* Go back and add bullets to all lines between here and the 
		 beginning of the mailing quotation. */
	  if (mquote)
		{
		  lo_add_leading_bullets(context,state,
								 mquote_line_num - 1,
								 state->line_num - state->linefeed_state - 1,
								 mquote_x);
		}
	}
}

/* TRUE if the innermost open element's style sets the property */
static Bool
lo_top_style_has(lo_DocState *state, char *name)
{
	StyleStruct *top = STYLESTACK_GetStyleByIndex(state->top_state->style_stack,
												  0);
	char *value = top ? STYLESTRUCT_GetString(top, name) : NULL;

	if(!value)
		return FALSE;
	XP_FREE(value);
	return TRUE;
}

/* bottom_margin: at </P>, whether the paragraph set its own (its style
 * is already popped) */
static void
lo_process_paragraph_tag(MWContext *context, lo_DocState *state, PA_Tag *tag,
			 StyleStruct *style_struct, Bool bottom_margin)
{
	if (tag->is_end == FALSE)
	{
		intn blank_lines=2;
		char *property;

		if (state->in_paragraph != FALSE)
		{
			lo_CloseParagraph(context, &state, tag, 2);
		}

		if(style_struct 
		   && (property = STYLESTRUCT_GetString(style_struct, 
							TOPMARGIN_STYLE)) != NULL)
		{
			/* there is a top margin for this paragraph,
			 * so don't add two CR's just one 
			 */
			blank_lines = 1;
			XP_FREE(property);
		}
		
		lo_OpenParagraph(context, &state, tag, blank_lines);
	}
	else
	{
		/* with a bottom margin of its own the paragraph just ends its
		 * line; else the default blank line */
		lo_CloseParagraph(context, &state, tag, bottom_margin ? 1 : 2);
	}
}

static void
lo_process_multicolumn_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
  LO_MulticolumnStruct *multicolumn;

  multicolumn = (LO_MulticolumnStruct*)lo_NewElement(context, state, LO_MULTICOLUMN, NULL, 0);
  XP_ASSERT(multicolumn);
  if (!multicolumn) return;

  multicolumn->lo_any.type = LO_MULTICOLUMN;
  /* multicolumn->lo_any.ele_id = NEXT_ELEMENT; */
  multicolumn->is_end = tag->is_end;
  multicolumn->tag = PA_CloneMDLTag(tag);
  multicolumn->multicol = NULL;

  /*
  multicolumn->lo_any.x = state->x;
  multicolumn->lo_any.y = state->y;
  */
  multicolumn->lo_any.x_offset = 0;
  multicolumn->lo_any.y_offset = 0;
  multicolumn->lo_any.width = 0;
  multicolumn->lo_any.height = 0;
  multicolumn->lo_any.line_height = 0;

  /* lo_AppendToLineList(context, state, (LO_Element*)multicolumn, 0); */
  
  lo_ProcessMulticolumnElement(context, &state, multicolumn);
}

/* A heading's break: a hard one, but its blank line is a margin, which a CSS
 * margin touching it merges with. */
static void
lo_heading_break(MWContext *context, lo_DocState *state)
{
	Bool blank_wanted = state->linefeed_state < 2;
	int32 margin = lo_MarginBeforeBlankLine(state, LO_LINEFEED_BREAK_PARAGRAPH);
	LO_Element *last;

	lo_SetLineBreakState(context, state, FALSE, LO_LINEFEED_BREAK_HARD, 2, FALSE);
	last = state->end_last_line;
	if(blank_wanted && state->linefeed_state >= 2
	   && last && last->type == LO_LINEFEED)
	{
		last->lo_linefeed.ele_attrmask |= LO_ELE_HEADING_GAP;
		lo_MergeBlankLine(state, margin);
	}
}

static void
lo_process_header_tag(MWContext *context, lo_DocState *state, PA_Tag *tag, int text_attr_size)
{
	if (state->in_paragraph != FALSE)
	{
		lo_CloseParagraph(context, &state, tag, 2);
	}
	if (tag->is_end == FALSE)
	{
		LO_TextAttr *old_attr;
		LO_TextAttr *attr;
		LO_TextAttr tmp_attr;

		/* lo_SetSoftLineBreakState(context, state, FALSE, 2); */
		lo_heading_break(context, state);
		lo_OpenHeader(context, state, tag);

		old_attr = state->font_stack->text_attr;
		lo_CopyTextAttr(old_attr, &tmp_attr);
		tmp_attr.fontmask |= LO_FONT_BOLD;
		tmp_attr.fontmask &= (~(LO_FONT_FIXED|LO_FONT_ITALIC));
		tmp_attr.size = text_attr_size;
		attr = lo_FetchTextAttr(state, &tmp_attr);

		lo_PushFont(state, tag->type, attr);
	}
	else
	{
		lo_PopFont(state, tag->type);

		lo_CloseHeader(context, state);
		/* lo_SetSoftLineBreakState(context, state, FALSE, 2); */
		lo_heading_break(context, state);
	}
}

#ifdef DOM
static void
lo_process_span_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
  LO_SpanStruct *span;
#ifdef DOM
  PA_Block buff;
  lo_DocLists *doc_lists;

  doc_lists = lo_GetCurrentDocLists(state);
#endif

  span = (LO_SpanStruct*)lo_NewElement(context, state, LO_SPAN, NULL, 0);
  XP_ASSERT(span);
  if (!span) return;

  span->lo_any.type = LO_SPAN;
  span->lo_any.ele_id = NEXT_ELEMENT;
  span->is_end = tag->is_end;

  span->lo_any.x = state->x;
  span->lo_any.y = state->y;
  span->lo_any.x_offset = 0;
  span->lo_any.y_offset = 0;
  span->lo_any.width = 0;
  span->lo_any.height = 0;
  span->lo_any.line_height = 0;

#ifdef DOM
    span->name_rec = NULL;
	if (tag->is_end == FALSE)
	{		
		/* get the span's ID. */
		buff = lo_FetchParamValue(context, tag, PARAM_ID);
		if (buff != NULL)
		{
		  state->in_span = TRUE;
		  state->current_span = buff;
		  if (lo_SetNamedSpan(state, buff))
			{
			  lo_BindNamedSpanToElement(state, buff, NULL);
			  lo_ReflectSpan(context, state, tag,
							 doc_lists->span_list,
							 lo_CurrentLayerId(state));
			  span->name_rec = doc_lists->span_list;
			}

		  PA_UNLOCK(buff);
		}
		lo_AppendToLineList(context, state, (LO_Element*)span, 0);
		state->in_span = TRUE;
	}
	else
	{
		state->in_span = FALSE;
		lo_AppendToLineList(context, state, (LO_Element*)span, 0);
	}
#endif
}
#endif

PRIVATE Bool lo_do_underline = TRUE;

#ifdef XP_MAC
PRIVATE
#endif
int PR_CALLBACK
lo_underline_pref_callback(const char *pref_name, void *closure)
{
    (void)pref_name; (void)closure;
    PREF_GetBoolPref("browser.underline_anchors", &lo_do_underline);

    return PREF_NOERROR;
}

PRIVATE
Bool 
lo_underline_anchors()
{
    static Bool first_time = TRUE;

    if(first_time)
    {
        first_time = FALSE;
        PREF_GetBoolPref("browser.underline_anchors", &lo_do_underline);
        PREF_RegisterCallback("browser.underline_anchors", lo_underline_pref_callback, NULL);
    }

    return (lo_do_underline);
}

/* if the color is currently equal to the default visited
 * or unvisited link color, change the color very slightly
 * to make it different.  That way we can tell the difference
 * between the default colors and the colors set by style sheets
 */
static void
lo_make_link_color_different_than_default(lo_DocState *state, LO_TextAttr *tmp_attr)
{
	if(    (tmp_attr->fg.red   == STATE_UNVISITED_ANCHOR_RED(state)
   			&& tmp_attr->fg.green == STATE_UNVISITED_ANCHOR_GREEN(state)
    		&& tmp_attr->fg.blue  == STATE_UNVISITED_ANCHOR_BLUE(state))
		|| (tmp_attr->fg.red   == STATE_VISITED_ANCHOR_RED(state)
   			&& tmp_attr->fg.green == STATE_VISITED_ANCHOR_GREEN(state)
    		&& tmp_attr->fg.blue  == STATE_VISITED_ANCHOR_BLUE(state)))
	{
		/* change the color slightly */
		if(tmp_attr->fg.red < 255)
			tmp_attr->fg.red++;
		else
			tmp_attr->fg.red--;
	}
}

static void
lo_process_anchor_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	LO_TextAttr tmp_attr;
    lo_DocLists *doc_lists;
    
    doc_lists = lo_GetCurrentDocLists(state);

	/*
	 * Opening a new anchor
	 */
	if (tag->is_end == FALSE)
	{
		LO_TextAttr *old_attr;
		LO_TextAttr *attr;
		char *url;
		char *full_url;
		PA_Block buff;
		Bool is_new;
		PA_Block anchor;

		/*
		 * Get the NAME param for the name list
		 */
		buff = lo_FetchParamValue(context, tag, PARAM_NAME);
		if (buff != NULL)
		{
		    char *name;

		    /*
		     * If we are looking to start at a name,
		     * fetch the NAME and compare.
		     */
		    if (state->display_blocking_element_id == -1)
		    {
			PA_LOCK(name, char *, buff);
			if (XP_STRCMP(name,
			    (char *)(state->top_state->name_target + 1))
				== 0)
			{
			    XP_FREE(state->top_state->name_target);
			    state->top_state->name_target = NULL;
			    state->display_blocking_element_id =
				state->top_state->element_id;
			}
			PA_UNLOCK(buff);
		    }

            /* Add the named anchor to the name_list. */			
			
			/*
			if (state->current_named_anchor != NULL)
				PA_FREE(state->current_named_anchor);
			*/

		    state->current_named_anchor = buff;
			if (lo_SetNamedAnchor(state, buff))
                {
				lo_BindNamedAnchorToElement(state, buff, NULL);
			    lo_ReflectNamedAnchor(context, state, tag,
                                      doc_lists->name_list,
                                      lo_CurrentLayerId(state));
                }
		}

		is_new = TRUE;
		state->current_anchor = NULL;
		/*
		 * Fetch the HREF, and turn it into an
		 * absolute URL.
		 */
		anchor = lo_FetchParamValue(context, tag, PARAM_HREF);
		if (anchor != NULL)
		{
		    char *target;
		    PA_Block targ_buff;

		    PA_LOCK(url, char *, anchor);
		    if (url != NULL)
		    {
			lo_StripTextWhitespace(url, XP_STRLEN(url));
		    }
		    url = NET_MakeAbsoluteURL(state->top_state->base_url, url);
		    if (url == NULL)
		    {
			buff = NULL;
		    }
		    else
		    {
			buff = PA_ALLOC(XP_STRLEN(url)+1);
			if (buff != NULL)
			{
			    PA_LOCK(full_url, char *, buff);
			    XP_STRCPY(full_url, url);
			    PA_UNLOCK(buff);

			    if (GH_CheckGlobalHistory(url) != -1)
			    {
				is_new = FALSE;
			    }
			}
			else
			{
#ifdef DEBUG
				assert (state);
#endif
				state->top_state->out_of_memory = TRUE;
			}
			
			XP_FREE(url);
		    }
		    PA_UNLOCK(anchor);
		    PA_FREE(anchor);
		    anchor = buff;

		    if (anchor != NULL)
		    {
			targ_buff = lo_FetchParamValue(context, tag, PARAM_TARGET);
			if (targ_buff != NULL)
			{
			    PA_LOCK(target, char *, targ_buff);
			    lo_StripTextWhitespace(target,
					XP_STRLEN(target));
			    if ((*target == '\0')||
				    (lo_IsValidTarget(target) == FALSE))
			    {
				PA_UNLOCK(targ_buff);
				PA_FREE(targ_buff);
				targ_buff = NULL;
			    }
			    else
			    {
				PA_UNLOCK(targ_buff);
			    }
			}

			/*
			 * If there was no target use the default one.
			 * (default provided by BASE tag)
			 */
			if ((targ_buff == NULL)&&
			    (state->top_state->base_target != NULL))
			{
				targ_buff = PA_ALLOC(XP_STRLEN(
					state->top_state->base_target) + 1);
				if (targ_buff != NULL)
				{
					char *targ;

					PA_LOCK(targ, char *, targ_buff);
					XP_STRCPY(targ,
						state->top_state->base_target);
					PA_UNLOCK(targ_buff);
				}
				else
				{
					state->top_state->out_of_memory = TRUE;
				}
			}

			state->current_anchor =
				lo_NewAnchor(state, anchor, targ_buff);
			if (state->current_anchor != NULL)
			{
				state->current_anchor->tabindex =
					lo_TabIndexParam(context, tag);
			}
			else
			{
			    PA_FREE(anchor);
			    if (targ_buff != NULL)
			    {
				PA_FREE(targ_buff);
			    }
			}
		    }

            /* If SUPPRESS attribute is present, suppress visual feedback (dashed rectangle)
               when link is selected */
            buff = lo_FetchParamValue(context, tag, PARAM_SUPPRESS);
            if (buff && !XP_STRCASECMP((char*)buff, "true"))
            {
                state->current_anchor->flags |= ANCHOR_SUPPRESS_FEEDBACK;
            }

			/* Look for PRE subtag and store its value in prevalue */
			buff = lo_FetchParamValue(context, tag, PARAM_PRE);
			if (buff)
			{
				char * val;
				PA_LOCK(val, char *, buff);
				if (val)
				{
					state->current_anchor->prevalue = atof(val);
					XP_FREE(val);
				}
				PA_UNLOCK(buff);
			}
		    /*
		     * Add this url's block to the list
		     * of all allocated urls so we can free
		     * it later.
		     */
		    lo_AddToUrlList(context, state, state->current_anchor);
		    if (state->top_state->out_of_memory != FALSE)
		    {
			return;
		    }
		    lo_ReflectLink(context, state, tag, state->current_anchor,
                           lo_CurrentLayerId(state),
                           doc_lists->url_list_len - 1);
		}

		/*
		 * Change the anchor attribute only for
		 * anchors with hrefs.
		 */
		if (state->current_anchor != NULL)
		{
            StyleStruct *style_struct = NULL;
            char *property=NULL;

			if (state->top_state->style_stack)
				style_struct = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);
			else
				style_struct = NULL;

            old_attr = state->font_stack->text_attr;
			lo_CopyTextAttr(old_attr, &tmp_attr);

			tmp_attr.attrmask = (old_attr->attrmask | LO_ATTR_ANCHOR);
            
            if(style_struct)
                property = STYLESTRUCT_GetString(style_struct, TEXTDECORATION_STYLE);
            if(property)
                XP_FREE(property);  /* don't underline here since SS will do it if neccessary */
            else if(lo_underline_anchors())
            {
                tmp_attr.attrmask = (old_attr->attrmask  | LO_ATTR_UNDERLINE);
                /* in the link's own colour, set below */
                tmp_attr.line_set &= ~(1 << LO_LINE_UNDER);
            }

			if (is_new != FALSE)
			{
                if(style_struct)
                    property = STYLESTRUCT_GetString(style_struct, LINK_COLOR);
                if (property)
                {
               		LO_ParseStyleSheetRGB(property, &tmp_attr.fg.red, &tmp_attr.fg.green, &tmp_attr.fg.blue);
                        lo_make_link_color_different_than_default(state, &tmp_attr);
            		XP_FREE(property);
                }
                else
                {
                        tmp_attr.fg.red =   STATE_UNVISITED_ANCHOR_RED(state);
                        tmp_attr.fg.green = STATE_UNVISITED_ANCHOR_GREEN(state);
                        tmp_attr.fg.blue =  STATE_UNVISITED_ANCHOR_BLUE(state);
                }
			}
			else
			{
                if(style_struct)
                    property = STYLESTRUCT_GetString(style_struct, VISITED_COLOR);
                if (property)
                {
                        LO_ParseStyleSheetRGB(property, &tmp_attr.fg.red, &tmp_attr.fg.green, &tmp_attr.fg.blue);
                        lo_make_link_color_different_than_default(state, &tmp_attr);
                        XP_FREE(property);
                }
                else
                {
                        tmp_attr.fg.red =   STATE_VISITED_ANCHOR_RED(state);
                        tmp_attr.fg.green = STATE_VISITED_ANCHOR_GREEN(state);
                        tmp_attr.fg.blue =  STATE_VISITED_ANCHOR_BLUE(state);
                }
            }
			attr = lo_FetchTextAttr(state, &tmp_attr);
			lo_PushFont(state, tag->type, attr);
		}
	}
	/*
	 * Closing an anchor.  Anchors can't be nested, so close
	 * ALL anchors.
	 */
	else
	{
		lo_PopAllAnchors(state);
		state->current_anchor = NULL;
	}
}


static void
lo_process_caption_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	if ((state->current_table != NULL)&&
	    (state->current_table->caption == NULL))
	{
	    lo_TableRec *table;

	    table = state->current_table;
	    if (tag->is_end == FALSE)
	    {
		/*
		 * If there is an unterminated row open,
		 * terminate it now.
		 */
		if ((table->row_ptr != NULL)&&
			(table->row_ptr->row_done == FALSE))
		{
			lo_EndTableRow(context, state, table);
		}
		lo_BeginTableCaption(context, state, table,tag);
	    }
	    else
	    {
		/*
		 * This never happens because the
		 * close caption feeds into the subdoc.
		 */
	    }
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CAPTION))
	{
	    if (tag->is_end == FALSE)
	    {
	    }
	    else
	    {
		lo_EndTableCaption(context, state);
	    }
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CELL))
	{
	    if (tag->is_end == FALSE)
	    {
		lo_TopState *top_state;
		lo_DocState *new_state;
		int32 doc_id;

		/*
		 * This can only happen if the close cell
		 * was omitted, AND the close row
		 * after it was omitted.
		 */
		lo_EndTableCell(context, state, FALSE);

		/*
		 * restore state to the new lowest level.
		 */
		doc_id = XP_DOCID(context);
		top_state = lo_FetchTopState(doc_id);
		new_state = lo_TopSubState(top_state);

		/*
		 * Now act just like a new caption has started.
		 */
		if (new_state->current_table != NULL)
		{
		    lo_TableRec *table;

		    table = new_state->current_table;
		    /*
		     * If there is an unterminated row open,
		     * terminate it now.
		     */
		    if ((table->row_ptr != NULL)&&
			(table->row_ptr->row_done == FALSE))
		    {
			lo_EndTableRow(context,new_state,table);
		    }
		    lo_BeginTableCaption(context, new_state,
					table, tag);
		}
	    }
	}
}

static void
lo_process_table_cell_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	if ((state->current_table != NULL)&&
	    (state->current_table->row_ptr != NULL)&&
	    (state->current_table->row_ptr->row_done == FALSE))
	{
	    lo_TableRec *table;
	    Bool is_a_header;

	    if (tag->type == P_TABLE_HEADER)
	    {
		is_a_header = TRUE;
	    }
	    else
	    {
		is_a_header = FALSE;
	    }

	    table = state->current_table;
	    if (tag->is_end == FALSE)
	    {
		lo_BeginTableCell(context, state, table, tag, is_a_header);
	    }
	    else
	    {
		/*
		 * This never happens because the
		 * close cell feeds into the subdoc.
		 */
	    }
	}
	else if ((state->current_table != NULL)&&
	    ((state->current_table->row_ptr == NULL)||
	    (state->current_table->row_ptr->row_done != FALSE)))
	{
	    lo_TableRec *table;
	    Bool is_a_header;

	    if (tag->is_end == FALSE)
	    {
		table = state->current_table;
		/*
		 * This is a starting data cell, with no open
		 * row.  Open up the row for them.
		 */
		lo_BeginTableRow(context, state, table, tag);

		if (tag->type == P_TABLE_HEADER)
		{
		    is_a_header = TRUE;
		}
		else
		{
		    is_a_header = FALSE;
		}

		lo_BeginTableCell(context, state, table, tag, is_a_header);
	    }
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CELL))
	{
	    if (tag->is_end == FALSE)
	    {
		lo_TopState *top_state;
		lo_DocState *new_state;
		int32 doc_id;

		/*
		 * This can only happen if the close cell
		 * was omitted.
		 */
		lo_EndTableCell(context, state, FALSE);

		/*
		 * restore state to the new lowest level.
		 */
		doc_id = XP_DOCID(context);
		top_state = lo_FetchTopState(doc_id);
		new_state = lo_TopSubState(top_state);

		/*
		 * Now act just like a new cell has started
		 * as above.
		 */
		if ((new_state->current_table != NULL)&&
		    (new_state->current_table->row_ptr != NULL)&&
		    (new_state->current_table->row_ptr->row_done == FALSE))
		{
		    lo_TableRec *table;
		    Bool is_a_header;

		    if (tag->type == P_TABLE_HEADER)
		    {
			is_a_header = TRUE;
		    }
		    else
		    {
			is_a_header = FALSE;
		    }

		    table = new_state->current_table;
		    lo_BeginTableCell(context, new_state, table, tag,
				is_a_header);
		}
	    }
	    else
	    {
		lo_EndTableCell(context, state, FALSE);
	    }
	}
}


/*
 * True while the open element is a SELECT, where OPTION and OPTGROUP
 * belong.
 */
static Bool
lo_in_select(lo_DocState *state)
{
	return ((state->top_state->in_form != FALSE)&&
		(state->current_ele != NULL)&&
		(!state->hide_content)&&
		(state->current_ele->type == LO_FORM_ELE)&&
		((state->current_ele->lo_form.element_data->type
			== FORM_TYPE_SELECT_ONE)||
		 (state->current_ele->lo_form.element_data->type
			== FORM_TYPE_SELECT_MULT)));
}


/*
 * Ends the OPTION whose text is being collected, as the next OPTION
 * would.
 */
static void
lo_finish_option_text(MWContext *context, lo_DocState *state)
{
	PA_Block buff = NULL;
	char *tptr;
	char *tptr2;
	int32 len;

	if (state->text_divert != P_OPTION)
		return;
	if (state->line_buf_len != 0)
	{
		PA_LOCK(tptr2, char *, state->line_buf);
		len = lo_CleanTextWhitespace(tptr2, state->line_buf_len);
		buff = PA_ALLOC(len + 1);
		if (buff != NULL)
		{
			PA_LOCK(tptr, char *, buff);
			XP_BCOPY(tptr2, tptr, len);
			tptr[len] = '\0';
			PA_UNLOCK(buff);
		}
		PA_UNLOCK(state->line_buf);
	}
	lo_EndOptionTag(context, state, buff);
	state->line_buf_len = 0;
	state->text_divert = P_SELECT;
}


/*
 * OPTGROUP: its LABEL heads the group's options in the pop-up or list,
 * and its DISABLED disables them. Groups don't nest (HTML 4.01).
 */
static void
lo_process_optgroup_tag(MWContext *context, lo_DocState *state,
	PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	PA_Block buff;

	if (!lo_in_select(state))
		return;
	lo_finish_option_text(context, state);
	if (top_state->optgroup_label != NULL)
	{
		PA_FREE(top_state->optgroup_label);
		top_state->optgroup_label = NULL;
	}
	top_state->in_optgroup = (tag->is_end == FALSE);
	top_state->optgroup_disabled = FALSE;
	if (tag->is_end != FALSE)
		return;
	top_state->optgroup_label =
		lo_FetchParamValue(context, tag, PARAM_LABEL);
	buff = lo_FetchParamValue(context, tag, PARAM_DISABLED);
	if (buff != NULL)
	{
		top_state->optgroup_disabled = TRUE;
		PA_FREE(buff);
	}
}


/*
 * FIELDSET draws as a one-cell, full-width table with a groove
 * border, built the way lo_SetStyleSheetBoxProperties builds a CSS
 * box, so table relayout replays it like any tag that opens a cell.
 * The LEGEND is a bold first line inside the box.
 */
static void
lo_begin_fieldset(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	/* writable: lo_ValueOrPercent edits the string in place */
	char border[] = "2";
	char border_style[] = "groove";
	char width[] = "100%";
	char cellpad[] = "6";
	char cellspace[] = "0";
	char valign[] = "TOP";

	if (state->in_paragraph != FALSE)
	{
		lo_CloseParagraph(context, &state, tag, 2);
	}

	lo_BeginTableAttributes(context, state,
		NULL,			/* align */
		border,
		NULL, NULL, NULL, NULL,	/* per-side borders */
		NULL,			/* border color */
		border_style,
		NULL, NULL,		/* vspace, hspace */
		NULL, NULL,		/* bgcolor, background */
		width,
		NULL,			/* height */
		cellpad,
		NULL, NULL, NULL, NULL,	/* per-side padding */
		cellspace,
		NULL);			/* cols */
	if (state->sub_state != NULL)
	{
		state = state->sub_state;
	}
	if (state->current_table == NULL)
	{
		return;
	}
	state->current_table->is_fieldset = TRUE;

	lo_BeginTableRowAttributes(context, state, state->current_table,
		NULL, NULL, valign, NULL);
	if (state->sub_state != NULL)
	{
		state = state->sub_state;
	}
	if (state->current_table != NULL &&
		state->current_table->row_ptr != NULL)
	{
		lo_BeginTableCellAttributes(context, state,
			state->current_table,
			NULL, NULL, NULL,	/* colspan, rowspan, nowrap */
			NULL, NULL,		/* bgcolor, background */
			LO_TILE_BOTH,
			NULL, NULL,		/* valign, halign */
			NULL, NULL,		/* width, height */
			FALSE,			/* not a header */
			FALSE);			/* no cell borders */
	}
}

/*
 * </FIELDSET> closes the innermost FIELDSET box, and any tables
 * left open inside it; with no box open it is ignored.
 */
static void
lo_end_fieldset(MWContext *context, lo_DocState *state)
{
	lo_TopState *top_state = state->top_state;
	lo_DocState *sptr;
	lo_TableRec *box;
	intn guard;

	box = NULL;
	for (sptr = top_state->doc_state; sptr != NULL; sptr = sptr->sub_state)
	{
		if ((sptr->current_table != NULL)&&
			(sptr->current_table->is_fieldset))
		{
			box = sptr->current_table;
		}
	}
	if (box == NULL)
	{
		return;
	}

	/* Each pass closes the innermost table; stop once the box is gone. */
	for (guard = 0; guard < 100; guard++)
	{
		Bool open;

		state = lo_TopSubState(top_state);
		lo_CloseTable(context, state);

		open = FALSE;
		for (sptr = top_state->doc_state; sptr != NULL;
			sptr = sptr->sub_state)
		{
			if (sptr->current_table == box)
			{
				open = TRUE;
			}
		}
		if (!open)
		{
			break;
		}
	}
}

/* Hard breaks: table relayout drops soft ones as word wraps. */
static void
lo_process_legend_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	if (tag->is_end == FALSE)
	{
		lo_SetLineBreakState(context, state, FALSE,
			LO_LINEFEED_BREAK_HARD, 1, FALSE);
	}
	lo_ProcessFontTag(state, tag, LO_FONT_BOLD, 0);
	if (tag->is_end != FALSE)
	{
		lo_SetLineBreakState(context, state, FALSE,
			LO_LINEFEED_BREAK_HARD, 1, FALSE);
	}
}


/*
 * THEAD, TBODY and TFOOT: a section boundary ends any open row (and
 * an unclosed cell), and rows inside TFOOT are flagged so lo_EndTable
 * can draw them last.
 */
static void
lo_process_table_section_tag(MWContext *context, lo_DocState *state,
	PA_Tag *tag)
{
	lo_TableRec *table;

	if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CELL))
	{
		lo_EndTableCell(context, state, FALSE);
		state = lo_TopSubState(lo_FetchTopState(XP_DOCID(context)));
	}

	table = state->current_table;
	if (table == NULL)
		return;

	if ((table->row_ptr != NULL)&&
		(table->row_ptr->row_done == FALSE))
	{
		lo_EndTableRow(context, state, table);
	}
	table->in_tfoot = (tag->is_end == FALSE && tag->type == P_TFOOT);
	table->section_halign = LO_ALIGN_DEFAULT;
	table->section_valign = LO_ALIGN_DEFAULT;
	if (tag->is_end == FALSE)
	{
		PA_Block buff;
		char *str;

		table->group_pending = TRUE;
		buff = lo_FetchParamValue(context, tag, PARAM_ALIGN);
		if (buff != NULL)
		{
			PA_LOCK(str, char *, buff);
			table->section_halign = lo_EvalCellAlignParam(str);
			PA_UNLOCK(buff);
			PA_FREE(buff);
		}
		buff = lo_FetchParamValue(context, tag, PARAM_VALIGN);
		if (buff != NULL)
		{
			PA_LOCK(str, char *, buff);
			table->section_valign = lo_EvalVAlignParam(str);
			PA_UNLOCK(buff);
			PA_FREE(buff);
		}
	}
}

static void
lo_process_table_row_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	if (state->current_table != NULL)
	{
	    lo_TableRec *table;

	    table = state->current_table;
	    if (tag->is_end == FALSE)
	    {
		/*
		 * If there is an unterminated row open,
		 * terminate it now.
		 */
		if ((table->row_ptr != NULL)&&
			(table->row_ptr->row_done == FALSE))
		{
			lo_EndTableRow(context, state, table);
		}
		lo_BeginTableRow(context, state, table, tag);
	    }
	    else
	    {
		if ((table->row_ptr != NULL)&&
			(table->row_ptr->row_done == FALSE))
		{
			lo_EndTableRow(context, state, table);
		}
	    }
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CELL))
	{
	    if (tag->is_end == FALSE)
	    {
		lo_TopState *top_state;
		lo_DocState *new_state;
		int32 doc_id;

		/*
		 * This can only happen if the close cell
		 * was omitted, AND the close row
		 * after it was omitted.
		 */
		lo_EndTableCell(context, state, FALSE);

		/*
		 * restore state to the new lowest level.
		 */
		doc_id = XP_DOCID(context);
		top_state = lo_FetchTopState(doc_id);
		new_state = lo_TopSubState(top_state);

		/*
		 * Now act just like a new row has started.
		 */
		if (new_state->current_table != NULL)
		{
		    lo_TableRec *table;

		    table = new_state->current_table;
		    /*
		     * If there is an unterminated row open,
		     * terminate it now.
		     */
		    if ((table->row_ptr != NULL)&&
			(table->row_ptr->row_done == FALSE))
		    {
			lo_EndTableRow(context, new_state, table);
		    }
		    lo_BeginTableRow(context, new_state, table, tag);
		}
	    }
	    else
	    {
		/*
		 * This can only happen if the close cell
		 * was omitted.
		 */
		lo_EndTableCell(context, state, FALSE);

		/*
		 * We should really go on to repeat all the code
		 * here to process the end row tag, but since
		 * we know our layout can recover fine without
		 * it, we don't bother.
		 */
	    }
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CAPTION))
	{
	    if (tag->is_end == FALSE)
	    {
		lo_TopState *top_state;
		lo_DocState *new_state;
		int32 doc_id;

		/*
		 * This can only happen if the close caption
		 * was omitted.
		 */
		lo_EndTableCaption(context, state);

		/*
		 * restore state to the new lowest level.
		 */
		doc_id = XP_DOCID(context);
		top_state = lo_FetchTopState(doc_id);
		new_state = lo_TopSubState(top_state);

		/*
		 * Now act just like a new row has started.
		 */
		if (new_state->current_table != NULL)
		{
		    lo_TableRec *table;

		    table = new_state->current_table;
		    /*
		     * If there is an unterminated row open,
		     * terminate it now.
		     */
		    if ((table->row_ptr != NULL)&&
			(table->row_ptr->row_done == FALSE))
		    {
			lo_EndTableRow(context, new_state, table);
		    }
		    lo_BeginTableRow(context, new_state, table, tag);
		}
	    }
	}
}


MODULE_PRIVATE void
lo_CloseTable(MWContext *context, lo_DocState *state)
{
	if (state->current_table != NULL)
	{
		lo_TableRec *table;

		table = state->current_table;
		/*
		 * If there is an unterminated row open,
		 * terminate it now.
		 */
		if ((table->row_ptr != NULL)&&
		    (table->row_ptr->row_done == FALSE))
		{
			lo_EndTableRow(context, state, table);
		}
		lo_EndTable(context, state, state->current_table, FALSE);
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CELL))
	{
		lo_TopState *top_state;
		lo_DocState *new_state;
		int32 doc_id;

		/*
		 * This can only happen if the close cell
		 * was omitted, AND the close row
		 * after it was omitted.
		 */
		lo_EndTableCell(context, state, FALSE);

		/*
		 * restore state to the new lowest level.
		 */
		doc_id = XP_DOCID(context);
		top_state = lo_FetchTopState(doc_id);
		new_state = lo_TopSubState(top_state);

		/*
		 * Now act like a close table with
		 * an omitted close row.
		 */
		if (new_state->current_table != NULL)
		{
			lo_TableRec *table;

			table = new_state->current_table;
			/*
			 * If there is an unterminated row open,
			 * terminate it now.
			 */
			if ((table->row_ptr != NULL)&&
			    (table->row_ptr->row_done == FALSE))
			{
				lo_EndTableRow(context, new_state, table);
			}
			lo_EndTable(context, new_state,
				new_state->current_table, FALSE);
		}
	}
	else if ((state->current_table == NULL)&&
		(state->is_a_subdoc == SUBDOC_CAPTION))
	{
		lo_TopState *top_state;
		lo_DocState *new_state;
		int32 doc_id;

		/*
		 * This can only happen if the close
		 * caption was omitted.
		 */
		lo_EndTableCaption(context, state);

		/*
		 * restore state to the new lowest level.
		 */
		doc_id = XP_DOCID(context);
		top_state = lo_FetchTopState(doc_id);
		new_state = lo_TopSubState(top_state);

		/*
		 * Now act like a close table.
		 */
		if (new_state->current_table != NULL)
		{
			lo_TableRec *table;

			table = new_state->current_table;
			/*
			 * If there is an unterminated row open,
			 * terminate it now.
			 */
			if ((table->row_ptr != NULL)&&
			    (table->row_ptr->row_done == FALSE))
			{
				lo_EndTableRow(context, new_state, table);
			}
			lo_EndTable(context, new_state,
				new_state->current_table, FALSE);
		}
	}
}


static void
lo_process_table_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	if (state->in_paragraph != FALSE)
	{
		lo_CloseParagraph(context, &state, tag, 2);
	}
	if (tag->is_end == FALSE)
	{
		lo_BeginTable(context, state, tag);
	}
	else
	{
		lo_CloseTable(context, state);
	}
}


void
lo_CloseOutTable(MWContext *context, lo_DocState *state)
{
	lo_CloseTable(context, state);
}


#ifdef HTML_CERTIFICATE_SUPPORT

static void
lo_process_certificate_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	Bool tmp_in_head;
	lo_Certificate *lo_cert;

	/*
	 * Do not let closing a paragraph before a cert change the
	 * in_head state.
	 */
	tmp_in_head = state->top_state->in_head;
	if (state->in_paragraph != FALSE)
	{
		lo_CloseParagraph(context, &state, tag, 2);
	}
	state->top_state->in_head = tmp_in_head;

	if (tag->is_end == FALSE)
	{
		/*
		 * Flush the line buffer so we can start
		 * storing the certificate data there.
		 */
		lo_FlushTextBlock(context, state);

		state->line_buf_len = 0;

		lo_cert = XP_NEW(lo_Certificate);
		if (lo_cert == NULL)
		{
			state->top_state->out_of_memory = TRUE;
			return;
		}

		lo_cert->cert = NULL;
		lo_cert->name = lo_FetchParamValue(context, tag, PARAM_NAME);

		lo_cert->next = state->top_state->cert_list;
		state->top_state->cert_list = lo_cert;

		state->text_divert = tag->type;
		return;
	}

	/*
	 * Get this out of the way so we can just return if we hit
	 * errors below.
	 */
	state->text_divert = P_UNKNOWN;

	/*
	 * Only if we captured a certificate
	 */
	if (state->line_buf_len != 0)
	{
		char *tptr;

		state->line_buf_len = 0;

		lo_cert = state->top_state->cert_list;
		if (lo_cert == NULL)
			return;

		PA_LOCK(tptr, char *, state->line_buf);
		lo_cert->cert = XP_STRDUP(tptr);
		PA_UNLOCK(state->line_buf);

		if (lo_cert->cert == NULL)
		{
			state->top_state->cert_list = lo_cert->next;
			PA_FREE(lo_cert->name);
			XP_FREE(lo_cert);
		}
	}
}

#endif /* HTML_CERTIFICATE_SUPPORT */


/* Prepends a tall thin bullet to all lines numbered between start and end, inclusive.
   Used for mailing quotations. */
void
lo_add_leading_bullets(MWContext *context, lo_DocState *state,
                       int32 start,int32 end,int32 mquote_x)
{
    int32 n;
    LO_Element **line_array;
    LO_TextAttr tmp_attr;
    LO_TextAttr *bullet_attr;
    XP_LOCK_BLOCK(line_array, LO_Element **, state->line_array);

    /* Make bullets blue. */
    lo_SetDefaultFontAttr(state, &tmp_attr, context);
    tmp_attr.fg.red = 0;
    tmp_attr.fg.green = 0;
    tmp_attr.fg.blue = 255;
    bullet_attr = lo_FetchTextAttr(state, &tmp_attr);

    for (n = start; n <= end; n++)
    {
        LO_BulletStruct *bullet;
	    
        bullet = (LO_BulletStruct *)lo_NewElement(context, state, LO_BULLET, NULL, 0);
        if (bullet == NULL)
        {
            /* Don't just return, still want to unlock block. */
            n = end;
            break;
        }
       
        bullet->type = LO_BULLET;
	    bullet->ele_id = NEXT_ELEMENT; 

        bullet->x = mquote_x;
        bullet->x_offset = 0; /* LIST_MARGIN_INC / 2; */
        bullet->y = line_array[n]->lo_any.y; 
	    bullet->y_offset = 0;
		bullet->width = 5; /* 2 larger than actual size */
	    bullet->height = line_array[n]->lo_any.line_height;
	    bullet->FE_Data = NULL;
        bullet->line_height = line_array[n]->lo_any.line_height;

        /* No easy way of finding out what the bullet level actually is */
        bullet->level = 0;
        
        bullet->bullet_type = BULLET_MQUOTE;

        bullet->text_attr = bullet_attr;
	    bullet->ele_attrmask = 0;

	    bullet->sel_start = -1;
	    bullet->sel_end = -1;

        bullet->next = line_array[n];
        bullet->prev = line_array[n]->lo_any.prev;
        if (line_array[n]->lo_any.prev) 
        {
            line_array[n]->lo_any.prev->lo_any.next = (LO_Element *)bullet;
        }
        line_array[n]->lo_any.prev = (LO_Element *)bullet;        
        line_array[n] = (LO_Element *)bullet;
        /*
         ** Since these elements are added behind the layout stream, that
         ** means they would only be displayed if the area was refreshed
         ** or not visible as layout streamed through.  In case that would
         ** be bad, we ask them to be displayed as we create them.
         ** --mtoy & ltabb
         */
        if ( state != NULL &&  (!state->display_blocked) )
        {
            lo_DisplayBullet(context, bullet);
        }
    }
        
    XP_UNLOCK_BLOCK(state->line_array);
}

/* finds the first token in a space separated list 
 * If there are more characters after the first token
 * *end_token will be set to the next set of characters
 * otherwise it will be set to NULL
 */

PRIVATE
char *
lo_find_first_style_token(char *string_ptr, char **end_token)
{
	if(!string_ptr)
		return NULL;

	while(isspace((unsigned char)*string_ptr)) 
		string_ptr++;

	for(*end_token = string_ptr; **end_token && !isspace((unsigned char)**end_token); (*end_token)++)
		; /* null body */

	if(!**end_token)
		*end_token = NULL; /* set end_token to NULL if this is the last token */
	else
		*((*end_token)++) = '\0';

	/* if it's an empty string return NULL */
	if(!*string_ptr)
		return(NULL);
	else
		return(string_ptr);
}

/* finds the next token in a space separated list.
 * the previous value of end_token is used to find
 * the beginning of the next token
 */
PRIVATE
char *
lo_find_next_style_token(char **end_token)
{
	if(end_token)
		return lo_find_first_style_token(*end_token, end_token);

	return NULL;
}

MODULE_PRIVATE int
lo_list_bullet_type(char *type_string, TagType tag_type)
{
    int type = BULLET_BASIC;

    if(!type_string)
        return type;

    if (!strcasecomp(type_string, "none"))
	    type = BULLET_NONE;
    else if (!strcasecomp(type_string, "disc"))
	    type = BULLET_BASIC;
    else if (!strcasecomp(type_string, "circle") || !strcasecomp(type_string, "round"))
	    type = BULLET_ROUND;
    else if (!strcasecomp(type_string, "square"))
	    type = BULLET_SQUARE;
    else if (!strcasecomp(type_string, "decimal"))
	    type = BULLET_NUM;
    else if (!strcasecomp(type_string, "lower-roman"))
	    type = BULLET_NUM_S_ROMAN;
    else if (!strcasecomp(type_string, "upper-roman"))
	    type = BULLET_NUM_L_ROMAN;
    else if (!strcasecomp(type_string, "lower-alpha"))
	    type = BULLET_ALPHA_S;
    else if (!strcasecomp(type_string, "upper-alpha"))
	    type = BULLET_ALPHA_L;
    else if (*type_string == 'A')
	    type = BULLET_ALPHA_L;
    else if (*type_string == 'a')
	    type = BULLET_ALPHA_S;
    else if (*type_string == 'I')
	    type = BULLET_NUM_L_ROMAN;
    else if (*type_string == 'i')
	    type = BULLET_NUM_S_ROMAN;
    else if(tag_type == P_NUM_LIST)
	    type = BULLET_NUM;		
    else
	    type = BULLET_BASIC;

    return type;
}

void
lo_SetupStateForList(MWContext *context,
		     lo_DocState *state,
		     LO_ListStruct *list,
		     XP_Bool in_resize_reflow)
{
  int32 old_right_margin;
  
  if (state->list_stack->level == 0 && !list->own_margin)
	{
	  /*
      lo_SetSoftLineBreakState(context, state,
			       FALSE, 2);
	  */
	  lo_SetLineBreakState (context, state, FALSE, LO_LINEFEED_BREAK_SOFT, 2, in_resize_reflow);
    }
  else
    {
	/*
      lo_SetSoftLineBreakState(context, state,
			       FALSE, 1);
	*/
	  lo_SetLineBreakState (context, state, FALSE, LO_LINEFEED_BREAK_SOFT, 1, in_resize_reflow);
    }
  /* THIS BREAKS FLOATING IMAGES IN LISTS
     state->list_stack->old_left_margin =
     state->left_margin;
     state->list_stack->old_right_margin =
     state->right_margin;
  */
  /*
   * For lists, we leave the right
   * margin unchanged.
   */
  old_right_margin =
    state->list_stack->old_right_margin;

  /*
   * handle nested description lists
   * with the right amount of indenting
   */
  if ((list->tag->type == P_DESC_LIST)&&
	  (state->list_stack->type == P_DESC_LIST)&&
	  (state->list_stack->value == 1))
	{
	  state->left_margin += LIST_MARGIN_INC;
	}

  {
	int32 hang = state->list_stack->marker_out;

	lo_PushList(state, list->tag, list->quote_type);
	/* with no default indent, a boxed list's markers need its padding */
	if(hang && list->own_padding)
	  state->list_stack->marker_out = 1;
  }

  /* <MQUOTE> gives less indent than other lists */
  if (list->quote_type == QUOTE_MQUOTE)
    {
      state->left_margin += MQUOTE_MARGIN_INC;
    }
  else if (list->tag->type != P_DESC_LIST && !list->own_padding)
    {
      state->left_margin += LIST_MARGIN_INC;
    }

  state->x = state->left_margin;
  state->list_stack->old_left_margin =
    state->left_margin;
  /*
   * Set right margin to be last list's right,
   * irregardless of current margin stack.
   */
  state->list_stack->old_right_margin =
    old_right_margin;
  state->list_stack->bullet_type = (intn) list->bullet_type;
  state->list_stack->value = list->bullet_start;
  state->list_stack->compact = list->compact;
}

void
lo_UpdateStateAfterList(MWContext *context,
			lo_DocState *state,
			LO_ListStruct *list,
			XP_Bool in_resize_reflow)
{
  lo_ListStack *lptr;
  Bool mquote = FALSE;
  int32 mquote_line_num = 0;
  int32 mquote_x = 0;

  /*
   * Reset fake linefeed state used to
   * fake out headers in lists.
   */
  if (state->at_begin_line == FALSE)
	{
	  state->linefeed_state = 0;
	}
  
  lptr = lo_PopList(state, NULL);
  if (lptr != NULL)
	{
	  if (lptr->quote_type == QUOTE_MQUOTE) {
		mquote = TRUE;
	  }
	  else {
		mquote = FALSE;
	  }
	  mquote_line_num = lptr->mquote_line_num;
	  mquote_x = lptr->mquote_x;
	  XP_DELETE(lptr);
	}
  state->left_margin =
	state->list_stack->old_left_margin;
  state->right_margin =
	state->list_stack->old_right_margin;
  /*
   * Reset the margins properly in case
   * there is a right-aligned image here.
   */
  lo_FindLineMargins(context, state, !in_resize_reflow);
  if (state->list_stack->level == 0 && !list->own_margin)
	{
	  if (state->linefeed_state >= 2)
		{
		  lo_FindLineMargins(context, state, !in_resize_reflow);
		}
	  else
		{
			if (!in_resize_reflow)
			{
				/* we only want to append a paragraph break if we're initially laying out the
				document, not if we're reflowing it. */			
				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 2, FALSE);
			}
		}
	}
  else
	{
	  if (state->linefeed_state >= 1)
		{
		  lo_FindLineMargins(context, state, !in_resize_reflow);
		}
	  else
		{
		  /* lo_SetSoftLineBreakState(context, state, FALSE, 1); */
		  lo_SetLineBreakState (context, state, FALSE, LO_LINEFEED_BREAK_SOFT, 1, in_resize_reflow);
		}
	}

	/* A list with nothing shown in it (display: none) adds no linefeed,
	 * which would leave x at the list's indent. */
	if (state->at_begin_line)
		state->x = state->left_margin;
  
  /* Go back and add bullets to all lines between here and the 
	 beginning of the mailing quotation. */
  if (mquote)
	{
	  lo_add_leading_bullets(context,state,
							 mquote_line_num - 1,
							 state->line_num - state->linefeed_state - 1,
							 mquote_x);
	}
}

PRIVATE void
lo_setup_list(lo_DocState *state, 
		MWContext *context,
		PA_Tag *tag,
		char *bullet_type,
		char *bullet_start,
		char *compact_attr)
{

		int32 type;
		int32 val;
		Bool compact;
		int8 quote_type = QUOTE_NONE;
		char *list_style_prop=NULL;
		LO_ListStruct *list;

		if (tag->type == P_MQUOTE)
		{
			quote_type = QUOTE_MQUOTE;
		}

		if (state->in_paragraph != FALSE)
		{
			lo_CloseParagraph(context, &state, tag, 2);
		}

		list = (LO_ListStruct*)lo_NewElement(context, state, LO_LIST, NULL, 0);
		XP_ASSERT(list);
		if (!list) return;

		/* check for a bullet type from style sheets */
		if(state && state->top_state && state->top_state->style_stack && tag->type != P_DESC_LIST)
		  {
			StyleStruct *style_struct = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);
			
			if(style_struct)
			  {
				list_style_prop = STYLESTRUCT_GetString(style_struct, LIST_STYLE_TYPE_STYLE);
				if(list_style_prop)
				  {
					bullet_type = list_style_prop;
				  }
			  }
		  }

		type = BULLET_BASIC;
		if(bullet_type && tag->type != P_DESC_LIST)
		{
            type = lo_list_bullet_type(bullet_type, tag->type);

            XP_FREEIF(list_style_prop);
		}
		else if (tag->type == P_NUM_LIST)
		{
			type = BULLET_NUM;
		}
		else if (tag->type != P_DESC_LIST)
		{
			intn lev;

			lev = state->list_stack->level;
			if (lev < 1)
			{
				type = BULLET_BASIC;
			}
			else if (lev == 1)
			{
				type = BULLET_ROUND;
			}
			else if (lev > 1)
			{
				type = BULLET_SQUARE;
			}
		}
		
		if (bullet_start != NULL)
		{

			val = XP_ATOI(bullet_start);
			if (val < 1)
			{
				val = 1;
			}
		}
		else
		{
			val = 1;
		}

		if (compact_attr)
		{
			compact = TRUE;
		}
		else
		{
			compact = FALSE;
		}

		list->lo_any.type = LO_LIST;
  		list->lo_any.ele_id = NEXT_ELEMENT;
		list->is_end = FALSE;
		list->bullet_type = type;
		list->bullet_start = val;
		list->quote_type = quote_type;
		list->compact = compact;
		list->own_margin = state->top_state->style_stack
						   && lo_top_style_has(state, TOPMARGIN_STYLE);
		list->own_padding = state->top_state->style_stack
							&& lo_top_style_has(state, LEFTPADDING_STYLE);
		list->tag = PA_CloneMDLTag(tag);

		list->lo_any.x = state->x;
		list->lo_any.y = state->y;
		list->lo_any.x_offset = 0;
		list->lo_any.y_offset = 0;
		list->lo_any.width = 0;
		list->lo_any.height = 0;
		list->lo_any.line_height = 0;
		
		lo_AppendToLineList(context, state, (LO_Element*)list, 0);
		lo_SetupStateForList(context, state, list, FALSE);
}

MODULE_PRIVATE void
lo_TeardownList(MWContext *context, lo_DocState *state, PA_Tag *tag,
				Bool own_margin)
{
		LO_ListStruct *list;

  		if (tag && state->in_paragraph != FALSE)
		{
			lo_CloseParagraph(context, &state, tag, 2);
		}

		list = (LO_ListStruct*)lo_NewElement(context, state, LO_LIST, NULL, 0);
		XP_ASSERT(list);
		if (!list) return;

		list->lo_any.type = LO_LIST;
  		list->lo_any.ele_id = NEXT_ELEMENT;
		list->is_end = TRUE;
		list->own_margin = own_margin;
		list->tag = PA_CloneMDLTag(tag);

		list->lo_any.x = state->x;
		list->lo_any.y = state->y;
		list->lo_any.x_offset = 0;
		list->lo_any.y_offset = 0;
		list->lo_any.width = 0;
		list->lo_any.height = 0;
		list->lo_any.line_height = 0;

		lo_AppendToLineList(context, state, (LO_Element*)list, 0);
		lo_UpdateStateAfterList(context, state, list, FALSE);
}

/* The height of the blank line a tag left by default, which is a margin
 * too (<BR>'s is not); 0 if the last thing isn't one. */
PRIVATE int32
lo_blank_line_margin(lo_DocState *state)
{
	LO_LinefeedStruct *blank = (LO_LinefeedStruct *)state->end_last_line;

	if(state->linefeed_state >= 2 && blank && blank->type == LO_LINEFEED
	   && (blank->break_type != LO_LINEFEED_BREAK_HARD
		   || (blank->ele_attrmask & LO_ELE_HEADING_GAP))
	   && blank->y + blank->y_offset + blank->line_height == state->y)
		return blank->line_height;
	return 0;
}

int32
lo_TrailingMargin(lo_DocState *state)
{
	if(!state->at_begin_line)
		return 0;
	if(state->margin_y >= 0 && state->y == state->margin_y)
		return state->margin_pos + state->margin_neg;
	return lo_blank_line_margin(state);
}

/* Moves down by a block's top or bottom margin. Margins that touch, with
 * no text, padding or border between, become one: the largest, less the
 * most negative. */
PRIVATE void
lo_add_block_margin(lo_DocState *state, int32 margin)
{
	int32 before;

	if(state->margin_y < 0 || state->y != state->margin_y)
	{
		state->margin_pos = lo_blank_line_margin(state);
		state->margin_neg = 0;
	}
	before = state->margin_pos + state->margin_neg;
	if(margin > state->margin_pos)
		state->margin_pos = margin;
	if(margin < state->margin_neg)
		state->margin_neg = margin;
	state->y += state->margin_pos + state->margin_neg - before;
	if(state->y < 0)
		state->y = 0;
	state->margin_y = state->y;
}

/* A block's new margins, for LO_MARK_PUSH_MARGINS. They are measured from
 * its container's, not from floats beside it; a float's own are measured
 * from what it goes next to. */
PRIVATE void
lo_push_style_margins(MWContext *context, lo_DocState *state, int32 *val,
					  Bool relayout)
{
	lo_ListStack *outer = state->list_stack, *lptr;
	int32 cb_left = outer->old_left_margin;
	int32 cb_right = outer->old_right_margin;
	int32 cb_width = cb_right - cb_left;
	int32 line_left = state->left_margin, line_right = state->right_margin;
	int32 line_x = state->x;
	int32 flags = val[LO_MM_FLAGS];
	int32 left, right, width;
	/* a first pass at 5000 wide, or before a cell's width is known,
	 * only measures */
	Bool known = (cb_right < 5000 && state->allow_percent_width);

	if(cb_width <= 0 || cb_right >= 5000)
		cb_width = state->win_width;
	left = val[LO_MM_LEFT] + val[LO_MM_LEFT_PCT] * cb_width / 10000;
	right = val[LO_MM_RIGHT] + val[LO_MM_RIGHT_PCT] * cb_width / 10000;
	width = val[LO_MM_WIDTH];
	if(val[LO_MM_WIDTH_PCT])
		width = known ? width + val[LO_MM_WIDTH_PCT] * cb_width / 10000 : 0;
	if(relayout && (flags & LO_MM_CELL))
		width = 0;
	/* these need the cell's width, even if it turns out to be the same */
	if(!known && !relayout && !(flags & LO_MM_CELL)
	   && (val[LO_MM_WIDTH_PCT] || val[LO_MM_LEFT_PCT]
		   || val[LO_MM_RIGHT_PCT] || (width > 0 && (flags & LO_MM_AUTO_LEFT))))
		state->must_relayout_subdoc = TRUE;

	if(width > 0)
	{
		int32 space = cb_width - left - right - width;

		if(known && space > 0 && (flags & LO_MM_AUTO_LEFT))
			left += (flags & LO_MM_AUTO_RIGHT) ? space / 2 : space;
	}

	lptr = XP_NEW(lo_ListStack);
	if(lptr == NULL)
	{
		state->top_state->out_of_memory = TRUE;
		return;
	}
	/* the same list goes on inside, with its bullets and numbers; the
	 * bottom entry's type marks it as one not to pop */
	*lptr = *outer;
	if(lptr->type == P_UNKNOWN)
		lptr->type = P_DIVISION;
	lptr->quote_type = QUOTE_NONE;
	lptr->next = outer;
	state->list_stack = lptr;

	cb_left += left;
	/* a negative margin may reach out of a cell, not off the page */
	if(cb_left < 0 && state->is_a_subdoc != SUBDOC_CELL)
		cb_left = 0;
	/* the right margin loses when a width is set */
	cb_right = (width > 0) ? cb_left + width : cb_right - right;
	lptr->old_left_margin = cb_left;
	lptr->old_right_margin = cb_right;

	if(flags & LO_MM_FLOAT)
	{
		state->left_margin = (line_left + left > 0) ? line_left + left : 0;
		state->right_margin = line_right - right;
		state->x = state->at_begin_line ? state->left_margin : line_x;
	}
	else
	{
		state->left_margin = cb_left;
		state->right_margin = cb_right;
		if((state->left_margin_stack || state->right_margin_stack)
		   && state->at_begin_line)
			lo_FindLineMargins(context, state, TRUE);
		state->x = state->left_margin;
	}
}

PRIVATE void
lo_pop_style_margins(MWContext *context, lo_DocState *state, Bool line_open)
{
	lo_ListStack *lptr = lo_PopList(state, NULL);

	if(lptr != NULL)
	{
		/* an LI numbered inside counts for the list */
		state->list_stack->value = lptr->value;
		XP_DELETE(lptr);
	}
	if(line_open && !state->at_begin_line)
	{
		lo_RestoreLineMargins(state);
		return;
	}
	state->left_margin = state->list_stack->old_left_margin;
	state->right_margin = state->list_stack->old_right_margin;
	/* the restored margins don't know about floats still beside the
	 * line: put them back */
	if(state->at_begin_line)
		lo_FindLineMargins(context, state, TRUE);
	state->x = state->left_margin;
}

/* Makes the change an LO_DIV stands for, and puts it on the line list:
 * when a page is first laid out, and again in every reflow. */
void
lo_DoStyleMark(MWContext *context, lo_DocState *state, LO_DivStruct *div,
			   Bool relayout)
{
	int32 *val = div->val;
	int32 old_y;
	LO_Element *ele;

	switch(div->mark)
	{
		case LO_MARK_POP_MARGINS:
			if(val[0])
				break;
			/* fall through */
		case LO_MARK_ADD_Y:
		case LO_MARK_CLEAR:
		case LO_MARK_BREAK:
			lo_SetLineBreakState(context, state, FALSE,
								 LO_LINEFEED_BREAK_SOFT, 1, relayout);
			break;
		case LO_MARK_BOX_START:
		case LO_MARK_SHIFT_X:
			/* no room for the box's left side: it wraps with its first
			 * word. Text laid out past the margin wouldn't wrap at all. */
			if(!state->at_begin_line && state->old_break_pos != -1
			   && state->x <= state->right_margin
			   && state->x + val[0] > state->right_margin)
				lo_BreakOldElement(context, state);
			break;
		default:
			break;
	}

	div->lo_any.ele_id = NEXT_ELEMENT;
	div->lo_any.x = state->x;
	div->lo_any.y = state->y;
	div->lo_any.x_offset = 0;
	div->lo_any.y_offset = 0;
	div->lo_any.next = NULL;
	div->lo_any.prev = NULL;
	lo_AppendToLineList(context, state, (LO_Element *)div, 0);

	old_y = state->y;
	switch(div->mark)
	{
		case LO_MARK_SHIFT_X:
			if(val[1] && state->at_begin_line)
				state->x = state->left_margin;
			state->x += val[0];
			break;
		case LO_MARK_FIRST_LINE:
			if(relayout)
				state->top_state->fl_reflow = state;
			break;
		case LO_MARK_BOX_START:
			state->x += val[0];
			state->box_first_pending = TRUE;
			state->box_last = NULL;
			break;
		case LO_MARK_BOX_END:
			if(state->box_last && state->box_last->type == LO_TEXT)
				state->box_last->lo_text.ele_attrmask |= LO_ELE_BOX_LAST;
			state->box_last = NULL;
			state->box_first_pending = FALSE;
			state->x += val[0];
			break;
		case LO_MARK_TOP_MARGIN:
			if(val[1] && !state->end_last_line)
			{
				state->y += val[0] - state->win_top;
				if(state->y < 0)
					state->y = 0;
			}
			else
			{
				LO_Element *e;

				old_y = state->y;
				lo_add_block_margin(state, val[0]);
				/* a list marker already on the line moves with it */
				for(e = state->line_list; e != NULL; e = e->lo_any.next)
					e->lo_any.y += state->y - old_y;
			}
			break;
		case LO_MARK_ADD_Y:
			if(val[1])
				lo_add_block_margin(state, val[0]);
			else
			{
				state->y += val[0];
				state->margin_y = -1;
			}
			break;
		case LO_MARK_PUSH_MARGINS:
			lo_push_style_margins(context, state, val, relayout);
			break;
		case LO_MARK_TRIM_MARGIN:
		{
			int32 margin = lo_TrailingMargin(state);

			if(margin > 0)
			{
				state->y -= margin;
				state->margin_y = -1;
			}
			break;
		}
		case LO_MARK_BOX_MARGIN:
			lo_add_block_margin(state, val[0]);
			/* as after a block with no box, the next one adds no blank
			 * line of its own */
			if(val[1])
				state->linefeed_state = 2;
			break;
		case LO_MARK_POP_MARGINS:
			lo_pop_style_margins(context, state, val[0] != 0);
			break;
		case LO_MARK_LIST:
			state->list_stack->type = (int)val[0];
			state->list_stack->level = (intn)val[1];
			state->list_stack->value = val[2];
			state->list_stack->bullet_type = (int)val[3];
			state->list_stack->compact = (val[4] != 0);
			state->list_stack->marker_out = val[5];
			break;
		case LO_MARK_PUSH_ALIGN:
			lo_PushAlignment(state, (intn)val[0], val[1]);
			if(state->align_stack)
				state->align_stack->marked = TRUE;
			break;
		case LO_MARK_POP_ALIGN:
		{
			lo_AlignStack *aptr = lo_PopAlignment(state);

			if(aptr != NULL)
				XP_DELETE(aptr);
			break;
		}
		case LO_MARK_PUSH_LEADING:
			lo_PushLineHeight(state, val[0], val[1]);
			break;
		case LO_MARK_POP_LEADING:
		{
			lo_LineHeightStack *hptr = lo_PopLineHeight(state);

			if(hptr != NULL)
				XP_DELETE(hptr);
			break;
		}
		case LO_MARK_CLEAR:
			if(val[1] && state->at_begin_line)
			{
				lo_BeginFloatClear(context, state, val[0], TRUE);
				break;
			}
			/* place the last line's floats first */
			lo_FindLineMargins(context, state, TRUE);
			if(val[0] == LO_CLEAR_TO_LEFT)
				lo_ClearToLeftMargin(context, state);
			else if(val[0] == LO_CLEAR_TO_RIGHT)
				lo_ClearToRightMargin(context, state);
			else
				lo_ClearToBothMargins(context, state);
			lo_FindLineMargins(context, state, TRUE);
			state->x = state->left_margin;
			break;
		default:
			break;
	}

	/* a line is found by its first element's y, so what is waiting on
	 * this one moves with it */
	if(state->y != old_y)
	{
		for(ele = state->line_list; ele != NULL; ele = ele->lo_any.next)
		{
			if(ele->lo_any.y == old_y)
				ele->lo_any.y = state->y;
		}
	}
}

PRIVATE LO_DivStruct *
lo_new_style_mark(MWContext *context, lo_DocState *state, int16 mark)
{
	LO_DivStruct *div;

	/* the text so far ends before the change */
	lo_FlushTextBlock(context, state);
	div = (LO_DivStruct *)lo_NewElement(context, state, LO_DIV, NULL, 0);
	if(div == NULL)
		return NULL;
	XP_BZERO(div, sizeof(LO_DivStruct));
	div->lo_any.type = LO_DIV;
	div->mark = mark;
	return div;
}

void
lo_AddStyleMark(MWContext *context, lo_DocState *state, int16 mark,
				int32 val0, int32 val1)
{
	LO_DivStruct *div = lo_new_style_mark(context, state, mark);

	if(div == NULL)
		return;
	div->val[0] = val0;
	div->val[1] = val1;
	lo_DoStyleMark(context, state, div, FALSE);
}

PRIVATE void
lo_AddMarginsMark(MWContext *context, lo_DocState *state, int32 *val)
{
	LO_DivStruct *div = lo_new_style_mark(context, state,
										  LO_MARK_PUSH_MARGINS);

	if(div == NULL)
		return;
	XP_MEMCPY(div->val, val, sizeof(div->val));
	lo_DoStyleMark(context, state, div, FALSE);
}

int PR_CALLBACK  lo_face_attribute_pref_callback(const char *pref_name, void *);
/*************************************
 * Function: lo_face_attribute_pref_callback
 *
 * Description: This function is registered with XP prefs and is called whenever
 *              the value of "browser.use_document_fonts" is changed.
 *
 * Params: pref_name is the pref string that the call is registered with,
 *         "browser.use_document_fonts" and a void pointer that is registered as NULL.
 *
 * Returns: PREF_NOERROR (which is ignored)
 *************************************/
PRIVATE Bool lo_do_face_attribute = TRUE;

int PR_CALLBACK 
lo_face_attribute_pref_callback(const char *pref_name, void *notUsed)
{
	int32	fontPrefValue;
	(void)notUsed;
    PREF_GetIntPref(pref_name, &fontPrefValue);

	/* We use the face attribute if the pref value is 1 (face attribute only)
		or 2 (face attribute and web fonts), but not if the it is 0 (never use
		document fonts). */
	lo_do_face_attribute = fontPrefValue ? TRUE: FALSE;

    return PREF_NOERROR;
}


Bool lo_face_attribute();
/*************************************
 * Function: lo_face_attribute
 * Description: This function determines whether or not we should use the FACE
 *				attribute in FONT tags. It cache the answer in a static and only
 *				calls into the prefs the first time. A callback is registered to
 *				keep the cache value current.
 *
 * Params: none.
 *
 * Returns: true iff the current pref setting calls for the use of the FACE
 *          attribute in FONT tags
 *************************************/
Bool 
lo_face_attribute()
{
    static Bool first_time = TRUE;

    if(first_time)
    {
		int32	fontPrefValue;
        first_time = FALSE;
        PREF_GetIntPref("browser.use_document_fonts", &fontPrefValue);
		/* We use the face attribute if the pref value is 1 (face attribute only)
			or 2 (face attribute and web fonts), but not if the it is 0 (never use
			document fonts). */
		lo_do_face_attribute = fontPrefValue ? TRUE: FALSE;
        PREF_RegisterCallback(	"browser.use_document_fonts",
        						lo_face_attribute_pref_callback,
        						NULL);
    }

    return (lo_do_face_attribute);
}

/* returns true if the tag can or did push a font
 * of a different size onto the font stack
 */
PRIVATE
Bool
lo_tag_pushes_different_size_font(TagType type)
{
	if(type == P_FONT
	   || type == P_HEADER_1
	   || type == P_HEADER_2
	   || type == P_HEADER_3
	   || type == P_HEADER_4
	   || type == P_HEADER_5
	   || type == P_HEADER_6
	  )
		return TRUE;

	return FALSE;
}

static void
lo_adjust_border_thickness_for_style(StyleStruct *style_struct, SS_Number *width)
{
	char *border_style_value;

	if(!width)
		return;

	border_style_value = STYLESTRUCT_GetString(style_struct, 
													 BORDER_STYLE_STYLE);

	if(!border_style_value)
		return;

	if(!strcasecomp(border_style_value, "groove")
	   || !strcasecomp(border_style_value, "ridge"))
	{
		width->value *= 2;	
	}
	else if(!strcasecomp(border_style_value, "double"))
	{
		width->value *= 3;	
	}
	XP_FREE(border_style_value);
}

/* letter-spacing or word-spacing in pixels. "normal" is 0; em and ex
 * use the element's own font, so the font is already pushed. Returns
 * FALSE if the property isn't set. */
static Bool
lo_get_text_spacing(MWContext *context, lo_DocState *state,
					StyleStruct *style_struct, char *name, int16 *px)
{
	char *property = STYLESTRUCT_GetString(style_struct, name);
	SS_Number *num;
	double v;

	if(!property)
		return FALSE;
	if(!strcasecomp(property, "normal"))
	{
		XP_FREE(property);
		*px = 0;
		return TRUE;
	}
	XP_FREE(property);
	num = STYLESTRUCT_GetNumber(style_struct, name);
	if(!num)
		return FALSE;
	LO_AdjustSSUnits(num, name, context, state);
	v = num->value;
	STYLESTRUCT_FreeSSNumber(style_struct, num);
	if(v > 1000.0)
		v = 1000.0;
	else if(v < -1000.0)
		v = -1000.0;
	*px = (int16)(v < 0 ? v - 0.5 : v + 0.5);
	return TRUE;
}

/* Notes that the element pushed a font, and how deep the stack was then,
 * so that LO_PopStyleTagByIndex pops that one (lo_PopStyleFont). */
PRIVATE void
lo_mark_style_font(lo_DocState *state, StyleStruct *style_struct)
{
	char depth[16];

	XP_SPRINTF(depth, "%ld", (long)lo_StyleFontDepth(state));
	STYLESTRUCT_SetString(style_struct, STYLE_NEED_TO_POP_FONT, depth, 0);
}

/* Makes attr the element's font: replaces the one it already pushed,
 * or pushes it. */
static void
lo_use_style_font(lo_DocState *state, StyleStruct *style_struct,
				  LO_TextAttr *attr, XP_Bool pushed)
{
	if(pushed)
	{
		state->font_stack->text_attr = attr;
	}
	else
	{
		lo_PushFont(state, P_UNKNOWN, attr);
		lo_mark_style_font(state, style_struct);
	}
}

/* Inherited like the other font properties, so it rides on the text
 * attributes. Returns TRUE if the element now has its own font. */
static XP_Bool
lo_set_text_spacing(MWContext *context, lo_DocState *state,
					StyleStruct *style_struct, XP_Bool pushed)
{
	LO_TextAttr *cur, *attr;
	LO_TextAttr tmp_attr;
	int16 letter, word;
	Bool set;

	if(!state->font_stack || !state->font_stack->text_attr)
		return pushed;
	cur = state->font_stack->text_attr;
	letter = cur->letter_spacing;
	word = cur->word_spacing;
	set = lo_get_text_spacing(context, state, style_struct,
							  LETTERSPACING_STYLE, &letter);
	set = lo_get_text_spacing(context, state, style_struct,
							  WORDSPACING_STYLE, &word) || set;
	if(!set || (letter == cur->letter_spacing && word == cur->word_spacing))
		return pushed;
	lo_CopyTextAttr(cur, &tmp_attr);
	tmp_attr.letter_spacing = letter;
	tmp_attr.word_spacing = word;
	attr = lo_FetchTextAttr(state, &tmp_attr);
	if(!attr)
		return pushed;
	lo_use_style_font(state, style_struct, attr, pushed);
	return TRUE;
}

MODULE_PRIVATE Bool lo_IsEmptyTag(TagType type);

/* TRUE if the element is display:inline-block */
static Bool
lo_is_inline_block(StyleStruct *style_struct)
{
	char *display = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	Bool rv = display && !strcasecomp(display, "inline-block");

	XP_FREEIF(display);
	return rv;
}

PRIVATE Bool lo_can_be_inline_block(PA_Tag *tag);
PRIVATE Bool lo_is_floated_block(StyleStruct *style_struct, PA_Tag *tag);

/* An element CSS lays out inline, so vertical-align applies to it.
 * HTML's SUB and SUP keep their own handling. */
static Bool
lo_is_inline_box(StyleStruct *style_struct, PA_Tag *tag)
{
	char *display = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	Bool rv;

	if(display)
	{
		rv = !strcasecomp(display, "inline");
		XP_FREE(display);
		return rv;
	}
	switch(tag->type)
	{
		case P_SPAN: case P_ANCHOR: case P_BOLD: case P_ITALIC:
		case P_EMPHASIZED: case P_STRONG: case P_CODE: case P_SAMPLE:
		case P_KEYBOARD: case P_VARIABLE: case P_CITATION: case P_FIXED:
		case P_FONT: case P_BLINK: case P_BIG: case P_SMALL:
		case P_STRIKE: case P_STRIKEOUT: case P_UNDERLINE:
		case P_ABBR: case P_ACRONYM: case P_DFN: case P_Q:
		case P_LABEL: case P_INS: case P_DEL: case P_BDO:
			return TRUE;
		default:
			return FALSE;
	}
}

/* The font metrics of a text attribute. */
static void
lo_attr_metrics(MWContext *context, LO_TextAttr *attr, LO_TextInfo *info)
{
	LO_TextStruct tmp_text;
	PA_Block buff;
	char *str;

	XP_MEMSET(info, 0, sizeof(*info));
	buff = PA_ALLOC(1);
	if(buff == NULL)
		return;
	XP_MEMSET(&tmp_text, 0, sizeof(tmp_text));
	PA_LOCK(str, char *, buff);
	str[0] = 'x';
	PA_UNLOCK(buff);
	tmp_text.text = buff;
	tmp_text.text_len = 1;
	tmp_text.text_attr = attr;
	FE_GetTextInfo(context, &tmp_text, info);
	PA_FREE(buff);
}

/* CSS vertical-align on inline text, carried on the text attributes
 * (LO_VALIGN_*) and applied as each line is finished (layout.c
 * lo_apply_vertical_align). parent is the font around the element.
 * Not inherited: a block inside resets it. */
static void
lo_set_vertical_align(MWContext *context, lo_DocState *state,
					  StyleStruct *style_struct, PA_Tag *tag,
					  LO_TextAttr *parent, XP_Bool pushed)
{
	LO_TextAttr *cur, *attr;
	LO_TextAttr tmp_attr;
	LO_TextInfo pinfo, info;
	char *value;
	int16 mode = LO_VALIGN_BASELINE, px = 0;

	if(!state->font_stack || !(cur = state->font_stack->text_attr))
		return;
	value = STYLESTRUCT_GetString(style_struct, VERTICAL_ALIGN_STYLE);
	if(!value || !parent || !lo_is_inline_box(style_struct, tag))
	{
		XP_FREEIF(value);
		if(cur->valign == LO_VALIGN_BASELINE
		   || lo_is_inline_box(style_struct, tag))
			return;
		/* a block or other box inside a raised span starts level */
		mode = LO_VALIGN_BASELINE;
	}
	else
	{
		double v = 0;

		lo_attr_metrics(context, parent, &pinfo);
		lo_attr_metrics(context, cur, &info);
		if(!strcasecomp(value, "sub"))
		{
			mode = LO_VALIGN_SHIFT;
			v = -(pinfo.ascent + pinfo.descent) / 5.0;
		}
		else if(!strcasecomp(value, "super"))
		{
			mode = LO_VALIGN_SHIFT;
			v = (pinfo.ascent + pinfo.descent) / 3.0;
		}
		else if(!strcasecomp(value, "text-top"))
		{
			mode = LO_VALIGN_TEXTTOP;
			v = pinfo.ascent;
		}
		else if(!strcasecomp(value, "text-bottom"))
		{
			mode = LO_VALIGN_TEXTBOTTOM;
			v = pinfo.descent;
		}
		else if(!strcasecomp(value, "middle"))
		{
			/* half the parent's x-height, taken as half its ascent */
			mode = LO_VALIGN_MIDDLE;
			v = pinfo.ascent / 4.0;
		}
		else if(!strcasecomp(value, "top"))
			mode = LO_VALIGN_TOP;
		else if(!strcasecomp(value, "bottom"))
			mode = LO_VALIGN_BOTTOM;
		else if(strcasecomp(value, "baseline"))
		{
			SS_Number *num = STYLESTRUCT_GetNumber(style_struct,
												   VERTICAL_ALIGN_STYLE);
			int32 own_h = info.ascent + info.descent;

			if(num && num->units)
			{
				mode = LO_VALIGN_SHIFT;
				/* em, ex and % are of the element's own font and
				 * line height */
				if(!strncasecomp(num->units, "em", 2))
					v = num->value * own_h;
				else if(!strncasecomp(num->units, "ex", 2))
					v = num->value * own_h / 2;
				else if(!XP_STRCMP(num->units, "%"))
					v = num->value / 100.0 * (state->line_height_stack
						? state->line_height_stack->height : own_h);
				else
				{
					LO_AdjustSSUnits(num, VERTICAL_ALIGN_STYLE, context, state);
					v = num->value;
				}
			}
			STYLESTRUCT_FreeSSNumber(style_struct, num);
		}
		XP_FREE(value);
		if(v > 1000.0)
			v = 1000.0;
		else if(v < -1000.0)
			v = -1000.0;
		px = (int16)(v < 0 ? v - 0.5 : v + 0.5);
	}
	if(mode == cur->valign && px == cur->valign_px)
		return;
	lo_CopyTextAttr(cur, &tmp_attr);
	tmp_attr.valign = mode;
	tmp_attr.valign_px = px;
	attr = lo_FetchTextAttr(state, &tmp_attr);
	if(attr)
		lo_use_style_font(state, style_struct, attr, pushed);
}

PRIVATE
void
lo_SetStyleSheetFontProperties(MWContext *context, 
								lo_DocState *state, 
								StyleStruct *style_struct, 
								PA_Tag *tag,
                                XP_Bool use_background_color)
{
	char *property;
	SS_Number *ss_num;
	LO_TextAttr *attr;
	LO_TextAttr tmp_attr;
	XP_Bool push_font = FALSE;
	LO_TextAttr *parent_attr;

	if(!style_struct || !state)
		return;

	parent_attr = state->font_stack ? state->font_stack->text_attr : NULL;
	if(state->font_stack)
    {
        lo_CopyTextAttr(state->font_stack->text_attr, &tmp_attr);
    }
    else
    {
        XP_MEMSET(&tmp_attr,0,sizeof(tmp_attr));
    }

	property = STYLESTRUCT_GetString(style_struct, COLOR_STYLE);
	if (property)
	{
		LO_ParseStyleSheetRGB(property, &tmp_attr.fg.red, &tmp_attr.fg.green, &tmp_attr.fg.blue);
		XP_FREE(property);
		push_font = TRUE;
	}

    /* don't inherit text background colors from the body and table tags */
    if(use_background_color
       && tag->type != P_UNKNOWN  /* table relayout dummy tag */
       && tag->type != P_BODY
       && tag->type != P_TABLE
       && tag->type != P_TABLE_DATA
       && tag->type != P_TABLE_HEADER
       && tag->type != P_TABLE_ROW
       && tag->type != P_THEAD
       && tag->type != P_TBODY
       && tag->type != P_TFOOT
       && tag->type != P_COLGROUP
       && tag->type != P_COL)
    {
        property = STYLESTRUCT_GetString(style_struct, BG_COLOR_STYLE);
        if (property)
        {
	        LO_ParseStyleSheetRGB(property, &tmp_attr.bg.red, &tmp_attr.bg.green, &tmp_attr.bg.blue);
            if(strcasecomp(property, "transparent"))
                tmp_attr.no_background = FALSE;  /* force layout to show the background color */
        else
                tmp_attr.no_background = TRUE;  /* no background */
            XP_FREE(property);
	        push_font = TRUE;
        }
    }

	if (lo_face_attribute())
	{
		property = STYLESTRUCT_GetString(style_struct, FONTFACE_STYLE);
		if (property)
		{
			tmp_attr.font_face = lo_FetchFontFace(context, state, property);
			XP_FREE(property);
			push_font = TRUE;
		}
	}
	
	property = STYLESTRUCT_GetString(style_struct, FONTSIZE_STYLE);
	if(property)
	{
		/* scaling factor of 1.4 with medium at 10pts
 		 */
		if(!strcasecomp(property, "xx-small"))		
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "6pt");
		}
		else if(!strcasecomp(property, "x-small"))		
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "8pt");
		}
		else if(!strcasecomp(property, "small"))		
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "10pt");
		}
		else if(!strcasecomp(property, "medium"))		
		{
			/* the size text has when nothing sets one */
			ss_num = NULL;
			tmp_attr.point_size = 0;
			tmp_attr.size = DEFAULT_BASE_FONT_SIZE;
			push_font = TRUE;
		}
		else if(!strcasecomp(property, "large"))		
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "18pt");
		}
		else if(!strcasecomp(property, "x-large"))		
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "27pt");
		}
		else if(!strcasecomp(property, "xx-large"))		
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "40pt");
		}
		else if(!strcasecomp(property, "larger"))		
		{
			/* scale up by 1.5 */
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "1.5em");
		}
		else if(!strcasecomp(property, "smaller"))		
		{
			/* scale down by 1.5 */
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, "0.66667em");
		}
		else
		{
			/* interpret the property as a number 
			 * invalid properties will resolve to 0 and be ignored
			 */
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, property);
		}

		if(ss_num && ss_num->value > 0)
		{
			LO_TextAttr *top_font=NULL;

			/* if the current tag pushed a font of different
			 * size on the stack, temporarily pop it off
			 * so that we can calculate EM units from the parent's
			 * tag size rather than this tags size
			 */
			if(lo_tag_pushes_different_size_font(tag->type))
			    top_font = lo_PopFont(state, tag->type);

			LO_AdjustSSUnits(ss_num, FONTSIZE_STYLE, context, state);
			tmp_attr.point_size = ss_num->value;
			push_font = TRUE;

			/* push the old font back on the stack */
			if(top_font)
				lo_PushFont(state, tag->type, top_font);  
		}

		if(ss_num)
			STYLESTRUCT_FreeSSNumber(style_struct, ss_num);

		XP_FREE(property);
	}

	property = STYLESTRUCT_GetString(style_struct, FONTWEIGHT_STYLE);
	if(property)
	{
		/* The weight now. The bold bit is what draws, and HTML's B, TH
		 * and headings set only that, so it decides; font_weight just
		 * refines it.
		 */
		int32 weight;

		if(tmp_attr.fontmask & LO_FONT_BOLD)
			weight = tmp_attr.font_weight >= 600 ? tmp_attr.font_weight : 700;
		else
			weight = (tmp_attr.font_weight && tmp_attr.font_weight < 600)
				? tmp_attr.font_weight : 400;

		push_font = TRUE;

		/* bolder and lighter per CSS Fonts 4 */
		if(!strcasecomp(property, "normal"))
			weight = 400;
		else if(!strcasecomp(property, "bold"))
			weight = 700;
		else if(!strcasecomp(property, "bolder"))
			weight = weight < 350 ? 400 : weight < 550 ? 700 : 900;
		else if(!strcasecomp(property, "lighter"))
			weight = weight < 100 ? weight : weight < 550 ? 100
				: weight < 750 ? 400 : 700;
		else
		{
			ss_num = STYLESTRUCT_StringToSSNumber(style_struct, property);

			if(ss_num && ss_num->value >= 1 && ss_num->value <= 1000)
				weight = (int32)ss_num->value;
			STYLESTRUCT_FreeSSNumber(style_struct, ss_num);
		}

		/* QuickDraw has plain and bold only: 600 and up is bold */
		tmp_attr.font_weight = (uint16)weight;
		if(weight >= 600)
			tmp_attr.fontmask |= LO_FONT_BOLD;
		else
			tmp_attr.fontmask &= ~LO_FONT_BOLD;

		XP_FREE(property);
	}

	property = STYLESTRUCT_GetString(style_struct, FONTSTYLE_STYLE);
	if(property)
	{
		tmp_attr.fontmask &= (~LO_FONT_ITALIC);

		if(!strcasecomp(property, NORMAL_STYLE))
		{
			/* do nothing */
		}
		else if(!strcasecomp(property, ITALIC_STYLE))
		{
			tmp_attr.fontmask |= LO_FONT_ITALIC;
		}
		else if(!strcasecomp(property, OBLIQUE_STYLE))
		{
			/* QuickDraw's italic is a slanted roman: an oblique */
			tmp_attr.fontmask |= LO_FONT_ITALIC;
		}
		XP_FREE(property);
		push_font = TRUE;
	}

	property = STYLESTRUCT_GetString(style_struct, FONTVARIANT_STYLE);
	if(property)
	{
		if(!strcasecomp(property, "small-caps"))
			tmp_attr.fontmask |= LO_FONT_SMALLCAPS;
		else
			tmp_attr.fontmask &= ~LO_FONT_SMALLCAPS;
		XP_FREE(property);
		push_font = TRUE;
	}

	property = STYLESTRUCT_GetString(style_struct, TEXTDECORATION_STYLE);
	if(property)
	{
		char *token, *end_token;
		LO_TextAttr *outer = NULL;
		const int32 lines = LO_ATTR_BLINK | LO_ATTR_STRIKEOUT
							| LO_ATTR_UNDERLINE | LO_ATTR_OVERLINE;

		/* CSS1 5.4.3: a parent's lines run on through its children,
		 * whatever they say; what goes is the tag's own (<U>, <A>...),
		 * already on the font stack */
		if(state->font_stack && state->font_stack->next
		   && state->font_stack->tag_type == tag->type)
			outer = state->font_stack->next->text_attr;
		if(outer)
		{
			tmp_attr.attrmask = (tmp_attr.attrmask & ~lines)
								| (outer->attrmask & lines);
			tmp_attr.line_set = outer->line_set;
			XP_MEMCPY(tmp_attr.line_color, outer->line_color,
					  sizeof(tmp_attr.line_color));
		}

		/* parse out separate tokens */
		token = lo_find_first_style_token(property, &end_token);
		while(token)
		{
			if(!strcasecomp(token, "none"))
			{
				/* do nothing */
			}
			else if(!strcasecomp(token, BLINK_STYLE))
			{
				tmp_attr.attrmask |= LO_ATTR_BLINK;
			}
			else if(!strcasecomp(token, STRIKEOUT_STYLE))
			{
				lo_add_line(&tmp_attr, LO_ATTR_STRIKEOUT);
			}
			else if(!strcasecomp(token, UNDERLINE_STYLE))
			{
				lo_add_line(&tmp_attr, LO_ATTR_UNDERLINE);
			}
			else if(!strcasecomp(token, OVERLINE_STYLE))
			{
				lo_add_line(&tmp_attr, LO_ATTR_OVERLINE);
			}
			else   
			{
				/* all others no decoration */
			}

			token = lo_find_next_style_token(&end_token);
		}
		push_font = TRUE;
		XP_FREE(property);
	}

	if(push_font)
	{
		attr = lo_FetchTextAttr(state, &tmp_attr);
        /* don't use the tag type since the A tag is treated special 
         * and we don't want that special treatment
         */
		lo_PushFont(state, P_UNKNOWN, attr);  
		lo_mark_style_font(state, style_struct);
	}

	push_font = lo_set_text_spacing(context, state, style_struct, push_font);
	lo_set_vertical_align(context, state, style_struct, tag, parent_attr,
						  push_font);
}

static SS_Number *
lo_get_border_width(MWContext *context, lo_DocState *state, StyleStruct *style_struct, char *which_one)
{
	char *property = STYLESTRUCT_GetString(style_struct, which_one);
	SS_Number *width;

	if(!property)
		return NULL;

	if(!strcasecomp(property, "thin"))
	{
		width = STYLESTRUCT_StringToSSNumber(style_struct, "1px");
		lo_adjust_border_thickness_for_style(style_struct, width);
	}
	else if(!strcasecomp(property, "medium"))
	{
		width = STYLESTRUCT_StringToSSNumber(style_struct, "3px");
		lo_adjust_border_thickness_for_style(style_struct, width);
	}
	else if(!strcasecomp(property, "thick"))
	{
		width = STYLESTRUCT_StringToSSNumber(style_struct, "5px");
		lo_adjust_border_thickness_for_style(style_struct, width);
	}
	else
	{
		width = STYLESTRUCT_StringToSSNumber(style_struct, property);
	}

	LO_AdjustSSUnits(width, which_one, context, state);
	XP_FREE(property);

	return(width);
}

/* TRUE if the element has a background-color other than transparent */
PRIVATE Bool
lo_style_has_bg_color(StyleStruct *style_struct)
{
	char *property = STYLESTRUCT_GetString(style_struct, BG_COLOR_STYLE);
	uint8 red, green, blue;
	Bool rv = FALSE;

	if(property)
	{
		rv = LO_ParseStyleSheetRGB(property, &red, &green, &blue);
		XP_FREE(property);
	}
	return rv;
}

PRIVATE Bool
lo_is_list_tag(PA_Tag *tag)
{
	switch(tag->type)
	{
		case P_NUM_LIST:
		case P_UNUM_LIST:
		case P_MENU:
		case P_DIRECTORY:
		case P_DESC_LIST:
			return TRUE;
		default:
			return FALSE;
	}
}

/* TRUE if the element lays out as a block box: display:block, or with
 * no display set, one of HTML's block elements.
 */
PRIVATE Bool
lo_is_block_box(StyleStruct *style_struct, PA_Tag *tag)
{
	char *display = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	Bool rv;

	if(display)
	{
		rv = !strcasecomp(display, BLOCK_STYLE)
			 || !strcasecomp(display, LIST_ITEM_STYLE);
		XP_FREE(display);
		return rv;
	}

	switch(tag->type)
	{
		case P_DIVISION:
		case P_PARAGRAPH:
		case P_HEADER_1:
		case P_HEADER_2:
		case P_HEADER_3:
		case P_HEADER_4:
		case P_HEADER_5:
		case P_HEADER_6:
		case P_ADDRESS:
		case P_BLOCKQUOTE:
		case P_PREFORMAT:
		case P_CENTER:
		case P_LIST_ITEM:
		case P_DESC_TITLE:
		case P_DESC_TEXT:
			return TRUE;
		default:
			return lo_is_list_tag(tag);
	}
}

/* TRUE if the property's value is "auto" */
PRIVATE Bool
lo_style_is_auto(StyleStruct *style_struct, char *name)
{
	char *value = STYLESTRUCT_GetString(style_struct, name);
	Bool rv = value && !strcasecomp(value, "auto");

	XP_FREEIF(value);
	return rv;
}

/* A percentage times 100, before LO_AdjustSSUnits makes it pixels; 0 if
 * it isn't one */
PRIVATE int32
lo_percent_of(SS_Number *n)
{
	return (n && n->units && !XP_STRCMP(n->units, "%"))
		   ? (int32)(n->value * 100) : 0;
}

/* a border width in pixels, 0 if unset */
PRIVATE int32
lo_border_px(SS_Number *side, SS_Number *all)
{
	SS_Number *n = side ? side : all;

	return (n && n->value > 0) ? (int32)n->value : 0;
}

/* A CSS border-style name as a BORDER_* code; solid if unset, as for
 * blocks. */
PRIVATE uint8
lo_border_style_code(char *value)
{
	if(!value || !strcasecomp(value, "solid"))
		return BORDER_SOLID;
	if(!strcasecomp(value, "none") || !strcasecomp(value, "hidden"))
		return BORDER_NONE;
	if(!strcasecomp(value, "dotted"))
		return BORDER_DOTTED;
	if(!strcasecomp(value, "dashed"))
		return BORDER_DASHED;
	if(!strcasecomp(value, "double"))
		return BORDER_DOUBLE;
	if(!strcasecomp(value, "groove"))
		return BORDER_GROOVE;
	if(!strcasecomp(value, "ridge"))
		return BORDER_RIDGE;
	if(!strcasecomp(value, "inset"))
		return BORDER_INSET;
	if(!strcasecomp(value, "outset"))
		return BORDER_OUTSET;
	return BORDER_SOLID;
}

/* each side's border-style and border-color names: top, right, bottom,
 * left */
static char *const lo_bstyle_keys[4] = { "borderTopStyle", "borderRightStyle",
										 "borderBottomStyle", "borderLeftStyle" };
static char *const lo_bcolor_keys[4] = { "borderTopColor", "borderRightColor",
										 "borderBottomColor", "borderLeftColor" };

/* TRUE if a side has a border style: its own, else the all-sides one
 * (also set by script), and not none or hidden */
PRIVATE Bool
lo_side_has_border(StyleStruct *style_struct, int side)
{
	char *value = STYLESTRUCT_GetString(style_struct, lo_bstyle_keys[side]);
	Bool rv;

	if(!value)
		value = STYLESTRUCT_GetString(style_struct, BORDER_STYLE_STYLE);
	rv = value && strcasecomp(value, "none") && strcasecomp(value, "hidden");
	XP_FREEIF(value);
	return rv;
}

/* As CSS says, a side with no border style has no border whatever its
 * width, and a styled side with no width is medium. width[] is top,
 * right, bottom, left; all is the all-sides width. */
PRIVATE void
lo_resolve_side_widths(MWContext *context, lo_DocState *state,
					   StyleStruct *style_struct, SS_Number **width[4],
					   SS_Number *all)
{
	int side;

	for(side = 0; side < 4; side++)
	{
		if(!lo_side_has_border(style_struct, side))
		{
			if(*width[side])
				(*width[side])->value = 0;
			else
				*width[side] = STYLESTRUCT_StringToSSNumber(style_struct, "0px");
		}
		else if(!*width[side] && !all)
		{
			*width[side] = STYLESTRUCT_StringToSSNumber(style_struct, "3px");
			LO_AdjustSSUnits(*width[side], BORDERWIDTH_STYLE, context, state);
		}
	}
}

/* Give a box table each side's own border style and colour; a side
 * without one keeps the table's. */
PRIVATE void
lo_set_side_borders(StyleStruct *style_struct, LO_TableStruct *table_ele)
{
	int side;

	for(side = 0; side < 4; side++)
	{
		char *value = STYLESTRUCT_GetString(style_struct, lo_bstyle_keys[side]);
		uint8 red, green, blue;

		if(value)
			table_ele->border_side_style[side] = lo_border_style_code(value);
		XP_FREEIF(value);

		value = STYLESTRUCT_GetString(style_struct, lo_bcolor_keys[side]);
		if(value && LO_ParseStyleSheetRGB(value, &red, &green, &blue))
		{
			table_ele->border_side_color[side].red = red;
			table_ele->border_side_color[side].green = green;
			table_ele->border_side_color[side].blue = blue;
		}
		XP_FREEIF(value);
	}
}

PRIVATE int32
lo_clamp_px(SS_Number *n, int32 max)
{
	if(!n || n->value <= 0)
		return 0;
	return n->value > max ? max : (int32)n->value;
}

/* The element's own text attributes: replaces the font it pushed, or
 * pushes one. */
PRIVATE void
lo_set_box_font(lo_DocState *state, StyleStruct *style_struct,
				LO_TextAttr *attr)
{
	char *pushed = STYLESTRUCT_GetString(style_struct, STYLE_NEED_TO_POP_FONT);

	lo_use_style_font(state, style_struct, attr, pushed != NULL);
	XP_FREEIF(pushed);
}

/* A box inside an inline box doesn't draw its border again. */
PRIVATE void
lo_clear_inline_box(lo_DocState *state, StyleStruct *style_struct)
{
	LO_TextAttr tmp_attr, *attr;

	if(!state->font_stack || !state->font_stack->text_attr
	   || !LO_ATTR_HAS_BOX(state->font_stack->text_attr))
		return;
	lo_CopyTextAttr(state->font_stack->text_attr, &tmp_attr);
	XP_MEMSET(tmp_attr.box_border, 0, sizeof(tmp_attr.box_border));
	XP_MEMSET(tmp_attr.box_pad, 0, sizeof(tmp_attr.box_pad));
	attr = lo_FetchTextAttr(state, &tmp_attr);
	if(attr)
		lo_set_box_font(state, style_struct, attr);
}

/* An inline box's border style and colour for each side (top, right,
 * bottom, left): the side's own, else the all-sides one, else solid
 * in the text colour. */
PRIVATE void
lo_inline_box_sides(StyleStruct *style_struct, LO_TextAttr *cur,
					char *style_value, char *color_value,
					uint8 style[4], LO_Color color[4])
{
	int side;

	for(side = 0; side < 4; side++)
	{
		char *value = STYLESTRUCT_GetString(style_struct,
											lo_bstyle_keys[side]);

		style[side] = lo_border_style_code(value ? value : style_value);
		XP_FREEIF(value);

		color[side] = cur->fg;
		value = STYLESTRUCT_GetString(style_struct, lo_bcolor_keys[side]);
		if(!value && color_value)
			value = XP_STRDUP(color_value);
		if(value)
			LO_ParseStyleSheetRGB(value, &color[side].red,
								  &color[side].green, &color[side].blue);
		XP_FREEIF(value);
	}
}

/* Starts an inline element's box: its left margin, border and padding
 * go before its text; the text attributes carry the border and padding
 * for the front end to draw round each piece of text. The right side is
 * added by lo_EndInlineBox when the element ends. */
PRIVATE void
lo_begin_inline_box(MWContext *context, lo_DocState *state,
					StyleStruct *style_struct,
					SS_Number *left_margin, SS_Number *right_margin,
					SS_Number *left_padding, SS_Number *right_padding,
					SS_Number *bw_all, SS_Number *bw_top,
					SS_Number *bw_right, SS_Number *bw_bottom,
					SS_Number *bw_left, char *style_value, char *color_value)
{
	LO_TextAttr tmp_attr, *attr;
	SS_Number *pad;
	uint8 border[4], style[4];
	LO_Color color[4];
	int16 padding[4];
	int32 ml = 0, mr = 0, lead, trail;
	char *end;
	int i;

	/* a side without a style has no width by now
	 * (lo_resolve_side_widths) */
	border[0] = (uint8)lo_clamp_px(bw_top ? bw_top : bw_all, 255);
	border[1] = (uint8)lo_clamp_px(bw_right ? bw_right : bw_all, 255);
	border[2] = (uint8)lo_clamp_px(bw_bottom ? bw_bottom : bw_all, 255);
	border[3] = (uint8)lo_clamp_px(bw_left ? bw_left : bw_all, 255);

	pad = STYLESTRUCT_GetNumber(style_struct, TOPPADDING_STYLE);
	LO_AdjustSSUnits(pad, TOPPADDING_STYLE, context, state);
	padding[0] = (int16)lo_clamp_px(pad, 1000);
	STYLESTRUCT_FreeSSNumber(style_struct, pad);
	padding[1] = (int16)lo_clamp_px(right_padding, 1000);
	pad = STYLESTRUCT_GetNumber(style_struct, BOTTOMPADDING_STYLE);
	LO_AdjustSSUnits(pad, BOTTOMPADDING_STYLE, context, state);
	padding[2] = (int16)lo_clamp_px(pad, 1000);
	STYLESTRUCT_FreeSSNumber(style_struct, pad);
	padding[3] = (int16)lo_clamp_px(left_padding, 1000);

	if(left_margin)
		ml = (int32)left_margin->value;
	if(right_margin)
		mr = (int32)right_margin->value;

	lead = ml + border[3] + padding[3];
	trail = mr + border[1] + padding[1];

	if(state->font_stack && state->font_stack->text_attr)
	{
		LO_TextAttr *cur = state->font_stack->text_attr;
		Bool has_box = FALSE;

		for(i = 0; i < 4; i++)
			if(border[i] || padding[i])
				has_box = TRUE;

		/* the element's own box, or none: an inline child inside a
		 * bordered one keeps the parent's */
		if(has_box)
		{
			lo_CopyTextAttr(cur, &tmp_attr);
			XP_MEMCPY(tmp_attr.box_border, border, sizeof(border));
			XP_MEMCPY(tmp_attr.box_pad, padding, sizeof(padding));
			lo_inline_box_sides(style_struct, cur, style_value,
								color_value, style, color);
			XP_MEMCPY(tmp_attr.box_style, style, sizeof(style));
			for(i = 0; i < 4; i++)
				tmp_attr.box_color[i] = color[i];
			attr = lo_FetchTextAttr(state, &tmp_attr);
			if(attr)
				lo_set_box_font(state, style_struct, attr);
		}
		if(!has_box && !lead && !trail)
			return;
		/* the text so far ends before the box */
		lo_AddStyleMark(context, state,
						has_box ? LO_MARK_BOX_START : LO_MARK_SHIFT_X,
						lead, 0);
		end = PR_smprintf("%ld,%d", trail, has_box ? 1 : 0);
		if(end)
		{
			STYLESTRUCT_SetString(style_struct, STYLE_END_INLINE_BOX, end, 0);
			XP_FREE(end);
		}
	}
}

/* Ends an inline box that lo_begin_inline_box started; how is the
 * STYLE_END_INLINE_BOX value: the right margin, border and padding, and
 * whether a box was drawn. */
void
lo_EndInlineBox(MWContext *context, lo_DocState *state, char *how)
{
	long trail = 0;
	int has_box = 0;

	if(!how || sscanf(how, "%ld,%d", &trail, &has_box) != 2)
		return;
	lo_AddStyleMark(context, state,
					has_box ? LO_MARK_BOX_END : LO_MARK_SHIFT_X,
					(int32)trail, 0);
}

/* A table cell's CSS border: drawn with the cell, inside its edge, so its
 * content keeps clear of it. room is the space each side needs. */
PRIVATE void
lo_set_cell_border(lo_DocState *state, StyleStruct *style_struct,
				   SS_Number *width[4], SS_Number *all,
				   char *style_value, char *color_value, int32 room[4])
{
	lo_DocState *outer = state->top_state->doc_state;
	LO_SubDocStruct *cell;
	int side;

	while(outer && outer->sub_state != state)
		outer = outer->sub_state;
	if(!outer || !outer->current_table || !outer->current_table->current_subdoc
	   || !state->font_stack || !state->font_stack->text_attr)
		return;
	cell = outer->current_table->current_subdoc;
	lo_inline_box_sides(style_struct, state->font_stack->text_attr,
						style_value, color_value,
						cell->backdrop.css_border_style,
						cell->backdrop.css_border_color);
	for(side = 0; side < 4; side++)
	{
		int32 px = lo_clamp_px(width[side] ? width[side] : all, 255);

		cell->backdrop.css_border[side] = (uint8)px;
		/* it replaces the table's own, which has some room already */
		px -= cell->border_width;
		room[side] = px > 0 ? px : 0;
	}
}

/* Hands an image its own box (lo_ApplyImageBox reads it back): its
 * margins, padding, border and background, and whether CSS floats it. */
PRIVATE void
lo_set_image_box(MWContext *context, lo_DocState *state,
				 StyleStruct *style_struct, SS_Number *width[4],
				 SS_Number *all, char *style_value, char *color_value,
				 Bool floated, Bool block)
{
	static char *const margin_keys[4] = { TOPMARGIN_STYLE,
		RIGHTMARGIN_STYLE, BOTTOMMARGIN_STYLE, LEFTMARGIN_STYLE };
	static char *const padding_keys[4] = { TOPPADDING_STYLE,
		RIGHTPADDING_STYLE, BOTTOMPADDING_STYLE, LEFTPADDING_STYLE };
	int32 val[LO_IMAGE_BOX_VALUES];
	uint8 style[4], red = 0, green = 0, blue = 0;
	LO_Color color[4];
	SS_Number *num;
	char *value, how[LO_IMAGE_BOX_VALUES * 12 + 5 * 6 + 1];
	int side, len = 0;

	if(!state->font_stack || !state->font_stack->text_attr)
		return;
	XP_BZERO(val, sizeof(val));
	lo_inline_box_sides(style_struct, state->font_stack->text_attr,
						style_value, color_value, style, color);
	for(side = 0; side < 4; side++)
	{
		num = STYLESTRUCT_GetNumber(style_struct, margin_keys[side]);
		LO_AdjustSSUnits(num, margin_keys[side], context, state);
		if(num)
			val[side] = num->value > 1000 ? 1000
				: num->value < -1000 ? -1000 : (int32)num->value;
		STYLESTRUCT_FreeSSNumber(style_struct, num);

		/* a block's go above and below its line */
		if(block && (side == 0 || side == 2))
			val[side] = 0;
		val[side] += LO_IMAGE_BOX_BIAS;

		num = STYLESTRUCT_GetNumber(style_struct, padding_keys[side]);
		LO_AdjustSSUnits(num, padding_keys[side], context, state);
		val[4 + side] = lo_clamp_px(num, 1000);
		STYLESTRUCT_FreeSSNumber(style_struct, num);

		val[8 + side] = lo_clamp_px(width[side] ? width[side] : all, 255);
		val[12 + side] = style[side];
		value = STYLESTRUCT_GetString(style_struct, lo_bstyle_keys[side]);
		if(value)
			val[18] = 1;
		XP_FREEIF(value);
	}
	if(style_value || (all && all->value <= 0))
		val[18] = 1;
	val[16] = floated ? 1 : 0;

	value = STYLESTRUCT_GetString(style_struct, BG_COLOR_STYLE);
	if(value && LO_ParseStyleSheetRGB(value, &red, &green, &blue))
		val[17] = 1;
	XP_FREEIF(value);

	for(side = 0; side < LO_IMAGE_BOX_VALUES; side++)
		len += sprintf(how + len, "%ld,", (long)val[side]);
	for(side = 0; side < 4; side++)
		len += sprintf(how + len, "%02x%02x%02x", color[side].red,
					   color[side].green, color[side].blue);
	sprintf(how + len, "%02x%02x%02x", red, green, blue);
	STYLESTRUCT_SetString(style_struct, STYLE_IMAGE_BOX, how, 0);
}

/* TRUE for IMG and for INPUT TYPE=IMAGE */
PRIVATE Bool
lo_is_image_tag(MWContext *context, PA_Tag *tag)
{
	PA_Block buff;
	Bool rv;

	if(tag->type != P_INPUT)
		return tag->type == P_IMAGE || tag->type == P_NEW_IMAGE;
	buff = lo_FetchParamValue(context, tag, PARAM_TYPE);
	if(buff == NULL)
		return FALSE;
	rv = !strcasecomp((char *)buff, "image");
	PA_FREE(buff);
	return rv;
}

/* The edges of BODY's box, for a background of its own */
PRIVATE void
lo_note_body_margins(MWContext *context, lo_DocState *state,
					 StyleStruct *style_struct, SS_Number *left,
					 SS_Number *right)
{
	int32 *margin = state->top_state->body_margin;
	SS_Number *n;

	n = STYLESTRUCT_GetNumber(style_struct, TOPMARGIN_STYLE);
	LO_AdjustSSUnits(n, TOPMARGIN_STYLE, context, state);
	if(n)
		margin[0] = (int32)n->value;
	STYLESTRUCT_FreeSSNumber(style_struct, n);
	n = STYLESTRUCT_GetNumber(style_struct, BOTTOMMARGIN_STYLE);
	LO_AdjustSSUnits(n, BOTTOMMARGIN_STYLE, context, state);
	if(n)
		margin[2] = (int32)n->value;
	STYLESTRUCT_FreeSSNumber(style_struct, n);
	if(right)
		margin[1] = (int32)right->value;
	if(left)
		margin[3] = (int32)left->value;
}

PRIVATE
void
lo_SetStyleSheetBoxProperties(MWContext *context,
                                lo_DocState *state,
                                StyleStruct *style_struct,
                                PA_Tag *tag)
{
    SS_Number *left_margin, *right_margin; 
    SS_Number *left_padding, *right_padding; 
	SS_Number *text_indent;
	SS_Number *text_width;
	char *align_value, *bgimage_value, *border_style_value, *border_color_value;
	SS_Number *borderwidth_value;
	SS_Number *bordertopwidth_value;
	SS_Number *borderbottomwidth_value;
	SS_Number *borderrightwidth_value;
	SS_Number *borderleftwidth_value;
	char *display_prop, *align_property, *page_break_property;
	Bool use_table_for_box=FALSE;
	Bool inline_box;
	Bool ib_box;
	Bool is_image = lo_is_image_tag(context, tag);
	Bool inline_image;
	char *ib_halign = NULL;
	int32 mm[LO_MARK_VALUES];	/* the margins, for LO_MARK_PUSH_MARGINS */
	int32 left_pct, right_pct, width_pct;
	int32 cell_border[4] = { 0, 0, 0, 0 };
	int32 css_height_px = 0, css_factor = 0;
	Bool has_leading = FALSE, pushed_margins = FALSE;
	Bool is_cell = (tag->type == P_TABLE_DATA || tag->type == P_TABLE_HEADER);
	Bool row_part = (tag->type == P_TABLE_ROW || tag->type == P_THEAD
					 || tag->type == P_TBODY || tag->type == P_TFOOT
					 || tag->type == P_COLGROUP || tag->type == P_COL);
	Bool is_table_relayout_begin_dummy_tag=FALSE;

    if(!style_struct)
        return;

    /* if we get in here and the tag->type is UKNOWN then this must
     * be a dummy tag inserted for the sake of table relayout passes
     * Mark it as such
     */
    if(tag->type == P_UNKNOWN)
		is_table_relayout_begin_dummy_tag = TRUE;

	page_break_property = STYLESTRUCT_GetString(style_struct, PAGE_BREAK_BEFORE_STYLE);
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

	align_value = STYLESTRUCT_GetString(style_struct, HORIZONTAL_ALIGN_STYLE);
	if(align_value && !strcasecomp(align_value, "none"))
	{
		XP_FREE(align_value);
		align_value = NULL;
	}

	/* add a linebreak for block elements, but not for floats, which
	 * leave the line open. HTML's own blocks have closed any P by now;
	 * an inline element made a block stays inside it. */
	display_prop = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	if(!is_table_relayout_begin_dummy_tag
	   && lo_is_floated_block(style_struct, tag))
	{
		;
	}
	else if(display_prop && !strcasecomp(display_prop, BLOCK_STYLE))
	{
		lo_SetLineBreakState(context, state, FALSE,
							 LO_LINEFEED_BREAK_HARD, 1, FALSE);
	}
	else if(display_prop && !strcasecomp(display_prop, LIST_ITEM_STYLE))
	{
		/* a block box; lo_place_list_marker adds its bullet once the
		 * margins are set */
		lo_SetLineBreakState(context, state, FALSE,
							 LO_LINEFEED_BREAK_HARD, 1, FALSE);
	}
	XP_FREEIF(display_prop);

	XP_BZERO(mm, sizeof(mm));
	left_margin = STYLESTRUCT_GetNumber(style_struct, LEFTMARGIN_STYLE);
	left_pct = lo_percent_of(left_margin);
	LO_AdjustSSUnits(left_margin, LEFTMARGIN_STYLE, context, state);
	right_margin = STYLESTRUCT_GetNumber(style_struct, RIGHTMARGIN_STYLE);
	right_pct = lo_percent_of(right_margin);
	LO_AdjustSSUnits(right_margin, RIGHTMARGIN_STYLE, context, state);

	
	if(tag->type == P_BODY)
	{
		/* the body's margins replace the page's built-in ones */
		if(left_margin)
			mm[LO_MM_LEFT] = (int32)left_margin->value - state->win_left;
		if(right_margin)
			mm[LO_MM_RIGHT] = (int32)right_margin->value - state->win_right;
		lo_note_body_margins(context, state, style_struct, left_margin,
							 right_margin);
	}
	else
	{
		if(left_pct)
			mm[LO_MM_LEFT_PCT] = left_pct;
		else if(left_margin)
			mm[LO_MM_LEFT] = (int32)left_margin->value;
		if(right_pct)
			mm[LO_MM_RIGHT_PCT] = right_pct;
		else if(right_margin)
			mm[LO_MM_RIGHT] = (int32)right_margin->value;
	}

	left_padding   = STYLESTRUCT_GetNumber(style_struct, LEFTPADDING_STYLE);
	LO_AdjustSSUnits(left_padding, LEFTPADDING_STYLE, context, state);

	right_padding  = STYLESTRUCT_GetNumber(style_struct, RIGHTPADDING_STYLE);
	LO_AdjustSSUnits(right_padding, RIGHTPADDING_STYLE, context, state);

    text_indent = STYLESTRUCT_GetNumber(style_struct, TEXTINDENT_STYLE);
	/* text-indent is inherited: a block without its own takes the
	 * nearest open element's */
	if(!text_indent && state->top_state->style_stack
	   && !lo_is_list_tag(tag) && lo_is_block_box(style_struct, tag))
	{
		StyleStruct *outer;
		int32 i;

		for(i = 1; !text_indent; i++)
		{
			outer = STYLESTACK_GetStyleByIndex(state->top_state->style_stack,
											   i);
			if(!outer)
				break;
			text_indent = STYLESTRUCT_GetNumber(outer, TEXTINDENT_STYLE);
		}
	}
	LO_AdjustSSUnits(text_indent, TEXTINDENT_STYLE, context, state);

	text_width = STYLESTRUCT_GetNumber(style_struct, WIDTH_STYLE);
	/* "auto" reads as a number, 0 */
	if(text_width && lo_style_is_auto(style_struct, WIDTH_STYLE))
	{
		STYLESTRUCT_FreeSSNumber(style_struct, text_width);
		text_width = NULL;
	}
	width_pct = lo_percent_of(text_width);
	LO_AdjustSSUnits(text_width, WIDTH_STYLE, context, state);

	/* process bottom margin and padding in PopTag
	 *    bottom_margin = STYLESTRUCT_GetNumber(style_struct, BOTTOMMARGIN_STYLE);
	 */	   

    bgimage_value = STYLESTRUCT_GetString(style_struct, BG_IMAGE_STYLE);
    if(bgimage_value && !strcasecomp(bgimage_value, "none"))
    {
       	XP_FREEIF(bgimage_value);
		bgimage_value = NULL;
    }

	if(bgimage_value
       && (tag->type == P_BODY
           || tag->type == P_TABLE_DATA   /* these tags can do their own backgrounds */
           || tag->type == P_TABLE_HEADER
           || tag->type == P_TABLE_ROW))
	{
        XP_FREEIF(bgimage_value);
        bgimage_value = NULL;
	}

	borderwidth_value       = lo_get_border_width(context, state, style_struct, 
													BORDERWIDTH_STYLE);
	bordertopwidth_value    = lo_get_border_width(context, state, style_struct, 
													BORDERTOPWIDTH_STYLE);
	borderbottomwidth_value = lo_get_border_width(context, state, style_struct, 
													BORDERBOTTOMWIDTH_STYLE);
	borderleftwidth_value   = lo_get_border_width(context, state, style_struct, 
													BORDERLEFTWIDTH_STYLE);
	borderrightwidth_value  = lo_get_border_width(context, state, style_struct, 
													BORDERRIGHTWIDTH_STYLE);

	border_style_value = STYLESTRUCT_GetString(style_struct, BORDER_STYLE_STYLE);
	border_color_value = STYLESTRUCT_GetString(style_struct, BORDER_COLOR_STYLE);
	{
		SS_Number **side_width[4];

		side_width[0] = &bordertopwidth_value;
		side_width[1] = &borderrightwidth_value;
		side_width[2] = &borderbottomwidth_value;
		side_width[3] = &borderleftwidth_value;
		lo_resolve_side_widths(context, state, style_struct, side_width,
							   borderwidth_value);
	}

	/* an inline element (not floated) keeps to the line: its border,
	 * padding and side margins are laid out with its text, and its width,
	 * height, text-indent, text-align and top and bottom margins don't
	 * apply */
	inline_box = !is_table_relayout_begin_dummy_tag && !align_value
				 && (lo_is_inline_box(style_struct, tag)
					 || tag->type == P_SUB || tag->type == P_SUPER);
	if(inline_box)
		STYLESTRUCT_SetString(style_struct, STYLE_IS_INLINE, "1", 0);
	else
		lo_clear_inline_box(state, style_struct);

	if(is_cell && !is_table_relayout_begin_dummy_tag)
	{
		SS_Number *side_width[4];
		char bottom[12];

		side_width[0] = bordertopwidth_value;
		side_width[1] = borderrightwidth_value;
		side_width[2] = borderbottomwidth_value;
		side_width[3] = borderleftwidth_value;
		lo_set_cell_border(state, style_struct, side_width,
						   borderwidth_value, border_style_value,
						   border_color_value, cell_border);
		mm[LO_MM_LEFT] += cell_border[3];
		mm[LO_MM_RIGHT] += cell_border[1];
		if(cell_border[2])
		{
			sprintf(bottom, "%ld", (long)cell_border[2]);
			STYLESTRUCT_SetString(style_struct, STYLE_CELL_BOTTOM_BORDER,
								  bottom, 0);
		}
	}

	/* an image lays out and draws its own box, floated or not */
	inline_image = is_image && (align_value
								|| !lo_is_block_box(style_struct, tag));
	if(is_image)
	{
		SS_Number *side_width[4];

		side_width[0] = bordertopwidth_value;
		side_width[1] = borderrightwidth_value;
		side_width[2] = borderbottomwidth_value;
		side_width[3] = borderleftwidth_value;
		lo_set_image_box(context, state, style_struct, side_width,
						 borderwidth_value, border_style_value,
						 border_color_value, align_value != NULL,
						 !inline_image);
		if(inline_image)
			STYLESTRUCT_SetString(style_struct, STYLE_IS_INLINE, "1", 0);
	}

	/* an inline-block (not floated) is a one-cell table that sits on
	 * the line (lo_EndTable): no line breaks, no full width, and its
	 * margins space it on the line instead of moving the line's */
	ib_box = !is_table_relayout_begin_dummy_tag && !align_value
			 && !inline_box
			 && (!lo_IsEmptyTag(tag->type) || tag->type == P_LIST_ITEM
				 || tag->type == P_DESC_TITLE || tag->type == P_DESC_TEXT)
			 && tag->type != P_BODY && lo_is_inline_block(style_struct);

	/* do backgrounds and floats using tables */
	if(!inline_box && !is_image && !(tag->type == P_TABLE
         || tag->type == P_TABLE_DATA
         || tag->type == P_TABLE_HEADER
         || tag->type == P_TABLE_ROW
         || tag->type == P_THEAD
         || tag->type == P_TBODY
         || tag->type == P_TFOOT
         || tag->type == P_COLGROUP
         || tag->type == P_COL)  /* never create a table for these tags */
       && (align_value 
           || ib_box
           || bgimage_value
		   || (borderwidth_value && borderwidth_value->value > 0)
		   || (bordertopwidth_value && bordertopwidth_value->value > 0)
		   || (borderbottomwidth_value && borderbottomwidth_value->value > 0)
		   || (borderrightwidth_value && borderrightwidth_value->value > 0)
	       || (borderleftwidth_value && borderleftwidth_value->value > 0)
	       || (tag->type != P_BODY
	           && lo_is_block_box(style_struct, tag)
	           && lo_style_has_bg_color(style_struct))))
	{
		use_table_for_box = TRUE;

		/* a side with no style has no width by now, so this only
		 * keeps the table's default bevel away */
		if(!border_style_value)
			border_style_value = XP_STRDUP("solid");

		/* the border colour defaults to the element's text colour */
		if(!border_color_value && state->font_stack)
		{
			LO_TextAttr *fattr = state->font_stack->text_attr;

			border_color_value = PR_smprintf("#%02x%02x%02x",
											 fattr->fg.red, fattr->fg.green,
											 fattr->fg.blue);
		}
	}
	else if(!inline_box)
	{
		/* add the paddings to the margin widths since there will not
		 * be a table; a TABLE's go inside its cells (lo_BeginTable)
		 */
		if(left_padding && left_padding->value > 0 && tag->type != P_TABLE)
			mm[LO_MM_LEFT] += (int32)left_padding->value;

		if(right_padding && right_padding->value > 0 && tag->type != P_TABLE)
			mm[LO_MM_RIGHT] += (int32)right_padding->value;
	}

	/* the width the margins go round, and auto ones share the rest of;
	 * an HR applies its own (lo_HorizontalRule) */
	if(text_width && text_width->value >= 0 && !align_value
	   && tag->type != P_HRULE)
	{
		if(width_pct)
			mm[LO_MM_WIDTH_PCT] = width_pct;
		else
			mm[LO_MM_WIDTH] = (int32)text_width->value;
		if(use_table_for_box)
		{
			if(left_padding && left_padding->value > 0)
				mm[LO_MM_WIDTH] += (int32)left_padding->value;
			if(right_padding && right_padding->value > 0)
				mm[LO_MM_WIDTH] += (int32)right_padding->value;
			mm[LO_MM_WIDTH] +=
				lo_border_px(borderleftwidth_value, borderwidth_value)
				+ lo_border_px(borderrightwidth_value, borderwidth_value);
		}
		if(lo_is_block_box(style_struct, tag))
		{
			if(lo_style_is_auto(style_struct, LEFTMARGIN_STYLE))
				mm[LO_MM_FLAGS] |= LO_MM_AUTO_LEFT;
			if(lo_style_is_auto(style_struct, RIGHTMARGIN_STYLE))
				mm[LO_MM_FLAGS] |= LO_MM_AUTO_RIGHT;
		}
	}
	if(align_value)
		mm[LO_MM_FLAGS] |= LO_MM_FLOAT;
	if(is_cell)
		mm[LO_MM_FLAGS] |= LO_MM_CELL;
	/* BODY's own background stops where its box does */
	if(tag->type == P_BODY && mm[LO_MM_WIDTH] > 0)
	{
		int32 width = mm[LO_MM_WIDTH];

		if(!use_table_for_box)
		{
			if(left_padding && left_padding->value > 0)
				width += (int32)left_padding->value;
			if(right_padding && right_padding->value > 0)
				width += (int32)right_padding->value;
		}
		state->top_state->body_width = width;
	}

	/* the space above: only at the start of a line, which a list item's
	 * marker doesn't end. A float's is part of the room it takes up
	 * (lo_EndTable). */
	if((state->at_begin_line
		|| (state->marker_only && state->line_buf_len == 0))
	   && !inline_box && !ib_box && !inline_image
	   && !(align_value && use_table_for_box)
	   && !is_table_relayout_begin_dummy_tag)
	{
		SS_Number *top_margin = STYLESTRUCT_GetNumber(style_struct,
													  TOPMARGIN_STYLE);

		LO_AdjustSSUnits(top_margin, TOPMARGIN_STYLE, context, state);
		if(top_margin)
			lo_AddStyleMark(context, state, LO_MARK_TOP_MARGIN,
							FEUNITS_Y((int32)top_margin->value, context),
							tag->type == P_BODY);
		STYLESTRUCT_FreeSSNumber(style_struct, top_margin);
	}

	if(!is_table_relayout_begin_dummy_tag && !row_part)
	{
		char *clear = STYLESTRUCT_GetString(style_struct, CLEAR_STYLE);

		if(clear)
		{
			int32 side = !strcasecomp(clear, "left") ? LO_CLEAR_TO_LEFT
				: !strcasecomp(clear, "right") ? LO_CLEAR_TO_RIGHT
				: !strcasecomp(clear, "both") ? LO_CLEAR_TO_BOTH
				: LO_CLEAR_NONE;

			if(side != LO_CLEAR_NONE)
			{
				char *flt = STYLESTRUCT_GetString(style_struct,
												  HORIZONTAL_ALIGN_STYLE);

				lo_AddStyleMark(context, state, LO_MARK_CLEAR, side,
								flt && (!strcasecomp(flt, "left")
										|| !strcasecomp(flt, "right")));
				XP_FREEIF(flt);
			}
			XP_FREE(clear);
		}
	}

	if(inline_box)
	{
		lo_begin_inline_box(context, state, style_struct, left_margin,
							right_margin, left_padding, right_padding,
							borderwidth_value, bordertopwidth_value,
							borderrightwidth_value, borderbottomwidth_value,
							borderleftwidth_value, border_style_value,
							border_color_value);
	}
	/* an image or form control is inline: its width sizes it
	 * (layimage.c, layform.c), and new margins would send the line back
	 * to the left edge. A float's table takes its width, so it doesn't
	 * narrow the line here. The dummy tag that starts a table's relayout
	 * already has margins. */
	else if(!ib_box && !row_part
			&& (mm[LO_MM_LEFT] || mm[LO_MM_LEFT_PCT] || mm[LO_MM_RIGHT]
				|| mm[LO_MM_RIGHT_PCT] || mm[LO_MM_WIDTH]
				|| mm[LO_MM_WIDTH_PCT])
			&& !is_table_relayout_begin_dummy_tag
			&& !is_image
			&& tag->type != P_INPUT && tag->type != P_SELECT
			&& tag->type != P_TEXTAREA && tag->type != P_BUTTON)
	{
		STYLESTRUCT_SetString(style_struct, STYLE_NEED_TO_POP_MARGINS, "1", 0);
		pushed_margins = TRUE;
		lo_AddMarginsMark(context, state, mm);
	}

		/* handle text alignment here too, even though it's not really a font */
	align_property = (inline_box || inline_image) ? NULL
					 : STYLESTRUCT_GetString(style_struct, TEXT_ALIGN_STYLE);
	/* a block image is alone on its line: auto margins align it */
	if(is_image && !inline_image)
	{
		XP_FREEIF(align_property);
		align_property = NULL;
		if(lo_style_is_auto(style_struct, LEFTMARGIN_STYLE))
			align_property = XP_STRDUP(
				lo_style_is_auto(style_struct, RIGHTMARGIN_STYLE)
				? "center" : "right");
	}
	/* a box's text-align is its cell's, not the line's */
	if (use_table_for_box && !is_table_relayout_begin_dummy_tag)
	{
		ib_halign = align_property;
		align_property = NULL;
		if (!ib_halign && !ib_box && lo_can_be_inline_block(tag))
		{
			PA_Block buff = lo_FetchParamValue(context, tag, PARAM_ALIGN);

			if (buff != NULL)
			{
				ib_halign = XP_STRDUP((char *)buff);
				PA_FREE(buff);
			}
			else if (tag->type == P_CENTER)
				ib_halign = XP_STRDUP("center");
		}
		if (!ib_halign && state->align_stack)
		{
			switch (state->align_stack->alignment)
			{
				case LO_ALIGN_RIGHT:
					ib_halign = XP_STRDUP("right");
					break;
				case LO_ALIGN_CENTER:
					ib_halign = XP_STRDUP("center");
					break;
				case LO_ALIGN_JUSTIFY:
					ib_halign = XP_STRDUP("justify");
					break;
				default:
					break;
			}
		}
	}
	if (align_property)
	{
	  	intn alignment = lo_EvalDivisionAlignParam(align_property);

		lo_AddStyleMark(context, state, LO_MARK_PUSH_ALIGN, tag->type,
						alignment);
		STYLESTRUCT_SetString(style_struct, 
							  STYLE_NEED_TO_POP_ALIGNMENT,
							  "1",
							  0);
		XP_FREE(align_property);
	}



	/* add vertical formatting
	 * but only if we are at the beginning of a line 
	 */
	if(state->at_begin_line)
	{
		SS_Number *ss_num=NULL;
		char *line_height_char_prop;

		line_height_char_prop = STYLESTRUCT_GetString(style_struct, LINE_HEIGHT_STYLE);

		if(line_height_char_prop)
		{
			if(!strcasecomp(line_height_char_prop, "normal"))
			{
				ss_num = NULL;
				if(state->line_height_stack)
				{
					has_leading = TRUE;
					css_factor = -1;
				}
			}
			else
			{
				ss_num = STYLESTRUCT_StringToSSNumber(style_struct, 
													  line_height_char_prop);
				/* a number is inherited as it is, not as pixels */
				if(ss_num && ss_num->units && !*ss_num->units
				   && ss_num->value > 0)
					css_factor = (int32)(ss_num->value * 1000);
			}
			LO_AdjustSSUnits(ss_num, LINE_HEIGHT_STYLE, context, state);

			XP_FREE(line_height_char_prop);
		}

		/* calculate a y offset to do a correct line height */
		if (ss_num)
		{
			if(ss_num->value < 0)
				ss_num->value = 0;  /* negative lineheight values are always illegal */

			/* adjust line-height for printing */
			ss_num->value = FEUNITS_Y(ss_num->value, context);

			/* applied to every line of the element
			 * (lo_UpdateStateWhileFlushingLine)
			 */
			has_leading = TRUE;
			css_height_px = (int32)ss_num->value;

			STYLESTRUCT_FreeSSNumber(style_struct, ss_num);
		}

		/* a box's goes inside its cell */
		if(has_leading && !use_table_for_box)
		{
			lo_AddStyleMark(context, state, LO_MARK_PUSH_LEADING,
							css_height_px, css_factor);
			STYLESTRUCT_SetString(style_struct,
								  STYLE_NEED_TO_POP_LINE_HEIGHT, "1", 0);
		}

		/* now add top padding if there is any and we arn't using table padding */
		if(!use_table_for_box && !inline_box && !inline_image && !row_part
		   && tag->type != P_TABLE)
		{
			SS_Number *top_padding    = STYLESTRUCT_GetNumber(style_struct, TOPPADDING_STYLE);
			LO_AdjustSSUnits(top_padding, TOPPADDING_STYLE, context, state);
	
			if((top_padding && top_padding->value > 0) || cell_border[0])
				lo_AddStyleMark(context, state, LO_MARK_ADD_Y,
								FEUNITS_Y((int32)lo_clamp_px(top_padding, 10000),
										  context) + cell_border[0],
								0);

			STYLESTRUCT_FreeSSNumber(style_struct, top_padding);
		}
		
	}

	/* the only way an unknown tag can get in here is if
	 * its a special relayout place holder for table styles
	 * we never want to redo the table in that case
	 */
	if(use_table_for_box
		&& !is_table_relayout_begin_dummy_tag)
	{
		/* begin a table */
		lo_DocState *prev_state, *outer_state = state;
		LO_TextAttr tmp_attr, *attr;
		int32 frame_w = 0, frame_h = 0;
		Bool css_fill = FALSE, has_height = FALSE;

		SS_Number *top_padding, *bottom_padding;

		/* begin table attributes */
        char *align_attr= align_value;
        char *border_attr=NULL;
        char *border_top_attr=NULL;
        char *border_bottom_attr=NULL;
        char *border_left_attr=NULL;
        char *border_right_attr=NULL;
        char *border_color_attr=border_color_value;
        char *border_style_attr=border_style_value;
        char *vspace_attr=NULL;
        char *hspace_attr=NULL;
        char *bgcolor_attr=NULL;
        char *width_attr= NULL;
        char *height_attr=NULL;
        char *cellpad_attr="0"; /* default to zero */
        char *toppad_attr=NULL;
        char *bottompad_attr=NULL;
        char *leftpad_attr=NULL;
        char *rightpad_attr=NULL;
        char *cellspace_attr="0";
        char *cols_attr=NULL;

		/* begin table row attributes */
		char * row_valign_attr= NULL;
        char * row_halign_attr= NULL;
        
		/* begin table data attributes */
        char * colspan_attr= NULL;
        char * rowspan_attr= NULL;
        char * nowrap_attr= NULL;
		char * cell_bgcolor_attr= NULL;
        char * cell_bgimage_attr=lo_ParseStyleSheetURL(bgimage_value);
        char * cell_valign_attr= NULL;
        char * cell_halign_attr= ib_halign;
        char * cell_width_attr= NULL;
        char * cell_height_attr= NULL;
        Bool is_a_header = FALSE;

		/* the right_margin setting doesn't really effect tables so we need to use
		 * the table width setting to get the desired effect
         *
         * if right_margin == 5000 then the margin is really unknown and we cant
         * do correct margin calculations
		 */
		/* CSS width and height are the content box's; the table's take in
		 * the padding and borders too. A block with no width fills the
		 * line, less its margins (already taken off the state's); a float
		 * with none shrinks to fit. right_margin 5000 is the min-width
		 * pass, where the width isn't known.
		 */
		{
			SS_Number *css_height;

			if(left_padding && left_padding->value > 0)
				frame_w += (int32)left_padding->value;
			if(right_padding && right_padding->value > 0)
				frame_w += (int32)right_padding->value;
			frame_w += lo_border_px(borderleftwidth_value, borderwidth_value)
			         + lo_border_px(borderrightwidth_value, borderwidth_value);

			/* with no width it fills the space between the margins, as
			 * lo_SetTableDimensions finds it then: a cell's first pass,
			 * before the cell has a width, only measures its contents */
			if(width_pct)
				;
			else if(text_width && text_width->value >= 0)
				width_attr = PR_smprintf("%ld",
					(int32)text_width->value + frame_w);
			else
				css_fill = (!align_value && !ib_box);

			css_height = STYLESTRUCT_GetNumber(style_struct, HEIGHT_STYLE);
			LO_AdjustSSUnits(css_height, HEIGHT_STYLE, context, state);
			if(css_height && css_height->value >= 0)
			{
				SS_Number *pad;

				pad = STYLESTRUCT_GetNumber(style_struct, TOPPADDING_STYLE);
				LO_AdjustSSUnits(pad, TOPPADDING_STYLE, context, state);
				if(pad && pad->value > 0)
					frame_h += (int32)pad->value;
				STYLESTRUCT_FreeSSNumber(style_struct, pad);
				pad = STYLESTRUCT_GetNumber(style_struct, BOTTOMPADDING_STYLE);
				LO_AdjustSSUnits(pad, BOTTOMPADDING_STYLE, context, state);
				if(pad && pad->value > 0)
					frame_h += (int32)pad->value;
				STYLESTRUCT_FreeSSNumber(style_struct, pad);
				frame_h += lo_border_px(bordertopwidth_value, borderwidth_value)
				         + lo_border_px(borderbottomwidth_value, borderwidth_value);
				has_height = TRUE;
				height_attr = PR_smprintf("%ld",
					(int32)css_height->value + frame_h);
			}
			STYLESTRUCT_FreeSSNumber(style_struct, css_height);
		}

		if(left_padding)
			leftpad_attr = PR_smprintf("%ld", (int32)left_padding->value);
		if(right_padding)
			rightpad_attr = PR_smprintf("%ld", (int32)right_padding->value);

		/* top and bottom padding values */
		top_padding    = STYLESTRUCT_GetNumber(style_struct, TOPPADDING_STYLE);
	    LO_AdjustSSUnits(top_padding, TOPPADDING_STYLE, context, state);

		if(top_padding)
		{
			toppad_attr = PR_smprintf("%ld", (int32)top_padding->value);
			STYLESTRUCT_FreeSSNumber(style_struct, top_padding);
		}

		bottom_padding    = STYLESTRUCT_GetNumber(style_struct, BOTTOMPADDING_STYLE);
	    LO_AdjustSSUnits(bottom_padding, BOTTOMPADDING_STYLE, context, state);
		
		if(bottom_padding)
		{
			bottompad_attr = PR_smprintf("%ld", (int32)bottom_padding->value);
			STYLESTRUCT_FreeSSNumber(style_struct, bottom_padding);
		}

		if(borderwidth_value)
			border_attr = PR_smprintf("%ld", (int32)borderwidth_value->value);
		if(bordertopwidth_value)
			border_top_attr = PR_smprintf("%ld", (int32)bordertopwidth_value->value);
		if(borderbottomwidth_value)
			border_bottom_attr = PR_smprintf("%ld", (int32)borderbottomwidth_value->value);
		if(borderleftwidth_value)
			border_left_attr = PR_smprintf("%ld", (int32)borderleftwidth_value->value);
		if(borderrightwidth_value)
			border_right_attr = PR_smprintf("%ld", (int32)borderrightwidth_value->value);
		/* no border at all: none is drawn or given room (it would zero
		 * every side, so not if there is one) */
		if(!lo_border_px(bordertopwidth_value, borderwidth_value)
		   && !lo_border_px(borderrightwidth_value, borderwidth_value)
		   && !lo_border_px(borderbottomwidth_value, borderwidth_value)
		   && !lo_border_px(borderleftwidth_value, borderwidth_value))
		{
			XP_FREEIF(border_attr);
			border_attr = XP_STRDUP("0");
		}

        		
    	bgcolor_attr = STYLESTRUCT_GetString(style_struct, BG_COLOR_STYLE);
        if(bgcolor_attr && !strcasecomp(bgcolor_attr, "transparent"))
        {
       	    XP_FREEIF(bgcolor_attr);
		    bgcolor_attr = NULL;
        }
	
		/* mark that we are in a table */
		STYLESTRUCT_SetString(style_struct, STYLE_NEED_TO_POP_TABLE, "1", 0);
		if(!align_value && !ib_box && tag->type != P_BODY && !has_height
		   && !(bottompad_attr && XP_ATOI(bottompad_attr) > 0)
		   && !lo_border_px(borderbottomwidth_value, borderwidth_value))
			STYLESTRUCT_SetString(style_struct, STYLE_BOX_OPEN_BOTTOM, "1", 0);

		lo_BeginTableAttributes(context,
                        state,
                        align_attr,
                        border_attr,
                        border_top_attr,
                        border_bottom_attr,
                        border_left_attr,
                        border_right_attr,
                        border_color_attr,
                        border_style_attr,
                        vspace_attr,
                        hspace_attr,
                        bgcolor_attr,
                        NULL,   /* Backdrop URL */
                        width_attr,
                        height_attr,
                        cellpad_attr,
                        toppad_attr,
                        bottompad_attr,
						leftpad_attr,
						rightpad_attr,
                        cellspace_attr,
                        cols_attr);

		XP_FREEIF(width_attr);
		XP_FREEIF(height_attr);
		XP_FREEIF(border_attr);
		XP_FREEIF(border_top_attr);
		XP_FREEIF(border_bottom_attr);
		XP_FREEIF(border_left_attr);
		XP_FREEIF(border_right_attr);
		XP_FREEIF(toppad_attr);
		XP_FREEIF(bottompad_attr);
		XP_FREEIF(leftpad_attr);
		XP_FREEIF(rightpad_attr);

		if(state->sub_state)
			state = state->sub_state;

	    if(state->current_table && state->current_table->table_ele)
			lo_set_side_borders(style_struct, state->current_table->table_ele);

		if(state->current_table)
		{
			lo_TableRec *box = state->current_table;

			box->css_box = TRUE;
			box->css_fill = css_fill;
			box->css_width_pct = width_pct;
			box->css_frame = frame_w;
			box->css_margins = pushed_margins;
			if(css_fill)
				box->table_width_fixed = (state->allow_percent_width
										  && state->right_margin < 4000);
			if(css_fill || width_pct)
				lo_SetTableDimensions(state, box, state->allow_percent_width,
									  state->allow_percent_height);
		}

		if((ib_box || align_value) && state->current_table)
		{
			lo_TableRec *ib_table = state->current_table;
			SS_Number *m;

			ib_table->inline_block = ib_box;
			m = STYLESTRUCT_GetNumber(style_struct, TOPMARGIN_STYLE);
			LO_AdjustSSUnits(m, TOPMARGIN_STYLE, context, state);
			ib_table->ib_margin[0] = (m && m->value > 0) ? (int32)m->value : 0;
			STYLESTRUCT_FreeSSNumber(style_struct, m);
			m = STYLESTRUCT_GetNumber(style_struct, BOTTOMMARGIN_STYLE);
			LO_AdjustSSUnits(m, BOTTOMMARGIN_STYLE, context, state);
			ib_table->ib_margin[2] = (m && m->value > 0) ? (int32)m->value : 0;
			STYLESTRUCT_FreeSSNumber(style_struct, m);
			ib_table->ib_margin[1] = (right_margin && right_margin->value > 0)
									 ? (int32)right_margin->value : 0;
			ib_table->ib_margin[3] = (left_margin && left_margin->value > 0)
									 ? (int32)left_margin->value : 0;
		}

	    if(state->current_table)
		{

			/* change the vertical alignment to top so that top and bottom 
			 * margins work correctly.  "Center" seems to be the default
			 */
			row_valign_attr = strdup("TOP");

			/* begin a table row */
			lo_BeginTableRowAttributes(context,
                            			state,
                            			state->current_table,
                            			bgcolor_attr,
                                        NULL, /* Backdrop URL */
                            			row_valign_attr,
                            			row_halign_attr);

			XP_FREEIF(row_valign_attr);

			if(state->sub_state)
				state = state->sub_state;

			if(state->current_table->row_ptr)
			{
				/* now begin the table data */
				lo_BeginTableCellAttributes(context,
                            				state,
                            				state->current_table,
                            				colspan_attr,
                            				rowspan_attr,
                            				nowrap_attr,
                            				cell_bgcolor_attr,
                                            cell_bgimage_attr, /* Backdrop URL */
                                            LO_TILE_BOTH, /* Backdrop tiling mode */
                            				cell_valign_attr,
                            				cell_halign_attr,
                            				cell_width_attr,
                            				cell_height_attr,
                            				is_a_header,
											FALSE);  /* no cell borders */
			}
		}

		prev_state = state;
		if(state->sub_state)
			state = state->sub_state;

        XP_FREEIF(bgcolor_attr);

		/* inherit the font stack from the prev state to allow proper inheritance
		 * rules  -- as far as I know we don't need to inherit any other props now
		 */

		lo_CopyTextAttr(prev_state->font_stack->text_attr, &tmp_attr);
		/* don't inherit text background colors. Set before the fetch:
		 * fetched attrs are shared through a cache */
		tmp_attr.no_background = TRUE;
		attr = lo_FetchTextAttr(state, &tmp_attr);
        
        /* don't use the tag type since the A tag is treated special 
         * and we don't want that special treatment
         */
		lo_PushFont(state, P_UNKNOWN, attr);  

        if(tag->type == P_PARAGRAPH)
            state->in_paragraph = TRUE;

		/* the lines inside have the block's line height, or the one it
		 * inherits */
		if(has_leading)
			lo_AddStyleMark(context, state, LO_MARK_PUSH_LEADING,
							css_height_px, css_factor);
		else if(outer_state->line_height_stack)
			lo_AddStyleMark(context, state, LO_MARK_PUSH_LEADING,
							outer_state->line_height_stack->height,
							outer_state->line_height_stack->factor);

		/* the list goes on inside; an item's marker hangs outside its box,
		 * unless it's floated */
		if(tag->type == P_LIST_ITEM || lo_is_list_tag(tag))
		{
			lo_ListStack *list = outer_state->list_stack;
			LO_DivStruct *div = lo_new_style_mark(context, state,
												  LO_MARK_LIST);

			if(div)
			{
				div->val[0] = list->type;
				div->val[1] = list->level;
				div->val[2] = list->value;
				div->val[3] = list->bullet_type;
				div->val[4] = list->compact;
				if(tag->type == P_LIST_ITEM && !align_value)
					div->val[5] = 1
						+ lo_border_px(borderleftwidth_value,
									   borderwidth_value)
						+ ((left_padding && left_padding->value > 0)
						   ? (int32)left_padding->value : 0);
				/* a list's own markers hang in its padding */
				else if(tag->type != P_LIST_ITEM && left_padding
						&& left_padding->value > 0)
					div->val[5] = 1;
				lo_DoStyleMark(context, state, div, FALSE);
			}
		}

		/* the font copied already has this tag's font properties: they
		 * went on the outer state's font stack first. Applying them again
		 * would compound a relative font-size. */

	}

	/* add text indent to the current X position */
	if(text_indent && !inline_box && !inline_image && !row_part
	   && ((int32)text_indent->value || state->x != state->left_margin))
		lo_AddStyleMark(context, state, LO_MARK_SHIFT_X,
						(int32)text_indent->value, 1);

	XP_FREEIF(align_value);
	XP_FREEIF(ib_halign);
    XP_FREEIF(bgimage_value);
	XP_FREEIF(border_style_value);
	XP_FREEIF(border_color_value);
	
	STYLESTRUCT_FreeSSNumber(style_struct, right_margin);
	STYLESTRUCT_FreeSSNumber(style_struct, left_margin);

	STYLESTRUCT_FreeSSNumber(style_struct, right_padding);
	STYLESTRUCT_FreeSSNumber(style_struct, left_padding);

	STYLESTRUCT_FreeSSNumber(style_struct, text_indent);
	STYLESTRUCT_FreeSSNumber(style_struct, text_width);

	STYLESTRUCT_FreeSSNumber(style_struct, borderwidth_value);
	STYLESTRUCT_FreeSSNumber(style_struct, bordertopwidth_value);
	STYLESTRUCT_FreeSSNumber(style_struct, borderbottomwidth_value);
	STYLESTRUCT_FreeSSNumber(style_struct, borderrightwidth_value);
	STYLESTRUCT_FreeSSNumber(style_struct, borderleftwidth_value);
}

/* white-space: whether lines may break in the element */
PRIVATE void
lo_set_style_wrap(lo_DocState *state, StyleStruct *style_struct, Bool wrap)
{
	if((state->breakable != FALSE) == (wrap != FALSE))
		return;
	STYLESTRUCT_SetString(style_struct, STYLE_NEED_TO_RESET_WRAP,
						  state->breakable ? "1" : "0", 0);
	state->breakable = wrap;
}

PRIVATE
void
lo_SetStyleSheetRandomProperties(MWContext *context, 
								lo_DocState *state, 
								StyleStruct *style_struct, 
								PA_Tag *tag)
{
	char * property;
	(void)tag;

	property = STYLESTRUCT_GetString(style_struct, WHITESPACE_STYLE);
	if (property)
	{
		if(!strcasecomp(property, "PRE"))
		{
			state->preformatted = PRE_TEXT_YES;
			FE_BeginPreSection(context);
			STYLESTRUCT_SetString(style_struct, STYLE_NEED_TO_POP_PRE, "1", 0);
		}
		else if(!strcasecomp(property, "NORMAL"))
		{
			lo_set_style_wrap(state, style_struct, TRUE);
			if(state->preformatted == PRE_TEXT_YES)
			{
				state->preformatted = PRE_TEXT_NO;
				FE_EndPreSection(context);
				STYLESTRUCT_SetString(style_struct, 
									  STYLE_NEED_TO_RESET_PRE, 
									  "1",
									  0);
			}
		}
		else if(!strcasecomp(property, "NOWRAP"))
		{
			if(state->preformatted == PRE_TEXT_YES)
			{
				state->preformatted = PRE_TEXT_NO;
				FE_EndPreSection(context);
				STYLESTRUCT_SetString(style_struct,
									  STYLE_NEED_TO_RESET_PRE, "1", 0);
			}
			lo_set_style_wrap(state, style_struct, FALSE);
		}
		XP_FREE(property);
	}
}


/* FALSE if the style sheet makes the LI on top of the style stack other
 * than a list item, so it has no marker and isn't counted (CSS1 5.6.1). */
PRIVATE Bool
lo_li_has_marker(lo_DocState *state)
{
	StyleStruct *style;
	char *display;
	Bool rv;

	if(!state->top_state->style_stack)
		return TRUE;
	style = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);
	if(!style)
		return TRUE;
	display = STYLESTRUCT_GetString(style, DISPLAY_STYLE);
	rv = !display || !strcasecomp(display, LIST_ITEM_STYLE);
	XP_FREEIF(display);
	return rv;
}

/* Puts the marker of a display:list-item box (other than LI, which
 * places its own) at the start of its first line. */
PRIVATE void
lo_place_list_marker(MWContext *context, lo_DocState *state,
					 StyleStruct *style_struct, PA_Tag *tag)
{
	char *display;
	char *list_type;
	int type;

	if(tag->is_end || tag->type == P_LIST_ITEM || !state->list_stack)
		return;

	display = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	if(!display)
		return;
	if(strcasecomp(display, LIST_ITEM_STYLE))
	{
		XP_FREE(display);
		return;
	}
	XP_FREE(display);

	list_type = STYLESTRUCT_GetString(style_struct, LIST_STYLE_TYPE_STYLE);
	type = list_type ? lo_list_bullet_type(list_type, P_UNUM_LIST)
					 : BULLET_BASIC;
	XP_FREEIF(list_type);

	if(type == BULLET_NONE)
	{
		char *img = STYLESTRUCT_GetString(style_struct, LIST_STYLE_IMAGE_STYLE);
		Bool has_img = (img && strcasecomp(img, NONE_STYLE));

		XP_FREEIF(img);
		if(!has_img)
			return;
	}

	if(type == BULLET_NUM || type == BULLET_ALPHA_L
	   || type == BULLET_ALPHA_S || type == BULLET_NUM_L_ROMAN
	   || type == BULLET_NUM_S_ROMAN)
	{
		lo_PlaceListMarker(context, state, TRUE);
		state->list_stack->value++;
	}
	else
	{
		lo_PlaceListMarker(context, state, FALSE);
	}
}

PRIVATE
void
lo_SetStyleSheetProperties(MWContext *context, 
							StyleStruct *style_struct, 
							PA_Tag *tag)
{
	int32 doc_id;
	lo_TopState *top_state;
	lo_DocState *state;

	if(tag->type == P_TEXT || !style_struct)
		return;
	
	/* get a fresh state since it may get free'd by
	 * previous table code
	 */
	doc_id = XP_DOCID(context);
	top_state = lo_FetchTopState(doc_id);
	state = lo_TopSubState(top_state);

	if(!state)
		return;

	/* ignore uknown tags unless we are in the relayout phase */
	if(tag->type == P_UNKNOWN && state->in_relayout == FALSE)
		return;

	/* if we are hiding content skip applying styles */
	if(state->hide_content)
		return;

	/* optimization!
	 *
 	 * if there we know that there are no styles for this tag
	 * return immediately
	 */
	if(STYLESTRUCT_Count(style_struct) == 0)
		return;

	/* check for display: none 
	 * if set then we are ignoring tags and text for the duration
	 * of this tag span 
	 */
	if(LO_CheckForContentHiding(state))
	{
		state->hide_content = TRUE;
		STYLESTRUCT_SetString(style_struct, 	
							  STYLE_NEED_TO_POP_CONTENT_HIDING, 	
							  "1", 	
							  0);
		/* don't apply any more properties */
		return;
	}
	
	lo_SetStyleSheetFontProperties(context, state, style_struct, tag, TRUE);

    /* if we get in here and the tag->type is UKNOWN then this must
	 * be a dummy tag inserted for the sake of table relayout passes
	 * don't open layers in this case because we would be creating
     * two layers instead of just the one.
	 */
	if(tag->type != P_UNKNOWN)
    	lo_SetStyleSheetLayerProperties(context, state, style_struct, tag);

	lo_SetStyleSheetBoxProperties (context, state, style_struct, tag);

	/* BoxProperties may force a table.  If that is the case then
	 * we need to get the new state
	 */
	doc_id = XP_DOCID(context);
	top_state = lo_FetchTopState(doc_id);
	state = lo_TopSubState(top_state);

	if(!state)
		return;

	lo_SetStyleSheetRandomProperties(context, state, style_struct, tag);

	lo_place_list_marker(context, state, style_struct, tag);
}

/* return TRUE if the tag type is an empty tag. (not a container tag)
 */
MODULE_PRIVATE /* used in layblock.c */
Bool
lo_IsEmptyTag(TagType type)
{
    if(type == P_OPTION
       || type == P_INPUT
       || type == P_INDEX
       || type == P_HRULE
       || type == P_HYPE
       || type == P_META
       || type == P_COLORMAP
       || type == P_LINEBREAK
       || type == P_SPACER
       || type == P_WORDBREAK
       || type == P_PARAM
       || type == P_IMAGE
       || type == P_NEW_IMAGE
       || type == P_EMBED
       || type == P_KEYGEN
       || type == P_JAVA_APPLET
       || type == P_LIST_ITEM
       || type == P_BASEFONT
       || type == P_AREA
       || type == P_DESC_TITLE
       || type == P_NSDT
       || type == P_DESC_TEXT
       || type == P_COL
       || type == P_LINK
       || type == P_BASE)
    {
        return TRUE;
    }

    return FALSE;

}

static Bool
lo_is_desc_item(TagType type)
{
	return (type == P_DESC_TITLE || type == P_DESC_TEXT || type == P_NSDT);
}

/* An empty tag for the style stack: popped straight after it's laid
 * out, its style set before. LI, DT and DD are containers there (until
 * LO_ImplicitPop closes them), but an LI still takes its style before
 * it's laid out, for the marker.
 */
static Bool
lo_style_empty(TagType type)
{
	if(type == P_LIST_ITEM || lo_is_desc_item(type))
		return FALSE;
	return lo_IsEmptyTag(type);
}


static void lo_ProcessFontTag( lo_DocState *state, PA_Tag *tag, int32 fontSpecifier, int32 attrSpecifier )
{
	LO_TextAttr tmp_attr;

	if (tag->is_end == FALSE)
	{
		LO_TextAttr *old_attr;
		LO_TextAttr *attr;

		old_attr = state->font_stack->text_attr;
		lo_CopyTextAttr(old_attr, &tmp_attr);
		tmp_attr.fontmask |= fontSpecifier;
		if (attrSpecifier == LO_ATTR_STRIKEOUT
			|| attrSpecifier == LO_ATTR_UNDERLINE)
			lo_add_line(&tmp_attr, attrSpecifier);
		else
			tmp_attr.attrmask |= attrSpecifier;
		attr = lo_FetchTextAttr(state, &tmp_attr);

		lo_PushFont(state, tag->type, attr);
	}
	else
	{
		lo_PopFont(state, tag->type);
	}
}

static int32
lo_font_stack_depth(lo_DocState *state, int32 tag_type)
{
	lo_FontStack *fptr;
	int32 depth = 0;

	for (fptr = state->font_stack; fptr != NULL; fptr = fptr->next)
	{
		if (fptr->tag_type == tag_type)
			depth++;
	}
	return depth;
}

/*
 * Lay out text that comes from markup rather than the document
 * (the quote marks of <Q>), the way lo_process_text_tag would.
 */
static void
lo_format_generated_text(MWContext *context, lo_DocState *state, char *text)
{
	if (state->hide_content ||
	    (state->text_divert != P_UNKNOWN && state->text_divert != P_TEXT))
	{
		return;
	}
	if (state->cur_ele_type != LO_TEXT)
	{
		lo_FreshText(state);
		state->cur_ele_type = LO_TEXT;
	}
	if (state->preformatted != PRE_TEXT_NO)
		lo_PreformatedText(context, state, text);
	else
		lo_FormatText(context, state, text);
}

/*
 * <Q> draws curly quotes around its content, double outside and
 * single when nested, converted to the window charset.
 */
static void
lo_process_q_tag(MWContext *context, lo_DocState *state, PA_Tag *tag,
	int16 win_csid)
{
	int32 depth = lo_font_stack_depth(state, P_Q);
	INTL_Unicode quote;
	unsigned char buf[8];

	if (tag->is_end != FALSE)
	{
		if (depth == 0)
			return;
		depth--;
	}
	if (depth % 2 == 0)
		quote = (tag->is_end == FALSE) ? 0x201C : 0x201D;
	else
		quote = (tag->is_end == FALSE) ? 0x2018 : 0x2019;

	buf[0] = '\0';
	INTL_UnicodeToStr(win_csid, &quote, 1, buf, sizeof(buf));
	if (buf[0] == '\0' || (buf[0] == '?' && buf[1] == '\0'))
	{
		buf[0] = (depth % 2 == 0) ? '"' : '\'';
		buf[1] = '\0';
	}

	lo_format_generated_text(context, state, (char *)buf);
	lo_ProcessFontTag(state, tag, 0, 0);
}

/*
 * <BDO DIR=RTL> lays its text out reversed (single-byte charsets only).
 * Each BDO pushes a font stack entry marking its extent; the innermost
 * one's direction wins.
 */
#define LO_BDO_LTR_MARK	(-2)

static void
lo_process_bdo_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	if (tag->is_end == FALSE)
	{
		PA_Block buff;
		int32 mark = LO_BDO_LTR_MARK;

		buff = lo_FetchParamValue(context, tag, PARAM_DIR);
		if (buff != NULL)
		{
			char *str;

			PA_LOCK(str, char *, buff);
			if (pa_TagEqual("rtl", str))
				mark = P_BDO;
			PA_UNLOCK(buff);
			PA_FREE(buff);
		}
		lo_PushFont(state, (intn)mark, state->font_stack->text_attr);
	}
	else if (state->font_stack->tag_type == P_BDO ||
		 state->font_stack->tag_type == LO_BDO_LTR_MARK)
	{
		lo_PopFont(state, (intn)state->font_stack->tag_type);
	}
}

static XP_Bool
lo_in_rtl_override(lo_DocState *state)
{
	lo_FontStack *fptr;

	for (fptr = state->font_stack; fptr != NULL; fptr = fptr->next)
	{
		if (fptr->tag_type == P_BDO)
			return TRUE;
		if (fptr->tag_type == LO_BDO_LTR_MARK)
			return FALSE;
	}
	return FALSE;
}

/*
 * TITLE (HTML 4.01 7.4.3): advisory text about an element and what it
 * contains, which the front end shows when the pointer is over it.  Each
 * distinct text is kept once in top_state->titles; text, images and form
 * controls carry the number of the innermost TITLE that applies.  Open
 * elements are tracked on top_state->title_stack, but only while some
 * TITLE applies, so a page without TITLE costs one string search per
 * tag.  Optional end tags are ended as the parser's own rules would end
 * them: a new LI ends the open LI, a block ends an open P, and so on.
 */
static Bool
lo_title_inline(intn type)
{
	switch (type)
	{
		case P_ANCHOR: case P_ABBR: case P_ACRONYM: case P_BOLD:
		case P_BIG: case P_BDO: case P_CITATION: case P_CODE:
		case P_DFN: case P_EMPHASIZED: case P_FONT: case P_ITALIC:
		case P_KEYBOARD: case P_Q: case P_STRIKEOUT: case P_STRIKE:
		case P_SAMPLE: case P_SMALL: case P_SPAN: case P_STRONG:
		case P_SUB: case P_SUPER: case P_FIXED: case P_UNDERLINE:
		case P_VARIABLE: case P_LABEL: case P_INS: case P_DEL:
		case P_BLINK: case P_NOBREAK: case P_BUTTON: case P_SELECT:
		case P_TEXTAREA: case P_OPTION: case P_OPTGROUP: case P_OBJECT:
		case P_MAP:
			return TRUE;
		default:
			return FALSE;
	}
}

/* Starts a block, which ends an open P. */
static Bool
lo_title_block(intn type)
{
	switch (type)
	{
		case P_PARAGRAPH: case P_DIVISION: case P_HEADER_1:
		case P_HEADER_2: case P_HEADER_3: case P_HEADER_4:
		case P_HEADER_5: case P_HEADER_6: case P_UNUM_LIST:
		case P_NUM_LIST: case P_MENU: case P_DIRECTORY:
		case P_DESC_LIST: case P_PREFORMAT: case P_LISTING_TEXT:
		case P_PLAIN_TEXT: case P_BLOCKQUOTE: case P_TABLE: case P_FORM:
		case P_HRULE: case P_ADDRESS: case P_CENTER: case P_FIELDSET:
		case P_MULTICOLUMN:
			return TRUE;
		default:
			return FALSE;
	}
}

static Bool
lo_title_is(intn type, intn a, intn b, intn c, intn d)
{
	return (type == a || type == b || type == c || type == d);
}

/* An element with no content, so its TITLE is its own only. */
static Bool
lo_title_empty(intn type)
{
	if (lo_title_is(type, P_LIST_ITEM, P_DESC_TITLE, P_DESC_TEXT, P_NSDT) ||
	    type == P_OPTION)
	{
		return FALSE;
	}
	return lo_IsEmptyTag((TagType)type);
}

/* For the tag closing (a start tag if !is_end): whether entry is one it
 * ends, and whether entry stops the search. */
static Bool
lo_title_ends(intn entry, intn closing, Bool is_end)
{
	if (is_end)
		return (entry == closing);
	switch (closing)
	{
		case P_LIST_ITEM:
			return (entry == P_LIST_ITEM);
		case P_DESC_TITLE: case P_DESC_TEXT: case P_NSDT:
			return lo_title_is(entry, P_DESC_TITLE, P_DESC_TEXT,
				P_NSDT, P_NSDT);
		case P_TABLE_DATA: case P_TABLE_HEADER:
			return lo_title_is(entry, P_TABLE_DATA, P_TABLE_HEADER,
				P_TABLE_HEADER, P_TABLE_HEADER);
		case P_TABLE_ROW:
			return (entry == P_TABLE_ROW);
		case P_THEAD: case P_TBODY: case P_TFOOT:
			return lo_title_is(entry, P_THEAD, P_TBODY, P_TFOOT, P_TFOOT);
		case P_OPTION:
			return (entry == P_OPTION);
		case P_OPTGROUP:
			return lo_title_is(entry, P_OPTION, P_OPTGROUP, P_OPTGROUP,
				P_OPTGROUP);
		default:
			return (lo_title_block(closing) && entry == P_PARAGRAPH);
	}
}

static Bool
lo_title_stops(intn entry, intn closing, Bool is_end)
{
	if (!is_end)
	{
		switch (closing)
		{
			case P_LIST_ITEM:
				return (lo_title_is(entry, P_UNUM_LIST, P_NUM_LIST,
					P_MENU, P_DIRECTORY) || lo_title_is(entry,
					P_TABLE, P_TABLE_DATA, P_TABLE_HEADER, P_TABLE));
			case P_DESC_TITLE: case P_DESC_TEXT: case P_NSDT:
				return lo_title_is(entry, P_DESC_LIST, P_TABLE,
					P_TABLE_DATA, P_TABLE_HEADER);
			case P_TABLE_DATA: case P_TABLE_HEADER:
				return lo_title_is(entry, P_TABLE_ROW, P_TABLE,
					P_TABLE, P_TABLE);
			case P_TABLE_ROW:
				return lo_title_is(entry, P_TABLE, P_THEAD, P_TBODY,
					P_TFOOT);
			case P_THEAD: case P_TBODY: case P_TFOOT:
				return (entry == P_TABLE);
			case P_OPTION: case P_OPTGROUP:
				return (entry == P_SELECT);
			default:
				return !lo_title_inline(entry);
		}
	}
	if (lo_title_inline(closing))
		return !lo_title_inline(entry);
	if (closing == P_TABLE)
		return FALSE;
	if (lo_title_is(closing, P_TABLE_ROW, P_TABLE_DATA, P_TABLE_HEADER,
		P_CAPTION) || lo_title_is(closing, P_THEAD, P_TBODY, P_TFOOT,
		P_TFOOT))
	{
		return (entry == P_TABLE);
	}
	return lo_title_is(entry, P_TABLE, P_TABLE_DATA, P_TABLE_HEADER,
		P_CAPTION);
}

/* Pops through the innermost entry closing ends, if one comes before an
 * entry that stops the search. */
static void
lo_title_close(lo_TopState *top_state, intn closing, Bool is_end)
{
	lo_TitleRec *rec;
	lo_TitleRec *next;

	for (rec = top_state->title_stack; rec != NULL; rec = rec->next)
	{
		if (lo_title_ends(rec->type, closing, is_end))
			break;
		if (lo_title_stops(rec->type, closing, is_end))
			return;
	}
	if (rec == NULL)
		return;
	do
	{
		next = top_state->title_stack;
		top_state->title_stack = next->next;
		XP_DELETE(next);
	} while (next != rec);
}

/* The number for TITLE text, adding it if it is new. */
static int16
lo_title_number(lo_TopState *top_state, char *text)
{
	char **titles;
	char *copy;
	char *p;
	int16 i;

	for (p = text; *p != '\0'; p++)
	{
		if (*p == '\r' || *p == '\n' || *p == '\t')
			*p = ' ';
	}
	for (i = 0; i < top_state->title_count; i++)
	{
		if (XP_STRCMP(top_state->titles[i], text) == 0)
			return (int16)(i + 1);
	}
	if (top_state->title_count >= 0x7FFF)
		return 0;
	copy = XP_STRDUP(text);
	if (copy == NULL)
	{
		top_state->out_of_memory = TRUE;
		return 0;
	}
	titles = (char **)XP_REALLOC(top_state->titles,
		(top_state->title_count + 1) * sizeof(char *));
	if (titles == NULL)
	{
		XP_FREE(copy);
		top_state->out_of_memory = TRUE;
		return 0;
	}
	top_state->titles = titles;
	titles[top_state->title_count] = copy;
	return ++top_state->title_count;
}

/* The tag's TITLE number: 0 for TITLE="", -1 if it has none. */
static int16
lo_title_fetch(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	PA_Block buff;
	char *str;
	Bool maybe;
	int16 num = 0;

	if (tag->data == NULL)
		return -1;
	PA_LOCK(str, char *, tag->data);
	maybe = (XP_STRCASESTR(str, PARAM_TITLE) != NULL);
	PA_UNLOCK(tag->data);
	if (!maybe)
		return -1;
	buff = lo_FetchParamValue(context, tag, PARAM_TITLE);
	if (buff == NULL)
		return -1;
	PA_LOCK(str, char *, buff);
	if (*str != '\0')
		num = lo_title_number(state->top_state, str);
	PA_UNLOCK(buff);
	PA_FREE(buff);
	return num;
}

int16
lo_TitleParam(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	int16 num = lo_title_fetch(context, state, tag);

	return (num < 0) ? 0 : num;
}

/* TABINDEX by the HTML rules for parsing integers: 0 if absent or not a
 * number, -1 if negative (left out of the tab order), at most 32767. */
int16
lo_TabIndexParam(MWContext *context, PA_Tag *tag)
{
	PA_Block buff;
	char *str;
	char *p;
	Bool negative = FALSE;
	int32 val = 0;
	int16 result = 0;

	if (tag == NULL)
		return 0;
	buff = lo_FetchParamValue(context, tag, PARAM_TABINDEX);
	if (buff == NULL)
		return 0;
	PA_LOCK(str, char *, buff);
	p = str;
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' ||
	       *p == '\f')
		p++;
	if (*p == '-' || *p == '+')
	{
		negative = (*p == '-');
		p++;
	}
	if (*p >= '0' && *p <= '9')
	{
		while (*p >= '0' && *p <= '9')
		{
			if (val < 32767)
				val = val * 10 + (*p - '0');
			p++;
		}
		if (negative && val > 0)
			result = -1;
		else
			result = (int16)(val > 32767 ? 32767 : val);
	}
	PA_UNLOCK(buff);
	PA_FREE(buff);
	return result;
}

/* Before a tag is laid out: end what it implicitly ends, and open its
 * TITLE scope. */
void
lo_TitleTagStart(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	lo_TitleRec *rec;
	int16 num;

	if (tag->is_end || tag->type == P_TEXT || tag->type == P_UNKNOWN ||
	    tag->type == P_TITLE || tag->type == P_SCRIPT ||
	    tag->type == P_STYLE || tag->type == P_HTML ||
	    tag->type == P_HEAD || tag->type == P_COLGROUP)
	{
		return;
	}
	if (top_state->title_stack != NULL)
		lo_title_close(top_state, tag->type, FALSE);
	num = lo_title_fetch(context, state, tag);
	if (num < 0)
	{
		if (top_state->title_stack == NULL)
			return;
		num = top_state->title_stack->num;
	}
	rec = XP_NEW(lo_TitleRec);
	if (rec == NULL)
	{
		top_state->out_of_memory = TRUE;
		return;
	}
	rec->type = tag->type;
	rec->num = num;
	rec->next = top_state->title_stack;
	top_state->title_stack = rec;
}

/* After a tag is laid out: an end tag, or an element with no content,
 * closes its TITLE scope. */
void
lo_TitleTagEnd(lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	lo_TitleRec *rec = top_state->title_stack;

	if (rec == NULL)
		return;
	if (!tag->is_end)
	{
		if (lo_title_empty(tag->type) && rec->type == tag->type)
		{
			top_state->title_stack = rec->next;
			XP_DELETE(rec);
		}
		return;
	}
	lo_title_close(top_state, tag->type, TRUE);
}

/* Ends every open TITLE scope; the titles themselves go only with the
 * whole document, since a relayout replays tags against the same table. */
void
lo_FreeTitles(lo_TopState *top_state, Bool whole_doc)
{
	lo_TitleRec *rec;
	int16 i;

	while (top_state->title_stack != NULL)
	{
		rec = top_state->title_stack;
		top_state->title_stack = rec->next;
		XP_DELETE(rec);
	}
	if (!whole_doc)
		return;
	for (i = 0; i < top_state->title_count; i++)
		XP_FREE(top_state->titles[i]);
	XP_FREEIF(top_state->titles);
	top_state->titles = NULL;
	top_state->title_count = 0;
}

/* The TITLE that applies to element, or NULL. */
const char *
LO_ElementTitle(MWContext *context, LO_Element *element)
{
	lo_TopState *top_state;
	int16 num = 0;

	if (element == NULL)
		return NULL;
	switch (element->type)
	{
		case LO_TEXT:
			num = element->lo_text.title;
			break;
		case LO_IMAGE:
			num = element->lo_image.title;
			break;
		case LO_FORM_ELE:
			num = element->lo_form.title;
			break;
		default:
			break;
	}
	if (num <= 0)
		return NULL;
	top_state = lo_FetchTopState(XP_DOCID(context));
	if (top_state == NULL || num > top_state->title_count)
		return NULL;
	return top_state->titles[num - 1];
}

/*************************************
 * Function: lo_LayoutTag
 *
 * Description: This function begins the process of laying
 *	out a single MDL tag.
 *
 * Params: Window context and document state, and the tag to be laid out.
 *
 * Returns: Nothing
 *************************************/
/* TRUE for the block tags display:inline can turn into inline boxes */
PRIVATE Bool
lo_can_be_inline_block(PA_Tag *tag)
{
	switch(tag->type)
	{
		case P_PARAGRAPH: case P_DIVISION:
		case P_HEADER_1: case P_HEADER_2: case P_HEADER_3:
		case P_HEADER_4: case P_HEADER_5: case P_HEADER_6:
		case P_ADDRESS: case P_BLOCKQUOTE: case P_CENTER:
			return TRUE;
		default:
			return FALSE;
	}
}

/* TRUE for a block start tag styled display:inline or inline-block,
 * which then gets none of the tag's own breaks, spacing, indents or
 * alignment (an inline-block's box is the style's table). */
PRIVATE Bool
lo_display_inline_block(StyleStruct *style_struct, PA_Tag *tag)
{
	char *display;
	Bool rv;

	if(!lo_can_be_inline_block(tag) && tag->type != P_LIST_ITEM)
		return FALSE;

	display = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	/* an inline LI is no longer a list item: no bullet, no break */
	rv = display && (!strcasecomp(display, "inline-block")
					 || !strcasecomp(display, INLINE_STYLE));
	XP_FREEIF(display);
	return rv;
}

/* TRUE for a block tag styled float:left or right */
PRIVATE Bool
lo_is_floated_block(StyleStruct *style_struct, PA_Tag *tag)
{
	char *side;
	Bool rv;

	if(!lo_can_be_inline_block(tag))
		return FALSE;

	side = STYLESTRUCT_GetString(style_struct, HORIZONTAL_ALIGN_STYLE);
	rv = side && strcasecomp(side, "none");
	XP_FREEIF(side);
	return rv;
}

/* TRUE if this end tag closes a box that lo_LayoutTag marked
 * STYLE_INLINE_BOX. */
PRIVATE Bool
lo_open_inline_box(lo_DocState *state, PA_Tag *tag)
{
	StyleAndTagStack *stack = state->top_state->style_stack;
	TagStruct *top_tag;
	StyleStruct *top_style;
	char *flag;

	if(!stack || (!lo_can_be_inline_block(tag) && tag->type != P_LIST_ITEM))
		return FALSE;

	top_tag = STYLESTACK_GetTagByIndex(stack, 0);
	if(!top_tag || !top_tag->name
	   || strcasecomp((char *)pa_PrintTagToken((int32)tag->type),
					  top_tag->name))
		return FALSE;

	top_style = STYLESTACK_GetStyleByIndex(stack, 0);
	if(!top_style)
		return FALSE;

	flag = STYLESTRUCT_GetString(top_style, STYLE_INLINE_BOX);
	if(!flag)
		return FALSE;
	XP_FREE(flag);
	return TRUE;
}

/* TRUE for a list that needs a box: a background, a border or a float.
 * Its style opens the box before the tag sets up the list, so the indent
 * and the bullets are inside. */
PRIVATE Bool
lo_list_needs_box(MWContext *context, lo_DocState *state,
				  StyleStruct *style_struct, PA_Tag *tag, Bool *floated)
{
	static char *keys[4] = { BORDERTOPWIDTH_STYLE, BORDERRIGHTWIDTH_STYLE,
							 BORDERBOTTOMWIDTH_STYLE, BORDERLEFTWIDTH_STYLE };
	SS_Number *width[4], **pwidth[4], *all;
	char *value;
	Bool rv;
	int side;

	*floated = FALSE;
	if(!lo_is_list_tag(tag) || state->hide_content)
		return FALSE;
	value = STYLESTRUCT_GetString(style_struct, HORIZONTAL_ALIGN_STYLE);
	*floated = value && strcasecomp(value, "none");
	XP_FREEIF(value);
	if(!lo_is_block_box(style_struct, tag) && !*floated)
		return FALSE;
	value = STYLESTRUCT_GetString(style_struct, DISPLAY_STYLE);
	rv = value && !strcasecomp(value, NONE_STYLE);
	XP_FREEIF(value);
	if(rv)
	{
		*floated = FALSE;
		return FALSE;
	}
	if(*floated || lo_style_has_bg_color(style_struct))
		return TRUE;
	value = STYLESTRUCT_GetString(style_struct, BG_IMAGE_STYLE);
	rv = value && strcasecomp(value, "none");
	XP_FREEIF(value);
	if(rv)
		return TRUE;

	all = lo_get_border_width(context, state, style_struct,
							  BORDERWIDTH_STYLE);
	for(side = 0; side < 4; side++)
	{
		width[side] = lo_get_border_width(context, state, style_struct,
										  keys[side]);
		pwidth[side] = &width[side];
	}
	lo_resolve_side_widths(context, state, style_struct, pwidth, all);
	for(side = 0; side < 4; side++)
	{
		if(lo_border_px(width[side], all))
			rv = TRUE;
		STYLESTRUCT_FreeSSNumber(style_struct, width[side]);
	}
	STYLESTRUCT_FreeSSNumber(style_struct, all);
	return rv;
}

/* A list's or list item's style, set before its tag is laid out: the
 * lines before it end first, so that its top margin and box start on a
 * line of their own. */
PRIVATE void
lo_open_list_style(MWContext *context, lo_DocState **state,
				   StyleStruct *style_struct, PA_Tag *tag, Bool floated,
				   lo_DocState **outer)
{
	Bool item = (tag->type == P_LIST_ITEM);
	char *margin;

	(*state)->top_state->in_head = FALSE;
	(*state)->top_state->in_body = TRUE;
	if((*state)->in_paragraph)
		lo_CloseParagraph(context, state, tag, 2);
	if(!floated)
	{
		intn lines = 1;

		if(item && !(*state)->at_begin_line)
			(*state)->linefeed_state = 0;
		if(!item && (*state)->list_stack->level == 0)
		{
			margin = STYLESTRUCT_GetString(style_struct, TOPMARGIN_STYLE);
			if(!margin)
				lines = 2;
			XP_FREEIF(margin);
		}
		lo_SetLineBreakState(context, *state, FALSE,
							 item ? LO_LINEFEED_BREAK_HARD
								  : LO_LINEFEED_BREAK_PARAGRAPH,
							 lines, FALSE);
	}
	if(!item)
		STYLESTRUCT_SetString(style_struct, STYLE_LIST_BOX,
							  floated ? "2" : "1", 0);
	*outer = *state;
	lo_SetStyleSheetProperties(context, style_struct, tag);
	/* the style may have opened a box */
	*state = lo_TopSubState((*state)->top_state);
}

/* A block tag made inline keeps only its font: headings are bold and
 * sized, ADDRESS is italic. */
PRIVATE void
lo_inline_block_font(lo_DocState *state, PA_Tag *tag)
{
	LO_TextAttr tmp_attr, *attr;
	int size = 0;

	switch(tag->type)
	{
		case P_HEADER_1: size = 6; break;
		case P_HEADER_2: size = 5; break;
		case P_HEADER_3: size = 4; break;
		case P_HEADER_4: size = 3; break;
		case P_HEADER_5: size = 2; break;
		case P_HEADER_6: size = 1; break;
		case P_ADDRESS: break;
		default: return;
	}

	if(tag->is_end)
	{
		lo_PopFont(state, tag->type);
		return;
	}
	if(!state->font_stack)
		return;
	lo_CopyTextAttr(state->font_stack->text_attr, &tmp_attr);
	if(size)
	{
		tmp_attr.fontmask |= LO_FONT_BOLD;
		tmp_attr.fontmask &= (~(LO_FONT_FIXED|LO_FONT_ITALIC));
		tmp_attr.size = size;
	}
	else
	{
		tmp_attr.fontmask |= LO_FONT_ITALIC;
	}
	attr = lo_FetchTextAttr(state, &tmp_attr);
	lo_PushFont(state, tag->type, attr);
}

/* Any element's id is a fragment target (#id), as a NAME on <A> is. */
void
lo_SetIdAnchor(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	PA_Block buff;
	char *id;
	Bool empty;

	buff = lo_FetchParamValue(context, tag, PARAM_ID);
	if (buff == NULL)
		return;
	PA_LOCK(id, char *, buff);
	empty = (*id == '\0');
	if (!empty && state->display_blocking_element_id == -1 &&
	    state->top_state->name_target != NULL &&
	    XP_STRCMP(id, state->top_state->name_target + 1) == 0)
	{
		XP_FREE(state->top_state->name_target);
		state->top_state->name_target = NULL;
		state->display_blocking_element_id =
			state->top_state->element_id;
	}
	PA_UNLOCK(buff);
	if (empty)
	{
		PA_FREE(buff);
		return;
	}
	if (lo_SetNamedAnchor(state, buff))
	{
		lo_BindNamedAnchorToElement(state, buff, NULL);
		lo_GetCurrentDocLists(state)->name_list->pending = TRUE;
	}
}

/* Lays out a tag that isn't in the document; data is copied */
static void
lo_fake_tag(MWContext *context, lo_DocState *state, int type, Bool is_end,
			const char *data)
{
	PA_Tag *tag = XP_NEW_ZAP(PA_Tag);

	if (tag == NULL)
		return;
	tag->type = type;
	tag->is_end = is_end;
	tag->data = (PA_Block)XP_STRDUP(data);
	if (tag->data != NULL)
	{
		tag->data_len = (int32)XP_STRLEN(data);
		tag->true_len = tag->data_len;
		lo_LayoutTag(context, lo_CurrentSubState(state), tag);
	}
	PA_FreeTag(tag);
}

/* An attribute value, decoded; NULL if missing or empty */
static char *
lo_frame_param(MWContext *context, PA_Tag *tag, char *name)
{
	char *value = (char *)lo_FetchParamValue(context, tag, name);

	if (value != NULL && *value == '\0')
	{
		XP_FREE(value);
		value = NULL;
	}
	return(value);
}

/* A link on its own line in place of a FRAME or IFRAME */
static void
lo_frame_link(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	char *src = lo_frame_param(context, tag, PARAM_SRC);
	char *name = lo_frame_param(context, tag, PARAM_NAME);
	char *width = lo_frame_param(context, tag, PARAM_WIDTH);
	char *height = lo_frame_param(context, tag, PARAM_HEIGHT);
	Bool hidden = (width != NULL && XP_ATOI(width) <= 1) ||
				  (height != NULL && XP_ATOI(height) <= 1);
	char *data = NULL, *label = NULL;
	const char *in;
	char *out;

	/* one-pixel and empty frames are for scripts and trackers */
	if (src != NULL && !hidden &&
		XP_STRNCASECMP(src, "about:", 6) != 0 &&
		XP_STRNCASECMP(src, "javascript:", 11) != 0 &&
		(data = (char *)XP_ALLOC(XP_STRLEN(src) * 6 + 10)) != NULL)
	{
		/* the value is decoded again when the anchor reads it */
		XP_STRCPY(data, " href=\"");
		out = data + XP_STRLEN(data);
		for (in = src; *in != '\0'; in++)
		{
			if (*in == '&' || *in == '"')
			{
				XP_STRCPY(out, *in == '&' ? "&amp;" : "&quot;");
				out += XP_STRLEN(out);
			}
			else
			{
				*out++ = *in;
			}
		}
		XP_STRCPY(out, "\">");
		label = PR_smprintf("%s: %s",
				tag->type == P_IFRAME ? "Embedded page" : "Frame",
				name != NULL ? name : src);
		if (label != NULL)
		{
			lo_SetSoftLineBreakState(context, state, FALSE, 1);
			lo_fake_tag(context, state, P_ANCHOR, FALSE, data);
			lo_fake_tag(context, state, P_TEXT, FALSE, label);
			lo_fake_tag(context, state, P_ANCHOR, TRUE, ">");
			lo_SetSoftLineBreakState(context, lo_CurrentSubState(state),
					FALSE, 1);
			PR_smprintf_free(label);
		}
		XP_FREE(data);
	}
	XP_FREEIF(src);
	XP_FREEIF(name);
	XP_FREEIF(width);
	XP_FREEIF(height);
}

/* HTML comes before the style sheet, and nothing is put on the style stack
 * until there is one, so HTML waits here for the first tag of the body
 * that is. Its fonts and colour apply from there. */
static void
lo_push_html_tag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	PA_Tag *html = top_state->html_tag;
	StyleAndTagStack *stack = top_state->style_stack;

	if(html == NULL || stack == NULL || state->in_relayout)
		return;
	switch(tag->type)
	{
		case P_TEXT:
		case P_UNKNOWN:
		case P_HEAD:
		case P_TITLE:
		case P_BASE:
		case P_META:
		case P_LINK:
		case P_STYLE:
		case P_SCRIPT:
			return;
		default:
			break;
	}
	if(!STYLESTACK_IsSaveOn(stack)
	   && !(html->data && XP_STRCASESTR((char *)html->data, PARAM_STYLE)))
		return;
	top_state->html_tag = NULL;
	if(STYLESTACK_GetTagByIndex(stack, 0) == NULL
	   && LO_PushTagOnStyleStack(context, state, html) == PUSH_TAG_SUCCESS)
		lo_SetStyleSheetFontProperties(context, state,
									   STYLESTACK_GetStyleByIndex(stack, 0),
									   html, FALSE);
	PA_FreeTag(html);
}

void
lo_LayoutTag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	char *tptr;
	char *tptr2;
#ifdef OJI
	char* javaPlugin;
#endif
	LO_TextAttr tmp_attr;
	StyleStruct *style_struct=NULL;
	Bool inline_box = FALSE;
	Bool floated = FALSE;
	Bool end_margin = FALSE;
	Bool list_float = FALSE;
	int list_box = 0;		/* 1, or 2 for a float */
	lo_DocState *list_outer;
	INTL_CharSetInfo c = LO_GetDocumentCharacterSetInfo(context);

	XP_ASSERT(state);

#ifdef LOCAL_DEBUG
XP_TRACE(("lo_LayoutTag(%d)\n", tag->type));
#endif /* LOCAL_DEBUG */

	/* 
	 * see if there are any &{} constructs for this tag.  If so,
	 *   convert them now, if we can't convert them (since we couldn't
	 *   get the mocha lock, for example) block layout and try to do 
	 *   this tag convertion again later
	 */
	/*
	 * Don't expand these inside XMP and PLAINTEXT or when the text
	 *   is coming from a document.write()
	 */
	if (state->allow_amp_escapes != FALSE && tag->type != P_TEXT &&
	    (state->top_state->input_write_level == 0 ||
             state->top_state->tag_from_inline_stream == TRUE))
	{
		if (lo_ConvertMochaEntities(context, state, tag) == FALSE) {
			state->top_state->wedged_on_mocha = TRUE;
			lo_CloneTagAndBlockLayout(context, state, tag);
			return;
		} 
	}

	lo_PreLayoutTag(context, state, tag);
	if ( state->top_state->out_of_memory )
		return;

	/* anything but an inline element ends the word */
	if (tag->type != P_TEXT && tag->type != P_UNKNOWN
	    && !lo_title_inline(tag->type))
		state->mid_word = FALSE;

	if (!tag->is_end && tag->type != P_TEXT && !state->in_relayout)
		lo_SetIdAnchor(context, state, tag);
		
	/* implicitly pop tags before we push a new one on the stack 
	 * the call to this may alter the state variable due to
	 * a table closure
	 */
	LO_ImplicitPop(context, &state, tag);

	/* Call into the style sheet code to let it know
	 * that we are starting a new tag
	 *
	 * Since we need to get the id and class out of
	 * the tag->data call an LO function first 
	 */
	if(tag->type == P_HTML)
	{
		if(!tag->is_end && !state->top_state->html_tag
		   && !state->top_state->in_body)
			state->top_state->html_tag = PA_CloneMDLTag(tag);
	}
	else if(!tag->is_end)
	{
		PushTagStatus push_status;

		lo_push_html_tag(context, state, tag);
 		push_status = LO_PushTagOnStyleStack(context, state, tag);

		if(push_status == PUSH_TAG_SUCCESS) {
			if(state->top_state->style_stack)
				style_struct = STYLESTACK_GetStyleByIndex(state->top_state->style_stack, 0);
			else
				style_struct = NULL;
			if(style_struct && lo_display_inline_block(style_struct, tag))
				inline_box = TRUE;
			/* a floated block's box is the style's table too, and it
			 * leaves the line around it open; but it ends a P */
			if(style_struct && lo_is_floated_block(style_struct, tag))
			{
				inline_box = floated = TRUE;
				state->top_state->in_head = FALSE;
				state->top_state->in_body = TRUE;
				if(state->in_paragraph)
					lo_CloseParagraph(context, &state, tag, 2);
			}
			if(inline_box)
				STYLESTRUCT_SetString(style_struct, STYLE_INLINE_BOX, "1", 0);
		}
		else if(push_status == PUSH_TAG_BLOCKED)
			/* layout has been locked */
			return;
		else
			style_struct = NULL;  /* push error */
	} 
	else
	{
        /* don't pop on unknown or empty tags.
         * we have already pop'd empty tags.
         */
		if((tag->type != P_UNKNOWN || state->in_relayout)
            && !lo_style_empty(tag->type) && tag->type != P_HTML)
		{
			inline_box = lo_open_inline_box(state, tag);

			/* </P> and list ends close after the style is gone: note
			 * now whether it set its own bottom margin */
			if(state->top_state->style_stack
			   && (tag->type == P_PARAGRAPH || tag->type == P_NUM_LIST
				   || tag->type == P_UNUM_LIST || tag->type == P_MENU
				   || tag->type == P_DIRECTORY || tag->type == P_DESC_LIST))
			{
				char *flag = NULL;

				end_margin = lo_top_style_has(state, BOTTOMMARGIN_STYLE);
				/* a list with no rules has no style */
				style_struct = STYLESTACK_GetStyleByIndex(
										state->top_state->style_stack, 0);
				if(style_struct && tag->type != P_PARAGRAPH)
					flag = STYLESTRUCT_GetString(style_struct,
												 STYLE_LIST_BOX);
				if(flag)
				{
					list_box = (*flag == '2') ? 2 : 1;
					XP_FREE(flag);
				}
			}

			/* pop the previous style tag, since this is an end tag */
			LO_PopStyleTag(context, &state, tag);

			/* if we have a pointer to the style struct it will
			 * be dangling now since we just pop'd and detroyed the
			 * top style struct.
			 */
			style_struct = NULL;
		}
	}

	if(state->top_state)
		lo_pe_tag(state, tag, style_struct, inline_box && !floated);

	if(tag->type != P_TEXT && tag->type != P_UNKNOWN)
	{
		XP_ASSERT(state->top_state);
		if(state->top_state)
			state->top_state->tag_count++;
	}

	LO_LockLayout();

	list_outer = state;
	if(!tag->is_end && style_struct && !inline_box
	   && tag->type == P_LIST_ITEM && !state->hide_content
	   && STYLESTRUCT_Count(style_struct) != 0)
	{
		char *side = STYLESTRUCT_GetString(style_struct,
										   HORIZONTAL_ALIGN_STYLE);

		list_float = side && strcasecomp(side, "none");
		XP_FREEIF(side);
		lo_open_list_style(context, &state, style_struct, tag, list_float,
						   &list_outer);
	}
	else if(!tag->is_end && style_struct
			&& lo_list_needs_box(context, state, style_struct, tag,
								 &list_float))
	{
		lo_open_list_style(context, &state, style_struct, tag, list_float,
						   &list_outer);
		style_struct = NULL;
	}
	else if(!tag->is_end && lo_IsEmptyTag(tag->type)
			&& !lo_is_desc_item(tag->type))
	{
		lo_SetStyleSheetProperties(context, style_struct, tag);
	}

	lo_TitleTagStart(context, state, tag);
	
	/* a block tag made display:inline lays out like SPAN */
	if(inline_box)
		lo_inline_block_font(state, tag);
	/* the list itself ended with its box */
	else if(tag->is_end && list_box)
	{
		if(list_box == 1)
			lo_SetLineBreakState(context, state, FALSE,
								 LO_LINEFEED_BREAK_PARAGRAPH,
								 (state->list_stack->level == 0
								  && !end_margin) ? 2 : 1, FALSE);
	}
	else
	switch(tag->type)
	  {
		case P_TEXT:
			if(!state->hide_content)
				lo_process_text_tag(context, state, tag);
			break;

		/*
		 * Title text is special, it is not displayed, just
		 * captured and sent to the front end.
		 */
		case P_TITLE:
			lo_process_title_tag(context, state, tag);
			break;

		/*
		 * Certificate text is special, it is not displayed,
		 * but decoded and saved for later reference.
		 */
		case P_CERTIFICATE:
#ifdef HTML_CERTIFICATE_SUPPORT
			lo_process_certificate_tag(context, state, tag);
#endif
			break;

		/*
		 * All these tags just flip the fixed width font
		 * bit, and push a new font on the font stack.
		 */
		case P_FIXED:
		case P_CODE:
		case P_SAMPLE:
		case P_KEYBOARD:
			lo_ProcessFontTag( state, tag, LO_FONT_FIXED, 0);
			break;

#ifdef EDITOR
		process_server:
		case P_SERVER:
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;

				state->preformatted = PRE_TEXT_YES;
				FE_BeginPreSection(context);

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				tmp_attr.fontmask |= LO_FONT_FIXED;
				if( tag->type == P_SCRIPT ){
					tmp_attr.fg.green = 0;
				    tmp_attr.fg.red = 0xff;
				    tmp_attr.fg.blue = 0;
				}
				else {
					tmp_attr.fg.green = 0;
				    tmp_attr.fg.red = 0;
				    tmp_attr.fg.blue = 0xff;
				}
				tmp_attr.size = 3;
				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				LO_TextAttr *attr;

				attr = lo_PopFont(state, tag->type);
				state->preformatted = PRE_TEXT_NO;
				FE_EndPreSection(context);
			}

			break;
#endif


		/*
		 * All these tags just flip the bold font
		 * bit, and push a new font on the font stack.
		 */
		case P_BOLD:
		case P_STRONG:
			lo_ProcessFontTag( state, tag, LO_FONT_BOLD, 0);
			break;

		/*
		 * All these tags just flip the italic font
		 * bit, and push a new font on the font stack.
		 */
		case P_ITALIC:
		case P_EMPHASIZED:
		case P_VARIABLE:
		case P_CITATION:
		case P_DFN:
			lo_ProcessFontTag( state, tag, LO_FONT_ITALIC, 0);
			break;

		/*
		 * All headers force whitespace, then set the bold
		 * font bit and unset the fixed and/or italic if set.
		 * In addition, they set the size attribute of the
		 * new font they will push, like <font size=num>
		 * Sizes are:
		 * 	H1 -> 6
		 * 	H2 -> 5
		 * 	H3 -> 4
		 * 	H4 -> 3
		 * 	H5 -> 2
		 * 	H6 -> 1
		 */
		case P_HEADER_1:
			lo_process_header_tag(context, state, tag, 6);
			break;
		case P_HEADER_2:
			lo_process_header_tag(context, state, tag, 5);
			break;
		case P_HEADER_3:
			lo_process_header_tag(context, state, tag, 4);
			break;
		case P_HEADER_4:
			lo_process_header_tag(context, state, tag, 3);
			break;
		case P_HEADER_5:
			lo_process_header_tag(context, state, tag, 2);
			break;
		case P_HEADER_6:
			lo_process_header_tag(context, state, tag, 1);
			break;

		/*
		 * Description titles are just normal,
		 * unless value > 1 and then they are outdented
		 * the width of one list indention.
		 */
		case P_NSDT:
		case P_DESC_TITLE:
			/*
			 * The start of a list infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;

			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE)
			{
				LO_DescTitleStruct *title = (LO_DescTitleStruct*)lo_NewElement(context, state, LO_DESCTITLE, NULL, 0);

				XP_ASSERT(title);
				if (!title) 
				{
				    LO_UnlockLayout();
				    return;
				}

				title->lo_any.type = LO_DESCTITLE;
				title->lo_any.ele_id = NEXT_ELEMENT;
				
				title->lo_any.x = state->x;
				title->lo_any.y = state->y;
				title->lo_any.x_offset = 0;
				title->lo_any.y_offset = 0;
				title->lo_any.width = 0;
				title->lo_any.height = 0;
				title->lo_any.line_height = 0;

				lo_AppendToLineList(context, state, (LO_Element*)title, 0);

				lo_ProcessDescTitleElement(context, state, title, FALSE);
			}
			break;

		/*
		 * Description text, is just normal text, but since there
		 * is no ending <dd> tag, we need to put the
		 * linebreak from the previous line in here.
		 * Compact lists may not linebreak since they try to
		 * put description text on the same line as title
		 * text if there is room.
		 * If value == 1 then we need to indent for the description
		 * text, if it is > 1 then we are already indented.
		 */
		case P_DESC_TEXT:
			/*
			 * The start of a list infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;

			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE)
			{
				LO_DescTextStruct *text = (LO_DescTextStruct*)lo_NewElement(context, state, LO_DESCTEXT, NULL, 0);

				XP_ASSERT(text);
				if (!text) 
				{
				    LO_UnlockLayout();
				    return;
				}

				text->lo_any.type = LO_DESCTEXT;
				text->lo_any.ele_id = NEXT_ELEMENT;
				
				text->lo_any.x = state->x;
				text->lo_any.y = state->y;
				text->lo_any.x_offset = 0;
				text->lo_any.y_offset = 0;
				text->lo_any.width = 0;
				text->lo_any.height = 0;
				text->lo_any.line_height = 0;

				lo_AppendToLineList(context, state, (LO_Element*)text, 0);

				lo_ProcessDescTextElement(context, state, text, FALSE);
			}
			break;
		/*
		 * A new list level, but don't move the
		 * left margin in until you need to.
		 * val is overloaded to tell us if we are
		 * not indented (val=1) or indented (val > 1).
		 * Push a new element on the list stack.
		 */
		case P_DESC_LIST:
			/*
			 * The start of a list infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;

			if (tag->is_end == FALSE)
			{
				PA_Block buff;
				char * t_ptr;

				buff = lo_FetchParamValue(context, tag, PARAM_COMPACT);
				
				PA_LOCK(t_ptr, char *, buff);

				lo_setup_list(state,
							  context,
							  tag,
							  NULL,
							  NULL,
							  t_ptr);
				
				PA_UNLOCK(buff);

				if (buff) PA_FREE(buff);
			}
			else /* tag->is_end is TRUE */
			{
				lo_TeardownList(context, state, tag, end_margin);
			}

			break;
		/*
		 * Move the left margin in another indent step.
		 * Push a new element on the list stack.
		 */
		case P_NUM_LIST:
		case P_UNUM_LIST:
		case P_MENU:
		case P_DIRECTORY:
    /*    case P_MQUOTE:  mquote tag disabled, replaced by  <blockquote mail> */
			/*
			 * The start of a list infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;

			if (tag->is_end == FALSE)
			{
				char *bullet_type;
				char *bullet_start;
				char *compact_attr;

				bullet_type = (char*)lo_FetchParamValue(context, 
														tag, 
														PARAM_TYPE);
				
				bullet_start = (char*)lo_FetchParamValue(context, 
														tag, 
														PARAM_START);

				compact_attr = (char*)lo_FetchParamValue(context, 
														tag, 
														PARAM_COMPACT);

				lo_setup_list(state, 
							  context,
							  tag,
							  bullet_type,
							  bullet_start,
							  compact_attr);

				XP_FREEIF(bullet_type);
				XP_FREEIF(bullet_start);
				XP_FREEIF(compact_attr);
			}
			/* tag->is_end is TRUE */
			else {
				lo_TeardownList(context, state, tag, end_margin);
			}
			break;

		/*
		 * Complex because we have to place one of many types
		 * of bullet here, or one of several types of numbers.
		 */
		case P_LIST_ITEM:
			/*
			 * The start of a list infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;

			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE && !state->hide_content)
			{
				int type;
				int bullet_type;
				int list_type;
				PA_Block buff;

				/*
				 * Reset fake linefeed state used to
				 * fake out headers in lists.
				 */
				if (state->at_begin_line == FALSE)
				{
					state->linefeed_state = 0;
				}

				lo_SetLineBreakState(context, state, FALSE, LO_LINEFEED_BREAK_HARD, 1, FALSE);
				/*
				 * Artificially setting state to 2 here
				 * allows us to put headers on list items
				 * even if they aren't double spaced.
				 */
				state->linefeed_state = 2;

				type = state->list_stack->bullet_type;
				buff = lo_FetchParamValue(context, tag, PARAM_TYPE);
				if ((buff != NULL)&&
					(state->list_stack->type == P_NUM_LIST))
				{
					char *type_str;

					PA_LOCK(type_str, char *, buff);
					if (*type_str == 'A')
					{
						type = BULLET_ALPHA_L;
					}
					else if (*type_str == 'a')
					{
						type = BULLET_ALPHA_S;
					}
					else if (*type_str == 'I')
					{
						type = BULLET_NUM_L_ROMAN;
					}
					else if (*type_str == 'i')
					{
						type = BULLET_NUM_S_ROMAN;
					}
					else
					{
						type = BULLET_NUM;
					}
					PA_UNLOCK(buff);
				}
				else if ((buff != NULL)&&
					(state->list_stack->type !=P_DESC_LIST))
				{
					char *type_str;

					PA_LOCK(type_str, char *, buff);
					if (pa_TagEqual("round", type_str))
					{
						type = BULLET_ROUND;
					}
					else if (pa_TagEqual("circle",type_str))
					{
						type = BULLET_ROUND;
					}
					else if (pa_TagEqual("square",type_str))
					{
						type = BULLET_SQUARE;
					}
					else
					{
						type = BULLET_BASIC;
					}
					PA_UNLOCK(buff);
				}
				/*
				 * An LI's TYPE styles that item only
				 * (HTML 4.01 10.3); later items go back
				 * to the list's own type.
				 */
				list_type = state->list_stack->bullet_type;
				state->list_stack->bullet_type = type;

				if (buff != NULL) 
				{
					PA_FREE(buff);
				}

				buff = lo_FetchParamValue(context, tag, PARAM_VALUE);
				if (buff != NULL)
				{
					int32 val;
					char *val_str;

					PA_LOCK(val_str, char *, buff);
					val = XP_ATOI(val_str);
					if (val < 1)
					{
						val = 1;
					}
					PA_UNLOCK(buff);
					state->list_stack->value = val;

					PA_FREE(buff);
				}

				bullet_type = state->list_stack->bullet_type;
				if (!lo_li_has_marker(state))
				{
					/* display: block and the like */
				}
				else if ((bullet_type == BULLET_NUM)||
				    (bullet_type == BULLET_ALPHA_L)||
				    (bullet_type == BULLET_ALPHA_S)||
				    (bullet_type == BULLET_NUM_L_ROMAN)||
				    (bullet_type == BULLET_NUM_S_ROMAN))
				{
					lo_PlaceListMarker(context, state, TRUE);
					state->list_stack->value++;
				}
				else
				{
					lo_PlaceListMarker(context, state, FALSE);
				}
				state->list_stack->bullet_type = list_type;
				/* numbering goes on after an item's box */
				if (state != list_outer && list_outer->sub_state != NULL)
				{
					list_outer->list_stack->value = state->list_stack->value;
				}
			}
			break;

		/*
		 * Another font attribute, another font on the font stack
		 */
		case P_BLINK:
            /*
             * Blink is ignored in the editor.
             */
            if ( EDT_IS_EDITOR(context) ) {
                break;
            }
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				tmp_attr.attrmask |= LO_ATTR_BLINK;
				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);
			}
			break;

		/*
		 * Another font attribute, another font on the font stack
		 * Because of spec mutation, two tags do the same thing.
		 * <s> and <strike> are the same.
		 */
		case P_STRIKEOUT:
		case P_STRIKE:
		case P_DEL:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_STRIKEOUT);			
			break;

		case P_INS:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_UNDERLINE);
			break;

		case P_Q:
			lo_process_q_tag(context, state, tag, INTL_GetCSIWinCSID(c));
			break;

		case P_BDO:
			lo_process_bdo_tag(context, state, tag);
			break;

		case P_SPELL:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_SPELL);
			break;


		case P_INLINEINPUT:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_INLINEINPUT);			
			break;


		case P_INLINEINPUTTHICK:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_INLINEINPUTTHICK);						
			break;


		case P_INLINEINPUTDOTTED:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_INLINEINPUTDOTTED);
			break;

		/*
		 * Another font attribute, another font on the font stack
		 */
		case P_UNDERLINE:
			lo_ProcessFontTag( state, tag, 0, LO_ATTR_UNDERLINE);			
			break;

		/*
		 * Center all following lines.  Forces a single
		 * line break to start and end the new centered lines.
		 */
		case P_CENTER:
			lo_process_center_tag(context, state, tag);
			break;

		/*
		 * For plaintext there is no endtag, so this is
		 * really the last tag will we be parsing if this
		 * is a plaintext tag.
		 *
		 * Difference between these three tags are
		 * all based on what things the parser allows to
		 * be tags while inside them.
		 */
		case P_PREFORMAT:
		case P_PLAIN_PIECE:
		case P_PLAIN_TEXT:
			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;
				PA_Block buff;

				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 2, FALSE);

				if ((tag->type == P_PLAIN_PIECE)||
					(tag->type == P_PLAIN_TEXT))
				{
					state->allow_amp_escapes = FALSE;
				}

				state->preformatted = PRE_TEXT_YES;
				FE_BeginPreSection(context);

				/*
				 * Special WRAP attribute of the PRE tag
				 * to make wrapped pre sections.
				 */
				if (tag->type == P_PREFORMAT)
				{
					buff = lo_FetchParamValue(context, tag,
							PARAM_WRAP);
					if (buff != NULL)
					{
						state->preformatted =
							PRE_TEXT_WRAP;
						PA_FREE(buff);
					}

					/*
					 * Wrap at a certain column.
					 */
					buff = lo_FetchParamValue(context, tag,
							PARAM_COLS);
					if (buff != NULL)
					{
						char * str;
						int32 val;
						
						PA_LOCK(str, char *, buff);
						val = XP_ATOI(str);
						if (val < 0)
						{
							val = 0;
						}

						state->preformat_cols = val;
						state->preformatted =
							PRE_TEXT_COLS;
						PA_FREE(buff);
					}
					
					/*
					 * Special TABSTOP attribute of the PRE tag
					 * to set the tab stop width.
					 */
					buff = lo_FetchParamValue(context, tag,
							PARAM_TABSTOP);
					if (buff != NULL)
					{
						char * str;
						int32 val;
						
						PA_LOCK(str, char *, buff);
						val = XP_ATOI(str);
						
						/*
						 * Note that I made a tabwidth of 0 be an
						 * illegal value. lo_PreformatedText divides
						 * with tab_stop.
						 */
						if ( val <= 0 )
						{
							val = DEF_TAB_WIDTH;
						}
						state->tab_stop = val;
						PA_FREE(buff);
					}
				}

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);

				/*
				 * Allow <PRE VARIABLE> to create a variable
				 * width font preformatted section.  This
				 * is only to be used internally for 
				 * mail and news in Netscape 2.0 and greater.
				 */
				buff = lo_FetchParamValue(context, tag, PARAM_VARIABLE);
				if ((tag->type == P_PREFORMAT)&&(buff != NULL))
				{
					tmp_attr.fontmask &= (~(LO_FONT_FIXED));
				}
				else
				{
					tmp_attr.fontmask |= LO_FONT_FIXED;
				}
				/*
				 * If VARIABLE attribute was there, free
				 * the value buffer.
				 */
				if (buff != NULL)
				{
					PA_FREE(buff);
				}

				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);

				state->preformat_cols = 0;
				state->preformatted = PRE_TEXT_NO;
				state->allow_amp_escapes = TRUE;
				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 2, FALSE);
				FE_EndPreSection(context);
			}
			break;

		/*
		 * Historic text type.  Paragraph break, font size change
		 * and font set to fixed.  Was supposed to support
		 * lineprinter listings if you can believe that!
		 */
		case P_LISTING_TEXT:
			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;

				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 2, FALSE);

				state->preformatted = PRE_TEXT_YES;
				FE_BeginPreSection(context);

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				tmp_attr.fontmask |= LO_FONT_FIXED;
				tmp_attr.size = DEFAULT_BASE_FONT_SIZE - 1;
				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);

				state->preformatted = PRE_TEXT_NO;
				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 2, FALSE);
				FE_EndPreSection(context);
			}
			break;

		/*
		 * Another historic tag.  Break a line, and switch to italic.
		 */
		case P_ADDRESS:
			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;

				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 1, FALSE);

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				tmp_attr.fontmask |= LO_FONT_ITALIC;
				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);

				lo_SetLineBreakState(context, state, FALSE,
					LO_LINEFEED_BREAK_PARAGRAPH, 1, FALSE);
			}
			break;

		/*
		 * Subscript.  Move down so the middle of the ascent
		 * of the new text aligns with the baseline of the old.
		 */
		case P_SUB:
			if (state->font_stack != NULL)
			{
				PA_Block buff;
				char *str;
				LO_TextStruct tmp_text;
				LO_TextInfo text_info;

				if (tag->is_end == FALSE)
				{
					LO_TextAttr *old_attr;
					LO_TextAttr *attr;
					intn new_size;

					old_attr = state->font_stack->text_attr;
					lo_CopyTextAttr(old_attr, &tmp_attr);
					new_size = LO_ChangeFontSize(tmp_attr.size,
								"-1");
					tmp_attr.size = new_size;
					attr = lo_FetchTextAttr(state,
						&tmp_attr);

					lo_PushFont(state, tag->type, attr);
				}

				/*
				 * All this work is to get the text_info
				 * filled in for the current font in the font
				 * stack. Yuck, there must be a better way.
				 */
				memset (&tmp_text, 0, sizeof (tmp_text));
				buff = PA_ALLOC(1);
				if (buff == NULL)
				{
					state->top_state->out_of_memory = TRUE;
					LO_UnlockLayout();
					return;
				}
				PA_LOCK(str, char *, buff);
				str[0] = ' ';
				PA_UNLOCK(buff);
				tmp_text.text = buff;
				tmp_text.text_len = 1;
				tmp_text.text_attr =
					state->font_stack->text_attr;
				FE_GetTextInfo(context, &tmp_text, &text_info);
				PA_FREE(buff);

				if (tag->is_end == FALSE)
				{
					state->baseline +=
						(text_info.ascent / 2);
				}
				else
				{
					state->baseline -=
						(text_info.ascent / 2);

					lo_PopFont(state, tag->type);
				}
			}
			break;

		/*
		 * Superscript.  Move up so the baseline of the new text
		 * is raised above the baseline of the old by 1/2 the
		 * ascent of the new text.
		 */
		case P_SUPER:
			if (state->font_stack != NULL)
			{
				PA_Block buff;
				char *str;
				LO_TextStruct tmp_text;
				LO_TextInfo text_info;

				if (tag->is_end == FALSE)
				{
					LO_TextAttr *old_attr;
					LO_TextAttr *attr;
					intn new_size;

					old_attr = state->font_stack->text_attr;
					lo_CopyTextAttr(old_attr, &tmp_attr);
					new_size = LO_ChangeFontSize(tmp_attr.size,
								"-1");
					tmp_attr.size = new_size;
					attr = lo_FetchTextAttr(state,
						&tmp_attr);

					lo_PushFont(state, tag->type, attr);
				}

				/*
				 * All this work is to get the text_info
				 * filled in for the current font in the font
				 * stack. Yuck, there must be a better way.
				 */
				memset (&tmp_text, 0, sizeof (tmp_text));
				buff = PA_ALLOC(1);
				if (buff == NULL)
				{
					state->top_state->out_of_memory = TRUE;
					LO_UnlockLayout();
					return;
				}
				PA_LOCK(str, char *, buff);
				str[0] = ' ';
				PA_UNLOCK(buff);
				tmp_text.text = buff;
				tmp_text.text_len = 1;
				tmp_text.text_attr =
					state->font_stack->text_attr;
				FE_GetTextInfo(context, &tmp_text, &text_info);
				PA_FREE(buff);

				if (tag->is_end == FALSE)
				{
					state->baseline -=
						(text_info.ascent / 2);
				}
				else
				{
					state->baseline +=
						(text_info.ascent / 2);

					lo_PopFont(state, tag->type);
				}
			}
			break;

		/*
		 * Change the base font size that relative font size changes
		 * are figured from.
		 */
		case P_BASEFONT:
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;
				PA_Block buff;
				intn new_size;
				char *size_str;
				lo_FontStack *fptr;

				buff = lo_FetchParamValue(context, tag, PARAM_SIZE);
				if (buff != NULL)
				{
					PA_LOCK(size_str, char *, buff);
					new_size = LO_ChangeFontSize(
						state->base_font_size,
						size_str);
					PA_UNLOCK(buff);
					PA_FREE(buff);
				}
				else
				{
					new_size = DEFAULT_BASE_FONT_SIZE;
				}
				state->base_font_size = new_size;

				fptr = state->font_stack;
				/*
				 * If the current font is the basefont
				 * we are changing the current font size.
				 */
				if (fptr->tag_type == P_UNKNOWN)
				{
					/*
					 * Flush all current text before
					 * changing the font size.
					 */
					lo_FlushTextBlock(context, state);
				}

				/*
				 * Traverse the font stack to the base font
				 * entry.
				 */
				while (fptr->tag_type != P_UNKNOWN)
				{
					fptr = fptr->next;
				}

				/*
				 * Copy the old base entry, change its
				 * size, and stuff the new one in its place
				 */
				old_attr = fptr->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				tmp_attr.size = state->base_font_size;
				attr = lo_FetchTextAttr(state, &tmp_attr);
				if (attr != NULL)
				{
					fptr->text_attr = attr;
				}
			}
			break;


		/*
		 * Change font, currently only lets you change size.
		 * Now let you change color.
		 * Now let you change FACE.
		 */
		case P_FONT:
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;
				PA_Block buff;
				intn new_size;
				uint16 new_point_size;
				uint16 new_font_weight;
				char *size_str;
				char *str;
				char *new_face;
				Bool has_face;
				Bool has_size;
				Bool has_point_size;
				Bool has_font_weight = FALSE;
				Bool new_colors;
				uint8 red, green, blue;

				new_size = state->base_font_size;
				has_size = FALSE;
				has_point_size = FALSE;
				has_font_weight = FALSE;
				has_face = FALSE;
				buff = lo_FetchParamValue(context, tag, PARAM_SIZE);
				if (buff != NULL)
				{
					PA_LOCK(size_str, char *, buff);
					new_size = LO_ChangeFontSize(
						state->base_font_size,
						size_str);
					PA_UNLOCK(buff);
					PA_FREE(buff);
					has_size = TRUE;
				}

				buff = lo_FetchParamValue(context, tag, PARAM_POINT_SIZE);
				if (buff != NULL)
				{
					PA_LOCK(size_str, char *, buff);
					new_point_size = LO_ChangePointSize(
						DEFAULT_BASE_POINT_SIZE,
						size_str);
					PA_UNLOCK(buff);
					PA_FREE(buff);
					has_point_size = TRUE;
				}

				buff = lo_FetchParamValue(context, tag, PARAM_FONT_WEIGHT);
				if (buff != NULL)
				{
					PA_LOCK(size_str, char *, buff);
					new_font_weight = LO_ChangeFontOrPointSize(
						DEFAULT_BASE_FONT_WEIGHT,
						size_str,
						MIN_FONT_WEIGHT,
						MAX_FONT_WEIGHT);

					/* normalize 100, 200, ... 900 */
					new_font_weight = new_font_weight - (new_font_weight % 100);

					PA_UNLOCK(buff);
					PA_FREE(buff);
					has_font_weight = TRUE;
				}

				/*
				 * For backwards compatibility, a font
				 * tag with NO attributes will reset the
				 * font size to the base size.
				 */
				if (PA_TagHasParams(tag) == FALSE)
				{
					new_size = state->base_font_size;
					has_size = TRUE;
				}

				new_colors = FALSE;
				buff = lo_FetchParamValue(context, tag, PARAM_COLOR);
				if (buff != NULL)
				{
				    PA_LOCK(str, char *, buff);
				    LO_ParseRGB(str, &red, &green, &blue);
				    PA_UNLOCK(buff);
				    PA_FREE(buff);
				    new_colors = TRUE;
				}

				if (lo_face_attribute())
				{
					buff = lo_FetchParamValue(context, tag,
							PARAM_FACE);
					new_face = NULL;
					if (buff != NULL)
					{
						PA_LOCK(str, char *, buff);
						new_face = lo_FetchFontFace(context, state,
								str);
						PA_UNLOCK(buff);
						PA_FREE(buff);
						has_face = TRUE;
					}
				}

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);

				if (has_size != FALSE)
				{
					tmp_attr.size = new_size;
				}

				if (has_point_size)
					tmp_attr.point_size = (double)new_point_size;

				if (has_font_weight)
					tmp_attr.font_weight = new_font_weight;

				if (new_colors != FALSE)
				{
				    tmp_attr.fg.red = red;
				    tmp_attr.fg.green = green;
				    tmp_attr.fg.blue = blue;
				}

				if (has_face != FALSE)
				{
				    tmp_attr.font_face = new_face;
				}

				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);
			}
			break;

		/*
		 * Change font to bigger than current font.
		 */
		case P_BIG:
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;
				intn new_size;

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				new_size = LO_ChangeFontSize(tmp_attr.size, "+1");
				tmp_attr.size = new_size;
				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);
			}
			break;

		/*
		 * Change font to smaller than current font.
		 */
		case P_SMALL:
			if (tag->is_end == FALSE)
			{
				LO_TextAttr *old_attr;
				LO_TextAttr *attr;
				intn new_size;

				old_attr = state->font_stack->text_attr;
				lo_CopyTextAttr(old_attr, &tmp_attr);
				new_size = LO_ChangeFontSize(tmp_attr.size, "-1");
				tmp_attr.size = new_size;
				attr = lo_FetchTextAttr(state, &tmp_attr);

				lo_PushFont(state, tag->type, attr);
			}
			else
			{
				lo_PopFont(state, tag->type);
			}
			break;

		/*
		 * Change the absolute URL that describes where this
		 * docuemtn came from for all following
		 * relative URLs.
		 */
		case P_BASE:
			{
				PA_Block buff;
				char *url;
				char *target;

				buff = lo_FetchParamValue(context, tag, PARAM_HREF);
				if (buff != NULL)
				{
					PA_LOCK(url, char *, buff);
					if (url != NULL)
					{
					    lo_StripTextWhitespace(
							url, XP_STRLEN(url));
					}
                    lo_SetBaseUrl(state->top_state, url, FALSE);
					PA_UNLOCK(buff);
					PA_FREE(buff);
				}

				buff = lo_FetchParamValue(context, tag, PARAM_TARGET);
				if (buff != NULL)
				{
					PA_LOCK(target, char *, buff);
					if (target != NULL)
					{
					    lo_StripTextWhitespace(
						target, XP_STRLEN(target));
					}
				        if (lo_IsValidTarget(target) == FALSE)
					{
					    PA_UNLOCK(buff);
					    PA_FREE(buff);
#ifdef XP_OS2_FIX /*trap on double free of buff...*/
						buff = NULL;
#endif
					    target = NULL;
					}
					if (state->top_state->base_target !=
						NULL)
					{
					    XP_FREE(
						state->top_state->base_target);
					    state->top_state->base_target =NULL;
					}
					if (target != NULL)
					{
					    state->top_state->base_target =
							XP_STRDUP(target);
					}
					PA_UNLOCK(buff);
					PA_FREE(buff);
				}
			}
			break;

		/*
		 * Begin an anchor.  Change font colors if
		 * there is an HREF here.  Make the HREF absolute
		 * based on the base url.  Check name in case we
		 * are jumping to a named anchor inside this document.
		 */
		case P_ANCHOR:
			/* HTML 4: an A with SHAPE/COORDS inside a MAP is
			 * also one of the map's areas. */
			if ((tag->is_end == FALSE)&&
			    (state->top_state->current_map != NULL))
			{
				PA_Block coords, shape;
				Bool is_area = FALSE;

				coords = lo_FetchParamValue(context, tag,
						PARAM_COORDS);
				shape = lo_FetchParamValue(context, tag,
						PARAM_SHAPE);
				if (coords != NULL)
				{
					is_area = TRUE;
				}
				else if (shape != NULL)
				{
					char *s;

					PA_LOCK(s, char *, shape);
					is_area = pa_TagEqual(
						S_AREA_SHAPE_DEFAULT, s);
					PA_UNLOCK(shape);
				}
				if (coords != NULL)
				{
					PA_FREE(coords);
				}
				if (shape != NULL)
				{
					PA_FREE(shape);
				}
				if (is_area != FALSE)
				{
					lo_BeginMapArea(context, state, tag);
				}
			}
			lo_process_anchor_tag(context, state, tag);
			if (state->top_state->out_of_memory != FALSE)
			{
				LO_UnlockLayout();
				return;
			}
			break;

		/*
		 * Insert a wordbreak.  Allows layout to break a line
		 * at this location in case it needs to.
		 */
		case P_WORDBREAK:
			lo_InsertWordBreak(context, state);
			break;

		/*
		 * All text inside these tags must be considered one
		 * word, and not broken (unless there is a word break
		 * in there).
		 */
		case P_NOBREAK:
			if (tag->is_end == FALSE)
			{
				state->breakable = FALSE;
			}
			else
			{
				state->breakable = TRUE;
			}
			break;

		/*
		 * spacer element to move stuff around
		 */
		case P_SPACER:
			if (tag->is_end == FALSE && !state->hide_content)
			{
				lo_ProcessSpacerTag(context, state, tag);
			}
			break;

		case P_MULTICOLUMN:
			lo_process_multicolumn_tag(context, state, tag);
			break;

		case P_LAYER:
        case P_ILAYER:

			if(state->hide_content)
			{
				break;  /* skip layer */
            }
			else if (tag->is_end == FALSE)
			{
                /* Can't have a layer inside a form */
                if (state->top_state->in_form != FALSE)
                {
                    lo_EndForm(context, state);
                    lo_SetSoftLineBreakState(context, state, FALSE, 2);
                }

				lo_BeginLayerTag(context, state, tag);
			}
			else
			{
   			    /* Don't close blocks unless they were opened in this scope. */
				if (state->layer_nest_level > 0)
				{
					lo_EndLayerTag(context, state, tag);
				}
			}
			break;

		/*
		 * Break the current line.
		 * Optionally break furthur down to get past floating
		 * elements in the margins.
		 */
		case P_LINEBREAK:
		  
		  {
			uint8 clear_type = LO_CLEAR_NONE;

			if(state->hide_content)
				break;  /* skip the whole tag */

			{
			    PA_Block buff;

			    buff = lo_FetchParamValue(context, tag, PARAM_CLEAR);
			    if (buff != NULL)
			    {
				char *clear_str;

				PA_LOCK(clear_str, char *, buff);
				if (pa_TagEqual("left", clear_str))
				{
				  clear_type = LO_CLEAR_TO_LEFT;
				}
				else if (pa_TagEqual("right", clear_str))
				{
				  clear_type = LO_CLEAR_TO_RIGHT;
				}
				else if (pa_TagEqual("all", clear_str) ||
					 pa_TagEqual("both", clear_str))
				{
				  clear_type = LO_CLEAR_TO_BOTH;
				}
				else
				{
				  /* "none", and the default  */
				  clear_type = LO_CLEAR_NONE;
				}
				PA_UNLOCK(buff);
				PA_FREE(buff);
			    }
			}

			/*
			 * <br> tag diabled in preformatted text
			 */
#ifdef EDITOR
			if (state->preformatted != PRE_TEXT_NO && !EDT_IS_EDITOR(context))
#else
			if (state->preformatted != PRE_TEXT_NO)
#endif
			{
				lo_SetSoftLineBreakState(context, state, FALSE, 1);
				break;
			}
			lo_HardLineBreakWithClearType(context, state, clear_type, FALSE);
#ifdef EDITOR
			/* editor hack.  Make breaks always do something. */
			if ( EDT_IS_EDITOR(context) ) {
				state->linefeed_state = 0;
            }
#endif

			/*
			 * Place floats from the line just ended first, so
			 * the clear moves below them instead of over them.
			 */
			if (clear_type != LO_CLEAR_NONE)
			{
				lo_FindLineMargins(context, state, TRUE);
			}
			switch(clear_type) 
			  {
			  case LO_CLEAR_TO_LEFT:
				lo_ClearToLeftMargin(context, state);
				break;
			  case LO_CLEAR_TO_RIGHT:
				lo_ClearToRightMargin(context, state);
				break;
			  case LO_CLEAR_TO_ALL:
			  case LO_CLEAR_TO_BOTH:
				lo_ClearToBothMargins(context, state);
				break;
			  case LO_CLEAR_NONE:
			  default:
				break;
			}
			/*
			 * Reset the margins properly in case
			 * we are inside a list.
			 */
			lo_FindLineMargins(context, state, TRUE);
			state->x = state->left_margin;
			
			break;
		  }

		/*
		 * The head tag.  The tag is supposed to be a container
		 * for the head of the HTML document.
		 * We use it to try and detect when we should
		 * suppress the content of unknown head tags.
		 */
		case P_HEAD:
			/*
			 * The end HEAD tags defines the end of
			 * the HEAD section of the HTML
			 */
			if (tag->is_end != FALSE)
			{
				state->top_state->in_head = FALSE;
			}
			break;

		/*
		 * The body tag.  The tag is supposed to be a container
		 * for the body of the HTML document.
		 * Right now we are just using it to specify
		 * the document qualities and colors.
		 */
		case P_BODY:
			/*
			 * The start of BODY definitely ends
			 * the HEAD section of the HTML and starts the BODY.
			 * Later bodies are processed too, to pick up
			 * attributes the first body didn't set.
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;
			lo_ProcessBodyTag(context, state, tag);
			break;

		/*
		 * The colormap tag.  This is used to specify the colormap
		 * to be used by all the images on this page.
		 */
		case P_COLORMAP:
			if ((tag->is_end == FALSE)&&
				(state->end_last_line == NULL))
			{
				PA_Block buff;
				char *str;
				char *image_url;

				image_url = NULL;
				buff = lo_FetchParamValue(context, tag, PARAM_SRC);
				if (buff != NULL)
				{
					PA_LOCK(str, char *, buff);
					if (str != NULL)
					{
						lo_StripTextWhitespace(
							str, XP_STRLEN(str));
					}
					image_url = NET_MakeAbsoluteURL(
						state->top_state->base_url,str);
					PA_UNLOCK(buff);
					PA_FREE(buff);
				}
#ifndef M12N                    /* XXXM12N Fix me.  Colormap tag has yet to
                                   implemented. */
				(void)IL_ColormapTag(image_url, context);
#endif /* M12N */
				if (image_url != NULL)
				{
					XP_FREE(image_url);
				}
			}
			break;

		/*
		 * The meta tag.  This tag can only appear in the
		 * head of the document.
		 * It overrides HTTP headers sent by the
		 * web server that served this document.
		 * If URLStruct somehow became NULL, META must
		 * be ignored.
		 */
		case P_META:
			/* A refresh is the document's, not netlib's: it counts
			 * even after netlib has finished (layout held up by a
			 * style sheet), when nurl is gone. */
			if ((tag->is_end == FALSE)&&
				lo_MetaRefresh(context, state, tag))
			{
				break;
			}
			if ((tag->is_end == FALSE)&&
				/* (state->end_last_line == NULL)&& allow in head */
				(state->top_state->nurl != NULL))
			{
				PA_Block buff;
				PA_Block buff2;
				PA_Block buff3;
				char *name;
				char *value;
				char *link_ptr;

				buff = lo_FetchParamValue(context, tag, "rel");
				if (buff != NULL)
				{
					char *rel_val = (char*)buff;
					
					/* try and fetch the src */
					buff2 = lo_FetchParamValue(context, tag, PARAM_SRC);
					if (buff2 != NULL)
					{
						if(!strcasecomp(rel_val, "SMALL_BOOKMARK_ICON"))
						{
							state->top_state->small_bm_icon =
								 NET_MakeAbsoluteURL(state->top_state->base_url, 
												  rel_val);
						}
						else if(!strcasecomp(rel_val, "LARGE_BOOKMARK_ICON"))
						{
							state->top_state->large_bm_icon =
								 NET_MakeAbsoluteURL(state->top_state->base_url, 
												  rel_val);
						}

						PA_FREE(buff2);
					}

					PA_FREE(buff);
	
				}

				buff = lo_FetchParamValue(context, tag,
					PARAM_HTTP_EQUIV);
				if (buff != NULL)
				{
				    /*
				     * Lou needs a colon on the end of
				     * the name.
				     */
				    PA_LOCK(link_ptr, char *, buff);
				    buff3 = PA_ALLOC(XP_STRLEN(link_ptr) + 2);
				    if (buff3 != NULL)
				    {
					PA_LOCK(name, char *, buff3);
					XP_STRCPY(name, link_ptr);
					XP_STRCAT(name, ":");
					PA_UNLOCK(buff);
					PA_FREE(buff);

					buff2 = lo_FetchParamValue(context, tag,
						PARAM_CONTENT);
					if (buff2 != NULL)
					{
						PA_LOCK(value, char *, buff2);
						NET_ParseMimeHeader(
							FO_PRESENT,
							context,
							state->top_state->nurl,
							name, value, FALSE);
						PA_UNLOCK(buff2);
						PA_FREE(buff2);
						if (INTL_GetCSIRelayoutFlag(c) == METACHARSET_REQUESTRELAYOUT)
						{
							INTL_SetCSIRelayoutFlag(c, METACHARSET_FORCERELAYOUT);
							INTL_Relayout(context);
						}

					}
					PA_UNLOCK(buff3);
					PA_FREE(buff3);
				    }
				    else
				    {
					PA_UNLOCK(buff);
					PA_FREE(buff);
				    }
				}
			}
			break;

		/*
		 * The hype tag is just for fun.
		 * It only effects the UNIX version
		 * which can affor to have a sound file
		 * compiled into the binary.
		 */
		case P_HYPE:
#if defined(XP_UNIX) || defined(XP_MAC)
			if (tag->is_end == FALSE && !state->hide_content)
			{
			    PA_Tag tmp_tag;
			    PA_Block buff;
			    PA_Block abuff;
			    LO_AnchorData *hold_current_anchor;
			    LO_AnchorData *hype_anchor;
			    char *str;

			    /*
			     * Try to allocate the hype anchor as if we
			     * were inside:
			     * <A HREF="HYPE_ANCHOR">
			     * Save the real current anchor to restore later
			     */
			    hype_anchor = NULL;
			    abuff = PA_ALLOC(XP_STRLEN(HYPE_ANCHOR) + 1);
			    if (abuff != NULL)
			    {
				hype_anchor = lo_NewAnchor(state, NULL, NULL);
				if (hype_anchor == NULL)
				{
				    PA_FREE(abuff);
				    abuff = NULL;
				}
				else
				{
				    PA_LOCK(str, char *, abuff);
				    XP_STRCPY(str, HYPE_ANCHOR);
				    PA_UNLOCK(abuff);

				    hype_anchor->anchor = abuff;
				    hype_anchor->target = NULL;

				    /*
				     * Add this url's block to the list
				     * of all allocated urls so we can free
				     * it later.
				     */
				    lo_AddToUrlList(context, state,
					hype_anchor);
				    if (state->top_state->out_of_memory !=FALSE)
				    {
					PA_FREE(abuff);
					XP_DELETE(hype_anchor);
					LO_UnlockLayout();
					return;
				    }
				}
			    }
			    hold_current_anchor = state->current_anchor;
			    state->current_anchor = hype_anchor;

			    /*
			     * If we have the memory, create a fake image
			     * tag to replace the <HYPE> tag and process it.
			     */
			    buff = PA_ALLOC(XP_STRLEN(HYPE_TAG_BECOMES)+1);
			    if (buff != NULL)
			    {

				PA_LOCK(str, char *, buff);
				XP_STRCPY(str, HYPE_TAG_BECOMES);
				PA_UNLOCK(buff);

				tmp_tag.type = P_IMAGE;
				tmp_tag.is_end = FALSE;
				tmp_tag.newline_count = tag->newline_count;
				tmp_tag.data = buff;
				tmp_tag.data_len = XP_STRLEN(HYPE_TAG_BECOMES);
				tmp_tag.true_len = 0;
				tmp_tag.lo_data = NULL;
				tmp_tag.next = NULL;
				lo_FormatImage(context, state, &tmp_tag);
				PA_FREE(buff);
			    }

			    /*
			     * Restore the proper current_anchor.
			     */
			    state->current_anchor = hold_current_anchor;
			}
#endif /* XP_UNIX */
			break;

		/*
		 * Insert a horizontal rule element.
		 * They always take up an entire line.
		 */
		case P_HRULE:
			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}

			/*
			 * HR now does alignment the same as P, H?, and DIV.
			 * Ignore </hr>.
			 */
			if (tag->is_end == FALSE && !state->hide_content)
			{
				lo_SetSoftLineBreakState(context, state, FALSE, 1);

				lo_HorizontalRule(context, state, tag);
			}
			break;

		/*
		 * Experimental!  May be used to implement TABLES
		 */
		case P_CELL:
			break;

		/*
		 * The start of a caption in a table
		 */
		case P_CAPTION:
			if(!state->hide_content)
				lo_process_caption_tag(context, state, tag);
			break;

		/*
		 * The start of a header or data cell
		 * in a row in a table
		 */
		case P_TABLE_HEADER:
		case P_TABLE_DATA:
			if(!state->hide_content)
				lo_process_table_cell_tag(context, state, tag);
			break;

		/*
		 * The start of a row in a table
		 */
		case P_TABLE_ROW:
			if(!state->hide_content)
				lo_process_table_row_tag(context, state, tag);
			break;

		case P_THEAD:
		case P_TBODY:
		case P_TFOOT:
			if(!state->hide_content)
				lo_process_table_section_tag(context, state, tag);
			break;

		case P_COLGROUP:
		case P_COL:
			if(!state->hide_content && state->current_table != NULL)
				lo_ProcessTableColumnTag(context, state->current_table, tag);
			break;

		/*
		 * The start of a table.  Since this can cause the 
		 *   destruction of elements that others may be holding
		 *   pointers to, make sure they are out of their critical
		 *   sections before starting to layout the table
		 */
		case P_TABLE:
			if(!state->hide_content)
				lo_process_table_tag(context, state, tag);
			break;

		/*
		 * Experimental!  Everything in these tags is a complete
		 * separate sub document, it should be formatted, and the
		 * resulting entire document placed just like an image.
		 */
		case P_SUBDOC:
			break;

		/*
		 * The front end has no child windows, so FRAMESET is
		 * ignored (its NOFRAMES content shows) and each FRAME or
		 * IFRAME becomes a link to its page.
		 */
		case P_GRID_CELL:
		case P_IFRAME:
			if (tag->is_end == FALSE)
			{
				lo_frame_link(context, state, tag);
			}
			break;

		/*
		 * Begin a map.  Maps define area in client-side
		 * image maps.
		 */
		case P_MAP:
			if ((tag->is_end == FALSE)&&
			    (state->top_state->current_map == NULL))
			{
				lo_BeginMap(context, state, tag);
			}
			else if ((tag->is_end != FALSE)&&
				 (state->top_state->current_map != NULL))
			{
				lo_MapRec *map;

				map = state->top_state->current_map;
				state->top_state->current_map = NULL;
				lo_EndMap(context, state, map);
			}
			break;

		/*
		 * An area definition, can only happen inside a MAP
		 * definition for a client-side image map.
		 */
		case P_AREA:
			if ((state->top_state->current_map != NULL)&&
				(tag->is_end == FALSE))
			{
				lo_BeginMapArea(context, state, tag);
			}
			break;

		/*
		 * Shortcut and old historic tag to auto-place
		 * a simple single item query form.
		 */
		case P_INDEX:
			/*
			 * No forms in the scrolling document
			 * hack
			 */
			if (state->top_state->scrolling_doc != FALSE)
			{
				break;
			}

			if ((tag->is_end == FALSE)&&
				(lo_InImplicitForm(state) != FALSE))
			{
				lo_EndForm(context, state);
			}
			if ((tag->is_end == FALSE)&&
				(state->top_state->in_form == FALSE))
			{
				if (state->in_paragraph != FALSE)
				{
					lo_CloseParagraph(context, &state, tag, 2);
				}
				if(!state->hide_content)
					lo_ProcessIsIndexTag(context, state, tag);
			}
			break;

		/*
		 * Begin a form.
		 * Form cannot be nested!
		 */
		case P_FORM:
#if defined(SingleSignon)
                        /* Notify the signon module of the new form */
                        SI_StartOfForm();
#endif
			/*
			 * No forms in the scrolling document
			 * hack
			 */
			if (state->top_state->scrolling_doc != FALSE)
			{
				break;
			}

			/*
			 * A FORM ends the implicit form of the controls
			 * before it; a stray end tag leaves it open.
			 */
			if (lo_InImplicitForm(state) != FALSE)
			{
				if (tag->is_end != FALSE)
				{
					break;
				}
				lo_EndForm(context, state);
			}
			if (tag->is_end != FALSE &&
				state->top_state->in_form != FALSE &&
				state->text_divert == P_BUTTON)
			{
				lo_EndButtonTag(context, state);
				state->line_buf_len = 0;
				state->text_divert = P_UNKNOWN;
			}
			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			if (tag->is_end == FALSE)
			{
				/*
				 * Sorry, no nested forms
				 */
				if (state->top_state->in_form == FALSE)
				{
					lo_SetLineBreakState(context, state, FALSE,
										 LO_LINEFEED_BREAK_HARD, 2, FALSE);

					lo_BeginForm(context, state, tag);
				}
			}
			else if (state->top_state->in_form != FALSE)
			{
				lo_EndLabel(state);
				lo_EndForm(context, state);
				lo_SetLineBreakState(context, state, FALSE,
									 LO_LINEFEED_BREAK_HARD, 2, FALSE);
			}
			break;

		/*
		 * Deceptive simple form element tag.  Can only be inside a
		 * form.  Really multiplies into one of many possible
		 * input elements.
		 */
		case P_INPUT:
			/* Under display:none too: the field isn't shown, but it
			 * is still in its form, as in current browsers. */
			if (tag->is_end == FALSE)
			{
				lo_BeginImplicitForm(state);
				if (state->top_state->in_form != FALSE)
					lo_ProcessInputTag(context, state, tag);
			}
			break;

		/*
		 * HTML 4 BUTTON: its content is the label.
		 */
		case P_BUTTON:
			if (tag->is_end == FALSE && !state->hide_content)
			{
				lo_BeginImplicitForm(state);
			}
			if (state->top_state->in_form != FALSE
				&& !state->hide_content)
			{
			    if (tag->is_end == FALSE)
			    {
				if (state->text_divert == P_BUTTON)
				{
				    lo_EndButtonTag(context, state);
				}
				else if (state->text_divert != P_UNKNOWN &&
					state->text_divert != P_TEXT)
				{
				    break;
				}
				lo_FlushTextBlock(context, state);
				state->line_buf_len = 0;
				state->text_divert = P_BUTTON;
				lo_BeginButtonTag(context, state, tag);
			    }
			    else if (state->text_divert == P_BUTTON)
			    {
				lo_EndButtonTag(context, state);
				state->line_buf_len = 0;
				state->text_divert = P_UNKNOWN;
			    }
			}
			break;

		/*
		 * A multi-line text input form element.  It encloses text
		 * that will be its default text.
		 */
		case P_TEXTAREA:
			if (tag->is_end == FALSE && !state->hide_content)
			{
				lo_BeginImplicitForm(state);
			}
			if (state->top_state->in_form != FALSE
				&& !state->hide_content)
			{
			    if (tag->is_end == FALSE)
			    {
				lo_FlushTextBlock(context, state);

				state->line_buf_len = 0;
				state->text_divert = tag->type;
				lo_BeginTextareaTag(context, state, tag);
			    }
			    else if (state->text_divert == tag->type)
			    {
				PA_Block buff;
				int32 len;
				int32 new_len;

				if (state->line_buf_len != 0)
				{
				    PA_LOCK(tptr2, char *,
					state->line_buf);
				    /*
				     * Don't do this, they were already
				     * expanded by the parser.
				    (void)pa_ExpandEscapes(tptr2,
					state->line_buf_len, &len, TRUE);
				     */
				    len = state->line_buf_len;
				    buff = lo_ConvertToFELinebreaks(tptr2, len,
						&new_len);
				    PA_UNLOCK(state->line_buf);
				}
				else
				{
				    buff = NULL;
				    new_len = 0;
				}
				lo_EndTextareaTag(context, state, buff);
				state->line_buf_len = 0;
				state->text_divert = P_UNKNOWN;
			    }
			}
			break;

		/*
		 * Option tag can only occur inside a select inside a form
		 */
		case P_OPTION:
			/*
			 * Select tags only inside an open select
			 * in an open form.
			 */
			if ((state->top_state->in_form != FALSE)&&
				(tag->is_end == FALSE)&&
				(state->current_ele != NULL)&&
				(!state->hide_content)&&
				(state->current_ele->type == LO_FORM_ELE)&&
                                ((state->current_ele->lo_form.element_data->type
                                        == FORM_TYPE_SELECT_ONE)||
                                 (state->current_ele->lo_form.element_data->type
                                        == FORM_TYPE_SELECT_MULT)))
			{
			    if (state->text_divert == P_OPTION)
			    {
				PA_Block buff;
				int32 len;

				if (state->line_buf_len != 0)
				{
				    PA_LOCK(tptr2, char *,
					state->line_buf);
				    /*  
				     * Don't do this, they were already
				     * expanded by the parser.
				    (void)pa_ExpandEscapes(tptr2,
					state->line_buf_len, &len, TRUE);
				     */
				    len = state->line_buf_len;
				    len = lo_CleanTextWhitespace(tptr2, len);
				    buff = PA_ALLOC(len + 1);
				    if (buff != NULL)
				    {
					PA_LOCK(tptr, char *, buff);
					XP_BCOPY(tptr2, tptr, len);
					tptr[len] = '\0';
					PA_UNLOCK(buff);
				    }
				    PA_UNLOCK(state->line_buf);
				}
				else
				{
				    buff = NULL;
				    len = 0;
				}
				lo_EndOptionTag(context, state, buff);
			    }
			    state->line_buf_len = 0;
			    lo_BeginOptionTag(context, state, tag);
			    state->text_divert = tag->type;
			}
			break;

		case P_OPTGROUP:
			lo_process_optgroup_tag(context, state, tag);
			break;

		case P_LABEL:
			if (tag->is_end == FALSE)
				lo_BeginLabel(context, state, tag);
			else
				lo_EndLabel(state);
			break;

		case P_FIELDSET:
			if (state->hide_content)
				break;
			if (tag->is_end == FALSE)
				lo_begin_fieldset(context, state, tag);
			else
				lo_end_fieldset(context, state);
			break;

		case P_LEGEND:
			if (!state->hide_content)
				lo_process_legend_tag(context, state, tag);
			break;

		/*
		 * Select tag, either an option menu or a scrolled
		 * list inside a form.  Lets you chose N of Many.
		 */
		case P_SELECT:
			if ((tag->is_end == FALSE)&&
				(state->current_ele == NULL)&&
				(!state->hide_content))
			{
				lo_BeginImplicitForm(state);
			}
			if ((state->top_state->in_form != FALSE)&&
				(!state->hide_content))
			{
			    /*
			     * Because SELECT doesn't automatically flush,
			     * we must do it here if this is the start of a
			     * select.
			     */
			    if ((tag->is_end == FALSE)&&
				(state->current_ele == NULL))
			    {
				lo_FlushTextBlock(context, state);
			    }

			    if ((tag->is_end == FALSE)&&
				(state->current_ele == NULL))
			    {
				/*
				 * Don't allow text between beginning of select
				 * and beginning of first option.
				 */
			        state->text_divert = tag->type;

				lo_BeginSelectTag(context, state, tag);
			    }
			    else if ((state->current_ele != NULL)&&
				(state->current_ele->type == LO_FORM_ELE)&&
				((state->current_ele->lo_form.element_data->type
					== FORM_TYPE_SELECT_ONE)||
				 (state->current_ele->lo_form.element_data->type
					== FORM_TYPE_SELECT_MULT)))
			    {
			        if (state->text_divert == P_OPTION)
			        {
				    PA_Block buff;
				    int32 len;

				    if (state->line_buf_len != 0)
				    {
				        PA_LOCK(tptr2, char *,
					    state->line_buf);
					/*  
					 * Don't do this, they were already
					 * expanded by the parser.
				        (void)pa_ExpandEscapes(tptr2,
					    state->line_buf_len, &len, TRUE);
					 */
					len = state->line_buf_len;
				        len = lo_CleanTextWhitespace(tptr2,len);
				        buff = PA_ALLOC(len + 1);
				        if (buff != NULL)
				        {
					    PA_LOCK(tptr, char *, buff);
					    XP_BCOPY(tptr2, tptr, len);
					    tptr[len] = '\0';
					    PA_UNLOCK(buff);
				        }
				        PA_UNLOCK(state->line_buf);
				    }
				    else
				    {
				        buff = NULL;
				        len = 0;
				    }
				    lo_EndOptionTag(context, state, buff);
			        }
			        state->line_buf_len = 0;
			        state->text_divert = P_UNKNOWN;

				lo_EndSelectTag(context, state);
			    }
			}
			break;

		/*
		 * Place an embedded object.
		 * Just reserve an area of layout for that object
		 * to use as it wishes.
		 */
		case P_EMBED:
			if (tag->is_end == FALSE && !state->hide_content)
			{
				/*
				 * If we have started loading an EMBED we are
				 * out if the HEAD section of the HTML
				 * and into the BODY
				 */
				state->top_state->in_head = FALSE;
				state->top_state->in_body = TRUE;
				lo_FormatEmbed(context, state, tag);
			}
			break;

		/*
		 * KEYGEN is obsolete (HTML Living Standard): parsed as a
		 * void element, but it draws nothing and submits nothing.
		 */
		case P_KEYGEN:
			break;

		/*
		 * Process Mocha script source in a <SCRIPT LANGUAGE="Mocha">
		 * ...</SCRIPT> container.  Drop all unknown language SCRIPT
		 * contents on the floor.  Process SRC=<url> attributes for
		 * known languages.
		 */
		case P_SCRIPT:
#ifdef EDITOR
			if( EDT_IS_EDITOR( context ) )
			{
				goto process_server;
			}
#endif

			if(!state->hide_content)
				lo_ProcessScriptTag(context, state, tag, NULL);
			break;

	        case P_STYLE:
			if(!state->hide_content)
				lo_ProcessStyleTag(context, state, tag);
			break;

		case P_LINK:
			/* link tag */
            {
				PA_Block buff = lo_FetchParamValue(context, tag, PARAM_REL);
                if (buff != NULL)
				{
					if (strcasestr((char *)buff, "stylesheet"))
					{
						lo_ProcessLinkTag(context, state, tag);
					}
					else if (!strcasecomp((char *)buff, "fontdef") &&
						!state->top_state->resize_reload)
					{
						/* Webfonts */
						PA_Block buff2 = lo_FetchParamValue(context, tag, PARAM_SRC);
						char *font_url = NULL;
						char *str = NULL;

						if (buff2 != NULL)
						{
							PA_LOCK(str, char *, buff2);
							if (str != NULL)
							{
								(void) lo_StripTextWhitespace(str,
									XP_STRLEN(str));
							}
							font_url = NET_MakeAbsoluteURL(
								state->top_state->base_url, str);
							PA_UNLOCK(buff2);
							PA_FREE(buff2);
						}

						if (font_url)
						{
#ifdef WEBFONTS
							if (WF_fbu)
							{
								/* Download the webfont */
								nffbu_LoadWebfont(WF_fbu, context, font_url,
									FORCE_RELOAD_FLAG(state->top_state), NULL);
							}
#endif /* WEBFONTS */
							XP_FREE(font_url);
						}
					}
					else if (!strcasecomp((char *)buff, "sitemap"))
					{
						/* RDF sitemaps */
						PA_Block buff2 = lo_FetchParamValue(context, tag, PARAM_SRC);
                        PA_Block buff3 = lo_FetchParamValue(context, tag, PARAM_NAME);
						char *rdfURL = NULL;
						char *str = NULL;

						if (buff2 != NULL)
						{
							PA_LOCK(str, char *, buff2);
							if (str != NULL)
							{
								(void) lo_StripTextWhitespace(str,
									XP_STRLEN(str));
							}
							rdfURL = NET_MakeAbsoluteURL(
								state->top_state->base_url, str);
                            if (rdfURL)
                              {
                                XP_AddNavCenterSitemap(context, rdfURL, (char *)buff3);
                              }

							PA_UNLOCK(buff2);
							PA_FREE(buff2);
							PA_UNLOCK(buff3);
							PA_FREE(buff3);

						}

					}
					else if (!strcasecomp((char *)buff, "prefetch"))
					{
						char *prefetchURL = NULL;
						char *str;
						PA_Block buff2 = lo_FetchParamValue(context, tag, PARAM_SRC);

						if (buff2)
						{
							PA_LOCK(str, char *, buff2);
							if (str)
							{
								(void) lo_StripTextWhitespace(str, XP_STRLEN(str));
							}
							prefetchURL = NET_MakeAbsoluteURL(
									state->top_state->base_url, str);
							PA_UNLOCK(buff2);
							PA_FREE(buff2);
						}
						if (prefetchURL)
						{
							PRE_AddToList(context, prefetchURL, 1.0);
						}
					}						
						
					PA_FREE(buff);
				}
			}
			break;

		/*
		 * We were blocking on a <script> tag, while being processed
		 *   it did a document.write("something that blocked us").
		 * Now the elements in the above call are no longer blocking
		 *   us but we need to continue to block on the script tag
		 *   since it might have more output
		 */
		case P_NSCP_REBLOCK:
		    if (state->in_relayout == FALSE) 
		    {
				state->top_state->layout_blocking_element = tag->lo_data;
				XP_ASSERT(tag->newline_count == state->top_state->input_write_level);
				state->top_state->input_write_level--;
				ET_DocWriteAck(context, 0);
		    }
		    break;

		/*
		 * This is the NEW HTML-WG approved embedded JAVA
		 * application.
		 */
#if defined(OJI)
		case P_JAVA_APPLET:
			javaPlugin = NPL_FindPluginEnabledForType(JAVA_PLUGIN_MIMETYPE);

			/* If there is a JVM installed as a plugin, redirect to the object tag */
			if(javaPlugin && !state->hide_content)
			{
				if(tag->is_end == FALSE)
				{
					PA_Block buff;
					char* str;

					buff = lo_FetchParamValue(context, tag, PARAM_CODE);
					if(buff)
					{
						PA_LOCK(str, char *, buff);
						lo_AddParam(tag, "DATA", str);
						lo_AddParam(tag, "TYPE", JAVA_PLUGIN_MIMETYPE);

						PA_UNLOCK(buff);
						XP_FREE(buff);

						tag->type = P_OBJECT;
						lo_ProcessObjectTag(context, state, tag, FALSE);
					}
				}
				else
				{
					tag->type = P_OBJECT;
					lo_ProcessObjectTag(context, state, tag, FALSE);
				}
				
				XP_FREE(javaPlugin);	

			}
			break;

#elif defined(JAVA)
		case P_JAVA_APPLET:
		    /*
		     * If the user has disabled Java, act like it we don't
		     * understand the APPLET tag.
		     */
		    if (!state->hide_content && LJ_GetJavaEnabled() != FALSE)
		    {
			if (tag->is_end == FALSE)
			{
			    /*
			     * If we open a new java applet without closing
			     * an old one, force a close of the old one
			     * first.
			     * Now open the new java applet.
			     */
			    if (state->current_java != NULL)
			    {
				lo_CloseJavaApp(context, state,
						state->current_java);
				state->current_java = NULL;

				lo_FormatJavaApp(context, state, tag);
			    }
			    /*
			     * Else this is a new java applet, open it.
			     */
			    else
			    {
				/*
				 * If we have started loading an APPLET we are
				 * out if the HEAD section of the HTML
				 * and into the BODY
				 */
				state->top_state->in_head = FALSE;
				state->top_state->in_body = TRUE;
				
				lo_FormatJavaApp(context, state, tag);
			    }
			}
			else
			{
			    /*
			     * Only close a java app if it exists.
			     */
			    if (state->current_java != NULL)
			    {
				lo_CloseJavaApp(context, state,
						state->current_java);
				state->current_java = NULL;
			    }
			}
		    }
			break;
#endif /* JAVA */

		case P_OBJECT:
			if(!state->hide_content)
				lo_ProcessObjectTag(context, state, tag, FALSE);
			break;

		case P_PARAM:
			if(!state->hide_content)
				lo_ProcessParamTag(context, state, tag, FALSE);
			break;

		/*
		 * Place an image.  Special because if layout of all
		 * other tags was blocked, image tags are still
		 * partially processed at that time.
		 */
		case P_IMAGE:
		case P_NEW_IMAGE:
			if (tag->is_end == FALSE && !state->hide_content)
			{
				/*
				 * If we have started loading an IMAGE we are
				 * out if the HEAD section of the HTML
				 * and into the BODY
				 */
				state->top_state->in_head = FALSE;
				state->top_state->in_body = TRUE;

				if (tag->lo_data != NULL)
				{
					lo_PartialFormatImage(context, state,tag);
				}
				else
				{
					lo_FormatImage(context, state, tag);
				}
			}
			break;

		/*
		 * Paragraph break, a single line of whitespace.
		 */
		case P_PARAGRAPH:
			lo_process_paragraph_tag(context, state, tag, style_struct,
									 end_margin);
			break;

		/*
		 * Division.  General alignment text block
		 */
		case P_DIVISION:
			/*
			 * The start of a division infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;

			if (state->in_paragraph != FALSE)
			{
				lo_CloseParagraph(context, &state, tag, 2);
			}
			lo_SetLineBreakState(context, state, FALSE,
								 LO_LINEFEED_BREAK_HARD, 1, FALSE);
			if (tag->is_end == FALSE)
			{
				PA_Block buff;
				char *str;
				int32 alignment;
				Bool is_multicol;

				/*
				 * By default inherit current alignment
				 * for DIV tags that set COLS but not
				 * ALIGN.
				 */
				if (state->align_stack != NULL)
				{
					alignment = state->align_stack->alignment;
				}
				else
				{
					alignment = LO_ALIGN_LEFT;
				}

				buff = lo_FetchParamValue(context, tag, PARAM_ALIGN);
				if (buff != NULL)
				{
					PA_LOCK(str, char *, buff);
					alignment =
					  (int32)lo_EvalDivisionAlignParam(str);
					PA_UNLOCK(buff);
					PA_FREE(buff);
				}
				else
				{
					(void)lo_dir_alignment(context, tag,
						&alignment);
				}

				is_multicol = FALSE;
				/*
				 * If a DIV tag has a COLS attribute of
				 * greater than 1, then treat it as a
				 * MULTICOL tag.
				 */
				buff = lo_FetchParamValue(context, tag, PARAM_COLS);
				if (buff != NULL)
				{
					int32 cols;

					PA_LOCK(str, char *, buff);
					cols = XP_ATOI(str);
					PA_UNLOCK(buff);
					PA_FREE(buff);
					if (cols > 1)
					{
						is_multicol = TRUE;
					}
				}

				if (is_multicol == FALSE &&
					alignment != ((state->align_stack != NULL)
						? state->align_stack->alignment
						: LO_ALIGN_LEFT))
				{
					lo_AddStyleMark(context, state,
						LO_MARK_PUSH_ALIGN, tag->type,
						alignment);
				}
				else if (is_multicol == FALSE)
				{
					/* no change, so a reflow needn't know */
					lo_PushAlignment(state, tag->type, alignment);
				}
				else
				{
					lo_PushAlignment(state, P_MULTICOLUMN, alignment);
					/*
					lo_BeginMulticolumn(context, state, tag);
					*/
					lo_process_multicolumn_tag(context, state, tag);
				}
			}
			else
			{
				lo_AlignStack *aptr;
				Bool is_multicol;

				is_multicol = FALSE;
				aptr = NULL;
				if (state->align_stack != NULL &&
					state->align_stack->marked)
				{
					lo_AddStyleMark(context, state,
						LO_MARK_POP_ALIGN, 0, 0);
				}
				else
				{
					aptr = lo_PopAlignment(state);
				}
				if (aptr != NULL)
				{
					if (aptr->type == P_MULTICOLUMN)
					{
						is_multicol = TRUE;
					}
					XP_DELETE(aptr);
				}

				/*
				 * If this closing DIV closes a DIV that
				 * was acting like a MULTICOL, then
				 * we must close the fake MULTICOL tag
				 * here.
				 */
				if ((is_multicol != FALSE)&&
					(state->current_multicol != NULL))
				{
					/*
					lo_EndMulticolumn(context, state, tag,
						state->current_multicol);
					*/
					lo_process_multicolumn_tag(context, state, tag);
				}
			}
			break;

		/* added for stylesheet support
		 *
		 * a general container tag.  The default style is
		 * inline.  It doesn't do anything without associated
		 * stylesheet properties.
		 * it's just ignored in normal layout
		 */
		case P_SPAN:
		{
#ifdef DOM
			lo_process_span_tag(context, state, tag);
#endif
			break;
		}

		/*
		 * Just move the left and right margins in for this paragraph
		 * of text.
		 */
		case P_BLOCKQUOTE:
		  {
			int8 quote_type = QUOTE_NONE;
			PA_Block buff;
			/* 
			 * Get the param to see if this is a mailing quote. <BLOCKQUOTE TYPE=CITE>
			 */
			buff = lo_FetchParamValue(context, tag, PARAM_TYPE);
			if (buff != NULL) {
			  char *str;
			  PA_LOCK(str, char *, buff);
			  /*
			   * cite used to map to QUOTE_MQUOTE.
			   * We now use QUOTE_CITE.
			   */
			  if (pa_TagEqual("cite",str)) {
				quote_type = QUOTE_CITE;     
			  }
			  else if (pa_TagEqual("jwz",str)) {
				quote_type = QUOTE_JWZ;     
			  }
			  PA_UNLOCK(buff);
			  PA_FREE(buff);
			}
			
			/*
			 * The start of a blockquote infers the end of
			 * the HEAD section of the HTML and starts the BODY
			 */
			state->top_state->in_head = FALSE;
			state->top_state->in_body = TRUE;
			
			if (state->in_paragraph != FALSE)
			  {
				lo_CloseParagraph(context, &state, tag, 2);
			  }

			{
			  LO_BlockQuoteStruct *quote = (LO_BlockQuoteStruct*)lo_NewElement(context, state, LO_BLOCKQUOTE, NULL, 0);
			  
			  XP_ASSERT(quote);
			  if (!quote) 
			  {
				LO_UnlockLayout();
				return;
			  }
			  
			  quote->lo_any.type = LO_BLOCKQUOTE;
			  quote->lo_any.ele_id = NEXT_ELEMENT;

			  quote->lo_any.x = state->x;
			  quote->lo_any.y = state->y;
			  quote->lo_any.x_offset = 0;
			  quote->lo_any.y_offset = 0;
			  quote->lo_any.width = 0;
			  quote->lo_any.height = 0;
			  quote->lo_any.line_height = 0;
			  
			  quote->is_end = tag->is_end;
			  quote->quote_type = quote_type;
			  quote->tag = PA_CloneMDLTag(tag);

			  lo_AppendToLineList(context, state, (LO_Element*)quote, 0);
			  
			  lo_ProcessBlockQuoteElement(context, state, quote, FALSE);
			}

		  }
			break;

		/*
		 * An internal tag to allow libmocha/lm_doc.c's
		 * doc_open_stream to get the new document's top
		 * state struct early.
		 */
		case P_NSCP_OPEN:
			break;

		/*
		 * An internal tag to allow us to merge two
		 * possibly incomplete HTML docs as neatly
		 * as possible.
		 */
		case P_NSCP_CLOSE:
			if (tag->is_end == FALSE)
			{
				LO_CloseAllTags(context);
				/* the previous function call
				 * closes tags and free's the top
				 * style struct
				 */
				style_struct = NULL;
			}
			break;

		/*
		 * Normally unknown tags are just ignored.
		 * But if the unknown tag is in the head of a document, we
		 * assume it is a tag that can contain content, and ignore
		 * that content.
		 * WARNING:  In special cases with omitted </head> tags,
		 * this can result in the loss of body data!
		 */
		case P_UNKNOWN:
#ifndef MOCHA
		unknown:
#endif
			if (state->top_state->in_head != FALSE)
			{
			    char *tdata;
			    char *text_ptr;
			    char tchar;

			    PA_LOCK(tdata, char *, tag->data);

			    /*
			     * Throw out non-tags like <!doctype>
			     */
			    if ((tag->data_len < 1)||(tdata[0] == '!'))
			    {
				PA_UNLOCK(tag->data);
				break;
			    }

			    /*
			     * Remove the unknown tag name from any attributes
			     * it might have.
			     */
			    text_ptr = tdata;
			    while ((!XP_IS_SPACE(*text_ptr))&&(*text_ptr != '>'))
			    {
				text_ptr++;
			    }
			    tchar = *text_ptr;
			    *text_ptr = '\0';

			    /*
			     * Save the unknown tag name to match to its
			     * end tag.
			     */
			    if (tag->is_end == FALSE)
			    {
				if (state->top_state->unknown_head_tag == NULL)
				{
				    state->top_state->unknown_head_tag =
					XP_STRDUP(tdata);
				}
			    }
			    /*
			     * Else if we already have a saved start and this
			     * is the matching end.  Clear the knowledge
			     * that we are in an unknown head tag.
			     */
			    else
			    {
				if ((state->top_state->unknown_head_tag != NULL)
				    &&(XP_STRCASECMP(state->top_state->unknown_head_tag, tdata) == 0))
				{
				    XP_FREE(state->top_state->unknown_head_tag);
				    state->top_state->unknown_head_tag = NULL;
				}
			    }

			    *text_ptr = tchar;
			    PA_UNLOCK(tag->data);
			}
			break;

		default:
			break;
	  }

	if(!tag->is_end)
	{
		if(!lo_IsEmptyTag(tag->type) || lo_is_desc_item(tag->type))
		{
			lo_SetStyleSheetProperties(context, style_struct, tag);
		}
		else if(lo_style_empty(tag->type))
		{
			/* get the new current state */
			int32 doc_id = XP_DOCID(context);
			lo_TopState *top_state = lo_FetchTopState(doc_id);
			state = lo_TopSubState(top_state);
		
		
			/* the tag is not a container so pop it off of
		 	 * the style stack
		 	 */
			if(top_state && top_state->style_stack
			   && top_state->layout_blocking_element
			   && top_state->layout_blocking_element->type == LO_IMAGE)
			{
				/* the image is placed once its size is known, and its
				 * style has to last till then (lo_SetImageInfo) */
				top_state->blocked_image_tag = tag->type;
			}
			else
				LO_PopStyleTag(context, &state, tag);
			style_struct = NULL;
		}
	}

	lo_TitleTagEnd(state, tag);

	LO_UnlockLayout();
}

void lo_PreLayoutTag(MWContext * context, lo_DocState *state, PA_Tag *tag)
{
	if (state->in_relayout == FALSE && 
        lo_IsTagInSourcedLayer(state, tag) == FALSE)
	{
		NET_StreamClass *stream = state->top_state->mocha_write_stream;

		if ((stream != NULL) &&
			state->top_state->in_script == SCRIPT_TYPE_NOT)
		{
			switch (tag->type)
			{
				case P_TEXT:
					if (tag->data != NULL)
					{
						stream->put_block(stream,
										  (char *)tag->data,
										  tag->data_len);
					}
					break;

				case P_UNKNOWN:
					if (tag->data != NULL)
					{
						char *tag_str = PR_smprintf("<%s%s",
													tag->is_end ? "/" : "",
													tag->data);

						if (tag_str == NULL)
						{
							state->top_state->out_of_memory = TRUE;
						}
						else
						{
							stream->put_block(stream, tag_str,
											  XP_STRLEN(tag_str));
							XP_FREE(tag_str);
						}
					}
					break;

				case P_NSCP_OPEN:
				case P_NSCP_CLOSE:
				case P_NSCP_REBLOCK:
				case P_SCRIPT:
				case P_NOSCRIPT:
					break;

				default:
					{
						const char *tag_name;
						char *tag_str;

						tag_name = pa_PrintTagToken(tag->type);
						if ((tag->data != NULL) &&
							(*(char *)tag->data != '>'))
						{
							tag_str = PR_smprintf("<%s%s%s",
												  tag->is_end ? "/" : "",
												  tag_name, tag->data);
						}
						else
						{
							tag_str = PR_smprintf("<%s%s>",
												  tag->is_end ? "/" : "",
												  tag_name);
						}
						if (tag_str == NULL)
						{
							state->top_state->out_of_memory = TRUE;
						}
						else
						{
							stream->put_block(stream, tag_str,
											  XP_STRLEN(tag_str));
							XP_FREE(tag_str);
						}
					}
					break;
			}
		}
	}

	/*
	 * If we get a non-text tag, and we have some previous text
	 * elements we have been merging into state, flush those
	 * before processing the new tag.
	 * Exceptions: P_TITLE does special stuff with title text.
	 * Exceptions: P_TEXTAREA does special stuff with text.
	 * Exceptions: P_OPTION does special stuff with text.
	 * Exceptions: P_SELECT does special stuff with option text on close.
	 * Exceptions: P_SCRIPT (and P_STYLE) does special stuff with Mocha script text.
	 * Exceptions: P_CERTIFICATE does special stuff with text.
	 * Exceptions: P_BASEFONT may not change text flow.
	 * Exceptions: P_BASE only affects URLs not text flow.
	 */
	if ((tag->type != P_TEXT)&&(tag->type != P_TITLE)&&
		(tag->type != P_BASEFONT)&&
		(tag->type != P_TEXTAREA)&&
		(tag->type != P_OPTION)&&
		(tag->type != P_SELECT)&&
		(tag->type != P_SCRIPT)&&
		(tag->type != P_STYLE)&&
		(tag->type != P_CERTIFICATE))
	{
		lo_FlushTextBlock(context, state);
		if (state->top_state->out_of_memory)
		{
			return;
		}
	}

#ifdef EDITOR
	/*  
	 * The editor needs all text elements to be individual text elements.
	 * Force the line buffer to be flushed so each individual text item
	 * remains such.
	 */
	if (EDT_IS_EDITOR(context))
	{
		lo_FlushTextBlock(context, state);
		if (state->top_state->out_of_memory)
		{
			return;
		}
	}

	/* LTNOTE:
	 *	This is a kludge.  We should allow all Layout elements to have
	 *	pointers to edit elements.  As should also be setting the
	 *	edit_element at the point we actually parse the tag.
	 */

	if( !state->edit_force_offset )
	{
		state->edit_current_offset = 0;
	}

	if( tag->type == P_TEXT 
			|| tag->type == P_IMAGE 
			|| tag->type == P_HRULE
			|| tag->type == P_LINEBREAK
			)
	{
		state->edit_current_element = tag->edit_element;
		if( tag->type != P_TEXT )
		{
			state->edit_current_offset = 0;
		}
	}
	else 
	{
		state->edit_current_element = 0;
	}
#endif
}

#ifdef OJI
static void lo_AddParam(PA_Tag* tag, char* aName, char* aValue)
{
	size_t nameLen, valueLen, oldTagLen, newTagLen;
	char* tagData;
	char* p;

	nameLen = XP_STRLEN(aName);
	valueLen = XP_STRLEN(aValue);
	oldTagLen = XP_STRLEN((char*)(tag->data));
	if (oldTagLen == 0)
		return;
	/* Replace the trailing '>' with " aName=aValue>". */
	newTagLen = oldTagLen + nameLen + valueLen + 2;

	tagData = (char*)XP_REALLOC(tag->data, newTagLen+1);
	if (tagData == NULL)
		return;
	tag->data = (PA_Block)tagData;

	p = tagData + oldTagLen - 1;
	*p++ = ' ';
	XP_MEMCPY(p, aName, nameLen);
	p += nameLen;
	*p++ = '=';
	XP_MEMCPY(p, aValue, valueLen);
	p += valueLen;
	*p++ = '>';
	*p = '\0';

	tag->data_len = (int32)newTagLen;
}
#endif /* OJI */

