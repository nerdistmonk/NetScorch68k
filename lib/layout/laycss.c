/* laycss.c --- STYLE and LINK REL=stylesheet, and fetching style sheets.
 *
 * A STYLE element's text is parsed when its end tag comes. A LINK's sheet,
 * and the sheets either one @imports, are fetched while layout is blocked,
 * so nothing is laid out before the style that applies to it. Imports are
 * fetched one at a time, depth first; an import of a sheet that is already
 * being imported (a cycle) is skipped, as are imports nested more than
 * CSS_MAX_DEPTH deep. When they're all in, the sheet joins the document's
 * sheets and layout goes on. A sheet that can't be fetched is left out.
 */

#include "xp.h"
#include "net.h"
#include "proto.h"
#include "pa_parse.h"
#include "pa_tags.h"
#include "layout.h"
#include "laystyle.h"
#include "stystack.h"
#include "css1.h"

#define CSS_MAX_DEPTH	8			/* nested @imports */
#define CSS_MAX_SIZE	(512L * 1024)	/* bytes in one sheet */

typedef struct {
	CSS1_Sheet *sheet;	/* NULL until fetched, or if the fetch failed */
	int32 next;			/* next of its imports to look at */
	char *url;			/* NULL for a STYLE element */
} lo_CSSFrame;

typedef struct lo_CSSLoad lo_CSSLoad;

struct lo_CSSLoad {
	MWContext *context;
	lo_TopState *top_state;	/* NULL once the document is gone */
	LO_Element *block_ele;
	lo_CSSFrame frames[CSS_MAX_DEPTH + 1];
	int depth;				/* the frame being fetched or worked on */
	char *buf;				/* the data of the fetch going on */
	int32 len, size;
	XP_Bool too_big;
	XP_Bool starting;		/* still inside the tag that started us */
	struct lo_CSSLoad *next;	/* in lo_css_loads */
};

/* Loads with a fetch going on, so the stream can tell its URL is ours. */
static lo_CSSLoad *lo_css_loads;

static CSS1_Media
lo_css_media(lo_TopState *top_state)
{
	CSS1_Media media;
	lo_DocState *doc = top_state->doc_state;

	media.width = doc ? doc->win_width : 0;
	media.height = doc ? doc->win_height : 0;
	return media;
}

/* The tag's attribute as a malloc'd string, or NULL. */
static char *
lo_css_param(MWContext *context, PA_Tag *tag, char *name)
{
	PA_Block buff = lo_FetchParamValue(context, tag, name);
	char *str, *copy;

	if (!buff)
		return NULL;
	PA_LOCK(str, char *, buff);
	copy = XP_STRDUP(str);
	PA_UNLOCK(buff);
	PA_FREE(buff);
	return copy;
}

/* An absent or empty TYPE, or text/css, is a style sheet. */
static XP_Bool
lo_css_type_ok(const char *type)
{
	while (type && XP_IS_SPACE(*type))
		type++;
	if (!type || !*type)
		return TRUE;
	if (strncasecomp(type, TEXT_CSS, XP_STRLEN(TEXT_CSS)))
		return FALSE;
	type += XP_STRLEN(TEXT_CSS);
	while (XP_IS_SPACE(*type))
		type++;
	return *type == '\0' || *type == ';';
}

/* Whether the space-separated list has the word, ignoring case. */
static XP_Bool
lo_css_has_word(const char *list, const char *word)
{
	int32 n = XP_STRLEN(word);

	while (list && *list)
	{
		const char *start;

		while (XP_IS_SPACE(*list))
			list++;
		start = list;
		while (*list && !XP_IS_SPACE(*list))
			list++;
		if (list - start == n && !strncasecomp(start, word, n))
			return TRUE;
	}
	return FALSE;
}

static void
lo_css_unlist(lo_CSSLoad *load)
{
	lo_CSSLoad **p;

	for (p = &lo_css_loads; *p; p = &(*p)->next)
		if (*p == load)
		{
			*p = load->next;
			break;
		}
}

