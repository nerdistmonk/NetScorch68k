/* See bookmarks.h. Only stdio, so claude/hosttest can run it. */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "bookmarks.h"

#define MAX_FILE (256L * 1024)
#define MAX_URL 2000
#define MAX_TITLE 255
#define EOL "\r" /* Mac line ends */

#define FACTORY(url, title) "    <DT><A HREF=\"" url "\">" title "</A>" EOL

/* What a Mac with no bookmarks file starts with. */
static const char header[] =
	"<!DOCTYPE NETSCAPE-Bookmark-file-1>" EOL
	"<META HTTP-EQUIV=\"Content-Type\" "
	"CONTENT=\"text/html; charset=x-mac-roman\">" EOL
	"<TITLE>Bookmarks</TITLE>" EOL
	"<H1>Bookmarks</H1>" EOL
	"<DL><p>" EOL
	FACTORY("https://gophervista.benjojo.co.uk/", "GopherVista")
	FACTORY("https://ooh.directory/", "ooh.directory")
	FACTORY("https://system7today.com/forums/", "System 7 Today Forums")
	FACTORY("https://macintoshgarden.org/", "Macintosh Garden")
	FACTORY("http://altexxanet.org/", "Altexxa Net")
	FACTORY("http://frogfind.com/", "FrogFind")
	FACTORY("https://www.wiby.org/", "Wiby")
	FACTORY("https://lite.duckduckgo.com/lite/", "DuckDuckGo Lite")
	FACTORY("https://www.bing.com/", "Bing")
	FACTORY("hotline://hltracker.com:5498/", "Hotline: hltracker.com")
	FACTORY("hotline://hotline.duckdns.org:5498/",
		"Hotline: hotline.duckdns.org")
	FACTORY("hotline://hotline.ubersoft.org:5498/",
		"Hotline: hotline.ubersoft.org")
	FACTORY("hotline://tracked.nailbat.com:5498/",
		"Hotline: tracked.nailbat.com")
	FACTORY("hotline://tracker.preterhuman.net:5498/",
		"Hotline: tracker.preterhuman.net")
	FACTORY("hotline://tracker.vespernet.net:5498/",
		"Hotline: tracker.vespernet.net")
	FACTORY("https://hotline.retro-os.live/HotlineServers/",
		"Hotline Servers (retro-os.live)")
	FACTORY("https://tracker.bigredh.com/", "Hotline Servers (bigredh.com)")
	FACTORY("http://gopher.quux.org:70/Software/Gopher/servers",
		"Gopher Servers")
	FACTORY("http://gopher.quux.org:70/", "Quux Gopher")
	FACTORY("https://wiki.archiveteam.org/index.php/FTP/List", "FTP Sites")
	"</DL><p>" EOL;

static const struct {
	char c;
	const char *name;
} entities[] = {
	{ '&', "&amp;" }, { '<', "&lt;" }, { '>', "&gt;" },
	{ '"', "&quot;" }, { '\'', "&#39;" }
};
#define ENTITY_N (sizeof entities / sizeof entities[0])

typedef struct {
	char *url, *title;
	long start, end; /* its "<DT><A ...>...</A>" line in doc */
} mark;

static char *file_path;
static char *doc; /* the whole file; NULL if it couldn't be read */
static mark marks[MARKS_MAX];
static int mark_n;

static char *copy_text(const char *s, long n)
{
	char *out = (char *)malloc((size_t)n + 1);
	long i = 0, o = 0;
	size_t e, len;

	if (!out)
		return NULL;
	while (i < n) {
		for (e = 0; e < ENTITY_N; e++) {
			len = strlen(entities[e].name);
			if ((long)len <= n - i &&
			    !strncasecmp(s + i, entities[e].name, len))
				break;
		}
		if (e < ENTITY_N) {
			out[o++] = entities[e].c;
			i += (long)strlen(entities[e].name);
		} else {
			out[o++] = (unsigned char)s[i] < ' ' ? ' ' : s[i];
			i++;
		}
	}
	out[o] = '\0';
	return out;
}

static const char *find_tag(const char *p, const char *tag)
{
	size_t len = strlen(tag);

	for (; (p = strchr(p, '<')) != NULL; p++)
		if (!strncasecmp(p, tag, len))
			break;
	return p;
}

/* Whether the n bytes before p are s, ignoring case. */
static int preceded(const char *p, const char *s, long n)
{
	return p - doc >= n && !strncasecmp(p - n, s, (size_t)n);
}

static void parse(void)
{
	const char *p = doc, *a, *q, *href, *href_end, *title, *end, *s;
	mark *m;

	while (mark_n) {
		mark_n--;
		free(marks[mark_n].url);
		free(marks[mark_n].title);
	}
	while (p && mark_n < MARKS_MAX && (a = find_tag(p, "<A ")) != NULL) {
		/* Attributes, which may hold '>' inside quotes. */
		href = href_end = NULL;
		for (q = a + 3; *q && *q != '>'; q++) {
			if (*q != '"')
				continue;
			end = strchr(q + 1, '"');
			if (!end)
				break;
			if (q - a >= 8 && !strncasecmp(q - 5, "HREF=", 5) &&
			    (unsigned char)q[-6] <= ' ') {
				href = q + 1;
				href_end = end;
			}
			q = end;
		}
		p = a + 3;
		if (*q != '>')
			continue;
		title = q + 1;
		end = find_tag(title, "</A>");
		if (!end)
			break;
		p = end + 4;
		if (!href || href_end == href)
			continue;
		m = &marks[mark_n];
		m->url = copy_text(href, (long)(href_end - href));
		m->title = copy_text(title, (long)(end - title));
		if (!m->url || !m->title) {
			free(m->url);
			free(m->title);
			break;
		}
		/* The line: back over "<DT>" and indentation, on over the
		 * line end. */
		s = a;
		if (preceded(s, "<DT>", 4))
			s -= 4;
		while (preceded(s, " ", 1) || preceded(s, "\t", 1))
			s--;
		m->start = (long)(s - doc);
		if (*p == '\r')
			p++;
		if (*p == '\n')
			p++;
		m->end = (long)(p - doc);
		mark_n++;
	}
}

