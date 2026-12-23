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
** This is a generated file, do not edit it.  If you need to make changes,
** edit the file pa_hash.template and re-build pa_hash.c on a UNIX machine.
** This whole hacky thing was done by Michael Toy.
*/

#include "pa_parse.h"
#define TOTAL_KEYWORDS 121
#define MIN_WORD_LENGTH 1
#define MAX_WORD_LENGTH 12
#define MIN_HASH_VALUE 1
#define MAX_HASH_VALUE 373
/* maximum key range = 373, duplicates = 0 */

#define MYLOWER(x) TOLOWER(((x) & 0x7f))

/*************************************
 * Function: pa_tokenize_tag
 *
 * Description: This function maps the passed in string
 * 		to one of the valid tag element tokens, or to
 *		the UNKNOWN token.
 *
 * Params: Takes a \0 terminated string.
 *
 * Returns: a 32 bit token to describe this tag element.  On error,
 * 	    which means it was not passed an unknown tag element string,
 * 	    it returns the token P_UNKNOWN.
 *
 * Performance Notes:
 * Profiling on mac revealed this routine as a big (5%) time sink.
 * This function was stolen from pa_mdl.c and merged with the perfect
 * hashing code and the tag comparison code so it would be flatter (fewer
 * function calls) since those are still expensive on 68K and x86 machines.
 *************************************/