static void
lo_css_free(lo_CSSLoad *load)
{
	int i;

	for (i = 0; i <= load->depth; i++)
	{
		CSS1_FreeSheet(load->frames[i].sheet);
		XP_FREEIF(load->frames[i].url);
	}
	XP_FREEIF(load->buf);
	XP_FREE(load);
}

/* All fetched: hand the sheet to the document and let layout go on. */
static void
lo_css_finish(lo_CSSLoad *load)
{
	lo_TopState *top_state = load->top_state;

	if (top_state)
	{
		CSS1_Sheet *sheet = load->frames[0].sheet;
		StyleAndTagStack *stack = top_state->style_stack;

		top_state->css_load = NULL;
		if (sheet && stack && SML_GetSheets(stack))
		{
			CSS1_AddSheet(SML_GetSheets(stack), sheet);
			load->frames[0].sheet = NULL;
		}
		if (top_state->layout_blocking_element == load->block_ele)
		{
			lo_FreeElement(load->context, load->block_ele, FALSE);
			if (load->starting)
				/* no tags were held back yet */
				top_state->layout_blocking_element = NULL;
			else
				lo_UnblockLayout(load->context, top_state);
		}
	}
	lo_css_free(load);
}

static void lo_css_exit(URL_Struct *url_struct, int status, MWContext *context);

/* Starts fetching url into frame depth. FALSE if it couldn't. */
static XP_Bool
lo_css_fetch(lo_CSSLoad *load, const char *url)
{
	URL_Struct *url_struct;

	/* a plain http sheet on a secure page is blocked (mixed content) */
	if (lo_IsInsecureContent(load->top_state, url))
		return FALSE;
	url_struct = NET_CreateURLStruct((char *)url,
		load->top_state->force_reload);
	if (!url_struct)
		return FALSE;
	url_struct->must_cache = TRUE;
	url_struct->preset_content_type = TRUE;
	StrAllocCopy(url_struct->content_type, TEXT_CSS);
	if (!url_struct->content_type)
	{
		NET_FreeURLStruct(url_struct);
		return FALSE;
	}
	url_struct->fe_data = load;
	load->len = 0;
	load->too_big = FALSE;
	load->next = lo_css_loads;
	lo_css_loads = load;
	NET_GetURL(url_struct, FO_CACHE_AND_PRESENT, load->context, lo_css_exit);
	return TRUE;
}

/* Whether url is being imported already, by this sheet or one that
 * imports it.
 */
static XP_Bool
lo_css_is_ancestor(lo_CSSLoad *load, const char *url)
{
	int i;

	for (i = 0; i <= load->depth; i++)
		if (load->frames[i].url && !XP_STRCMP(load->frames[i].url, url))
			return TRUE;
	return FALSE;
}

/* Fetches the next import, or finishes if there are no more. */
static void
lo_css_next(lo_CSSLoad *load)
{
	while (load->top_state)
	{
		lo_CSSFrame *f = &load->frames[load->depth];

		if (f->sheet && load->depth < CSS_MAX_DEPTH &&
		    f->next < CSS1_ImportCount(f->sheet))
		{
			const char *url = CSS1_ImportURL(f->sheet, f->next++);
			lo_CSSFrame *child = &load->frames[load->depth + 1];

			if (!url || lo_css_is_ancestor(load, url))
				continue;
			child->sheet = NULL;
			child->next = 0;
			child->url = XP_STRDUP(url);
			if (!child->url)
				continue;
			load->depth++;
			if (lo_css_fetch(load, url))
				return;
			XP_FREE(child->url);
			child->url = NULL;
			load->depth--;
			continue;
		}
		if (load->depth == 0)
			break;
		/* this import is done: it goes in its parent */
		CSS1_SetImport(load->frames[load->depth - 1].sheet,
			load->frames[load->depth - 1].next - 1, f->sheet);
		f->sheet = NULL;
		XP_FREEIF(f->url);
		load->depth--;
	}
	lo_css_finish(load);
}

