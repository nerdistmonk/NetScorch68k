#ifndef XPFILE68K_H
#define XPFILE68K_H

/* Creates the disk cache's folder in the app's folder if it is missing. */
void fe68k_MakeCacheFolder(void);

/* A file's path from its volume, "/Volume/folder/file", malloc'd (XP_FREE).
 * A '/' in a name becomes ':', which can't occur in a Mac name, as in
 * CFileMgr::EncodeMacPath; xp_FileName turns it back. With escape, each
 * name is URL-escaped, for a file: URL. */
#ifdef __FILES__
char *fe68k_SpecPath(const FSSpec *fs, int escape);
#endif

#endif
