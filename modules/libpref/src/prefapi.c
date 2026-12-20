/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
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

#include "xp_core.h"
#include "xp_mcom.h"
#include "xp_qsort.h"
#include <errno.h>

#include "prefldap.h"
#include "prefapi.h"

#if defined(XP_MAC) || defined(XP_UNIX)
#include "fe_proto.h"
#endif
#if defined(XP_WIN) || defined(XP_OS2)
#include "npapi.h"
#include "assert.h"
#define NOT_NULL(X)	X
#define XP_ASSERT(X) assert(X)
#define LINEBREAK "\n"
#endif
#include "sechash.h"
#ifndef NSPR20
#include "prhash.h"
#else
#include "plhash.h"
#endif

#if defined(XP_MAC) && defined (__MWERKS__)
/* Can't get the xp people to fix warnings... */
#pragma require_prototypes off
#endif

static char *				m_filename = NULL;
static char *				m_lifilename = NULL;
static struct CallbackNode*	m_Callbacks = NULL;
static XP_Bool				m_ErrorOpeningUserPrefs = FALSE;
static XP_Bool				m_CallbacksEnabled = FALSE;
static XP_Bool				m_IsAnyPrefLocked = FALSE;
static XP_Bool				m_DefaultsRead = FALSE;
/* The last script error (pref_ReadScript), and the user prefs file's
 * (pref_OpenFile) for PREF_UserPrefsError. */
static int					m_ErrorLine = 0;
static const char *			m_Error = NULL;
static int					m_UserErrorLine = 0;
static const char *			m_UserError = NULL;
static PRHashTable*			m_HashTable = NULL;

/* LI_STUFF - PREF_LILOCAL here to flag prefs as transferable or not */
typedef enum { PREF_LOCKED = 1, PREF_USERSET = 2, PREF_CONFIG = 4,
			   PREF_STRING = 8, PREF_INT = 16, PREF_BOOL = 32, 
			   PREF_LILOCAL = 64 } PrefType;
/* LI_STUFF  PREF_SETLI here to flag prefs as transferable or not */
typedef enum { PREF_SETDEFAULT, PREF_SETUSER, 
			   PREF_LOCK, PREF_SETCONFIG, PREF_SETLI } PrefAction;

#define PREF_IS_LOCKED(pref)			((pref)->flags & PREF_LOCKED)
#define PREF_IS_CONFIG(pref)			((pref)->flags & PREF_CONFIG)
#define PREF_HAS_USER_VALUE(pref)		((pref)->flags & PREF_USERSET)
#define PREF_HAS_LI_VALUE(pref)			((pref)->flags & PREF_LILOCAL) /* LI_STUFF */

typedef union
{
	char*		stringVal;
	int32		intVal;
	XP_Bool		boolVal;
} PrefValue;
 
typedef struct 
{
	PrefValue	defaultPref;
	PrefValue	userPref;
	uint8		flags;
} PrefNode;

/* Hash table allocation */
PR_IMPLEMENT(void *)
pref_AllocTable(void *pool, size_t size)
{
    (void)pool;
    return malloc(size);
}

PR_IMPLEMENT(void) 
pref_FreeTable(void *pool, void *item)
{
    (void)pool;
    free(item);		/* free items? */
}

/*
 * Each entry carries its own copy of the pref's name, just past the
 * entry; pref_HashPref points the key at it once the entry is added.
 */
PR_IMPLEMENT(PRHashEntry *)
pref_AllocEntry(void *pool, const void *key)
{
    size_t len = strlen((const char *)key) + 1;
    PRHashEntry *he = (PRHashEntry *)malloc(sizeof(PRHashEntry) + len);

    (void)pool;
    if (he)
        memcpy(he + 1, key, len);
    return he;
}

PR_IMPLEMENT(void)
pref_FreeEntry(void *pool, PRHashEntry *he, uint flag)
{
	PrefNode *pref = (PrefNode *) he->value;
	(void)pool;
	if (pref) {
		if (pref->flags & PREF_STRING) {
			XP_FREEIF(pref->defaultPref.stringVal);
			XP_FREEIF(pref->userPref.stringVal);
		}
		XP_FREE(he->value);
	}

    if (flag == HT_FREE_ENTRY)
        XP_FREE(he);
}

static PRHashAllocOps pref_HashAllocOps = {
	pref_AllocTable, pref_FreeTable,
	pref_AllocEntry, pref_FreeEntry
};

#include "prlink.h"
extern PRLibrary *pref_LoadAutoAdminLib(void);
PRLibrary *m_AutoAdminLib = NULL;

/* -- Privates */
struct CallbackNode {
	char*					domain;
	PrefChangedFunc			func;
	void*					data;
	struct CallbackNode*	next;
};

/* -- Prototypes */
int pref_DoCallback(const char* changed_pref);
int pref_OpenFile(const char* filename, XP_Bool is_error_fatal, XP_Bool verifyHash, XP_Bool bGlobalContext);
XP_Bool pref_VerifyLockFile(char* buf, long buflen);

int pref_GetCharPref(const char *pref_name, char * return_buffer, int * length, XP_Bool get_default);
int pref_CopyCharPref(const char *pref_name, char ** return_buffer, XP_Bool get_default);
int pref_GetIntPref(const char *pref_name,int32 * return_int, XP_Bool get_default);
int pref_GetBoolPref(const char *pref_name, XP_Bool * return_value, XP_Bool get_default);

void pref_Alert(char* msg);
int pref_HashPref(const char *key, PrefValue value, PrefType type, PrefAction action);

/* -- Platform specific function extern */
#if !defined(XP_OS2)
extern JSBool pref_InitInitialObjects(void);
#endif

static JSBool pref_ReadScript(const char *buf, size_t length,
	const char *filename, XP_Bool report);

int pref_OpenFile(const char* filename, XP_Bool is_error_fatal, XP_Bool verifyHash, XP_Bool bGlobalContext)
{
	int ok = PREF_ERROR;
	XP_File fp;
	XP_StatStruct stats;
	long fileLength;

	stats.st_size = 0;
	if ( stat(filename, &stats) == -1 )
		return PREF_ERROR;

	fileLength = stats.st_size;
	if (fileLength <= 1)
		return PREF_ERROR;
	fp = fopen(filename, "r");

	if (fp) {	
		char* readBuf = (char *) malloc(fileLength * sizeof(char));
		if (readBuf) {
			fileLength = XP_FileRead(readBuf, fileLength, fp);

			if ( verifyHash && pref_VerifyLockFile(readBuf, fileLength) == FALSE )
			{
				ok = PREF_BAD_LOCKFILE;
			}
			else
			{
				/* As PREF_EvaluateConfigScript, but an error in the user
				 * prefs file is left for the front end to report
				 * (PREF_UserPrefsError) once it has a window. */
				(void)bGlobalContext;
				m_CallbacksEnabled = FALSE;
				if (pref_ReadScript(readBuf, fileLength, filename,
						!is_error_fatal))
					ok = PREF_NOERROR;
				m_CallbacksEnabled = TRUE;
			}
			free(readBuf);
		}
		XP_FileClose(fp);
		
		/* If the user prefs file exists but generates an error,
		   don't clobber the file when we try to save it. */
		if ((!readBuf || ok != PREF_NOERROR) && is_error_fatal) {
			m_ErrorOpeningUserPrefs = TRUE;
			m_UserErrorLine = readBuf ? m_ErrorLine : 0;
			m_UserError = readBuf ? m_Error : "not enough memory";
		}
#ifdef XP_WIN
		if (m_ErrorOpeningUserPrefs && is_error_fatal)
			MessageBox(NULL,"Error in preference file (prefs.js).  Default preferences will be used.","Netscape - Warning", MB_OK);
#endif
	}
	return (ok);
}

/* Computes the MD5 hash of the given buffer (not including the first line)
   and verifies the first line of the buffer expresses the correct hash in the form:
   // xx xx xx xx xx xx xx xx xx xx xx xx xx xx xx xx
   where each 'xx' is a hex value. */
XP_Bool pref_VerifyLockFile(char* buf, long buflen)
{
	const int obscure_value = 7;
	const long hash_length = 51;		/* len = 48 chars of MD5 + // + EOL */
    unsigned char digest[16];
    char szHash[64];

	/* Unobscure file by subtracting some value from every char. */
	unsigned int i;
	for (i = 0; i < (unsigned long)buflen; i++) {
		buf[i] -= obscure_value;
	}

    if (buflen >= hash_length) {
    	const unsigned char magic_key[] = "VonGloda5652TX75235ISBN";
	    unsigned char *pStart = (unsigned char*) buf + hash_length;
	    unsigned int len;
	    
	    MD5Context * md5_cxt = MD5_NewContext();
		MD5_Begin(md5_cxt);
		
		/* start with the magic key */
		MD5_Update(md5_cxt, magic_key, sizeof(magic_key));

		MD5_Update(md5_cxt, pStart, buflen - hash_length);
		
		MD5_End(md5_cxt, digest, &len, 16);
		
		MD5_DestroyContext(md5_cxt, PR_TRUE);
		
	    XP_SPRINTF(szHash, "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
	        (int)digest[0],(int)digest[1],(int)digest[2],(int)digest[3],
	        (int)digest[4],(int)digest[5],(int)digest[6],(int)digest[7],
	        (int)digest[8],(int)digest[9],(int)digest[10],(int)digest[11],
	        (int)digest[12],(int)digest[13],(int)digest[14],(int)digest[15]);
	}
	
	/*
	 * Should compare szHash with buf + 3, but since the MD5 code is
	 * stubbed out, just return 'TRUE' until we have a replacement.
	 */
	return TRUE;
}