intn
pa_tokenize_tag(char *str)
{
  static unsigned short asso_values[] =
    {
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374,  45,
       40,  35,  25,  20,   5, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374,   0,  15,  25,
        5,   0,  75, 120,  25,   5,   5,  85,  10,  95,
       50,  40,  20,  45,  15,  10,   0,  65,  25,   0,
       15, 112, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374, 374, 374, 374, 374,
      374, 374, 374, 374, 374, 374
    };
  static unsigned char lengthtable[] =
    {
       0,  1,  2,  0,  0,  0,  0,  2,  0,  0,  0,  1,  2,  0,
       0,  0,  0,  2,  0,  4,  5,  1,  2,  8,  0,  0,  6,  2,
       3,  4,  5,  1,  2,  8,  4,  5,  6,  2,  3,  4,  5,  1,
       7,  3,  9,  0,  0,  2,  3,  0,  0, 11,  2,  0,  0,  5,
       6,  2,  3,  4,  0,  6,  2,  3,  4,  0,  6,  2,  0,  4,
       0,  6,  0,  0,  4,  0,  6,  2,  3,  0,  0, 11,  7,  0,
       0,  0,  0,  2,  3,  0,  0,  1,  7,  0,  0,  0,  6,  2,
       8,  4, 10,  6,  7,  3,  0,  0,  0,  2,  3,  4,  0,  0,
       0,  3,  0, 10,  0,  2,  3,  0,  5,  6,  7,  0,  0,  0,
       6,  0,  0,  0,  5,  1,  0,  8,  4,  5,  6,  5,  3,  4,
       0,  6,  5,  8,  4,  5,  0,  0,  6,  4,  0,  0,  7,  3,
       0,  0,  0,  0,  0,  0,  5,  4,  0,  0,  9,  0,  0,  0,
       0,  4,  5,  0,  0,  0,  0,  0,  0,  5,  0,  0,  0,  0,
       7,  3,  0,  0,  0,  0,  8,  0,  5,  6,  2,  8,  0,  0,
       0,  7,  8,  0,  0,  0, 12,  0,  0,  0,  0,  0,  8,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  8,
       0,  5,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
       0,  4,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  6,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  3,  0,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  4,
       0,  0,  0,  0,  0,  0,  0,  0,  4,  0,  0,  0,  0,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
       0,  0,  4,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
       0,  0,  0,  0,  0,  0,  0,  3,  0,  0,  0,  0,  0,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
       0,  0,  0,  0,  0,  0,  0,  0,  0,  6
    };
  static struct pa_TagTable wordlist[] =
    {
      {"", 0},
      {"a", P_ANCHOR},
      {"tt", P_FIXED},
      {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"dt", P_DESC_TITLE},
      {"", 0}, {"", 0}, {"", 0},
      {"i", P_ITALIC},
      {"td", P_TABLE_DATA},
      {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"dd", P_DESC_TEXT},
      {"", 0},
      {"area", P_AREA},
      {"title", P_TITLE},
      {"s", P_STRIKE},
      {"li", P_LIST_ITEM},
      {"textarea", P_TEXTAREA},
      {"", 0}, {"", 0},
      {"select", P_SELECT},
      {"dl", P_DESC_LIST},
      {"del", P_DEL},
      {"base", P_BASE},
      {"table", P_TABLE},
      {"b", P_BOLD},
      {"tr", P_TABLE_ROW},
      {"basefont", P_BASEFONT},
      {"cite", P_CITATION},
      {"thead", P_THEAD},
      {"strike", P_STRIKEOUT},
      {"h6", P_HEADER_6},
      {"pre", P_PREFORMAT},
      {"head", P_HEAD},
      {"label", P_LABEL},
      {"p", P_PARAGRAPH},
      {"address", P_ADDRESS},
      {"dir", P_DIRECTORY},
      {"plaintext", P_PLAIN_TEXT},
      {"", 0}, {"", 0},
      {"br", P_LINEBREAK},
      {"wbr", P_WORDBREAK},
      {"", 0}, {"", 0},
      {"certificate", P_CERTIFICATE},
      {"th", P_TABLE_HEADER},
      {"", 0}, {"", 0},
      {"spell", P_SPELL},
      {"applet", P_JAVA_APPLET},
      {"hr", P_HRULE},
      {"var", P_VARIABLE},
      {"cell", P_CELL},
      {"", 0},
      {"script", P_SCRIPT},
      {"ol", P_NUM_LIST},
      {"div", P_DIVISION},
      {"abbr", P_ABBR},
      {"", 0},
      {"object", P_OBJECT},
      {"h5", P_HEADER_5},
      {"", 0},
      {"nsdt", P_NSDT},
      {"", 0},
      {"server", P_SERVER},
      {"", 0}, {"", 0},
      {"code", P_CODE},
      {"", 0},
      {"spacer", P_SPACER},
      {"h4", P_HEADER_4},
      {"ins", P_INS},
      {"", 0}, {"", 0},
      {"inlineinput", P_INLINEINPUT},
      {"charles", P_INLINEINPUTDOTTED},
      {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"ul", P_UNUM_LIST},
      {"col", P_COL},
      {"", 0}, {"", 0},
      {"q", P_Q},
      {"isindex", P_INDEX},
      {"", 0}, {"", 0}, {"", 0},
      {"center", P_CENTER},
      {"h3", P_HEADER_3},
      {"fieldset", P_FIELDSET},
      {"meta", P_META},
      {"blockquote", P_BLOCKQUOTE},
      {"iframe", P_IFRAME},
      {"caption", P_CAPTION},
      {"bdo", P_BDO},
      {"", 0}, {"", 0}, {"", 0},
      {"h2", P_HEADER_2},
      {"sub", P_SUB},
      {"jean", P_INLINEINPUTTHICK},
      {"", 0}, {"", 0}, {"", 0},
      {"kbd", P_KEYBOARD},
      {"", 0},
      {"nscp_close", P_NSCP_CLOSE},
      {"", 0},
      {"h1", P_HEADER_1},
      {"sup", P_SUPER},
      {"", 0},
      {"embed", P_EMBED},
      {"option", P_OPTION},
      {"nolayer", P_NOLAYER},
      {"", 0}, {"", 0}, {"", 0},
      {"subdoc", P_SUBDOC},
      {"", 0}, {"", 0}, {"", 0},
      {"small", P_SMALL},
      {"u", P_UNDERLINE},
      {"", 0},
      {"noscript", P_NOSCRIPT},
      {"span", P_SPAN},
      {"param", P_PARAM},
      {"button", P_BUTTON},
      {"style", P_STYLE},
      {"map", P_MAP},
      {"nobr", P_NOBREAK},
      {"", 0},
      {"legend", P_LEGEND},
      {"layer", P_LAYER},
      {"colormap", P_COLORMAP},
      {"html", P_HTML},
      {"input", P_INPUT},
      {"", 0}, {"", 0},
      {"ilayer", P_ILAYER},
      {"samp", P_SAMPLE},
      {"", 0}, {"", 0},
      {"listing", P_LISTING_TEXT},
      {"xmp", P_PLAIN_PIECE},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"tfoot", P_TFOOT},
      {"hype", P_HYPE},
      {"", 0}, {"", 0},
      {"nscp_open", P_NSCP_OPEN},
      {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"font", P_FONT},
      {"blink", P_BLINK},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"tbody", P_TBODY},
      {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"acronym", P_ACRONYM},
      {"dfn", P_DFN},
      {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"multicol", P_MULTICOLUMN},
      {"", 0},
      {"frame", P_GRID_CELL},
      {"strong", P_STRONG},
      {"em", P_EMPHASIZED},
      {"frameset", P_GRID},
      {"", 0}, {"", 0}, {"", 0},
      {"noembed", P_NOEMBED},
      {"noframes", P_NOGRIDS},
      {"", 0}, {"", 0}, {"", 0},
      {"nscp_reblock", P_NSCP_REBLOCK},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"optgroup", P_OPTGROUP},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0},
      {"colgroup", P_COLGROUP},
      {"", 0},
      {"image", P_NEW_IMAGE},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0},
      {"link", P_LINK},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"mquote", P_MQUOTE},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"big", P_BIG},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0},
      {"menu", P_MENU},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0},
      {"body", P_BODY},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"form", P_FORM},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"img", P_IMAGE},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"", 0}, {"", 0}, {"", 0}, {"", 0}, {"", 0},
      {"keygen", P_KEYGEN}
    };

  if (str != NULL)
  {
    int len = strlen(str);
    if (len <= MAX_WORD_LENGTH && len >= MIN_WORD_LENGTH)
    {
  register unsigned int hval = len;

  switch (hval)
    {
      default:
        hval += asso_values[(unsigned char)MYLOWER(str[3])];
      /*FALLTHROUGH*/
      case 3:
        hval += asso_values[(unsigned char)MYLOWER(str[2])];
      /*FALLTHROUGH*/
      case 2:
        hval += asso_values[(unsigned char)MYLOWER(str[1])];
      /*FALLTHROUGH*/
      case 1:
        hval += asso_values[(unsigned char)MYLOWER(str[0])];
        break;
    }
  hval += asso_values[(unsigned char)MYLOWER(str[len - 1])];
      if (hval <= MAX_HASH_VALUE && hval >= MIN_HASH_VALUE)
      {
	if (len == lengthtable[hval])
	{
	  register char *tag = wordlist[hval].name;
	  /*
	  ** The following code was stolen from pa_TagEqual,
	  ** again to make this function flatter.
	  */

	  /*
	  ** While not at the end of the string, if they ever differ
	  ** they are not equal.  We know "tag" is already lower case.
	  */
	  while ((*tag != '\0')&&(*str != '\0'))
	  {
	    if (*tag != (char) TOLOWER((unsigned char) *str))
	      return(P_UNKNOWN);
	    tag++;
	    str++;
	  }
	  /*
	  ** One of the strings has ended, if they are both ended, then they
	  ** are equal, otherwise not.
	  */
	  if ((*tag == '\0')&&(*str == '\0'))
	    return wordlist[hval].id;
	}
      }
    }
  }
  return(P_UNKNOWN);
}
