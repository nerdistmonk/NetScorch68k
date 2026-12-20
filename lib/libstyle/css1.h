/* css1.h --- NetScorch's native CSS1 parser and cascade.
 *
 * Style sheets are parsed into a document's CSS1_Sheets (owned by its
 * style stack, see stystack.c). When layout pushes a tag on the style
 * stack, CSS1_Cascade fills the tag's StyleStruct with the declarations
 * of every matching rule, keyed by the names layout reads (laystyle.h),
 * at priority = specificity, plus CSS1_PRIO_STYLEATTR for the style
 * attribute and CSS1_PRIO_IMPORTANT for !important. A StyleStruct keeps
 * a value if its priority is at least the old one's, so applying the
 * rules in cascade order gives the CSS cascade.
 *
 * Syntax and error recovery follow CSS 2.2 section 4 (and CSS Syntax 3,
 * which defines the same thing precisely); values follow CSS1's grammar.
 */
#ifndef CSS1_H
#define CSS1_H

#include "xp.h"
#include "stystruc.h"
#include "stystack.h"

#define CSS1_PRIO_IMPORTANT	(1L << 28)
#define CSS1_PRIO_STYLEATTR	(1L << 24)

/* TagStruct.link_state */
#define CSS1_NOT_LINK		0
#define CSS1_LINK			1	/* an unvisited link: matches :link */
#define CSS1_VISITED		2	/* matches :visited */

/* Makes an absolute URL from rel against base; returns a malloc'd string
 * or NULL. NET_MakeAbsoluteURL in the browser.
 */
typedef char *(*CSS1_ResolveFn)(char *base, char *rel);

/* What @media and media attributes are tested against: the viewport, in
 * pixels.
 */
typedef struct {
	int32 width;
	int32 height;
} CSS1_Media;

typedef struct CSS1_Sheets CSS1_Sheets;	/* a document's sheets */
typedef struct CSS1_Sheet CSS1_Sheet;	/* one parsed sheet */

extern CSS1_Sheets *CSS1_NewSheets(void);
extern void CSS1_FreeSheets(CSS1_Sheets *sheets);

/* Parses a sheet. URLs in it resolve against base_url, the sheet's own
 * URL. NULL only when out of memory.
 */
extern CSS1_Sheet *CSS1_ParseSheet(const char *buf, int32 len,
	char *base_url, CSS1_ResolveFn resolve, const CSS1_Media *media);
extern void CSS1_FreeSheet(CSS1_Sheet *sheet);

/* The sheet's @import rules whose media match, in order, as absolute
 * URLs. The caller fetches each, parses it and hands it back with
 * CSS1_SetImport (NULL if the fetch failed); a sheet's imports come
 * before its own rules in the cascade.
 */
extern int32 CSS1_ImportCount(CSS1_Sheet *sheet);
extern const char *CSS1_ImportURL(CSS1_Sheet *sheet, int32 i);
extern void CSS1_SetImport(CSS1_Sheet *sheet, int32 i, CSS1_Sheet *child);

/* Adds sheet (and the imports set on it) after the sheets already added.
 * The sheets take it over.
 */
extern void CSS1_AddSheet(CSS1_Sheets *sheets, CSS1_Sheet *sheet);

/* Fills the style of the tag on top of stack from sheets. */
extern void CSS1_Cascade(CSS1_Sheets *sheets, StyleAndTagStack *stack);

/* Pseudo-elements, as bits. */
#define CSS1_FIRST_LINE		1
#define CSS1_FIRST_LETTER	2

/* Fills style with the declarations of the rules for pseudo-element
 * pseudo (one CSS1_FIRST_*) of the tag on top of stack, those of the
 * properties it takes: TRUE if there are any. A tag named "::..." is a
 * pseudo-element's box; CSS1_Cascade leaves it alone.
 */
/* The CSS1_FIRST_* bits some rule of the sheets styles */
extern int CSS1_SheetPseudos(CSS1_Sheets *sheets);

/* TRUE if some selector of the sheets has a sibling combinator (+ or ~),
 * so the tag stack must keep popped tags (stystack.h). */
extern XP_Bool CSS1_SheetSiblings(CSS1_Sheets *sheets);

/* The attribute names (lower case) some selector of the sheets tests, in
 * *n of them; the tag stack only needs those of a tag. */
extern char **CSS1_SheetAttrNames(CSS1_Sheets *sheets, int32 *n);

extern XP_Bool CSS1_CascadePseudo(CSS1_Sheets *sheets, StyleAndTagStack *stack,
	int pseudo, StyleStruct *style);

/* Copies the properties set in from into to, over those already there. */
extern void CSS1_CopyStyle(StyleStruct *from, StyleStruct *to);

/* Parses a style attribute's declarations into style. */
extern void CSS1_ApplyStyleAttribute(StyleStruct *style, const char *buf,
	int32 len, char *base_url, CSS1_ResolveFn resolve);

/* TRUE if a media attribute or @import media list (a media query list)
 * matches; an empty or NULL list matches.
 */
extern XP_Bool CSS1_MediaMatches(const char *list, const CSS1_Media *media);

/* The names CSS1 stores in a StyleStruct, for tests: NULL past the end. */
extern const char *CSS1_KeyName(int32 i);

#endif /* CSS1_H */