PR_IMPLEMENT(int)
PREF_ReadLIJSFile(char *filename)
{
	int ok;

    if (filename) m_lifilename = strdup(filename);

	ok = pref_OpenFile(filename, FALSE, FALSE, FALSE);

	return ok;
}

PR_IMPLEMENT(int)
PREF_ReadUserJSFile(char *filename)
{
	int ok = pref_OpenFile(filename, FALSE, FALSE, TRUE);

	return ok;
}

PR_IMPLEMENT(int)
PREF_Init(char *filename)
{
    JSBool ok = JS_TRUE;

	/* --ML hash test */
	if (!m_HashTable)
	m_HashTable = PR_NewHashTable(2048, PR_HashString, PR_CompareStrings,
		PR_CompareValues, &pref_HashAllocOps, NULL);
	if (!m_HashTable)
		return 0;

    if (filename) m_filename = strdup(filename);

#if !defined(XP_WIN) && !defined(XP_OS2)
	if (!m_DefaultsRead) {
		ok = pref_InitInitialObjects();
		m_DefaultsRead = TRUE;
	}
#endif

	if (ok && filename) {
	    ok = (JSBool) (pref_OpenFile(filename, TRUE, FALSE, FALSE) == PREF_NOERROR);
	}
	else if (!ok) {
		m_ErrorOpeningUserPrefs = TRUE;
	}
	return ok;
}

PR_IMPLEMENT(XP_Bool)
PREF_UserPrefsError(int *line, const char **error)
{
	if (!m_UserError)
		return FALSE;
	*line = m_UserErrorLine;
	*error = m_UserError;
	return TRUE;
}

/* Frees the callback list. */
PR_IMPLEMENT(void)
PREF_Cleanup()
{
	struct CallbackNode* node = m_Callbacks;
	struct CallbackNode* next_node;
	
	while (node) {
		next_node = node->next;
		XP_FREE(node->domain);
		XP_FREE(node);
		node = next_node;
	}
	m_DefaultsRead = FALSE;
	m_UserError = NULL;
	if (m_HashTable)
		PR_HashTableDestroy(m_HashTable);
}

PR_IMPLEMENT(int)
PREF_ReadLockFile(const char *filename)
{
	(void)filename;
/*
	return pref_OpenFile(filename, FALSE, FALSE, TRUE);

	Lock files are obscured, and the security code to read them has
	been removed from the free source.  So don't even try to read one.
	This is benign: no one listens closely to this error return,
	and no one mourns the missing lock file.
*/
	return PREF_ERROR;
}

/*
 * Preference scripts are read without JavaScript. A statement that calls
 * one of the preference functions below with literal arguments (strings,
 * which may be joined with +; integers; true or false) is carried out, as
 * the functions' native versions did; any other statement, like the
 * function and variable definitions in initpref.js or macprefsNav.js's
 * "platform.mac = true;", is skipped. A malformed call or a broken
 * string, comment or bracket is an error, and then none of the script
 * is carried out, as JavaScript ran nothing of a script that didn't
 * compile.
 */

typedef enum { PT_END, PT_ERROR, PT_NAME, PT_STRING, PT_INT, PT_OTHER_NUMBER,
			   PT_PUNCT } PrefToken;

typedef struct {
	const char *p, *end;
	int line;
	PrefToken type;
	char punct;
	char *text;			/* a PT_NAME or PT_STRING, NUL-terminated */
	size_t len, size;
	uint32 num;			/* a PT_INT */
	const char *error;
} PrefLexer;

typedef enum { PFN_DEFAULT, PFN_USER, PFN_LOCK, PFN_UNLOCK, PFN_CONFIG,
			   PFN_LOCAL, PFN_LOCAL_USER, PFN_LOCAL_DEFAULT, PFN_MIME_TYPE } PrefFunc;

static const struct { const char *name; PrefFunc func; } pref_funcs[] = {
	{ "pref", PFN_DEFAULT }, { "defaultPref", PFN_DEFAULT },
	{ "default_pref", PFN_DEFAULT }, { "user_pref", PFN_USER },
	{ "userPref", PFN_USER }, { "lockPref", PFN_LOCK },
	{ "lock_pref", PFN_LOCK }, { "unlockPref", PFN_UNLOCK },
	{ "unlock_pref", PFN_UNLOCK }, { "config", PFN_CONFIG },
	{ "localPref", PFN_LOCAL }, { "localUserPref", PFN_LOCAL_USER },
	{ "localDefPref", PFN_LOCAL_DEFAULT }, { "mime_type", PFN_MIME_TYPE }
};

#define PREF_MAX_ARGS 7

typedef struct {
	int type;			/* PREF_STRING, PREF_INT, PREF_BOOL, or 0 for a value
						   the functions ignore: null, or a number that
						   isn't an int32 */
	char *str;
	int32 num;
} PrefArg;

/* Keeps the first error, which is the one to report. */
static XP_Bool pref_LexError(PrefLexer *lx, const char *error)
{
	if (lx->type != PT_ERROR) {
		lx->type = PT_ERROR;
		lx->error = error;
	}
	return FALSE;
}

static XP_Bool pref_LexAppend(PrefLexer *lx, char c)
{
	if (lx->len + 1 >= lx->size) {
		size_t size = lx->size ? lx->size * 2 : 64;
		char *text = (char *) realloc(lx->text, size);

		if (!text)
			return pref_LexError(lx, "out of memory");
		lx->text = text;
		lx->size = size;
	}
	lx->text[lx->len++] = c;
	lx->text[lx->len] = '\0';
	return TRUE;
}

/* CR, LF and CRLF each end a line, as in JavaScript: prefs files saved by
 * Mac editors use CR. */
#define PREF_IS_EOL(c) ((c) == '\n' || (c) == '\r')

static void pref_LexNewline(PrefLexer *lx)
{
	if (*lx->p++ == '\r' && lx->p < lx->end && *lx->p == '\n')
		lx->p++;
	lx->line++;
}

static int pref_HexDigit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* Reads a string literal's escape after the backslash. \u escapes keep
 * their low byte, as JS_GetStringBytes did. */
static XP_Bool pref_LexEscape(PrefLexer *lx)
{
	char c;
	int digits = 0, value = 0, d;

	if (PREF_IS_EOL(*lx->p)) {
		pref_LexNewline(lx);	/* a continued line */
		return TRUE;
	}
	c = *lx->p++;
	switch (c) {
	case 'n': c = '\n'; break;
	case 'r': c = '\r'; break;
	case 't': c = '\t'; break;
	case 'b': c = '\b'; break;
	case 'f': c = '\f'; break;
	case 'v': c = '\v'; break;
	case '0': c = '\0'; break;
	case 'x': digits = 2; break;
	case 'u': digits = 4; break;
	default: break;
	}
	if (digits) {
		while (digits--) {
			if (lx->p >= lx->end || (d = pref_HexDigit(*lx->p)) < 0)
				return pref_LexError(lx, "bad escape in string");
			value = value * 16 + d;
			lx->p++;
		}
		c = (char) (value & 0xff);
	}
	return pref_LexAppend(lx, c);
}

