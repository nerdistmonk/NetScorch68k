#ifndef BOOKMARKS_H
#define BOOKMARKS_H

/* Bookmarks, kept in a file in the Netscape bookmarks.html format that
 * other browsers import. Titles are Mac Roman. Adding and removing change
 * only that bookmark's line, so folders and anything else in the file stay. */

#define MARKS_MAX 200 /* bookmarks listed */

/* Reads the file at path; call once, first. A missing file gives the
 * factory bookmarks. */
void Marks_Load(const char *path);

int Marks_Count(void);
const char *Marks_URL(int i);
const char *Marks_Title(int i); /* the URL, for one with no title */
int Marks_Find(const char *url); /* its index, or -1 */

/* These save the file. 0, leaving the bookmarks as they were, if the file
 * is full, couldn't be read or couldn't be written. */
int Marks_Add(const char *url, const char *title);
int Marks_Remove(int i);

#endif