static void
lo_css_exit(URL_Struct *url_struct, int status, MWContext *context)
{
	lo_CSSLoad *load = (lo_CSSLoad *)url_struct->fe_data;
	lo_CSSFrame *f = &load->frames[load->depth];
	(void)context;

	lo_css_unlist(load);
	/* a redirect moves the URL that the sheet's own URLs resolve against;
	 * 304 is a revalidated cache copy, whose body netlib has sent */
	if (status >= 0 && !load->too_big && load->buf && load->top_state &&
	    !lo_IsInsecureContent(load->top_state, url_struct->address) &&
	    (url_struct->server_status == 0 || url_struct->server_status == 304 ||
	     (url_struct->server_status >= 200 && url_struct->server_status < 300)))
	{
		CSS1_Media media = lo_css_media(load->top_state);

		f->sheet = CSS1_ParseSheet(load->buf, load->len,
			url_struct->address ? url_struct->address : f->url,
			NET_MakeAbsoluteURL, &media);
	}
	NET_FreeURLStruct(url_struct);
	XP_FREEIF(load->buf);
	load->len = load->size = 0;
	lo_css_next(load);
}

/* Starts loading: sheet is a STYLE element's (with imports), or NULL for
 * a LINK to url. Blocks layout until it's done.
 */
static void
lo_css_start(MWContext *context, lo_DocState *state, CSS1_Sheet *sheet,
	char *url)
{
	lo_TopState *top_state = state->top_state;
	lo_CSSLoad *load;
	LO_Element *ele;

	load = XP_NEW_ZAP(lo_CSSLoad);
	ele = load ? lo_NewElement(context, state, LO_SCRIPT, NULL, 0) : NULL;
	if (!ele)
	{
		XP_FREEIF(load);
		CSS1_FreeSheet(sheet);
		XP_FREEIF(url);
		top_state->out_of_memory = TRUE;
		return;
	}
	ele->type = LO_UNKNOWN;
	ele->lo_any.ele_id = NEXT_ELEMENT;
	top_state->layout_blocking_element = ele;
	top_state->css_load = load;

	load->context = context;
	load->top_state = top_state;
	load->block_ele = ele;
	load->frames[0].sheet = sheet;
	load->frames[0].url = url;
	load->starting = TRUE;
	if (sheet)
		lo_css_next(load);
	else if (!lo_css_fetch(load, url))
		lo_css_finish(load);
	/* NET_GetURL may have finished it already */
	if (top_state->css_load == load)
		load->starting = FALSE;
}

void
lo_CSSOrphanLoad(lo_TopState *top_state)
{
	if (top_state->css_load)
	{
		top_state->css_load->top_state = NULL;
		top_state->css_load = NULL;
	}
}

void
lo_ProcessStyleTag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	char *buf;
	int32 len;
	CSS1_Sheet *sheet;
	CSS1_Media media;

	if (!tag->is_end)
	{
		char *type, *media_list;

		/* the text is collected in line_buf, uninterpreted */
		lo_FlushLineBuffer(context, state);
		state->text_divert = P_STYLE;
		top_state->in_style = TRUE;

		type = lo_css_param(context, tag, PARAM_TYPE);
		media_list = lo_css_param(context, tag, PARAM_MEDIA);
		media = lo_css_media(top_state);
		top_state->style_wanted = LO_StyleSheetsEnabled(context) &&
			!state->in_relayout && top_state->style_stack &&
			lo_css_type_ok(type) && CSS1_MediaMatches(media_list, &media);
		XP_FREEIF(type);
		XP_FREEIF(media_list);
		return;
	}

	if (!top_state->in_style)
		return;
	top_state->in_style = FALSE;
	state->text_divert = P_UNKNOWN;
	len = state->line_buf_len;
	state->line_buf_len = 0;
	if (!top_state->style_wanted || !top_state->style_stack)
		return;

	STYLESTACK_SetSaveOn(top_state->style_stack, TRUE);
	media = lo_css_media(top_state);
	PA_LOCK(buf, char *, state->line_buf);
	sheet = CSS1_ParseSheet(buf, len, top_state->base_url,
		NET_MakeAbsoluteURL, &media);
	PA_UNLOCK(state->line_buf);
	if (!sheet)
	{
		top_state->out_of_memory = TRUE;
		return;
	}
	if (CSS1_ImportCount(sheet) > 0)
		lo_css_start(context, state, sheet, NULL);
	else if (SML_GetSheets(top_state->style_stack))
		CSS1_AddSheet(SML_GetSheets(top_state->style_stack), sheet);
	else
		CSS1_FreeSheet(sheet);
}