static void pref_Lex(PrefLexer *lx)
{
	char c;

	for (;;) {
		if (lx->p >= lx->end) {
			lx->type = PT_END;
			return;
		}
		c = *lx->p;
		if (PREF_IS_EOL(c)) {
			pref_LexNewline(lx);
		} else if (c == ' ' || c == '\t' || c == '\f' ||
				   c == '\v' || c == '\0') {
			lx->p++;
		} else if (c == '/' && lx->p + 1 < lx->end && lx->p[1] == '/') {
			while (lx->p < lx->end && !PREF_IS_EOL(*lx->p))
				lx->p++;
		} else if (c == '/' && lx->p + 1 < lx->end && lx->p[1] == '*') {
			for (lx->p += 2; ; ) {
				if (lx->p + 1 >= lx->end) {
					pref_LexError(lx, "unterminated comment");
					return;
				}
				if (PREF_IS_EOL(*lx->p))
					pref_LexNewline(lx);
				else if (*lx->p == '*' && lx->p[1] == '/')
					break;
				else
					lx->p++;
			}
			lx->p += 2;
		} else {
			break;
		}
	}

	lx->len = 0;
	if (lx->text)
		lx->text[0] = '\0';
	if (c == '"' || c == '\'') {
		lx->p++;
		lx->type = PT_STRING;
		if (!pref_LexAppend(lx, '\0'))
			return;
		lx->len = 0;
		for (;;) {
			char ch;

			if (lx->p >= lx->end || PREF_IS_EOL(*lx->p)) {
				pref_LexError(lx, "unterminated string");
				return;
			}
			ch = *lx->p++;
			if (ch == c)
				return;
			if (!(ch == '\\' ? (lx->p < lx->end && pref_LexEscape(lx)) :
				  pref_LexAppend(lx, ch))) {
				if (lx->type != PT_ERROR)
					pref_LexError(lx, "unterminated string");
				return;
			}
		}
	}
	if ((c >= '0' && c <= '9') ||
		(c == '.' && lx->p + 1 < lx->end && lx->p[1] >= '0' && lx->p[1] <= '9')) {
		uint32 value = 0, base = 10;
		XP_Bool overflow = FALSE;
		int d;

		lx->type = PT_INT;
		if (c == '0' && lx->p + 1 < lx->end &&
			(lx->p[1] == 'x' || lx->p[1] == 'X')) {
			base = 16;
			lx->p += 2;
			if (lx->p >= lx->end || pref_HexDigit(*lx->p) < 0) {
				pref_LexError(lx, "bad number");
				return;
			}
		}
		while (lx->p < lx->end && (d = pref_HexDigit(*lx->p)) >= 0 &&
			   (uint32) d < base) {
			if (value > (0xffffffffUL - (uint32) d) / base)
				overflow = TRUE;
			else
				value = value * base + (uint32) d;
			lx->p++;
		}
		if (base == 10 && lx->p < lx->end && *lx->p == '.') {
			lx->type = PT_OTHER_NUMBER;
			for (lx->p++; lx->p < lx->end && *lx->p >= '0' && *lx->p <= '9'; )
				lx->p++;
		}
		if (base == 10 && lx->p < lx->end && (*lx->p == 'e' || *lx->p == 'E')) {
			lx->type = PT_OTHER_NUMBER;
			lx->p++;
			if (lx->p < lx->end && (*lx->p == '+' || *lx->p == '-'))
				lx->p++;
			if (lx->p >= lx->end || *lx->p < '0' || *lx->p > '9') {
				pref_LexError(lx, "bad number");
				return;
			}
			while (lx->p < lx->end && *lx->p >= '0' && *lx->p <= '9')
				lx->p++;
		}
		if (lx->p < lx->end && (*lx->p == '_' || *lx->p == '$' ||
			(*lx->p >= 'A' && *lx->p <= 'Z') ||
			(*lx->p >= 'a' && *lx->p <= 'z') ||
			(*lx->p >= '0' && *lx->p <= '9'))) {
			pref_LexError(lx, "bad number");
			return;
		}
		if (overflow)
			lx->type = PT_OTHER_NUMBER;
		lx->num = value;
		return;
	}
	if (c == '_' || c == '$' || (c >= 'A' && c <= 'Z') ||
		(c >= 'a' && c <= 'z')) {
		lx->type = PT_NAME;
		while (lx->p < lx->end && (*lx->p == '_' || *lx->p == '$' ||
			   (*lx->p >= 'A' && *lx->p <= 'Z') ||
			   (*lx->p >= 'a' && *lx->p <= 'z') ||
			   (*lx->p >= '0' && *lx->p <= '9'))) {
			if (!pref_LexAppend(lx, *lx->p++))
				return;
		}
		return;
	}
	lx->p++;
	lx->type = PT_PUNCT;
	lx->punct = c;
}

static XP_Bool pref_IsPunct(PrefLexer *lx, char c)
{
	return lx->type == PT_PUNCT && lx->punct == c;
}

/* An argument: a string or strings joined with +, an integer with an
 * optional sign, true or false. Leaves the token after it current. */
static XP_Bool pref_ReadArg(PrefLexer *lx, PrefArg *arg)
{
	if (lx->type == PT_STRING) {
		char *str = XP_STRDUP(lx->text);

		if (!str)
			return pref_LexError(lx, "out of memory");
		for (;;) {
			char *joined;

			pref_Lex(lx);
			if (!pref_IsPunct(lx, '+'))
				break;
			pref_Lex(lx);
			if (lx->type != PT_STRING) {
				XP_FREE(str);
				return pref_LexError(lx, "only strings can be joined with +");
			}
			joined = (char *) malloc(XP_STRLEN(str) + lx->len + 1);
			if (!joined) {
				XP_FREE(str);
				return pref_LexError(lx, "out of memory");
			}
			XP_STRCPY(joined, str);
			XP_STRCAT(joined, lx->text);
			XP_FREE(str);
			str = joined;
		}
		arg->type = PREF_STRING;
		arg->str = str;
		return lx->type != PT_ERROR;
	}
	if (lx->type == PT_INT || lx->type == PT_OTHER_NUMBER ||
		(lx->type == PT_PUNCT && (lx->punct == '-' || lx->punct == '+'))) {
		XP_Bool negative = FALSE;

		if (lx->type == PT_PUNCT) {
			negative = lx->punct == '-';
			pref_Lex(lx);
			if (lx->type != PT_INT && lx->type != PT_OTHER_NUMBER)
				return pref_LexError(lx, "expected a number");
		}
		arg->type = PREF_INT;
		if (lx->type == PT_OTHER_NUMBER ||
			lx->num > (negative ? 0x80000000UL : 0x7fffffffUL))
			arg->type = 0;
		else if (negative)
			arg->num = (int32) (0U - lx->num);
		else
			arg->num = (int32) lx->num;
		pref_Lex(lx);
		return lx->type != PT_ERROR;
	}
	if (lx->type == PT_NAME && !XP_STRCMP(lx->text, "null")) {
		arg->type = 0;
		pref_Lex(lx);
		return lx->type != PT_ERROR;
	}
	if (lx->type == PT_NAME && (!XP_STRCMP(lx->text, "true") ||
								!XP_STRCMP(lx->text, "false"))) {
		arg->type = PREF_BOOL;
		arg->num = lx->text[0] == 't';
		pref_Lex(lx);
		return lx->type != PT_ERROR;
	}
	return pref_LexError(lx, "expected a string, number, true, false or null");
}

static void pref_HashArg(const char *key, PrefArg *arg, PrefAction action)
{
	PrefValue value;

	if (!arg->type)
		return;
	if (arg->type == PREF_STRING)
		value.stringVal = arg->str;
	else if (arg->type == PREF_INT)
		value.intVal = arg->num;
	else
		value.boolVal = (XP_Bool) arg->num;
	pref_HashPref(key, value, (PrefType) arg->type, action);
}

static void pref_MarkLocal(const char *key)
{
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, key);

	if (pref && !PREF_HAS_LI_VALUE(pref)) {
		pref->flags |= PREF_LILOCAL;
		if (m_CallbacksEnabled)
			pref_DoCallback(key);
	}
}

static void pref_Unlock(const char *key)
{
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, key);

	if (pref && PREF_IS_LOCKED(pref)) {
		pref->flags &= ~PREF_LOCKED;
		if (m_CallbacksEnabled)
			pref_DoCallback(key);
	}
}

/* mime_type(root, mimetype, extension, load_action, appname, appsig,
 * filetype), as initpref.js defined it. */
static void pref_MimeType(PrefArg *args, int argc)
{
	static const char *const leaf[] = { "mimetype", "extension",
		"load_action", "mac_appname", "mac_appsig", "mac_filetype",
		"description", "latent_plug_in" };
	static char empty_string[] = "";
	PrefArg extra[2];
	int i;

	extra[0].type = PREF_STRING;
	extra[0].str = empty_string;
	extra[1].type = PREF_BOOL;
	extra[1].num = FALSE;
	for (i = 0; i < 8; i++) {
		PrefArg *value = i < 6 ? (i + 1 < argc ? &args[i + 1] : NULL) :
			&extra[i - 6];
		char *key;

		if (!value)
			continue;
		key = PR_smprintf("%s.%s", args[0].str, leaf[i]);
		if (key) {
			pref_HashArg(key, value, PREF_SETDEFAULT);
			XP_FREE(key);
		}
	}
}

static void pref_Call(PrefFunc func, PrefArg *args, int argc)
{
	const char *key;

	if (argc < 1 || args[0].type != PREF_STRING)
		return;
	key = args[0].str;
	switch (func) {
	case PFN_UNLOCK:
		pref_Unlock(key);
		return;
	case PFN_LOCAL:
		pref_MarkLocal(key);
		return;
	case PFN_MIME_TYPE:
		pref_MimeType(args, argc);
		return;
	default:
		break;
	}
	if (argc < 2)
		return;
	switch (func) {
	case PFN_DEFAULT: pref_HashArg(key, &args[1], PREF_SETDEFAULT); break;
	case PFN_USER: pref_HashArg(key, &args[1], PREF_SETUSER); break;
	case PFN_LOCK: pref_HashArg(key, &args[1], PREF_LOCK); break;
	case PFN_CONFIG: pref_HashArg(key, &args[1], PREF_SETCONFIG); break;
	case PFN_LOCAL_USER:
		pref_HashArg(key, &args[1], PREF_SETUSER);
		pref_HashArg(key, &args[1], PREF_SETLI);
		break;
	case PFN_LOCAL_DEFAULT:
		pref_HashArg(key, &args[1], PREF_SETDEFAULT);
		pref_HashArg(key, &args[1], PREF_SETLI);
		break;
	default:
		break;
	}
}

/* Skips the rest of a statement that isn't a preference call: up to a ';'
 * or a block's closing '}' outside any bracket. */