/* The file's text, or NULL; *missing if there is no such file. */
static char *read_file(const char *path, int *missing)
{
	FILE *f = fopen(path, "rb");
	char *buf;
	size_t n;

	*missing = !f && errno == ENOENT;
	if (!f)
		return NULL;
	buf = (char *)malloc(MAX_FILE + 1);
	if (buf) {
		n = fread(buf, 1, MAX_FILE + 1, f);
		if (ferror(f) || n > MAX_FILE || memchr(buf, '\0', n)) {
			free(buf);
			buf = NULL;
		} else {
			char *fit = (char *)realloc(buf, n + 1);

			if (fit)
				buf = fit;
			buf[n] = '\0';
		}
	}
	fclose(f);
	return buf;
}

/* "<path> new", written whole before it replaces the file. */
static char *temp_path(void)
{
	char *t = (char *)malloc(strlen(file_path) + 5);

	if (t)
		sprintf(t, "%s new", file_path);
	return t;
}

void Marks_Load(const char *path)
{
	int missing;
	char *t;

	free(doc);
	doc = NULL;
	free(file_path);
	file_path = (char *)malloc(strlen(path) + 1);
	if (file_path) {
		strcpy(file_path, path);
		doc = read_file(path, &missing);
		if (!doc && missing) {
			/* A save that stopped between deleting and renaming. */
			t = temp_path();
			if (t)
				doc = read_file(t, &missing);
			free(t);
			if (!doc && missing) {
				doc = (char *)malloc(sizeof header);
				if (doc)
					strcpy(doc, header);
			}
		}
	}
	parse();
}

/* Replaces doc[start, end) with text and saves; frees nothing of the old
 * doc unless the new one reached the disk. */
static int splice(long start, long end, const char *text)
{
	size_t tail = strlen(doc + end), n = strlen(text);
	char *out, *t;
	FILE *f;
	int ok = 0;

	if ((size_t)start + n + tail > MAX_FILE)
		return 0;
	out = (char *)malloc((size_t)start + n + tail + 1);
	t = temp_path();
	if (out && t) {
		memcpy(out, doc, (size_t)start);
		memcpy(out + start, text, n);
		memcpy(out + start + n, doc + end, tail + 1);
		f = fopen(t, "wb");
		if (f) {
			size_t len = (size_t)start + n + tail;

			ok = fwrite(out, 1, len, f) == len;
			ok = !fclose(f) && ok;
			if (ok)
				ok = !rename(t, file_path);
			else
				remove(t);
		}
	}
	free(t);
	if (!ok) {
		free(out);
		return 0;
	}
	free(doc);
	doc = out;
	parse();
	return 1;
}

int Marks_Count(void)
{
	return mark_n;
}

const char *Marks_URL(int i)
{
	return marks[i].url;
}

const char *Marks_Title(int i)
{
	return *marks[i].title ? marks[i].title : marks[i].url;
}

int Marks_Find(const char *url)
{
	int i;

	for (i = 0; i < mark_n; i++)
		if (!strcmp(marks[i].url, url))
			return i;
	return -1;
}

static char *escape(char *out, const char *s, size_t max)
{
	size_t i, e;

	for (i = 0; s[i] && i < max; i++) {
		for (e = 0; e < ENTITY_N; e++)
			if (entities[e].c == s[i])
				break;
		if (e < ENTITY_N)
			out += sprintf(out, "%s", entities[e].name);
		else
			*out++ = (unsigned char)s[i] < ' ' ? ' ' : s[i];
	}
	*out = '\0';
	return out;
}

int Marks_Add(const char *url, const char *title)
{
	const char *list_end = NULL, *p;
	char *line, *o;
	long at;
	int ok;

	if (!doc || mark_n >= MARKS_MAX || !*url || strlen(url) > MAX_URL)
		return 0;
	/* Before the outermost list's end, or at the end of the file. */
	for (p = doc; (p = find_tag(p, "</DL")) != NULL; p++)
		list_end = p;
	at = list_end ? (long)(list_end - doc) : (long)strlen(doc);
	line = (char *)malloc(6 * (strlen(url) + MAX_TITLE) + 64);
	if (!line)
		return 0;
	o = line;
	if (at && doc[at - 1] != '\r' && doc[at - 1] != '\n')
		o += sprintf(o, EOL);
	o += sprintf(o, "    <DT><A HREF=\"");
	o = escape(o, url, MAX_URL);
	o += sprintf(o, "\">");
	o = escape(o, title, MAX_TITLE);
	sprintf(o, "</A>" EOL);
	ok = splice(at, at, line);
	free(line);
	return ok;
}

int Marks_Remove(int i)
{
	if (!doc || i < 0 || i >= mark_n)
		return 0;
	return splice(marks[i].start, marks[i].end, "");
}