void
lo_ProcessLinkTag(MWContext *context, lo_DocState *state, PA_Tag *tag)
{
	lo_TopState *top_state = state->top_state;
	char *rel, *type, *media_list, *href, *url;
	CSS1_Media media;
	XP_Bool wanted;

	if (state->in_relayout || !top_state->style_stack ||
	    !LO_StyleSheetsEnabled(context))
		return;
	rel = lo_css_param(context, tag, PARAM_REL);
	/* alternate style sheets aren't used unless chosen, which we can't */
	wanted = lo_css_has_word(rel, "stylesheet") &&
		!lo_css_has_word(rel, "alternate");
	XP_FREEIF(rel);
	if (!wanted)
		return;

	type = lo_css_param(context, tag, PARAM_TYPE);
	media_list = lo_css_param(context, tag, PARAM_MEDIA);
	media = lo_css_media(top_state);
	wanted = lo_css_type_ok(type) && CSS1_MediaMatches(media_list, &media);
	XP_FREEIF(type);
	XP_FREEIF(media_list);
	href = wanted ? lo_css_param(context, tag, PARAM_HREF) : NULL;
	if (!href)
		return;
	lo_StripTextWhitespace(href, XP_STRLEN(href));
	url = *href ? NET_MakeAbsoluteURL(top_state->base_url, href) : NULL;
	XP_FREE(href);
	if (!url)
		return;
	/* as for SCRIPT SRC: a page from the net can't read local files */
	if (NET_URL_Type(url) == FILE_TYPE_URL &&
	    NET_URL_Type(top_state->url) != FILE_TYPE_URL)
	{
		XP_FREE(url);
		return;
	}
	STYLESTACK_SetSaveOn(top_state->style_stack, TRUE);
	lo_css_start(context, state, NULL, url);
}

static int
lo_css_write(NET_StreamClass *stream, const char *str, int32 len)
{
	lo_CSSLoad *load = (lo_CSSLoad *)stream->data_object;

	if (load->too_big || len <= 0)
		return 1;
	if (load->len + len > CSS_MAX_SIZE)
	{
		load->too_big = TRUE;
		return 1;
	}
	if (load->len + len > load->size)
	{
		int32 size = load->size ? load->size : 4096;
		char *buf;

		while (size < load->len + len)
			size *= 2;
		buf = (char *)XP_REALLOC(load->buf, size);
		if (!buf)
		{
			load->too_big = TRUE;
			return 1;
		}
		load->buf = buf;
		load->size = size;
	}
	XP_MEMCPY(load->buf + load->len, str, len);
	load->len += len;
	return 1;
}

static void
lo_css_complete(NET_StreamClass *stream)
{
	(void)stream;
}

static void
lo_css_abort(NET_StreamClass *stream, int status)
{
	(void)stream;
	(void)status;
}

static unsigned int
lo_css_ready(NET_StreamClass *stream)
{
	(void)stream;
	return MAX_WRITE_READY;
}

/* The text/css converter. A style sheet fetched by layout is collected for
 * lo_css_exit; one opened as a page is shown as plain text.
 */
NET_StreamClass *
LO_NewCSSStream(FO_Present_Types format_out, void *data, URL_Struct *urls,
	MWContext *context)
{
	lo_CSSLoad *load;

	for (load = lo_css_loads; load; load = load->next)
		if (load == urls->fe_data)
			return NET_NewStream("StyleSheet", lo_css_write,
				lo_css_complete, lo_css_abort, lo_css_ready, load, context);
	return NET_PlainTextConverter(format_out, data, urls, context);
}