static XP_Bool pref_SkipStatement(PrefLexer *lx)
{
	int depth = 0;

	for (;;) {
		if (lx->type == PT_ERROR)
			return FALSE;
		if (lx->type == PT_END)
			return depth ? pref_LexError(lx, "unbalanced brackets") : TRUE;
		if (lx->type == PT_PUNCT) {
			switch (lx->punct) {
			case '(': case '[': case '{':
				depth++;
				break;
			case ')': case ']': case '}':
				if (--depth < 0)
					return pref_LexError(lx, "unbalanced brackets");
				if (depth == 0 && lx->punct == '}') {
					pref_Lex(lx);
					return lx->type != PT_ERROR;
				}
				break;
			case ';':
				if (depth == 0) {
					pref_Lex(lx);
					return lx->type != PT_ERROR;
				}
				break;
			default:
				break;
			}
		}
		pref_Lex(lx);
	}
}

static XP_Bool pref_RunScript(PrefLexer *lx, XP_Bool apply)
{
	PrefArg args[PREF_MAX_ARGS];
	int argc = 0, i;
	XP_Bool ok = TRUE;

	pref_Lex(lx);
	while (ok && lx->type != PT_END) {
		size_t f;
		PrefFunc func = PFN_DEFAULT;
		XP_Bool known = FALSE;

		if (lx->type == PT_ERROR)
			return FALSE;
		if (pref_IsPunct(lx, ';')) {
			pref_Lex(lx);
			continue;
		}
		if (lx->type == PT_NAME) {
			for (f = 0; f < sizeof pref_funcs / sizeof pref_funcs[0]; f++) {
				if (!XP_STRCMP(lx->text, pref_funcs[f].name)) {
					func = pref_funcs[f].func;
					known = TRUE;
					break;
				}
			}
			pref_Lex(lx);
			if (!known || !pref_IsPunct(lx, '(')) {
				ok = pref_SkipStatement(lx);
				continue;
			}
		} else {
			ok = pref_SkipStatement(lx);
			continue;
		}

		/* A call: the current token is its '('. */
		pref_Lex(lx);
		argc = 0;
		if (!pref_IsPunct(lx, ')')) {
			for (;;) {
				PrefArg arg;

				arg.str = NULL;
				if (!pref_ReadArg(lx, &arg)) {
					XP_FREEIF(arg.str);
					ok = FALSE;
					break;
				}
				if (argc < PREF_MAX_ARGS)
					args[argc++] = arg;
				else
					XP_FREEIF(arg.str);
				if (pref_IsPunct(lx, ')'))
					break;
				if (!pref_IsPunct(lx, ',')) {
					ok = pref_LexError(lx, "expected , or )");
					break;
				}
				pref_Lex(lx);
			}
		}
		if (ok) {
			/* As in JavaScript, the ';' may be left out at a line's end. */
			int line = lx->line;

			pref_Lex(lx);
			if (lx->type == PT_ERROR)
				ok = FALSE;
			else if (pref_IsPunct(lx, ';'))
				pref_Lex(lx);
			else if (lx->type != PT_END && lx->line == line)
				ok = pref_LexError(lx, "expected ;");
		}
		if (ok && apply)
			pref_Call(func, args, argc);
		for (i = 0; i < argc; i++)
			if (args[i].type == PREF_STRING)
				XP_FREE(args[i].str);
	}
	return ok && lx->type != PT_ERROR;
}

/* Checks the whole script, then carries it out. */
static JSBool pref_ReadScript(const char *buf, size_t length,
	const char *filename, XP_Bool report)
{
	PrefLexer lx;
	XP_Bool ok;

	if (!m_HashTable)
		return JS_FALSE;
	XP_MEMSET(&lx, 0, sizeof lx);
	lx.p = buf;
	lx.end = buf + length;
	lx.line = 1;
	ok = pref_RunScript(&lx, FALSE);
	if (ok) {
		lx.p = buf;
		lx.line = 1;
		pref_RunScript(&lx, TRUE);
	} else {
		m_ErrorLine = lx.line;
		m_Error = lx.error ? lx.error : "syntax error";
	}
	if (!ok && report) {
		char *msg = PR_smprintf("An error occurred reading the startup "
			"configuration file.  Please contact your administrator."
			LINEBREAK LINEBREAK "%s%sline %d: %s.",
			filename ? filename : "", filename ? ", " : "",
			m_ErrorLine, m_Error);

		if (msg) {
			pref_Alert(msg);
			XP_FREE(msg);
		}
	}
	XP_FREEIF(lx.text);
	return ok ? JS_TRUE : JS_FALSE;
}

/* bGlobalContext chose the JavaScript scope the script ran in; there is
 * now only the one. */
PR_IMPLEMENT(JSBool)
PREF_EvaluateConfigScript(const char * js_buffer, size_t length,
	const char* filename, XP_Bool bGlobalContext, XP_Bool bCallbacks)
{
	JSBool ok;

	(void)bGlobalContext;
	m_CallbacksEnabled = bCallbacks;
	ok = pref_ReadScript(js_buffer, length, filename, TRUE);
	m_CallbacksEnabled = TRUE;		/* ?? want to enable after reading user/lock file */
	return ok;
}

PR_IMPLEMENT(int)
PREF_EvaluateJSBuffer(const char * js_buffer, size_t length)
{
/* old routine that no longer triggers callbacks */
	int ret;

	ret = PREF_QuietEvaluateJSBuffer(js_buffer, length);
	
	return ret;
}

PR_IMPLEMENT(int)
PREF_QuietEvaluateJSBuffer(const char * js_buffer, size_t length)
{
	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;
	/* Hey, this really returns a JSBool */
	return pref_ReadScript(js_buffer, length, NULL, FALSE);
}

PR_IMPLEMENT(int)
PREF_QuietEvaluateJSBufferWithGlobalScope(const char * js_buffer, size_t length)
{
	return PREF_QuietEvaluateJSBuffer(js_buffer, length);
}

static char * str_escape(const char * original) {
	const char *p;
	char * ret_str, *q;

	if (original == NULL)
		return NULL;
	
	ret_str = malloc(2*strlen(original) + 1);  /* Paranoid worse case all slashes will free quickly */
	for(p = original, q=ret_str ; *p; p++, q++)
        switch(*p) {
            case '\\':
                q[0] = '\\';
				q[1] = '\\';
				q++;
                break;
            case '\"':
                q[0] = '\\';
				q[1] = '\"';
				q++;
                break;
            default:
				*q = *p;
                break;
        }
	*q = 0;
	return ret_str;
}

/*
// External calls
 */
PR_IMPLEMENT(int)
PREF_SetCharPref(const char *pref_name, const char *value)
{
	PrefValue pref;
	pref.stringVal = (char*) value;
	
	return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETUSER);
}

PR_IMPLEMENT(int)
PREF_SetIntPref(const char *pref_name, int32 value)
{
	PrefValue pref;
	pref.intVal = value;
	
	return pref_HashPref(pref_name, pref, PREF_INT, PREF_SETUSER);
}

PR_IMPLEMENT(int)
PREF_SetBoolPref(const char *pref_name, XP_Bool value)
{
	PrefValue pref;
	pref.boolVal = value;
	
	return pref_HashPref(pref_name, pref, PREF_BOOL, PREF_SETUSER);
}

#if !defined(XP_WIN) && !defined(XP_OS2)
extern char *EncodeBase64Buffer(char *subject, long size);
extern char *DecodeBase64Buffer(char *subject);
#else
/* temporary to make windows into a DLL...add a assert if used */
char *EncodeBase64Buffer(char *subject, long size) 
{
	assert(0);
}

char *DecodeBase64Buffer(char *subject)
{
	assert(0);
}
#endif

PR_IMPLEMENT(int)
PREF_SetBinaryPref(const char *pref_name, void * value, long size)
{
	char* buf = EncodeBase64Buffer(value, size);

	if (buf) {
		PrefValue pref;
		pref.stringVal = buf;
		return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETUSER);
	}
	else
		return PREF_ERROR;
}

PR_IMPLEMENT(int)
PREF_SetColorPref(const char *pref_name, uint8 red, uint8 green, uint8 blue)
{
	char colstr[63];
	PrefValue pref;
	XP_SPRINTF( colstr, "#%02X%02X%02X", red, green, blue);

	pref.stringVal = colstr;
	return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETUSER);
}

#define MYGetboolVal(rgb)   ((uint8) ((rgb) >> 16))
#define MYGetGValue(rgb)   ((uint8) (((uint16) (rgb)) >> 8)) 
#define MYGetRValue(rgb)   ((uint8) (rgb)) 

PR_IMPLEMENT(int)
PREF_SetColorPrefDWord(const char *pref_name, uint32 colorref)
{
	int red,green,blue;
	char colstr[63];
	PrefValue pref;

	red = MYGetRValue(colorref);
	green = MYGetGValue(colorref);
	blue = MYGetboolVal(colorref);
	XP_SPRINTF( colstr, "#%02X%02X%02X", red, green, blue);

	pref.stringVal = colstr;
	return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETUSER);
}

PR_IMPLEMENT(int)
PREF_SetRectPref(const char *pref_name, int16 left, int16 top, int16 right, int16 bottom)
{
	char rectstr[63];
	PrefValue pref;
	XP_SPRINTF( rectstr, "%d,%d,%d,%d", left, top, right, bottom);

	pref.stringVal = rectstr;
	return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETUSER);
}

/*
// DEFAULT VERSIONS:  Call internal with (set_default == TRUE)
 */
