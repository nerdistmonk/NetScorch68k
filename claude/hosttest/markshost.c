/*
 * markshost: checks cmd/macfe68k/bookmarks.c. Run by check.sh in a scratch
 * directory; prints "markshost: all N checks passed" or each failure.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bookmarks.h"

static int checks, failures;

static void
check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		failures++;
		printf("markshost: FAILED: %s\n", what);
	}
}

static void
put(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");

	if (!f || fputs(text, f) == EOF || fclose(f))
		exit(2);
}

static const char *
get(const char *path)
{
	static char buf[4096];
	FILE *f = fopen(path, "rb");
	size_t n;

	if (!f)
		return "";
	n = fread(buf, 1, sizeof buf - 1, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

int
main(void)
{
	/* Another browser's file: folders, other attributes, LF ends. */
	static const char imported[] =
		"<DL><p>\n    <DT><H3>Folder</H3>\n    <DL><p>\n"
		"        <DT><A ADD_DATE=\"1\" HREF=\"http://in/\" "
		"ICON=\"a>b\">Inside</A>\n    </DL><p>\n</DL><p>\n";
	const char *odd = "http://x/?a=1&b=\"<2>'";
	char url[32];
	int i;

	remove("marks");
	Marks_Load("marks");
	check(Marks_Count() == 20, "no file gives the factory bookmarks");
	while (Marks_Count() && Marks_Remove(0))
		;
	Marks_Load("marks");
	check(Marks_Count() == 0, "removed factory bookmarks stay removed");
	check(Marks_Add(odd, "A <b> & \"c\"\n;(-"), "add");
	check(Marks_Add("http://two/", ""), "add with no title");
	Marks_Load("marks");
	check(Marks_Count() == 2, "two saved");
	check(!strcmp(Marks_URL(0), odd), "URL round trip");
	check(!strcmp(Marks_Title(0), "A <b> & \"c\" ;(-"), "title round trip");
	check(!strcmp(Marks_Title(1), "http://two/"), "URL as title");
	check(Marks_Find("http://two/") == 1, "find");
	check(Marks_Find("http://two") == -1, "find is exact");
	check(Marks_Remove(0), "remove");
	Marks_Load("marks");
	check(Marks_Count() == 1 && Marks_Find("http://two/") == 0,
	      "the other stays");

	put("marks", imported);
	Marks_Load("marks");
	check(Marks_Count() == 1 && !strcmp(Marks_URL(0), "http://in/") &&
	      !strcmp(Marks_Title(0), "Inside"), "imported file read");
	check(Marks_Add("http://new/", "New"), "add to imported file");
	check(Marks_Remove(1) && !strcmp(get("marks"), imported),
	      "add and remove leave the rest alone");

	/* A save stopped after the old file was deleted. */
	rename("marks", "marks new");
	Marks_Load("marks");
	check(Marks_Count() == 1, "temporary file recovered");
	remove("marks new");

	put("marks", "<DL><p>\r");
	Marks_Load("marks");
	check(Marks_Add("http://a/", "a") && Marks_Count() == 1,
	      "file with no list end");

	put("marks", "<DL><p>\r</DL><p>\r");
	Marks_Load("marks");
	for (i = 0; i < MARKS_MAX; i++) {
		sprintf(url, "http://%d/", i);
		if (!Marks_Add(url, url))
			break;
	}
	check(i == MARKS_MAX && !Marks_Add("http://over/", ""), "the limit");
	remove("marks");

	if (!failures)
		printf("markshost: all %d checks passed\n", checks);
	return failures != 0;
}
