/* dlname: the name and Mac file type a download is saved with. Portable,
 * so the Linux harness (claude/hosttest) runs it too. */
#ifndef DLNAME_H
#define DLNAME_H

#include "net.h"

/* The name to offer in the Save dialog: the Content-Disposition name, or
 * else the last part of the URL's path, with any folder parts, colons,
 * control characters and leading dots or spaces taken out. UTF-8,
 * allocated with XP_ALLOC; NULL only when out of memory. */
char *DL_SuggestName(URL_Struct *url);

/* Shorten name in place to at most max bytes, keeping its extension
 * (".tar.gz" counts as one). utf8 says not to cut a UTF-8 character in
 * two; pass FALSE for a MacRoman name. */
void DL_FitName(char *name, size_t max, XP_Bool utf8);

/* A helper's mime.*.load_action: what to do with a file downloaded. */
enum { DL_ACTION_SAVE = 0, DL_ACTION_OPEN = 1, DL_ACTION_INTERNAL = 2,
       DL_ACTION_UNKNOWN = 3 };

/* The Finder type and creator for url's file, saved under name, from the
 * mime.* preferences (Netscape's helper table, macprefsNav.js): by MIME
 * type, else by extension. A file saved still encoded (a .tar.gz sent
 * with Content-Encoding: gzip) goes by its extension only. Returns the
 * matching helper's load action, DL_ACTION_SAVE if none matched. */
int32 DL_FileTypes(URL_Struct *url, const char *name,
		   uint32 *type, uint32 *creator);

/* A Mac server (Hotline) sends the file's own type and creator; they
 * replace the ones found above. */
void DL_ServerTypes(URL_Struct *url, uint32 *type, uint32 *creator);

#endif