PR_IMPLEMENT(int)
PREF_SetDefaultCharPref(const char *pref_name,const char *value)
{
	PrefValue pref;
	pref.stringVal = (char*) value;
	
	return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETDEFAULT);
}


PR_IMPLEMENT(int)
PREF_SetDefaultIntPref(const char *pref_name,int32 value)
{
	PrefValue pref;
	pref.intVal = value;
	
	return pref_HashPref(pref_name, pref, PREF_INT, PREF_SETDEFAULT);
}

PR_IMPLEMENT(int)
PREF_SetDefaultBoolPref(const char *pref_name,XP_Bool value)
{
	PrefValue pref;
	pref.boolVal = value;
	
	return pref_HashPref(pref_name, pref, PREF_BOOL, PREF_SETDEFAULT);
}

PR_IMPLEMENT(int)
PREF_SetDefaultBinaryPref(const char *pref_name,void * value,long size)
{
	char* buf = EncodeBase64Buffer(value, size);
	if (buf) {
		PrefValue pref;
		pref.stringVal = buf;
		return pref_HashPref(pref_name, pref, PREF_STRING, PREF_SETDEFAULT);
	}
	else
		return PREF_ERROR;
}

PR_IMPLEMENT(int)
PREF_SetDefaultColorPref(const char *pref_name, uint8 red, uint8 green, uint8 blue)
{
	char colstr[63];
	XP_SPRINTF( colstr, "#%02X%02X%02X", red, green, blue);

	return PREF_SetDefaultCharPref(pref_name, colstr);
}

PR_IMPLEMENT(int)
PREF_SetDefaultRectPref(const char *pref_name, int16 left, int16 top, int16 right, int16 bottom)
{
	char rectstr[63];
	XP_SPRINTF( rectstr, "%d,%d,%d,%d", left, top, right, bottom);

	return PREF_SetDefaultCharPref(pref_name, rectstr);
}


/* LI_STUFF this does the same as savePref except it omits the lilocal prefs from the file. */
PR_IMPLEMENT(int)
pref_saveLIPref(PRHashEntry *he, int i, void *arg)
{
	char **prefArray = (char**) arg;
	PrefNode *pref = (PrefNode *) he->value;
	if (pref && PREF_HAS_USER_VALUE(pref) && !PREF_HAS_LI_VALUE(pref)) {
		char buf[2048];

		if (pref->flags & PREF_STRING) {
			char *tmp_str = str_escape(pref->userPref.stringVal);
			if (tmp_str) {
				PR_snprintf(buf, 2048, "user_pref(\"%s\", \"%s\");" LINEBREAK,
					(char*) he->key, tmp_str);
				XP_FREE(tmp_str);
			}
		}
		else if (pref->flags & PREF_INT) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %ld);" LINEBREAK,
				(char*) he->key, (long) pref->userPref.intVal);
		}
		else if (pref->flags & PREF_BOOL) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %s);" LINEBREAK, (char*) he->key,
				(pref->userPref.boolVal) ? "true" : "false");
		}

		prefArray[i] = XP_STRDUP(buf);
	} else if (pref && PREF_IS_LOCKED(pref) && !PREF_HAS_LI_VALUE(pref)) {
		char buf[2048];

		if (pref->flags & PREF_STRING) {
			char *tmp_str = str_escape(pref->defaultPref.stringVal);
			if (tmp_str) {
				PR_snprintf(buf, 2048, "user_pref(\"%s\", \"%s\");" LINEBREAK,
					(char*) he->key, tmp_str);
				XP_FREE(tmp_str);
			}
		}
		else if (pref->flags & PREF_INT) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %ld);" LINEBREAK,
				(char*) he->key, (long) pref->defaultPref.intVal);
		}
		else if (pref->flags & PREF_BOOL) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %s);" LINEBREAK, (char*) he->key,
				(pref->defaultPref.boolVal) ? "true" : "false");
		}

		prefArray[i] = XP_STRDUP(buf);
	}
	return 0;
}


PR_IMPLEMENT(int)
pref_savePref(PRHashEntry *he, int i, void *arg)
{
	char **prefArray = (char**) arg;
	PrefNode *pref = (PrefNode *) he->value;

	if (pref && PREF_HAS_USER_VALUE(pref)) {
		char buf[2048];

		if (pref->flags & PREF_STRING) {
			char *tmp_str = str_escape(pref->userPref.stringVal);
			if (tmp_str) {
				PR_snprintf(buf, 2048, "user_pref(\"%s\", \"%s\");" LINEBREAK,
					(char*) he->key, tmp_str);
				XP_FREE(tmp_str);
			}
		}
		else if (pref->flags & PREF_INT) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %ld);" LINEBREAK,
				(char*) he->key, (long) pref->userPref.intVal);
		}
		else if (pref->flags & PREF_BOOL) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %s);" LINEBREAK, (char*) he->key,
				(pref->userPref.boolVal) ? "true" : "false");
		}

		prefArray[i] = XP_STRDUP(buf);
	} else if (pref && PREF_IS_LOCKED(pref)) {
		char buf[2048];

		if (pref->flags & PREF_STRING) {
			char *tmp_str = str_escape(pref->defaultPref.stringVal);
			if (tmp_str) {
				PR_snprintf(buf, 2048, "user_pref(\"%s\", \"%s\");" LINEBREAK,
					(char*) he->key, tmp_str);
				XP_FREE(tmp_str);
			}
		}
		else if (pref->flags & PREF_INT) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %ld);" LINEBREAK,
				(char*) he->key, (long) pref->defaultPref.intVal);
		}
		else if (pref->flags & PREF_BOOL) {
			PR_snprintf(buf, 2048, "user_pref(\"%s\", %s);" LINEBREAK, (char*) he->key,
				(pref->defaultPref.boolVal) ? "true" : "false");
		}

		prefArray[i] = XP_STRDUP(buf);
	}
	/* LI_STUFF?? may need to write out the lilocal stuff here if it applies - probably won't support in 
		the prefs.js file. We won't need to worry about the user.js since it is read only.
	*/
	return 0;
}

PR_IMPLEMENT(int)
pref_CompareStrings (const void *v1, const void *v2)
{
	char *s1 = *(char**) v1;
	char *s2 = *(char**) v2;

	if (!s1)
	{
		if (!s2)
			return 0;
		else
			return -1;
	}
	else if (!s2)
		return 1;
	else
		return strcmp(s1, s2);
}

/* LI_STUFF  
this is new.  clients should use the old PREF_SavePrefFile or new PREF_SaveLIPrefFile.  
This is called by them and does the right thing.  
?? make this private to this file.
*/
PR_IMPLEMENT(int)
PREF_SavePrefFileWith(const char *filename, PRHashEnumerator heSaveProc) {
	int success = PREF_ERROR;
	FILE * fp;
	char **valueArray = NULL;
	int valueIdx;

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;

	/* ?! Don't save (blank) user prefs if there was an error reading them */
#if defined(XP_WIN) || defined(XP_OS2)
	if (!filename)
#else
	if (!filename || m_ErrorOpeningUserPrefs)
#endif
		return PREF_NOERROR;

	valueArray = (char**) XP_CALLOC(m_HashTable->nentries, sizeof(char*));
	if (!valueArray)
		return PREF_OUT_OF_MEMORY;

	fp = fopen(filename, "w");
	if (fp) {
		XP_FileWrite("// Netscape User Preferences" LINEBREAK
			 "// This is a generated file!  Do not edit." LINEBREAK LINEBREAK,
			 -1, fp);
		
		/* LI_STUFF here we pass in the heSaveProc proc used so that li can do its own thing */
		PR_HashTableEnumerateEntries(m_HashTable, heSaveProc, valueArray);
		
		/* Sort the preferences to make a readable file on disk */
		XP_QSORT (valueArray, m_HashTable->nentries, sizeof(char*), pref_CompareStrings);
		for (valueIdx = 0; (PRUint32)valueIdx < m_HashTable->nentries; valueIdx++)
		{
			if (valueArray[valueIdx])
			{
				XP_FileWrite(valueArray[valueIdx], -1, fp);
				XP_FREE(valueArray[valueIdx]);
			}
		}

		XP_FileClose(fp);
		success = PREF_NOERROR;
	}
	else 
		success = errno;

	XP_FREE(valueArray);

	return success;
}


PR_IMPLEMENT(int)
PREF_SavePrefFile()
{
	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;
	return (PREF_SavePrefFileWith(m_filename, pref_savePref));
}

/* LI_STUFF  Create a saveprefFile for LI for outsiders to call */
PR_IMPLEMENT(int)
PREF_SaveLIPrefFile(const char *filename)
{

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;
	return (PREF_SavePrefFileWith(((filename) ? filename : m_lifilename), pref_saveLIPref));
}

/* LI_STUFF  pass in the pref_savePref proc used instead of assuming it so that li can share that code too */
PR_IMPLEMENT(int)
PREF_SavePrefFileAs(const char *filename) {
	return PREF_SavePrefFileWith(filename, pref_savePref);
}

