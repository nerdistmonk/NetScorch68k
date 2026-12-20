/* csshost: runs NetScorch's CSS parser and cascade (lib/libstyle/css1*.c)
 * natively over a script, printing what each element ends up with. See
 * claude/test.md, "Host harness". The script, one command per line:
 *
 *   # ...              a comment (echoed)
 *   @media W H         the viewport for media queries (default 800 600)
 *   @base URL          the URL of the next @sheet (default http://h/d/p.html)
 *   @file URL          the lines up to @end are the sheet at URL, for @import
 *   @sheet             the lines up to @end are a sheet: it's parsed, its
 *                      @imports are filled in from the @files, and it's added
 *   @mq LIST           prints whether the media query list matches
 *   @reset             drops the sheets and the element stack
 *   + TAG [.CLS] [#ID] [[NAME=VALUE]...] [:link|:visited] [{DECLS}]
 *                      pushes an element (with that style attribute) and
 *                      prints the properties it gets; .CLS may be "a b"
 *                      quoted, as .'a b'; [NAME] is a bare attribute
 *   -                  pops an element
 *   @pseudo first-line|first-letter
 *                      prints the pseudo-element's style for the element
 *                      on top
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xp.h"
#include "stystruc.h"
#include "stystack.h"
#include "css1.h"

#define MAX_FILES 32

static struct {
	char *url;
	char *text;
} files[MAX_FILES];
static int nfiles;

static CSS1_Media media = { 800, 600 };
static char base[4096] = "http://h/d/p.html";

static char *
resolve(char *b, char *rel)
{
	const char *slash;
	char *out;
	size_t n;

	if (strstr(rel, "://"))
		return strdup(rel);
	if (rel[0] == '/') {
		const char *host = strstr(b, "://");

		slash = host ? strchr(host + 3, '/') : NULL;
	} else {
		slash = strrchr(b, '/');
	}
	n = slash ? (size_t)(slash - b) : strlen(b);
	out = malloc(n + strlen(rel) + 2);
	if (!out)
		return NULL;
	memcpy(out, b, n);
	out[n] = 0;
	if (rel[0] != '/')
		strcat(out, "/");
	strcat(out, rel);
	/* "a/b/../c" is "a/c", as NET_MakeAbsoluteURL makes it */
	for (;;) {
		char *dots = strstr(out, "/../"), *prev;

		if (!dots)
			break;
		for (prev = dots - 1; prev > out && *prev != '/'; prev--)
			;
		if (prev <= out || prev[-1] == '/')
			break;
		memmove(prev, dots + 3, strlen(dots + 3) + 1);
	}
	return out;
}

static const char *
find_file(const char *url)
{
	int i;

	for (i = 0; i < nfiles; i++)
		if (!strcmp(files[i].url, url))
			return files[i].text;
	return NULL;
}

/* Fills in sheet's imports from the @files, as the browser's loader does:
 * an import of a sheet that's importing it is skipped, and it stops at 8
 * levels. chain[0..depth) are the URLs of the sheets being imported.
 */
static void
load_imports(CSS1_Sheet *sheet, const char **chain, int depth)
{
	int32 i;

	for (i = 0; i < CSS1_ImportCount(sheet); i++) {
		const char *url = CSS1_ImportURL(sheet, i);
		const char *text = find_file(url);
		CSS1_Sheet *child;
		int k;

		for (k = 0; k < depth; k++)
			if (!strcmp(chain[k], url))
				break;
		printf("  import %s%s\n", url, k < depth ? " (cycle)" : text ? "" : " (missing)");
		if (!text || k < depth || depth >= 8)
			continue;
		child = CSS1_ParseSheet(text, (int32)strlen(text), (char *)url, resolve, &media);
		chain[depth] = url;
		if (child)
			load_imports(child, chain, depth + 1);
		CSS1_SetImport(sheet, i, child);
	}
}

static char *
need(char *p)
{
	if (!p) {
		fprintf(stderr, "out of memory\n");
		exit(2);
	}
	return p;
}

/* Reads lines up to @end. */
static char *
read_block(FILE *in)
{
	char line[4096];
	char *s = NULL;
	size_t len = 0;

	while (fgets(line, sizeof line, in)) {
		size_t l = strlen(line);
		char *ns;

		if (!strncmp(line, "@end", 4))
			break;
		ns = need(realloc(s, len + l + 1));
		s = ns;
		memcpy(s + len, line, l + 1);
		len += l;
	}
	return s ? s : need(strdup(""));
}

static void
print_style(StyleStruct *style)
{
	int32 i;
	const char *key;
	int any = 0;

	for (i = 0; (key = CSS1_KeyName(i)) != NULL; i++) {
		char *v = STYLESTRUCT_GetString(style, (char *)key);

		if (v) {
			printf(" %s=%s", key, v);
			free(v);
			any = 1;
		}
	}
	if (!any)
		printf(" (none)");
	printf("\n");
}

/* The next word of *p: up to a space, or quoted with ''. */
static char *
word(char **p)
{
	char *s = *p, *e;

	while (*s == ' ')
		s++;
	if (*s == '\'') {
		e = strchr(++s, '\'');
		if (!e)
			e = s + strlen(s);
	} else {
		for (e = s; *e && *e != ' '; e++)
			;
	}
	*p = *e ? e + 1 : e;
	return need(strndup(s, (size_t)(e - s)));
}

static char *
memdup(const char *s, size_t n)
{
	char *d = malloc(n);

	if (!d) {
		fprintf(stderr, "out of memory\n");
		exit(2);
	}
	memcpy(d, s, n);
	return d;
}