int pref_GetCharPref(const char *pref_name, char * return_buffer, int * length, XP_Bool get_default)
{
	int result = PREF_ERROR;
	char* stringVal;
	
	PrefNode* pref;

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;

	pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);

	if (pref) {
		if (get_default || PREF_IS_LOCKED(pref) || !PREF_HAS_USER_VALUE(pref))
			stringVal = pref->defaultPref.stringVal;
		else
			stringVal = pref->userPref.stringVal;
		
		if (stringVal) {
			if (*length == 0) {
				*length = strlen(stringVal) + 1;
			}
			else {
				size_t n = strlen(stringVal);

				if (n > (size_t)(*length - 1))
					n = (size_t)(*length - 1);
				memcpy(return_buffer, stringVal, n);
				return_buffer[n] = '\0';
			}
			result = PREF_OK;
		}
	}
	return result;
}

int pref_CopyCharPref(const char *pref_name, char ** return_buffer, XP_Bool get_default)
{
	int result = PREF_ERROR;
	char* stringVal;	
	PrefNode* pref;

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;

	pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);

	if (pref && pref->flags & PREF_STRING) {
		if (get_default || PREF_IS_LOCKED(pref) || !PREF_HAS_USER_VALUE(pref))
			stringVal = pref->defaultPref.stringVal;
		else
			stringVal = pref->userPref.stringVal;
		
		if (stringVal) {
			*return_buffer = XP_STRDUP(stringVal);
			result = PREF_OK;
		}
	}
	return result;
}

int pref_GetIntPref(const char *pref_name,int32 * return_int, XP_Bool get_default)
{
	int result = PREF_ERROR;	
	PrefNode* pref;

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;

	pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);
	if (pref && pref->flags & PREF_INT) {
		if (get_default || PREF_IS_LOCKED(pref) || !PREF_HAS_USER_VALUE(pref))
			*return_int = pref->defaultPref.intVal;
		else
			*return_int = pref->userPref.intVal;
		result = PREF_OK;
	}
	return result;
}

int pref_GetBoolPref(const char *pref_name, XP_Bool * return_value, XP_Bool get_default)
{
	int result = PREF_ERROR;
	PrefNode* pref;

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;

	pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);	
	if (pref && pref->flags & PREF_BOOL) {
		if (get_default || PREF_IS_LOCKED(pref) || !PREF_HAS_USER_VALUE(pref))
			*return_value = pref->defaultPref.boolVal;
		else
			*return_value = pref->userPref.boolVal;
		result = PREF_OK;
	}
	return result;
}


PR_IMPLEMENT(int)
PREF_GetCharPref(const char *pref_name, char * return_buffer, int * length)
{
	return pref_GetCharPref(pref_name, return_buffer, length, FALSE);
}

PR_IMPLEMENT(int)
PREF_CopyCharPref(const char *pref_name, char ** return_buffer)
{
	return pref_CopyCharPref(pref_name, return_buffer, FALSE);
}

PR_IMPLEMENT(int)
PREF_GetIntPref(const char *pref_name,int32 * return_int)
{
	return pref_GetIntPref(pref_name, return_int, FALSE);
}

PR_IMPLEMENT(int)
PREF_GetBoolPref(const char *pref_name, XP_Bool * return_value)
{
	return pref_GetBoolPref(pref_name, return_value, FALSE);
}

PR_IMPLEMENT(int)
PREF_GetColorPref(const char *pref_name, uint8 *red, uint8 *green, uint8 *blue)
{
	char colstr[8];
	int iSize = 8;

	int result = PREF_GetCharPref(pref_name, colstr, &iSize);
	
	if (result == PREF_NOERROR) {
		int r, g, b;
		if (sscanf(colstr, "#%02X%02X%02X", &r, &g, &b) == 3) {
			*red = r;
			*green = g;
			*blue = b;
		}
		else
			result = PREF_ERROR;
	}
	
	return result;
}

#define MYRGB(r, g ,b)  ((uint32) (((uint8) (r) | ((uint16) (g) << 8)) | (((uint32) (uint8) (b)) << 16))) 

PR_IMPLEMENT(int)
PREF_GetColorPrefDWord(const char *pref_name, uint32 *colorref)
{
	char colstr[8];
	int iSize = 8;
	uint8 red, green, blue;

	int result = PREF_GetCharPref(pref_name, colstr, &iSize);
	
	if (result == 0) {
		int r, g, b;
		if (sscanf(colstr, "#%02X%02X%02X", &r, &g, &b) == 3) {
			red = r;
			green = g;
			blue = b;
			*colorref = MYRGB(red,green,blue);
		}
		else
			result = PREF_ERROR;
	}
	return result;
}

PR_IMPLEMENT(int)
PREF_GetRectPref(const char *pref_name, int16 *left, int16 *top, int16 *right, int16 *bottom)
{
	char rectstr[64];
	int iSize=64;
	int result = PREF_GetCharPref(pref_name, rectstr, &iSize);
	
	if (result == PREF_NOERROR) {
		int l, t, r, b;
		sscanf(rectstr, "%i,%i,%i,%i", &l, &t, &r, &b);
		*left = l;	*top = t;
		*right = r;	*bottom = b;
	}
	return result;
}

PR_IMPLEMENT(int)
PREF_GetBinaryPref(const char *pref_name, void * return_value, int *size)
{
	char* buf;
	int result;

	if (!m_HashTable || !return_value) return -1;

	result = PREF_CopyCharPref(pref_name, &buf);

	if (result == PREF_NOERROR) {
		char* debuf;
		if (strlen(buf) == 0) {		/* don't decode empty string ? */
			XP_FREE(buf);
			return -1;
		}
	
		debuf = DecodeBase64Buffer(buf);
		XP_MEMCPY(return_value, debuf, *size);
		
		XP_FREE(buf);
		XP_FREE(debuf);
	}
	return result;
}

typedef int (*CharPrefReadFunc)(const char*, char**);

static int
ReadCharPrefUsing(const char *pref_name, void** return_value, int *size, CharPrefReadFunc inFunc)
{
	char* buf;
	int result;

	if (!m_HashTable || !return_value)
		return -1;
	*return_value = NULL;

	result = inFunc(pref_name, &buf);

	if (result == PREF_NOERROR) {
		if (strlen(buf) == 0) {		/* do not decode empty string? */
			XP_FREE(buf);
			return -1;
		}
	
		*return_value = DecodeBase64Buffer(buf);
		*size = strlen(buf);
		
		XP_FREE(buf);
	}
	return result;
}

PR_IMPLEMENT(int)
PREF_CopyBinaryPref(const char *pref_name, void  ** return_value, int *size)
{
	return ReadCharPrefUsing(pref_name, return_value, size, PREF_CopyCharPref);
}

PR_IMPLEMENT(int)
PREF_CopyDefaultBinaryPref(const char *pref_name, void  ** return_value, int *size)
{
	return ReadCharPrefUsing(pref_name, return_value, size, PREF_CopyDefaultCharPref);
}

#ifndef XP_MAC
PR_IMPLEMENT(int)
PREF_CopyPathPref(const char *pref_name, char ** return_buffer)
{
	return PREF_CopyCharPref(pref_name, return_buffer);
}

PR_IMPLEMENT(int)
PREF_SetPathPref(const char *pref_name, const char *path, XP_Bool set_default)
{
	PrefAction action = set_default ? PREF_SETDEFAULT : PREF_SETUSER;
	PrefValue pref;
	pref.stringVal = (char*) path;
	
	return pref_HashPref(pref_name, pref, PREF_STRING, action);
}
#endif /* XP_MAC */


PR_IMPLEMENT(int)
PREF_GetDefaultCharPref(const char *pref_name, char * return_buffer, int * length)
{
	return pref_GetCharPref(pref_name, return_buffer, length, TRUE);
}

PR_IMPLEMENT(int)
PREF_CopyDefaultCharPref(const char *pref_name, char  ** return_buffer)
{
	return pref_CopyCharPref(pref_name, return_buffer, TRUE);
}

PR_IMPLEMENT(int)
PREF_GetDefaultIntPref(const char *pref_name, int32 * return_int)
{
	return pref_GetIntPref(pref_name, return_int, TRUE);
}

PR_IMPLEMENT(int)
PREF_GetDefaultBoolPref(const char *pref_name, XP_Bool * return_value)
{
	return pref_GetBoolPref(pref_name, return_value, TRUE);
}

PR_IMPLEMENT(int)
PREF_GetDefaultBinaryPref(const char *pref_name, void * return_value, int * length)
{
	(void)pref_name; (void)return_value; (void)length;
#ifdef XP_WIN
	assert( FALSE );
#else
	XP_ASSERT( FALSE );
#endif
	return TRUE;
}

PR_IMPLEMENT(int)
PREF_GetDefaultColorPref(const char *pref_name, uint8 *red, uint8 *green, uint8 *blue)
{
	char colstr[8];
	int iSize = 8;

	int result = PREF_GetDefaultCharPref(pref_name, colstr, &iSize);
	
	if (result == PREF_NOERROR) {
		int r, g, b;
		if (sscanf(colstr, "#%02X%02X%02X", &r, &g, &b) == 3) {
			*red = r;
			*green = g;
			*blue = b;
		}
		else
			result = PREF_ERROR;
	}

	return result;
}

PR_IMPLEMENT(int)
PREF_GetDefaultColorPrefDWord(const char *pref_name, uint32 * colorref)
{
	char colstr[8];
	int iSize = 8;
	uint8 red, green, blue;

	int result = PREF_GetDefaultCharPref(pref_name, colstr, &iSize);
	
	if (result == PREF_NOERROR) {
		int r, g, b;
		if (sscanf(colstr, "#%02X%02X%02X", &r, &g, &b) == 3) {
			red = r;
			green = g;
			blue = b;
			*colorref = MYRGB(red,green,blue);
		}
		else
			result = PREF_ERROR;
	}
	return result;
}

PR_IMPLEMENT(int)
PREF_GetDefaultRectPref(const char *pref_name, int16 *left, int16 *top, int16 *right, int16 *bottom)
{
	char rectstr[256];
	int iLen = 256;
	int result = PREF_GetDefaultCharPref(pref_name, (char *)&rectstr, &iLen);
	
	if (result == PREF_NOERROR) {
		int l, t, r, b;
		if (sscanf(rectstr, "%d,%d,%d,%d", &l, &t, &r, &b) == 4) {
			*left = (int16)l;
			*top = (int16)t;
			*right = (int16)r;
			*bottom = (int16)b;
		}
	}
	return result;
}

/* Delete a branch. Used for deleting mime types */
PR_IMPLEMENT(int)
pref_DeleteItem(PRHashEntry *he, int i, void *arg)
{
	const char *to_delete = (const char *) arg;
	int len = strlen(to_delete);
	(void)i;
	
	/* note if we're deleting "ldap" then we want to delete "ldap.xxx"
		and "ldap" (if such a leaf node exists) but not "ldap_1.xxx" */
	if (to_delete && (XP_STRNCMP(he->key, to_delete, len) == 0 ||
		((size_t)(len-1) == strlen(he->key) && XP_STRNCMP(he->key, to_delete, len-1) == 0)))
		return HT_ENUMERATE_REMOVE;
	else
		return HT_ENUMERATE_NEXT;
}

PR_IMPLEMENT(int)
PREF_DeleteBranch(const char *branch_name)
{
	char* branch_dot = PR_smprintf("%s.", branch_name);
	if (!branch_dot)
		return PREF_OUT_OF_MEMORY;		

	PR_HashTableEnumerateEntries(m_HashTable, pref_DeleteItem, (void*) branch_dot);
	
	XP_FREE(branch_dot);
	return 0;
}

/* LI_STUFF  add a function to clear the li pref 
   does anyone use this??
*/
PR_IMPLEMENT(int)
PREF_ClearLIPref(const char *pref_name)
{
	int success = PREF_ERROR;
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);
	if (pref && PREF_HAS_LI_VALUE(pref)) {
		pref->flags &= ~PREF_LILOCAL;
		if (m_CallbacksEnabled)
    		pref_DoCallback(pref_name);
		success = PREF_OK;
	}
    return success;
}



PR_IMPLEMENT(int)
PREF_ClearUserPref(const char *pref_name)
{
	int success = PREF_ERROR;
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);
	if (pref && PREF_HAS_USER_VALUE(pref)) {
		pref->flags &= ~PREF_USERSET;
		if (m_CallbacksEnabled)
    		pref_DoCallback(pref_name);
		success = PREF_OK;
	}
    return success;
}

/* Prototype Admin Kit support */
PR_IMPLEMENT(int)
PREF_GetConfigString(const char *obj_name, char * return_buffer, int size,
	int index, const char *field)
{
	(void)obj_name; (void)return_buffer; (void)size; (void)index; (void)field;
#ifdef XP_WIN
	assert( FALSE );
#else
	XP_ASSERT( FALSE );
#endif
	return -1;
}

/*
 * Administration Kit support 
 */
PR_IMPLEMENT(int)
PREF_CopyConfigString(const char *obj_name, char **return_buffer)
{
	int success = PREF_ERROR;
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, obj_name);
	
	if (pref && pref->flags & PREF_STRING) {
    	if (return_buffer)
    		*return_buffer = XP_STRDUP(pref->defaultPref.stringVal);
    	success = PREF_NOERROR;
    }
    return success;
}

PR_IMPLEMENT(int)
PREF_CopyIndexConfigString(const char *obj_name,
	int index, const char *field, char **return_buffer)
{
	int success = PREF_ERROR;
	PrefNode* pref;
	char* setup_buf = PR_smprintf("%s_%d.%s", obj_name, index, field);

	pref = (PrefNode*) PR_HashTableLookup(m_HashTable, setup_buf);
	
	if (pref && pref->flags & PREF_STRING) {
    	if (return_buffer)
    		*return_buffer = XP_STRDUP(pref->defaultPref.stringVal);
    	success = PREF_NOERROR;
    }
    XP_FREEIF(setup_buf);
    return success;
}

PR_IMPLEMENT(int)
PREF_GetConfigInt(const char *obj_name, int32 *return_int)
{
	int success = PREF_ERROR;
	
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, obj_name);
	
	if (pref && pref->flags & PREF_INT) {
		*return_int = pref->defaultPref.intVal;
		success = PREF_NOERROR;
	}

	return success;
}

PR_IMPLEMENT(int)
PREF_GetConfigBool(const char *obj_name, XP_Bool *return_bool)
{
	int success = PREF_ERROR;
	
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, obj_name);
	
	if (pref && pref->flags & PREF_BOOL) {
		*return_bool = pref->defaultPref.boolVal;
		success = PREF_NOERROR;
	}

	return success;
}

/*
 * Hash table functions
 */
static XP_Bool pref_ValueChanged(PrefValue oldValue, PrefValue newValue, PrefType type)
{
	XP_Bool changed = TRUE;
	switch (type) {
		case PREF_STRING:
			if (oldValue.stringVal && newValue.stringVal)
				changed = (strcmp(oldValue.stringVal, newValue.stringVal) != 0);
			break;
		
		case PREF_INT:
			changed = oldValue.intVal != newValue.intVal;
			break;
			
		case PREF_BOOL:
			changed = oldValue.boolVal != newValue.boolVal;
			break;

		default:
			break;
	}
	return changed;
}

static void pref_SetValue(PrefValue* oldValue, PrefValue newValue, PrefType type)
{
	switch (type) {
		case PREF_STRING:
			XP_ASSERT(newValue.stringVal);
			XP_FREEIF(oldValue->stringVal);
			oldValue->stringVal = newValue.stringVal ? XP_STRDUP(newValue.stringVal) : NULL;
			break;
		
		default:
			*oldValue = newValue;
	}
}

int pref_HashPref(const char *key, PrefValue value, PrefType type, PrefAction action)
{
	PrefNode* pref;
	int result = PREF_OK;

	if (!m_HashTable)
		return PREF_NOT_INITIALIZED;

	pref = (PrefNode*) PR_HashTableLookup(m_HashTable, key);
	if (!pref) {
    	pref = (PrefNode*) calloc(1, sizeof(PrefNode));
    	if (!pref)	
    		return PREF_OUT_OF_MEMORY;
    	pref->flags = type;
		if (pref->flags & PREF_BOOL)
			pref->defaultPref.boolVal = (XP_Bool) -2;
		/* ugly hack -- define it to a default that no pref will ever default to
		   this should really get fixed right by some out of band data */
		if (pref->flags & PREF_INT)
			pref->defaultPref.intVal = (int32) -5632;
		{
			PRHashEntry *he = PR_HashTableAdd(m_HashTable, key, pref);

			if (!he) {
				free(pref);
				return PREF_OUT_OF_MEMORY;
			}
			he->key = (const void *)(he + 1);
		}
    }
    else if (!(pref->flags & type)) {
		XP_ASSERT(0);			/* this shouldn't happen */
		return PREF_TYPE_CHANGE_ERR;
    }
    
    switch (action) {
    	case PREF_SETDEFAULT:
    	case PREF_SETCONFIG:
    		if (!PREF_IS_LOCKED(pref)) {		/* ?? change of semantics? */
				if (pref_ValueChanged(pref->defaultPref, value, type)) {
					pref_SetValue(&pref->defaultPref, value, type);
					if (!PREF_HAS_USER_VALUE(pref))
				    	result = PREF_VALUECHANGED;
			    }
			}
			if (action == PREF_SETCONFIG)
				pref->flags |= PREF_CONFIG;
			break;

		/* LI_STUFF  turn the li stuff on */
		case PREF_SETLI:
			if ( !PREF_HAS_LI_VALUE(pref) ||
					pref_ValueChanged(pref->userPref, value, type) ) {    	
				pref_SetValue(&pref->userPref, value, type);
				pref->flags |= PREF_LILOCAL;
				if (!PREF_IS_LOCKED(pref))
			    	result = PREF_VALUECHANGED;
		    }
			break;
			
		case PREF_SETUSER:
			/* If setting to the default value, then un-set the user value.
			   Otherwise, set the user value only if it has changed */
			if ( !pref_ValueChanged(pref->defaultPref, value, type) ) {
				if (PREF_HAS_USER_VALUE(pref)) {
					pref->flags &= ~PREF_USERSET;
					if (!PREF_IS_LOCKED(pref))
						result = PREF_VALUECHANGED;
				}
			}
			else if ( !PREF_HAS_USER_VALUE(pref) ||
					   pref_ValueChanged(pref->userPref, value, type) ) {    	
				pref_SetValue(&pref->userPref, value, type);
				pref->flags |= PREF_USERSET;
				if (!PREF_IS_LOCKED(pref))
			    	result = PREF_VALUECHANGED;
		    }
			break;
			
		case PREF_LOCK:
			if (pref_ValueChanged(pref->defaultPref, value, type)) {
				pref_SetValue(&pref->defaultPref, value, type);
		    	result = PREF_VALUECHANGED;
		    }
		    else if (!PREF_IS_LOCKED(pref)) {
		    	result = PREF_VALUECHANGED;
		    }
		    pref->flags |= PREF_LOCKED;
		    m_IsAnyPrefLocked = TRUE;
		    break;
	}

    if (result == PREF_VALUECHANGED && m_CallbacksEnabled) {
    	int result2 = pref_DoCallback(key);
    	if (result2 < 0)
    		result = result2;
    }
    return result;
}