static void
push(StyleAndTagStack *stack, char *args)
{
	char *name, *cls = NULL, *id = NULL, *attr = NULL;
	char attrs[512];
	size_t alen = 0;
	uint8 link = CSS1_NOT_LINK;
	char *brace = strchr(args, '{');

	if (brace) {
		char *close = strrchr(brace, '}');

		attr = strndup(brace + 1, close ? (size_t)(close - brace - 1) : strlen(brace + 1));
		*brace = 0;
	}
	name = word(&args);
	printf("%s", name);
	while (*args) {
		char *w;

		while (*args == ' ')
			args++;
		if (!*args)
			break;
		if (*args == '.') {
			args++;
			free(cls);
			cls = word(&args);
			printf(" .'%s'", cls);
		} else if (*args == '[') {
			/* [name] or [name=value], the value up to the ']' */
			char *e = strchr(args, ']'), *eq;

			if (!e)
				e = args + strlen(args);
			eq = memchr(args, '=', (size_t)(e - args));
			printf(" %.*s%s", (int)(e - args), args, *e ? "]" : "");
			if (!eq)
				eq = e;
			if (alen + (size_t)(e - args) + 2 < sizeof attrs) {
				memcpy(attrs + alen, args + 1, (size_t)(eq - args - 1));
				alen += (size_t)(eq - args - 1);
				attrs[alen++] = 0;
				if (eq < e) {
					memcpy(attrs + alen, eq + 1, (size_t)(e - eq - 1));
					alen += (size_t)(e - eq - 1);
				}
				attrs[alen++] = 0;
			}
			args = *e ? e + 1 : e;
		} else if (*args == '#') {
			args++;
			free(id);
			id = word(&args);
			printf(" #%s", id);
		} else {
			w = word(&args);
			if (!strcmp(w, ":link"))
				link = CSS1_LINK;
			else if (!strcmp(w, ":visited"))
				link = CSS1_VISITED;
			printf(" %s", w);
			free(w);
		}
	}
	if (attr)
		printf(" {%s}", attr);
	printf(":");
	attrs[alen++] = 0;
	if (STYLESTACK_PushTag(stack, name, cls, id, link,
						   alen > 1 ? memdup(attrs, alen) : NULL) != PUSH_TAG_SUCCESS) {
		printf(" push failed\n");
		free(attr);
		return;
	}
	if (attr) {
		CSS1_ApplyStyleAttribute(STYLESTACK_GetStyleByIndex(stack, 0), attr,
			(int32)strlen(attr), base, resolve);
		free(attr);
	}
	print_style(STYLESTACK_GetStyleByIndex(stack, 0));
}

static StyleAndTagStack *
new_stack(void)
{
	StyleAndTagStack *s = SML_StyleStack_Factory_Create();

	if (!s) {
		fprintf(stderr, "out of memory\n");
		exit(2);
	}
	STYLESTACK_SetSaveOn(s, TRUE);
	return s;
}

int
main(int argc, char **argv)
{
	FILE *in = argc > 1 ? fopen(argv[1], "r") : stdin;
	StyleAndTagStack *stack;
	char line[4096];
	int i;

	if (!in) {
		perror(argv[1]);
		return 2;
	}
	stack = new_stack();
	while (fgets(line, sizeof line, in)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!line[0])
			continue;
		if (line[0] == '#') {
			printf("%s\n", line);
		} else if (!strncmp(line, "@media ", 7)) {
			media.width = atoi(line + 7);
			media.height = atoi(strchr(line + 7, ' ') ? strchr(line + 7, ' ') + 1 : "0");
		} else if (!strncmp(line, "@base ", 6)) {
			snprintf(base, sizeof base, "%s", line + 6);
		} else if (!strncmp(line, "@file ", 6)) {
			if (nfiles < MAX_FILES) {
				files[nfiles].url = strdup(line + 6);
				files[nfiles].text = read_block(in);
				nfiles++;
			}
		} else if (!strcmp(line, "@sheet")) {
			char *text = read_block(in);
			CSS1_Sheet *sheet = CSS1_ParseSheet(text, (int32)strlen(text), base, resolve, &media);

			printf("sheet\n");
			if (sheet) {
				const char *chain[8];

				chain[0] = base;
				load_imports(sheet, chain, 1);
				CSS1_AddSheet(SML_GetSheets(stack), sheet);
			} else {
				printf("  out of memory\n");
			}
			free(text);
		} else if (!strncmp(line, "@mq ", 4)) {
			printf("mq '%s': %s\n", line + 4, CSS1_MediaMatches(line + 4, &media) ? "yes" : "no");
		} else if (!strncmp(line, "@pseudo ", 8)) {
			StyleStruct *style = STYLESTRUCT_Factory_Create();
			int which = !strcmp(line + 8, "first-line") ? CSS1_FIRST_LINE : CSS1_FIRST_LETTER;

			if (!style) {
				fprintf(stderr, "out of memory\n");
				exit(2);
			}
			printf("  ::%s:", line + 8);
			CSS1_CascadePseudo(SML_GetSheets(stack), stack, which, style);
			print_style(style);
			STYLESTRUCT_Delete(style);
		} else if (!strcmp(line, "@reset")) {
			STYLESTACK_Delete(stack);
			stack = new_stack();
			printf("reset\n");
		} else if (line[0] == '+') {
			push(stack, line + 1);
		} else if (!strcmp(line, "-")) {
			TagStruct *tag = STYLESTACK_GetTagByIndex(stack, 0);

			if (tag)
				STYLESTACK_PopTag(stack, tag->name);
		} else {
			printf("?? %s\n", line);
		}
	}
	STYLESTACK_Delete(stack);
	for (i = 0; i < nfiles; i++) {
		free(files[i].url);
		free(files[i].text);
	}
	if (in != stdin)
		fclose(in);
	return 0;
}