PR_IMPLEMENT(int)
PREF_GetPrefType(const char *pref_name)
{
	PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);
	if (pref) {
		if (pref->flags & PREF_STRING)
			return PREF_STRING;
		else if (pref->flags & PREF_INT)
			return PREF_INT;
		else if (pref->flags & PREF_BOOL)
			return PREF_BOOL;
	}
	return PREF_ERROR;
}

PR_IMPLEMENT(XP_Bool)
PREF_PrefIsLocked(const char *pref_name)
{
	XP_Bool result = FALSE;
	if (m_IsAnyPrefLocked) {
		PrefNode* pref = (PrefNode*) PR_HashTableLookup(m_HashTable, pref_name);
		if (pref && PREF_IS_LOCKED(pref))
			result = TRUE;
	}
	
	return result;
}

/*
 * Creates an iterator over the children of a node.
 */
typedef struct 
{
	char*		childList;
	char*		parent;
	int			bufsize;
} PrefChildIter; 

/* if entry begins with the given string, i.e. if string is
  "a"
  and entry is
  "a.b.c" or "a.b"
  then add "a.b" to the list, unless it's there already. Names may be
  any length, and a child is only found in the list as a whole entry
  (so "a.bc" doesn't hide "a.b"). */
PR_IMPLEMENT(int)
pref_addChild(PRHashEntry *he, int i, void *arg)
{
	PrefChildIter* pcs = (PrefChildIter*) arg;
	const char *key = (const char *) he->key;
	size_t parentlen = strlen(pcs->parent);
	const char *dot;
	size_t len, used;
	char *p, *q;

	(void) i;
	if (XP_STRNCMP(key, pcs->parent, parentlen) != 0)
		return 0;
	dot = strchr(key + parentlen, '.');
	len = dot ? (size_t) (dot - key) : strlen(key);
	if (len == parentlen)
		return 0;

	for (p = pcs->childList; *p; p = q + 1) {
		q = strchr(p, ';');
		if ((size_t) (q - p) == len && memcmp(p, key, len) == 0)
			return 0;
	}
	used = (size_t) (p - pcs->childList);

	if (used + len + 2 > (size_t) pcs->bufsize) {
		size_t size = (size_t) pcs->bufsize;
		char *grown;

		while (used + len + 2 > size)
			size *= 2;
		grown = (char *) realloc(pcs->childList, size);
		if (!grown) {
			free(pcs->childList);
			pcs->childList = NULL;
			return HT_ENUMERATE_STOP;
		}
		pcs->childList = grown;
		pcs->bufsize = (int) size;
	}
	memcpy(pcs->childList + used, key, len);
	pcs->childList[used + len] = ';';
	pcs->childList[used + len + 1] = '\0';
	return 0;
}

PR_IMPLEMENT(int)
PREF_CreateChildList(const char* parent_node, char **child_list)
{
	PrefChildIter pcs;

#ifdef XP_WIN16
	pcs.bufsize = 20480;
#else
	pcs.bufsize = 2048;
#endif
	pcs.childList = (char*) malloc(sizeof(char) * pcs.bufsize);
	pcs.parent = PR_smprintf("%s.", parent_node);
	if (!pcs.parent || !pcs.childList)
	{
		if (pcs.parent)
			XP_FREE(pcs.parent);
		if (pcs.childList)
			free(pcs.childList);
		return PREF_OUT_OF_MEMORY;
	}
	pcs.childList[0] = '\0';

	PR_HashTableEnumerateEntries(m_HashTable, pref_addChild, &pcs);

	*child_list = pcs.childList;
	XP_FREE(pcs.parent);
	
	return (pcs.childList == NULL) ? PREF_OUT_OF_MEMORY : PREF_OK;
}

PR_IMPLEMENT(char*)
PREF_NextChild(char *child_list, int *index)
{
	char* child = strtok(&child_list[*index], ";");
	if (child)
		*index += strlen(child) + 1;
	return child;
}

/* Adds a node to the beginning of the callback list. */
PR_IMPLEMENT(void)
PREF_RegisterCallback(const char *pref_node,
					   PrefChangedFunc callback,
					   void * instance_data)
{
	struct CallbackNode* node = (struct CallbackNode*) malloc(sizeof(struct CallbackNode));
	if (node) {
		node->domain = XP_STRDUP(pref_node);
		node->func = callback;
		node->data = instance_data;
		node->next = m_Callbacks;
		m_Callbacks = node;
	}
	return;
}

/* Deletes a node from the callback list. */
PR_IMPLEMENT(int)
PREF_UnregisterCallback(const char *pref_node,
						 PrefChangedFunc callback,
						 void * instance_data)
{
	int result = PREF_ERROR;
	struct CallbackNode* node = m_Callbacks;
	struct CallbackNode* prev_node = NULL;
	
	while (node != NULL)
	{
		if ( strcmp(node->domain, pref_node) == 0 &&
			 node->func == callback &&
			 node->data == instance_data )
		{
			struct CallbackNode* next_node = node->next;
			if (prev_node)
				prev_node->next = next_node;
			else
				m_Callbacks = next_node;
			XP_FREE(node->domain);
			XP_FREE(node);
			node = next_node;
			result = PREF_NOERROR;
		}
		else {
			prev_node = node;
			node = node->next;
		}
	}
	return result;
}

int pref_DoCallback(const char* changed_pref)
{
	int result = PREF_OK;
	struct CallbackNode* node;
	for (node = m_Callbacks; node != NULL; node = node->next)
	{
		if ( XP_STRNCMP(changed_pref, node->domain, strlen(node->domain)) == 0 ) {
			int result2 = (*node->func) (changed_pref, node->data);
			if (result2 != PREF_OK)
				result = result2;
		}
	}
	return result;
}

/* !! Front ends need to implement */
#ifndef XP_MAC
PR_IMPLEMENT(XP_Bool)
PREF_IsAutoAdminEnabled()
{
	if (m_AutoAdminLib == NULL)
		m_AutoAdminLib = pref_LoadAutoAdminLib();
	
	return (m_AutoAdminLib != NULL);
}
#endif

void pref_Alert(char* msg)
{
#if defined(XP_MAC) || defined(XP_UNIX) || defined(XP_OS2)
#if defined(XP_UNIX)
    if ( getenv("NO_PREF_SPAM") == NULL )
#endif
	FE_Alert(NULL, msg);
#endif
#if defined (XP_WIN)
		MessageBox (NULL, msg, "Netscape -- JS Preference Warning", MB_OK);
#endif
}


#ifdef XP_WIN16
#define ADMNLIBNAME "adm1640.dll"
#elif defined XP_WIN32 || defined XP_OS2
#define ADMNLIBNAME "adm3240.dll"
#elif defined XP_UNIX
#define ADMNLIBNAME "libAutoAdmin.so"
extern void fe_GetProgramDirectory(char *path, int len);
#else
#define ADMNLIBNAME "AutoAdmin"	/* internal fragment name */
#endif

/* Try to load AutoAdminLib */
PRLibrary *
pref_LoadAutoAdminLib()
{
	PRLibrary *lib = NULL;

#ifdef XP_MAC
	const char *oldpath = PR_GetLibraryPath();
	PR_SetLibraryPath( "/usr/local/netscape/" );
#endif

#ifdef XP_UNIX
	{
		char aalib[MAXPATHLEN];

		if (getenv("NS_ADMIN_LIB"))
		{
			lib = PR_LoadLibrary(getenv("NS_ADMIN_LIB"));
		}
		else
		{
			if (getenv("MOZILLA_HOME"))
			{
				strcpy(aalib, getenv("MOZILLA_HOME"));
				lib = PR_LoadLibrary(strcat(aalib, ADMNLIBNAME));
			}
			if (lib == NULL)
			{
				fe_GetProgramDirectory(aalib, sizeof(aalib)-1);
				lib = PR_LoadLibrary(strcat(aalib, ADMNLIBNAME));
			}
			if (lib == NULL)
			{
				(void) strcpy(aalib, "/usr/local/netscape/");
				lib = PR_LoadLibrary(strcat(aalib, ADMNLIBNAME));
			}
		}
	}
	/* Make sure it's really libAutoAdmin.so */
    
#ifndef NSPR20
	if ( lib && PR_FindSymbol("_POLARIS_SplashPro", lib) == NULL ) return NULL;
#else 
	if ( lib && PR_FindSymbol(lib, "_POLARIS_SplashPro") == NULL ) return NULL;
#endif
#else
	lib = PR_LoadLibrary( ADMNLIBNAME );
#endif

#ifdef XP_MAC
	PR_SetLibraryPath(oldpath);
#endif

	return lib;
}
