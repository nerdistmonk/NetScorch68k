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
 *
 * Designed and Implemented by Lou Montulli '94
 * Heavily modified by Judson Valeski '97
 * Yada yada yada... Gagan Saksena '98
 *
 * This file implements HTTP access authorization
 * and HTTP cookies
 */
#include <stdarg.h>
#include <time.h>
#include "xp.h"
#include "netutils.h"
#include "mkselect.h"
#include "mktcp.h"
#include "mkgeturl.h"
#include "mkparse.h"
#include "mkaccess.h"
#include "mkhash.h"
#include "cookies.h"
#include "httpauth.h"
#include "prefapi.h"
#include "shist.h"
#include "jscookie.h"
#include "prmon.h"

#ifdef XP_MAC
#include "prpriv.h"             /* for NewNamedMonitor */
#else
#include "private/prpriv.h"
#endif

#include "secnav.h"
#include "libevent.h"
#include "pwcacapi.h"

/* for XP_GetString() */
#include "xpgetstr.h"

extern int XP_CONFIRM_AUTHORIZATION_FAIL;
extern int XP_ACCESS_ENTER_USERNAME;
extern int XP_ACCESS_ENTER_USERNAME;
extern int XP_CONFIRM_PROXYAUTHOR_FAIL;
extern int XP_CONNECT_PLEASE_ENTER_PASSWORD_FOR_HOST;
extern int XP_PROXY_REQUIRES_UNSUPPORTED_AUTH_SCHEME;
extern int XP_LOOPING_OLD_NONCES;
extern int XP_UNIDENTIFIED_PROXY_SERVER;
extern int XP_PROXY_AUTH_REQUIRED_FOR;
extern int XP_CONNECT_PLEASE_ENTER_PASSWORD_FOR_PROXY;
extern int XP_FORTEZZA_PROXY_AUTH;
extern int MK_ACCESS_COOKIES_THE_SERVER;
extern int MK_ACCESS_COOKIES_WISHES; 
#if defined(CookieManagement)
extern int MK_ACCESS_COOKIES_WISHES0;
extern int MK_ACCESS_COOKIES_WISHES1;
extern int MK_ACCESS_COOKIES_WISHESN;
extern int MK_ACCESS_COOKIES_REMEMBER;
extern int MK_ACCESS_COOKIES_ACCEPTED;
extern int MK_ACCESS_COOKIES_PERMISSION;
#else
extern int MK_ACCESS_COOKIES_TOANYSERV; 
extern int MK_ACCESS_COOKIES_TOSELF;
extern int MK_ACCESS_COOKIES_NAME_AND_VAL;
extern int MK_ACCESS_COOKIES_COOKIE_WILL_PERSIST;
#endif
extern int MK_ACCESS_COOKIES_SET_IT;
extern int MK_ACCESS_YOUR_COOKIES;
extern int MK_ACCESS_MAXIMUM_COOKS;
extern int MK_ACCESS_COOK_COUNT;
extern int MK_ACCESS_MAXIMUM_COOKS_PER_SERV;
extern int MK_ACCESS_MAXIMUM_COOK_SIZE;
extern int MK_ACCESS_NO_COOKIES;
extern int MK_ACCESS_NAME;
extern int MK_ACCESS_VALUE;
extern int MK_ACCESS_HOST;
extern int MK_ACCESS_SEND_TO_HOST;
extern int MK_ACCESS_IS_DOMAIN;
extern int MK_ACCESS_IS_NOT_DOMAIN;
extern int MK_ACCESS_SEND_TO_PATH;
extern int MK_ACCESS_AND_BELOW;
extern int MK_ACCESS_SECURE;
extern int MK_ACCESS_EXPIRES;
extern int MK_ACCESS_END_OF_SESSION;

/* Firefox and Chrome keep 180 a host and 3000 in all. Each cookie costs
 * about 250 bytes on the Mac and every change rewrites the whole cookie
 * file, so the total is lower here. */
#define MAX_NUMBER_OF_COOKIES  1000
#define MAX_COOKIES_PER_SERVER 180
#define MAX_BYTES_PER_COOKIE   4096  /* name and value (RFC 6265bis 5.6) */
#define MAX_COOKIE_ATTR_BYTES  1024  /* a longer attribute is ignored */
#define MAX_COOKIE_AGE  (400L * 24 * 60 * 60)  /* RFC 6265bis 5.5 */

/*
 * Authentication information for servers and proxies is kept
 * on separate lists, but both lists consist of net_AuthStruct's.
 */

PRIVATE XP_List * net_auth_list = NULL;
PRIVATE XP_List * net_proxy_auth_list = NULL;

PRIVATE Bool cookies_changed = FALSE;
#if defined(CookieManagement)
PRIVATE Bool cookie_permissions_changed = FALSE;
#endif

PRIVATE NET_CookieBehaviorEnum net_CookieBehavior = NET_Accept;
PRIVATE Bool net_WarnAboutCookies = FALSE;
PRIVATE char *net_scriptName = (char *)0;

static const char *pref_cookieBehavior = "network.cookie.cookieBehavior";
static const char *pref_warnAboutCookies = "network.cookie.warnAboutCookies";
static const char *pref_scriptName = "network.cookie.filterName";


/*
 * Different schemes supported by the client.
 * Order means the order of preference between authentication schemes.
 *
 */
typedef enum _net_AuthType {
    AUTH_INVALID   = 0,
    AUTH_BASIC     = 1
#ifdef SIMPLE_MD5
	, AUTH_SIMPLEMD5 = 2		/* Much better than "Basic" */
#endif /* SIMPLE_MD5 */
    ,AUTH_FORTEZZA  = 3
} net_AuthType;


/*
 * This struct describes both Basic and SimpleMD5 authentication stuff,
 * for both HTTP servers and proxies.
 *
 */
typedef struct _net_AuthStruct {
    net_AuthType	auth_type;
    char *			path;			/* For normal authentication only */
	char *			proxy_addr;		/* For proxy authentication only */
	char *			username;		/* Obvious */
	char *			password;		/* Not too cryptic either */
	char *			auth_string;	/* Storage for latest Authorization str */
	char *			realm;			/* For all auth schemes */
	/* Digest (RFC 7616); Basic if digest is FALSE */
	PRBool			digest;
	char *			d_nonce;
	char *			d_opaque;
	char *			d_alg;			/* as the server named it; NULL if it didn't */
	PRBool			d_sha256;		/* SHA-256, else MD5 */
	PRBool			d_sess;			/* the -sess variant */
	PRBool			d_qop;			/* qop=auth (else RFC 2069 style) */
	PRBool			d_userhash;
	PRUint32		d_nc;			/* requests sent with d_nonce */
	void *			d_stale_url;	/* the load last retried for stale=true */
#ifdef SIMPLE_MD5
    char *			domain;			/* SimpleMD5 only */
    char *			nonce;			/* SimpleMD5 only */
    char *			opaque;			/* SimpleMD5 only */
    PRBool			oldNonce;		/* SimpleMD5 only */
	int				oldNonce_retries;
#endif
    char *                      challenge;
    char *                      certChain;
    char *                      signature;
    char *                      clientRan;
    PRBool                     oldChallenge;
    int                         oldChallenge_retries;
} net_AuthStruct;



/*----------------- Challenges and Digest (RFC 7616) ------------------ */

/* The best challenge in a WWW-Authenticate value (all the headers' values
 * joined with commas).
 */
typedef struct {
	int		rank;	/* 0 unusable, 1 Basic, 2 Digest MD5, 3 Digest SHA-256 */
	char *	realm;
	char *	nonce;
	char *	opaque;
	char *	alg;
	char *	qop;
	PRBool	stale;
	PRBool	userhash;
} net_Challenge;

PRIVATE void
net_free_challenge(net_Challenge *c)
{
	PR_FREEIF(c->realm);
	PR_FREEIF(c->nonce);
	PR_FREEIF(c->opaque);
	PR_FREEIF(c->alg);
	PR_FREEIF(c->qop);
	memset(c, 0, sizeof *c);
}

PRIVATE char *
net_auth_token(const char **pp)
{
	const char *p = *pp, *start = p;

	while(*p && !PL_strchr(" \t,=\"", *p))
		p++;
	*pp = p;
	return PL_strndup(start, p - start);
}

/* A token or a quoted-string, unquoted. */
PRIVATE char *
net_auth_value(const char **pp)
{
	const char *p = *pp;
	char *val, *out;

	if(*p != '"')
		return net_auth_token(pp);
	val = out = (char *) PR_Malloc(PL_strlen(p) + 1);
	if(!val)
		return NULL;
	for(p++; *p && *p != '"'; p++)
	  {
		if(*p == '\\' && p[1])
			p++;
		*out++ = *p;
	  }
	*out = '\0';
	if(*p == '"')
		p++;
	*pp = p;
	return val;
}

/* Whether list (a comma-separated qop value) has the token tok. */
PRIVATE PRBool
net_has_token(const char *list, const char *tok)
{
	size_t n = PL_strlen(tok);

	while(list && *list)
	  {
		while(*list == ' ' || *list == '\t' || *list == ',')
			list++;
		if(!PL_strncasecmp(list, tok, n)
		   && (!list[n] || PL_strchr(" \t,", list[n])))
			return TRUE;
		list = PL_strchr(list, ',');
	  }
	return FALSE;
}

PRIVATE void
net_rank_challenge(net_Challenge *c, int scheme)
{
	c->rank = 0;
	if(scheme == 1)
		c->rank = 1;
	else if(scheme == 2 && c->nonce && c->realm
			&& (!c->qop || net_has_token(c->qop, "auth")))
	  {
		if(!c->alg || !PL_strcasecmp(c->alg, "MD5")
		   || !PL_strcasecmp(c->alg, "MD5-sess"))
			c->rank = 2;
		else if(!PL_strcasecmp(c->alg, "SHA-256")
				|| !PL_strcasecmp(c->alg, "SHA-256-sess"))
			c->rank = 3;
	  }
}

/* Picks the strongest challenge we can answer: Digest with SHA-256, then
 * with MD5, then Basic; the first of equals. best->rank is 0 if none.
 */
PRIVATE void
net_parse_challenges(const char *p, net_Challenge *best)
{
	net_Challenge cur;
	int scheme = -1;	/* none yet; 0 one we can't answer */

	memset(best, 0, sizeof *best);
	memset(&cur, 0, sizeof cur);
	for(;;)
	  {
		const char *q;
		char *tok;

		while(*p == ' ' || *p == '\t' || *p == ',')
			p++;
		if(*p == '"' || *p == '=')
		  {
			/* stray value (or a token68's padding) */
			if(*p == '=')
				p++;
			else
			  {
				tok = net_auth_value(&p);
				PR_FREEIF(tok);
			  }
			continue;
		  }
		if(!*p || !(tok = net_auth_token(&p)))
			break;
		for(q = p; *q == ' ' || *q == '\t'; q++)
			;
		if(*q == '=')
		  {
			char *val, **slot = NULL;

			for(p = q + 1; *p == ' ' || *p == '\t'; p++)
				;
			val = net_auth_value(&p);
			if(!PL_strcasecmp(tok, "realm"))
				slot = &cur.realm;
			else if(!PL_strcasecmp(tok, "nonce"))
				slot = &cur.nonce;
			else if(!PL_strcasecmp(tok, "opaque"))
				slot = &cur.opaque;
			else if(!PL_strcasecmp(tok, "algorithm"))
				slot = &cur.alg;
			else if(!PL_strcasecmp(tok, "qop"))
				slot = &cur.qop;
			else if(val && !PL_strcasecmp(tok, "stale"))
				cur.stale = !PL_strcasecmp(val, "true");
			else if(val && !PL_strcasecmp(tok, "userhash"))
				cur.userhash = !PL_strcasecmp(val, "true");
			if(slot && scheme >= 0)
			  {
				PR_FREEIF(*slot);
				*slot = val;
			  }
			else
				PR_FREEIF(val);
		  }
		else
		  {
			/* a new challenge begins */
			if(scheme >= 0)
			  {
				net_rank_challenge(&cur, scheme);
				if(cur.rank > best->rank)
				  {
					net_free_challenge(best);
					*best = cur;
					memset(&cur, 0, sizeof cur);
				  }
				net_free_challenge(&cur);
			  }
			if(!PL_strcasecmp(tok, "Basic"))
				scheme = 1;
			else if(!PL_strcasecmp(tok, "Digest"))
				scheme = 2;
			else
				scheme = 0;
			if(p == q && !*tok)
				p++;	/* not a token; step over it */
		  }
		PR_Free(tok);
	  }
	if(scheme >= 0)
	  {
		net_rank_challenge(&cur, scheme);
		if(cur.rank > best->rank)
		  {
			net_free_challenge(best);
			*best = cur;
			memset(&cur, 0, sizeof cur);
		  }
	  }
	net_free_challenge(&cur);
}

PRIVATE void
net_auth_set_challenge(net_AuthStruct *a, net_Challenge *c)
{
	size_t n;

	a->digest = c->rank >= 2;
	if(!a->digest)
		return;
	StrAllocCopy(a->d_nonce, c->nonce);
	PR_FREEIF(a->d_opaque);
	if(c->opaque)
		a->d_opaque = PL_strdup(c->opaque);
	PR_FREEIF(a->d_alg);
	if(c->alg)
		a->d_alg = PL_strdup(c->alg);
	n = c->alg ? PL_strlen(c->alg) : 0;
	a->d_sha256 = c->rank == 3;
	a->d_sess = n > 5 && !PL_strcasecmp(c->alg + n - 5, "-sess");
	a->d_qop = c->qop != NULL;
	a->d_userhash = c->userhash;
	a->d_nc = 0;
}

/* The hash of s in lower-case hex (64 digits for SHA-256, 32 for MD5). */
PRIVATE void
net_digest_hex(PRBool sha256, const char *s, char out[65])
{
	unsigned char h[NET_SHA256_LEN];
	int i, n = sha256 ? NET_SHA256_LEN : NET_MD5_LEN;

	if(sha256)
		NET_SHA256((const unsigned char *) s, PL_strlen(s), h);
	else
		NET_MD5((const unsigned char *) s, PL_strlen(s), h);
	for(i = 0; i < n; i++)
		sprintf(out + 2 * i, "%02x", h[i]);
}

/* Hashes a:b:c... (NULL-terminated) into out. */
PRIVATE void
net_digest_join(PRBool sha256, char out[65], ...)
{
	va_list ap;
	const char *part;
	char *buf = NULL;

	va_start(ap, out);
	while((part = va_arg(ap, const char *)) != NULL)
	  {
		if(buf)
			StrAllocCat(buf, ":");
		else
			StrAllocCopy(buf, "");
		StrAllocCat(buf, part);
	  }
	va_end(ap);
	net_digest_hex(sha256, buf ? buf : "", out);
	PR_FREEIF(buf);
}

/* Appends value to *hdr, escaping " and \ as in a quoted-string. */
PRIVATE void
net_cat_escaped(char **hdr, const char *value)
{
	char one[2];

	one[1] = '\0';
	for(; *value; value++)
	  {
		if(*value == '"' || *value == '\\')
			StrAllocCat(*hdr, "\\");
		one[0] = *value;
		StrAllocCat(*hdr, one);
	  }
}

/* Adds , name="value" to *hdr. */
PRIVATE void
net_add_quoted(char **hdr, const char *name, const char *value)
{
	StrAllocCat(*hdr, ", ");
	StrAllocCat(*hdr, name);
	StrAllocCat(*hdr, "=\"");
	net_cat_escaped(hdr, value);
	StrAllocCat(*hdr, "\"");
}

/* The Authorization header for a request (request_len bytes so far; its
 * request line starts with the method and the request-target).
 */
PRIVATE char *
net_digest_header(net_AuthStruct *a, const char *request, size_t request_len)
{
	static PRUint32 counter;
	char ha1[65], ha2[65], resp[65], cnonce[65], nc[9], uname[65];
	char seed[64];
	char *method, *uri, *sp, *hdr = NULL;
	PRBool sha = a->d_sha256;
	size_t n;

	/* request is a block, not a string: copy its first line */
	for(n = 0; request && n < request_len && request[n] != '\r'
		&& request[n] != '\n'; n++)
		;
	method = n ? PL_strndup(request, n) : PL_strdup("GET /");
	if(!method)
		return NULL;
	sp = PL_strchr(method, ' ');
	uri = sp ? sp + 1 : "/";
	if(sp)
		*sp = '\0';
	if((sp = PL_strpbrk(uri, " \r\n")) != NULL)
		*sp = '\0';

	sprintf(seed, "%lu:%lu:%lu", (unsigned long) time(NULL),
			(unsigned long) ++counter, (unsigned long) clock());
	net_digest_hex(FALSE, seed, cnonce);
	cnonce[16] = '\0';
	sprintf(nc, "%08lx", (unsigned long) ++a->d_nc);

	net_digest_join(sha, ha1, a->username, a->realm, a->password, NULL);
	if(a->d_sess)
		net_digest_join(sha, ha1, ha1, a->d_nonce, cnonce, NULL);
	net_digest_join(sha, ha2, method, uri, NULL);
	if(a->d_qop)
		net_digest_join(sha, resp, ha1, a->d_nonce, nc, cnonce, "auth", ha2,
						NULL);
	else
		net_digest_join(sha, resp, ha1, a->d_nonce, ha2, NULL);

	StrAllocCopy(hdr, "Digest username=\"");
	if(a->d_userhash)
	  {
		net_digest_join(sha, uname, a->username, a->realm, NULL);
		StrAllocCat(hdr, uname);
	  }
	else
		net_cat_escaped(&hdr, a->username);
	StrAllocCat(hdr, "\"");
	net_add_quoted(&hdr, "realm", a->realm);
	net_add_quoted(&hdr, "nonce", a->d_nonce);
	net_add_quoted(&hdr, "uri", uri);
	net_add_quoted(&hdr, "response", resp);
	if(a->d_alg)
	  {
		StrAllocCat(hdr, ", algorithm=");
		StrAllocCat(hdr, a->d_alg);
	  }
	if(a->d_opaque)
		net_add_quoted(&hdr, "opaque", a->d_opaque);
	if(a->d_qop)
	  {
		StrAllocCat(hdr, ", qop=auth, nc=");
		StrAllocCat(hdr, nc);
		net_add_quoted(&hdr, "cnonce", cnonce);
	  }
	if(a->d_userhash)
		StrAllocCat(hdr, ", userhash=true");
	PR_Free(method);
	return hdr;
}


/*----------------- Normal client-server authentication ------------------ */

PRIVATE net_AuthStruct *
net_CheckForAuthorization(char * address, Bool exact_match)
{

    XP_List * list_ptr = net_auth_list;
    net_AuthStruct * auth_s;

	TRACEMSG(("net_CheckForAuthorization: checking for auth on: %s", address));

    while((auth_s = (net_AuthStruct *) XP_ListNextObject(list_ptr))!=0)
      {
		if(exact_match)
		  {
		    if(!PL_strcmp(address, auth_s->path))
			    return(auth_s);
		  }
		else
		  {
			/* shorter strings always come last so there can be no
			 * ambiquity
			 */
		    if(!PL_strncasecmp(address, auth_s->path, PL_strlen(auth_s->path)))
			    return(auth_s);
		  }
      }
   
    return(NULL);
}

/* returns TRUE if authorization is required
 */
PUBLIC Bool
NET_AuthorizationRequired(char * address)
{
    net_AuthStruct * rv;
	char * last_slash = PL_strrchr(address, '/');

	if(last_slash)
		*last_slash = '\0';

	rv = net_CheckForAuthorization(address, FALSE);

	if(last_slash)
		*last_slash = '/';

	if(!rv)
		return(FALSE);
	else
		return(TRUE);
}

/* returns a authorization string if one is required, otherwise
 * returns NULL
 */
PUBLIC char *
NET_BuildAuthString(MWContext * context, URL_Struct *URL_s,
					const char *request, size_t request_len)
{
	char * address = URL_s->address;
	net_AuthStruct * auth_s = net_CheckForAuthorization(address, FALSE);
	(void)context;

	if(!auth_s)
#if defined(XP_WIN) && defined(MOZILLA_CLIENT)
		return(WFE_BuildCompuserveAuthString(URL_s));
#else
		return(NULL);
#endif
	else
	  {
	  	static char * auth_header = 0;
		
		if(auth_header)
			PR_Free(auth_header);
		if(auth_s->digest)
		  {
			char *value = net_digest_header(auth_s, request, request_len);

			auth_header = value ? PR_smprintf("Authorization: %s"CRLF, value)
								: NULL;
			PR_FREEIF(value);
		  }
		else
			auth_header = PR_smprintf("Authorization: Basic %s"CRLF, auth_s->auth_string);
		return(auth_header);
	  }
}

PRIVATE net_AuthStruct *
net_ScanForHostnameRealmMatch(char * address, char * realm)
{
	char * proto_host = NET_ParseURL(address, GET_HOST_PART | GET_PROTOCOL_PART);
    XP_List * list_ptr = net_auth_list;
    net_AuthStruct * auth_s;

    while((auth_s = (net_AuthStruct *) XP_ListNextObject(list_ptr))!=0)
      {
        /* shorter strings always come last so there can be no
         * ambiquity
         */
        if(!PL_strncasecmp(proto_host, auth_s->path, PL_strlen(proto_host))
			&& !PL_strcasecmp(realm, auth_s->realm))
		{
			PR_Free(proto_host);
            return(auth_s);
		}
      }
	PR_Free(proto_host);
    return(NULL);
}

PRIVATE void
net_free_auth_struct(net_AuthStruct *auth)
{
    PR_Free(auth->path);
    PR_Free(auth->proxy_addr);
    PR_Free(auth->username);
    PR_Free(auth->password);
    PR_Free(auth->auth_string);
    PR_Free(auth->realm);
    PR_FREEIF(auth->d_nonce);
    PR_FREEIF(auth->d_opaque);
    PR_FREEIF(auth->d_alg);
    /*FORTEZZA related stuff   */
    PR_FREEIF(auth->challenge);
    PR_FREEIF(auth->certChain);
    PR_FREEIF(auth->signature);
    PR_FREEIF(auth->clientRan);
    /*End FORTEZZA related stuff*/
    PR_Free(auth);
}

/* blows away all authorization structs currently in the list, and the list itself.
 * frees and nulls the list pointer itself (net_auth_list)
 */
PUBLIC void
NET_RemoveAllAuthorizations()
{
	net_AuthStruct * victim;
	if(XP_ListIsEmpty(net_auth_list)) /* XP_ListIsEmpty handles null list */
		return;

    while((victim = (net_AuthStruct *) XP_ListNextObject(net_auth_list)) != 0)
		net_free_auth_struct(victim);
	XP_ListDestroy(net_auth_list);
	net_auth_list = NULL;
}

PRIVATE void
net_remove_exact_auth_match_on_cancel(net_AuthStruct *prev_auth, char *cur_path)
{
	if(!prev_auth || !cur_path)
		return;

	if(!PL_strcmp(prev_auth->path, cur_path))
      {
        /* if the paths are exact and the user cancels
         * remove the mapping
         */
        XP_ListRemoveObject(net_auth_list, prev_auth);
		net_free_auth_struct(prev_auth);
	  }
}

#define HTTP_PW_MODULE_NAME  "http_pw"
#define HTTP_PW_NAME_TOKEN            "name"
#define HTTP_PW_PASSWORD_TOKEN        "pass"

PRIVATE char *
gen_http_key(char *address, char *realm)
{
	char *rv=NULL;

	StrAllocCopy(rv, address);
	StrAllocCat(rv, "\t");
	StrAllocCat(rv, realm);

	return rv;
}

PRIVATE void
separate_http_key(char *key, char **address, char **realm)
{
	char *tab;

	*address = NULL;
	*realm = NULL;

	if(!key)
		return;

	tab = PL_strchr(key, '\t');

	if(!tab)
		return;

	*address = key;
	*realm = tab+1;
}

PRIVATE void
net_store_http_password(char *address, char *realm, char *username, char *password)
{
	char *key;
	PCNameValueArray *array = PC_NewNameValueArray();

	if(!array)
		return;

	PC_AddToNameValueArray(array, HTTP_PW_NAME_TOKEN, username);	
	PC_AddToNameValueArray(array, HTTP_PW_PASSWORD_TOKEN, password);	

	key = gen_http_key(address, realm);

	if(!key)
		return;

	PC_StorePasswordNameValueArray(HTTP_PW_MODULE_NAME, key, array);

	PR_Free(key);

}

PRIVATE void
net_remove_stored_http_password(char *url)
{
	PC_DeleteStoredPassword(HTTP_PW_MODULE_NAME, url);
}

MODULE_PRIVATE void
net_http_password_data_interp(
        char *module,
        char *key,
        char *data, int32 data_len,
        char *type_buffer, int32 type_buffer_size,
        char *url_buffer, int32 url_buffer_size,
        char *username_buffer, int32 username_buffer_size,
        char *password_buffer, int32 password_buffer_size)
{
	PCNameValueArray * array;
	char *username, *password;
	char *address, *realm;
	(void)module;

	array = PC_CharToNameValueArray(data, data_len);

	if(!array)
		return;

	username = PC_FindInNameValueArray(array, HTTP_PW_NAME_TOKEN);
	password = PC_FindInNameValueArray(array, HTTP_PW_PASSWORD_TOKEN);
	
	PL_strncpyz(type_buffer, "HTTP basic authorization", type_buffer_size);

	separate_http_key(key, &address, &realm);

	if(address)
	{
		PL_strncpyz(url_buffer, address, url_buffer_size);
	}

	if(username)
	{
		PL_strncpyz(username_buffer, username, username_buffer_size);
		PR_Free(username);
	}
	
	if(password)
	{
		PL_strncpyz(password_buffer, password, password_buffer_size);
		PR_Free(password);
	}
}

PRIVATE void
net_initialize_http_access(void)
{
	/* register PW cache interp function */
	
	PC_RegisterDataInterpretFunc(HTTP_PW_MODULE_NAME, 	
				     net_http_password_data_interp);
}

/* returns false if the user wishes to cancel authorization
 * and TRUE if the user wants to continue with a new authorization
 * string
 */
/* HARDTS: I took a whack at fixing up some of the strings leaked in this 
 * function.  All the PR_FREEIF()s are new. 
 */
PUBLIC Bool 
NET_AskForAuthString(MWContext *context,
					 URL_Struct * URL_s, 
					 char * authenticate, 
					 char * prot_template,
					 Bool   already_sent_auth)
{
	static PRBool first_time=TRUE;
	static net_Challenge chal;	/* the one answered; netlib is one thread */
	net_AuthStruct *prev_auth;
	char *address=URL_s->address;
	char *host=NET_ParseURL(address, GET_HOST_PART);
	char *new_address=NULL;
	char *username=NULL,*colon=NULL,*password=NULL,*unamePwd=NULL;
	char *u_pass_string=NULL;
	char *auth_string=NULL;
	char *realm;
	char *slash;
	char *authenticate_header_value;
	char *buf=NULL;
	int32 len=0;
	int status;
	PRBool re_authorize=FALSE;
	(void)prot_template;

	TRACEMSG(("Entering NET_AskForAuthString"));

	if(first_time)
	{
		net_initialize_http_access();
		first_time = FALSE;
	}

	if(authenticate)
	  {
		/* check for the compuserve Remote-Passphrase type of
	 	 * authentication
	 	 */
		authenticate_header_value = XP_StripLine(authenticate);

#define COMPUSERVE_HEADER_NAME "Remote-Passphrase"

		if(!PL_strncasecmp(authenticate_header_value, 
					 COMPUSERVE_HEADER_NAME, 
					 sizeof(COMPUSERVE_HEADER_NAME) - 1))
	  	{
	  		/* This is a compuserv style header 
	  	 	*/

		PR_FREEIF(host);
#if defined(XP_WIN) && defined(MOZILLA_CLIENT)
		return(WFE_DoCompuserveAuthenticate(context, URL_s, authenticate_header_value));
#else
		return(NET_AUTH_FAILED_DISPLAY_DOCUMENT);		
#endif	
	  	}			 
		net_free_challenge(&chal);
		net_parse_challenges(authenticate_header_value, &chal);
		if(!chal.rank)
		{
			/* no Basic or Digest we can answer */
			PR_FREEIF(host);
			return(NET_AUTH_FAILED_DISPLAY_DOCUMENT);		
		}
	  }
	else
		net_free_challenge(&chal);

	new_address = NET_ParseURL(address,	GET_PROTOCOL_PART | GET_HOST_PART | GET_PATH_PART);
	if(!new_address) {
		PR_FREEIF(host);
		return NET_AUTH_FAILED_DISPLAY_DOCUMENT;
	}

	unamePwd=NET_ParseURL(address, GET_USERNAME_PART | GET_PASSWORD_PART);
	/* get the username & password out of the combo string */
	if( (colon = PL_strchr(unamePwd, ':')) != NULL ) {
		*colon='\0';
		username=PL_strdup(unamePwd);
		password=PL_strdup(colon+1);
		*colon=':';
		PR_Free(unamePwd);
	} else {
		username=unamePwd;
	}

	if(username && !(*username) )
	{
		PR_FREEIF(username);
		username = NULL;
	}
	if(password && !(*password) )
	{
		PR_FREEIF(password);
		password = NULL;
	}

	/*if last char is not a slash then */
	if (new_address[PL_strlen(new_address)-1] != '/')
	{
		/* remove everything after the last slash */
		slash = PL_strrchr(new_address, '/');
		if(++slash)
			*slash = '\0';
	}

	/* Digest hashes the realm, so it is kept whole. */
	realm = chal.realm ? chal.realm : "unknown";

	/* no hostname/realm match search for exact match */
    prev_auth = net_CheckForAuthorization(new_address, FALSE);

    if(prev_auth && !already_sent_auth)
      {
		/* somehow the mapping changed since the time we sent
		 * the authorization.
		 * This happens sometimes because of the parrallel
		 * nature of the requests.
		 * In this case we want to just retry the connection
		 * since it will probably succede now.
		 */
		if(authenticate)
			net_auth_set_challenge(prev_auth, &chal);
		PR_FREEIF(host);
		PR_FREEIF(new_address);
		PR_FREEIF(username);
		PR_FREEIF(password);
		return(NET_RETRY_WITH_AUTH);
      }
    else if(prev_auth && prev_auth->digest && chal.rank >= 2 && chal.stale
			&& prev_auth->d_stale_url != (void *) URL_s)
      {
		/* the password was right but the nonce had expired: answer the
		 * new one without asking, once a load
		 */
		prev_auth->d_stale_url = (void *) URL_s;
		net_auth_set_challenge(prev_auth, &chal);
		PR_FREEIF(host);
		PR_FREEIF(new_address);
		PR_FREEIF(username);
		PR_FREEIF(password);
		return(NET_RETRY_WITH_AUTH);
      }
    else if(prev_auth)
      {
		/* we sent the authorization string and it was wrong
		 */
        if(!FE_Confirm(context, XP_GetString(XP_CONFIRM_AUTHORIZATION_FAIL)))
		  {
        	TRACEMSG(("User canceled login!!!"));

			if(!PL_strcmp(prev_auth->path, new_address))
			  {
				/* if the paths are exact and the user cancels
				 * remove the mapping
				 */
				net_remove_exact_auth_match_on_cancel(prev_auth, new_address);
				PR_FREEIF(host);
				PR_FREEIF(new_address);
				PR_FREEIF(username);
				PR_FREEIF(password);
            	return(NET_AUTH_FAILED_DISPLAY_DOCUMENT);
			  }
		  }
		
		if (!username)
			username = PL_strdup(prev_auth->username);
		if (!password)
			password = PL_strdup(prev_auth->password);
		re_authorize = TRUE;
      }
	else
	  {
		char *ptr1, *ptr2;

        /* scan all the authorization strings to see if we
         * can find a hostname and realm match.  If we find
         * a match then reduce the authorization path to include
         * the current path as well.
         */
        prev_auth = net_ScanForHostnameRealmMatch(address, realm);
    
        if(prev_auth)
          {
		char *tmp;
		int skipProtoHost;

		net_remove_stored_http_password(prev_auth->path);

		tmp = NET_ParseURL(prev_auth->path, GET_HOST_PART | GET_PROTOCOL_PART);
		skipProtoHost = PL_strlen(tmp);
		PR_ASSERT(!PL_strncasecmp(
			tmp, 
			NET_ParseURL(new_address, GET_HOST_PART | GET_PROTOCOL_PART), 
			skipProtoHost));
		PR_Free(tmp);

            /* compare the two url paths until they deviate
             * once they deviate truncate.
             * skip ptr1, ptr2 past the host names 
             * which we have already compared
             */
            for(ptr1 = prev_auth->path + skipProtoHost, ptr2 = new_address + skipProtoHost; *ptr1 && *ptr2; ptr1++, ptr2++)
			  {
                if(*ptr1 != *ptr2)
                  {
					break;        /* end for */
                  }
			  }
			/* truncate at *ptr1 now since the new address may
			 * be just a subpath of the original address and
			 * the compare above will not handle the subpath correctly
			 */
			*ptr1 = '\0'; /* truncate */

			if(*(ptr1-1) == '/')
				*(ptr1-1) = '\0'; /* strip a trailing slash */

			/* make sure a path always has at least a slash
			 * at the end.
			 * If the slash isn't there then
			 * the password will be sent to ports on the
			 * same host since we use a first part match
			 */
			tmp = NET_ParseURL(prev_auth->path, GET_PATH_PART);
			if(!*tmp)
				StrAllocCat(prev_auth->path, "/");
			PR_Free(tmp);				

			TRACEMSG(("Truncated new auth path to be: %s", prev_auth->path));

			net_store_http_password(prev_auth->path, prev_auth->realm, prev_auth->username, prev_auth->password);
			if(authenticate)
				net_auth_set_challenge(prev_auth, &chal);

			PR_Free(host);
			PR_Free(new_address);
			return(NET_RETRY_WITH_AUTH);
          }
	  }
					 
	/* Use username and/or password specified in URL_struct if exists. */
	if (!username && URL_s->username && *URL_s->username) {
		username = PL_strdup(URL_s->username);
	}
	if (!password && URL_s->password && *URL_s->password) {
		password = PL_strdup(URL_s->password);
	}

	if(!username && !password)
	{
		/* look for a previously stored password in the pw cache */
		PCNameValueArray *array;

		array = PC_CheckForStoredPasswordArray(HTTP_PW_MODULE_NAME, URL_s->address);

		if(array)
		{
			username = PC_FindInNameValueArray(array, HTTP_PW_NAME_TOKEN);
			password = PC_FindInNameValueArray(array, HTTP_PW_PASSWORD_TOKEN);

			if(!username)
			{
				PR_FREEIF(password);
				password = NULL;
			}
		}
	}

	/* if the password is filled in then the username must
	 * be filled in already.  
	 */
	if(!password || re_authorize)
	  {
		XP_Bool remember_password;

		/* malloc memory here to prevent buffer overflow */
		len = PL_strlen(XP_GetString(XP_ACCESS_ENTER_USERNAME));
		len += PL_strlen(realm) + PL_strlen(host) + 10;
		
		buf = (char *)PR_Malloc(len*sizeof(char));
		
		if(buf)
		  {
			char *old_username;

			PR_snprintf( buf, len*sizeof(char), 
						XP_GetString(XP_ACCESS_ENTER_USERNAME), 
						realm, host);


			NET_Progress(context, XP_GetString( XP_CONNECT_PLEASE_ENTER_PASSWORD_FOR_HOST) );
			if (username && !(*username))
				PR_FREEIF(username);
			PR_FREEIF(password);
			old_username = username;
#if defined(SingleSignon)
			/* prefill prompt with previous username/passwords if any */
			status = SI_PromptUsernameAndPassword
			    (context, buf, &username, &password, URL_s->address);
#else
			/* The front end's own login dialog; there is no password
			 * cache to remember it in.
			 */
			status = FE_PromptUsernameAndPassword
			    (context, buf, &username, &password);
			remember_password = FALSE;
#endif
			/* The front end fills in a new name without freeing the
			 * one it was offered.
			 */
			if (status && username != old_username)
				PR_FREEIF(old_username);
	
			PR_Free(buf);
		  }
		else
		  {
			status = 0;
		  }

		PR_FREEIF(host);

		if(!status)
		  {
			TRACEMSG(("User canceled login!!!"));

			/* if the paths are exact and the user cancels
			 * remove the mapping
			 */
			net_remove_exact_auth_match_on_cancel(prev_auth, new_address);

			PR_FREEIF(username);
			PR_FREEIF(password);
			PR_FREEIF(new_address);
			return(NET_AUTH_FAILED_DISPLAY_DOCUMENT);
		  }
		else if(!username || !password)
		  {
			PR_FREEIF(username);
			PR_FREEIF(password);
			PR_FREEIF(new_address);
			return(NET_AUTH_FAILED_DISPLAY_DOCUMENT);
		  }
		else if(remember_password)
		{
			net_store_http_password(URL_s->address, realm, username, password);
		}
	  }
	PR_FREEIF(host);

	StrAllocCopy(u_pass_string, username);
	StrAllocCat(u_pass_string, ":");
	StrAllocCat(u_pass_string, password);

	len = PL_strlen(u_pass_string);
	auth_string = (char*) PR_Malloc((((len+1)*4)/3)+10);

	if(!auth_string)
	  {
		PR_FREEIF(username);
		PR_FREEIF(password);
		PR_FREEIF(u_pass_string);
		PR_Free(new_address);
		return(NET_RETRY_WITH_AUTH);
	  }

	NET_UUEncode((unsigned char *)u_pass_string, (unsigned char*) auth_string, len);

	PR_Free(u_pass_string);

	if(prev_auth)
	  {
	    PR_FREEIF(prev_auth->auth_string);
        prev_auth->auth_string = auth_string;
		PR_FREEIF(prev_auth->username);
		prev_auth->username = username;
        PR_FREEIF(prev_auth->password);
        prev_auth->password = password;
		prev_auth->d_stale_url = NULL;
		net_auth_set_challenge(prev_auth, &chal);
	  }
	else
	  {
		XP_List * list_ptr = net_auth_list;
		net_AuthStruct * tmp_auth_ptr;
		size_t new_len;

		/* construct a new auth_struct
		 */
		prev_auth = PR_NEWZAP(net_AuthStruct);
	    if(!prev_auth)
		  {
			PR_FREEIF(auth_string);
			PR_FREEIF(username);
			PR_FREEIF(password);
		    PR_Free(new_address);
		    return(NET_RETRY_WITH_AUTH);
		  }
		
        prev_auth->auth_string = auth_string;
		prev_auth->username = username;
        prev_auth->password = password;
		prev_auth->path = 0;
		StrAllocCopy(prev_auth->path, new_address);
		prev_auth->realm = 0;
		StrAllocCopy(prev_auth->realm, realm);
		net_auth_set_challenge(prev_auth, &chal);

		if(!net_auth_list)
		  {
			net_auth_list = XP_ListNew();
		    if(!net_auth_list)
			  {
          /* Maybe should free prev_auth here. */
		   		PR_Free(new_address);
				return(NET_RETRY_WITH_AUTH);
			  }
		  }		

		/* add it to the list so that it is before any strings of
		 * smaller length
		 */
		new_len = PL_strlen(prev_auth->path);
		while((tmp_auth_ptr = (net_AuthStruct *) XP_ListNextObject(list_ptr))!=0)
		  { 
			if(new_len > PL_strlen(tmp_auth_ptr->path))
			  {
				XP_ListInsertObject(net_auth_list, tmp_auth_ptr, prev_auth);
		   		PR_Free(new_address);
				return(NET_RETRY_WITH_AUTH);
			  }
		  }
		/* no shorter strings found in list */	
		XP_ListAddObjectToEnd(net_auth_list, prev_auth);
	  }

	PR_Free(new_address);
	return(NET_RETRY_WITH_AUTH);
}

/*--------------------------------------------------
 * The following routines support the 
 * Set-Cookie: / Cookie: headers
 */

PRIVATE XP_List * net_cookie_list=0;
#if defined(CookieManagement)
PRIVATE XP_List * net_cookie_permission_list=0;
#endif

typedef struct _net_CookieStruct {
    char * path;
	char * host;
	char * name;
    char * cookie;
	time_t expires;
	time_t last_accessed;
	Bool   secure;      /* only send for https connections */
	Bool   is_domain;   /* is it a domain instead of an absolute host? */
} net_CookieStruct;

#if defined(CookieManagement)
typedef struct _net_CookiePermissionStruct {
    char * host;
    Bool permission;
} net_CookiePermissionStruct;
#endif

/* Routines and data to protect the cookie list so it
**   can be accessed by mulitple threads
*/

#include "prthread.h"
#include "prmon.h"

static PRMonitor * cookie_lock_monitor = NULL;
static PRThread  * cookie_lock_owner = NULL;
static int cookie_lock_count = 0;

PRIVATE void
net_lock_cookie_list(void)
{
    if(!cookie_lock_monitor)
	cookie_lock_monitor = PR_NewNamedMonitor("cookie-lock");

    PR_EnterMonitor(cookie_lock_monitor);

    while(TRUE) {

	/* no current owner or owned by this thread */
	PRThread * t = PR_CurrentThread();
	if(cookie_lock_owner == NULL || cookie_lock_owner == t) {
	    cookie_lock_owner = t;
	    cookie_lock_count++;

	    PR_ExitMonitor(cookie_lock_monitor);
	    return;
	}

	/* owned by someone else -- wait till we can get it */
	PR_Wait(cookie_lock_monitor, PR_INTERVAL_NO_TIMEOUT);

    }
}

PRIVATE void
net_unlock_cookie_list(void)
{
   PR_EnterMonitor(cookie_lock_monitor);

#ifdef DEBUG
    /* make sure someone doesn't try to free a lock they don't own */
    PR_ASSERT(cookie_lock_owner == PR_CurrentThread());
#endif

    cookie_lock_count--;

    if(cookie_lock_count == 0) {
	cookie_lock_owner = NULL;
	PR_Notify(cookie_lock_monitor);
    }
    PR_ExitMonitor(cookie_lock_monitor);

}

#if defined(CookieManagement)
static PRMonitor * cookie_permission_lock_monitor = NULL;
static PRThread  * cookie_permission_lock_owner = NULL;
static int cookie_permission_lock_count = 0;

PRIVATE void
net_lock_cookie_permission_list(void)
{
    if(!cookie_permission_lock_monitor)
	cookie_permission_lock_monitor =
            PR_NewNamedMonitor("cookie_permission-lock");

    PR_EnterMonitor(cookie_permission_lock_monitor);

    while(TRUE) {

	/* no current owner or owned by this thread */
	PRThread * t = PR_CurrentThread();
	if(cookie_permission_lock_owner == NULL || cookie_permission_lock_owner == t) {
	    cookie_permission_lock_owner = t;
	    cookie_permission_lock_count++;

	    PR_ExitMonitor(cookie_permission_lock_monitor);
	    return;
	}

	/* owned by someone else -- wait till we can get it */
	PR_Wait(cookie_permission_lock_monitor, PR_INTERVAL_NO_TIMEOUT);

    }
}

PRIVATE void
net_unlock_cookie_permission_list(void)
{
   PR_EnterMonitor(cookie_permission_lock_monitor);

#ifdef DEBUG
    /* make sure someone doesn't try to free a lock they don't own */
    PR_ASSERT(cookie_permission_lock_owner == PR_CurrentThread());
#endif

    cookie_permission_lock_count--;

    if(cookie_permission_lock_count == 0) {
	cookie_permission_lock_owner = NULL;
	PR_Notify(cookie_permission_lock_monitor);
    }
    PR_ExitMonitor(cookie_permission_lock_monitor);

}

PRIVATE int
net_SaveCookiePermissions(char * filename);

PRIVATE void
net_FreeCookiePermission
    (net_CookiePermissionStruct * cookie_permission, Bool save)
{

    /*
     * This routine should only be called while holding the
     * cookie permission list lock
     */

    if(!cookie_permission) {
	return;
    }
    XP_ListRemoveObject(net_cookie_permission_list, cookie_permission);
    PR_FREEIF(cookie_permission->host);
    PR_Free(cookie_permission);
    if (save) {
	cookie_permissions_changed = TRUE;
	net_SaveCookiePermissions(NULL);
    }
}

/* blows away all cookie permissions currently in the list */
PRIVATE void
net_RemoveAllCookiePermissions()
{
    net_CookiePermissionStruct * victim;
    XP_List * cookiePermissionList;

    /* check for NULL or empty list */
    net_lock_cookie_permission_list();
    cookiePermissionList = net_cookie_permission_list;

    if(XP_ListIsEmpty(cookiePermissionList)) {
	net_unlock_cookie_permission_list();
	return;
    }
    while((victim =
	    (net_CookiePermissionStruct *)
	    XP_ListNextObject(cookiePermissionList)) != 0) {
	net_FreeCookiePermission(victim, FALSE);
	cookiePermissionList = net_cookie_permission_list;
    }
    XP_ListDestroy(net_cookie_permission_list);
    net_cookie_permission_list = NULL;
    net_unlock_cookie_permission_list();
}
#endif


/* This should only get called while holding the cookie-lock
**
*/
PRIVATE void
net_FreeCookie(net_CookieStruct * cookie)
{

	if(!cookie)
		return;

	XP_ListRemoveObject(net_cookie_list, cookie);

	PR_FREEIF(cookie->path);
	PR_FREEIF(cookie->host);
	PR_FREEIF(cookie->name);
	PR_FREEIF(cookie->cookie);

	PR_Free(cookie);

	cookies_changed = TRUE;
}


PUBLIC void
NET_DeleteCookie(char* cookieURL)
{
    net_CookieStruct * cookie;
    XP_List * list_ptr;
    char * cookieURL2 = 0;

    net_lock_cookie_list();
    list_ptr = net_cookie_list;
    while((cookie = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0) {
        StrAllocCopy(cookieURL2, "cookie:");
	StrAllocCat(cookieURL2, cookie->host);
        StrAllocCat(cookieURL2, "!");
	StrAllocCat(cookieURL2, cookie->path);
        StrAllocCat(cookieURL2, "!");
	StrAllocCat(cookieURL2, cookie->name);
	if (PL_strcmp(cookieURL, cookieURL2)==0) {
	    net_FreeCookie(cookie);
	    break;
	}
    }
    PR_FREEIF(cookieURL2);
    net_unlock_cookie_list();
}


/* blows away all cookies currently in the list, then blows away the list itself
 * nulling it after it's free'd
 */
PUBLIC void
NET_RemoveAllCookies()
{
	net_CookieStruct * victim;
	XP_List * cookieList;

#if defined(CookieManagement)
	net_RemoveAllCookiePermissions();
#endif

	/* check for NULL or empty list */
	net_lock_cookie_list();
	cookieList = net_cookie_list;
	if(XP_ListIsEmpty(cookieList)) {
		net_unlock_cookie_list();
		return;
	}

    while((victim = (net_CookieStruct *) XP_ListNextObject(cookieList)) != 0) {
		net_FreeCookie(victim);
		cookieList=net_cookie_list;
	}
	XP_ListDestroy(net_cookie_list);
	net_cookie_list = NULL;
	net_unlock_cookie_list();
}

/* The file goes too: NET_SaveCookies doesn't write an empty list. */
PUBLIC void
NET_DeleteAllCookies(void)
{
	NET_RemoveAllCookies();
	XP_FileRemove("", xpHTTPCookie);
	cookies_changed = FALSE;
}

PRIVATE void
net_remove_oldest_cookie(void)
{
    XP_List * list_ptr;
    net_CookieStruct * cookie_s;
    net_CookieStruct * oldest_cookie;

	net_lock_cookie_list();
	list_ptr = net_cookie_list;

	if(XP_ListIsEmpty(list_ptr)) {
		net_unlock_cookie_list();
		return;
	}

	oldest_cookie = (net_CookieStruct*) list_ptr->next->object;
	
    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0)
      {
		if(cookie_s->last_accessed < oldest_cookie->last_accessed)
			oldest_cookie = cookie_s;
	  }

	if(oldest_cookie)
	  {
		TRACEMSG(("Freeing cookie because global max cookies has been exceeded"));
	    net_FreeCookie(oldest_cookie);
	  }
	net_unlock_cookie_list();
}

#if defined(CookieManagement)
/* Remove any expired cookies from memory 
** This routine should only be called while holding the cookie list lock
*/
PRIVATE void
net_remove_expired_cookies(void)
{
    XP_List * list_ptr = net_cookie_list;
    net_CookieStruct * cookie_s;
	time_t cur_time = time(NULL);

	if(XP_ListIsEmpty(list_ptr))
		return;

    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0)
      {
		/* Don't get rid of expire time 0 because these need to last for 
		 * the entire session. They'll get cleared on exit.
		 */
		if( cookie_s->expires && (cookie_s->expires < cur_time) ) {
			net_FreeCookie(cookie_s);
			/* Reset the list_ptr to the beginning of the list.
			 * Do this because list_ptr's object was just freed
			 * by the call to net_FreeCookie struct, even
			 * though it's inefficient.
			 */
			list_ptr = net_cookie_list;
		}
	  }
}
#endif

/* Cookies belong to a host whatever its port (RFC 6265 8.5), so the
 * port is dropped from the hosts they are stored and looked up under.
 */
PRIVATE void
net_StripCookiePort(char * host)
{
	char *colon;

	if(host && (colon = PL_strchr(host, ':')) != NULL)
		*colon = '\0';
}

/* checks to see if the maximum number of cookies per host
 * is being exceeded and deletes the oldest one in that
 * case
 * This routine should only be called while holding the cookie lock
 */
PRIVATE void
net_CheckForMaxCookiesFromHost(const char * cur_host)
{
    XP_List * list_ptr = net_cookie_list;
    net_CookieStruct * cookie_s;
    net_CookieStruct * oldest_cookie = 0;
	int cookie_count = 0;

    if(XP_ListIsEmpty(list_ptr))
        return;

    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0)
      {
	    if(!PL_strcasecmp(cookie_s->host, cur_host))
		  {
			cookie_count++;
			if(!oldest_cookie 
				|| oldest_cookie->last_accessed > cookie_s->last_accessed)
                oldest_cookie = cookie_s;
		  }
      }

	if(cookie_count >= MAX_COOKIES_PER_SERVER && oldest_cookie)
	  {
		TRACEMSG(("Freeing cookie because max cookies per server has been exceeded"));
        net_FreeCookie(oldest_cookie);
	  }
}


/* search for previous exact match
** This routine should only be called while holding the cookie lock
*/
PRIVATE net_CookieStruct *
net_CheckForPrevCookie(char * path,
                   char * hostname,
                   char * name)
{

    XP_List * list_ptr = net_cookie_list;
    net_CookieStruct * cookie_s;

    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0)
      {
		if(path 
			&& hostname 
				&& cookie_s->path
				   && cookie_s->host
					  && cookie_s->name
					 	 && !PL_strcmp(name, cookie_s->name)
							&& !PL_strcmp(path, cookie_s->path)
								&& !PL_strcasecmp(hostname, cookie_s->host))
                return(cookie_s);
			
      }

    return(NULL);
}

/* Whether host is domain or a host within it (leading dots ignored). */
PRIVATE PRBool
net_CookieDomainWithin(const char *host, const char *domain)
{
	size_t h, d;

	while(*host == '.')
		host++;
	while(*domain == '.')
		domain++;
	h = PL_strlen(host);
	d = PL_strlen(domain);
	if(h < d || PL_strcasecmp(host + h - d, domain))
		return PR_FALSE;
	return (PRBool)(h == d || host[h - d - 1] == '.');
}

/* Whether host is an IP address, which a domain cookie can't cover. */
PRIVATE PRBool
net_CookieHostIsIP(const char *host)
{
	if(PL_strchr(host, ':') || *host == '[')
		return PR_TRUE;
	for(; *host; host++)
		if(!((*host >= '0' && *host <= '9') || *host == '.'))
			return PR_FALSE;
	return PR_TRUE;
}

/* Whether domain is a public suffix, which no site may set a cookie for.
 * There's no Public Suffix List here: a name with no dot ("com"), or a
 * common second level under a two-letter country ("co.uk", "com.au",
 * "ne.jp"), is taken as one.
 */
PRIVATE PRBool
net_CookieIsPublicSuffix(const char *domain)
{
	static const char *second[] = {
		"ac", "co", "com", "edu", "go", "gob", "gov", "ltd", "mil", "ne",
		"net", "nhs", "or", "org", "plc", "sch", NULL
	};
	const char *dot = PL_strchr(domain, '.');
	int i;

	if(!dot)
		return PR_TRUE;
	if(PL_strchr(dot + 1, '.') || PL_strlen(dot + 1) != 2)
		return PR_FALSE;
	for(i = 0; second[i]; i++)
		if((size_t)(dot - domain) == PL_strlen(second[i])
			&& !PL_strncasecmp(domain, second[i], dot - domain))
			return PR_TRUE;
	return PR_FALSE;
}

/* Whether a cookie from an http page would shadow a secure one: the same
 * name, either's domain within the other's, and its path within the
 * secure one's (RFC 6265bis 5.7, "Leave Secure Cookies Alone").
** This routine should only be called while holding the cookie lock
*/
PRIVATE PRBool
net_ShadowsSecureCookie(const char *path, const char *host, const char *name)
{
    XP_List * list_ptr = net_cookie_list;
    net_CookieStruct * cookie_s;
	size_t n;

    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0)
      {
		if(!cookie_s->secure || !cookie_s->path || !cookie_s->host
			|| !cookie_s->name || PL_strcmp(name, cookie_s->name))
			continue;
		if(!net_CookieDomainWithin(host, cookie_s->host)
			&& !net_CookieDomainWithin(cookie_s->host, host))
			continue;
		n = PL_strlen(cookie_s->path);
		if(!PL_strncmp(path, cookie_s->path, n)
			&& (path[n] == '\0' || path[n] == '/'
				|| (n && cookie_s->path[n - 1] == '/')))
			return PR_TRUE;
      }
	return PR_FALSE;
}

/* cookie utility functions */
PRIVATE void
NET_SetCookieBehaviorPref(NET_CookieBehaviorEnum x)
{
	net_CookieBehavior = x;

	if(net_CookieBehavior == NET_DontUse)
		XP_FileRemove("", xpHTTPCookie);
#if defined(CookieManagement)
            XP_FileRemove("", xpHTTPCookiePermission);
#endif
}

PRIVATE void
NET_SetCookieWarningPref(Bool x)
{
/* morse start -- temporary until preference bug is fixed */
    /*	x = TRUE;  */
/* morse end */
	net_WarnAboutCookies = x;
}

PRIVATE void
NET_SetCookieScriptPref(const char *name)
{
    PR_FREEIF(net_scriptName);
	if( name && *name )
		net_scriptName=PL_strdup(name);
	else
		net_scriptName=NULL;
}

PRIVATE NET_CookieBehaviorEnum
NET_GetCookieBehaviorPref(void)
{
	return net_CookieBehavior;
}

PRIVATE Bool
NET_GetCookieWarningPref(void)
{
	return net_WarnAboutCookies;
}

PRIVATE const char *
NET_GetCookieScriptPref(void)
{
    return (const char *)net_scriptName;
}

MODULE_PRIVATE int PR_CALLBACK
NET_CookieBehaviorPrefChanged(const char * newpref, void * data)
{
	int32	n;
	(void)newpref; (void)data;
	PREF_GetIntPref(pref_cookieBehavior, &n);
	NET_SetCookieBehaviorPref((NET_CookieBehaviorEnum)n);
	return PREF_NOERROR;
}

MODULE_PRIVATE int PR_CALLBACK
NET_CookieWarningPrefChanged(const char * newpref, void * data)
{
	Bool	x;
	(void)newpref; (void)data;
	PREF_GetBoolPref(pref_warnAboutCookies, &x);
	NET_SetCookieWarningPref(x);
	return PREF_NOERROR;
}

MODULE_PRIVATE int PR_CALLBACK
NET_CookieScriptPrefChanged(const char * newpref, void * data)
{
    char    s[64];
    int len = sizeof(s);
    (void)newpref; (void)data;
	*s='\0';
    PREF_GetCharPref(pref_scriptName, s, &len);
    NET_SetCookieScriptPref(s);
    return PREF_NOERROR;
}
 
#if defined(CookieManagement)
/*
 * search if permission already exists
 */
PRIVATE net_CookiePermissionStruct *
net_CheckForCookiePermission(char * hostname) {
    XP_List * list_ptr;
    net_CookiePermissionStruct * cookie_s;

    net_lock_cookie_permission_list();
    list_ptr = net_cookie_permission_list;
    while((cookie_s = (net_CookiePermissionStruct *) XP_ListNextObject(list_ptr))!=0) {
	if(hostname && cookie_s->host
		&& !PL_strcmp(hostname, cookie_s->host)) {
	    net_unlock_cookie_permission_list();
	    return(cookie_s);
	}
    }
    return(NULL);
}
#endif

/* called from mkgeturl.c, NET_InitNetLib(). This sets the module local cookie pref variables
   and registers the callbacks */
PUBLIC void
NET_RegisterCookiePrefCallbacks(void)
{
	int32	n;
	Bool	x;
    char    s[64];
    int len = sizeof(s);

	PREF_GetIntPref(pref_cookieBehavior, &n);
	NET_SetCookieBehaviorPref((NET_CookieBehaviorEnum)n);
	PREF_RegisterCallback(pref_cookieBehavior, NET_CookieBehaviorPrefChanged, NULL);

	PREF_GetBoolPref(pref_warnAboutCookies, &x);
	NET_SetCookieWarningPref(x);
	PREF_RegisterCallback(pref_warnAboutCookies, NET_CookieWarningPrefChanged, NULL);

	*s='\0';
	PREF_GetCharPref(pref_scriptName, s, &len);
	NET_SetCookieScriptPref(s);
	PREF_RegisterCallback(pref_scriptName, NET_CookieScriptPrefChanged, NULL);
}

/* returns TRUE if authorization is required
** 
**
** IMPORTANT:  Now that this routine is mutli-threaded it is up
**             to the caller to free any returned string
*/
PUBLIC char *
NET_GetCookie(MWContext * context, char * address)
{
	char *name=0;
	char *host = NET_ParseURL(address, GET_HOST_PART);
	char *path = NET_ParseURL(address, GET_PATH_PART);
    XP_List * list_ptr;
    net_CookieStruct * cookie_s;
	Bool first=TRUE;
	Bool secure_path=FALSE;
	time_t cur_time = time(NULL);

	/* return string to build */
	char * rv=0;
	(void)context;

	net_StripCookiePort(host);

	/* disable cookie's if the user's prefs say so
	 */
	if(NET_GetCookieBehaviorPref() == NET_DontUse)
		return NULL;

	if(!PL_strncasecmp(address, "https", 5))
		secure_path = TRUE;

	/* search for all cookies
	 */
	net_lock_cookie_list();
	list_ptr = net_cookie_list;
    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0)
      {
		if(!cookie_s->host)
			continue;

		/* check the host or domain first
		 */
		if(cookie_s->is_domain)
		  {
			if(!net_CookieDomainWithin(host, cookie_s->host))
				continue;
		  }
		else if(PL_strcasecmp(host, cookie_s->host))
		  {
			/* hostname matchup failed. FAIL
			 */
			continue;
		  }

        /* shorter strings always come last so there can be no
         * ambiquity
         */
        if(cookie_s->path && !PL_strncmp(path,
                                         cookie_s->path,
                                         PL_strlen(cookie_s->path)))
          {

			/* if the cookie is secure and the path isn't
			 * dont send it
			 */
			if(cookie_s->secure && !secure_path)
				continue;  /* back to top of while */
			
			/* check for expired cookies
			 */
			if( cookie_s->expires && (cookie_s->expires < cur_time) )
			  {
				/* expire and remove the cookie 
				 */
		   		net_FreeCookie(cookie_s);

				/* start the list parsing over :(
				 * we must also start the string over
				 */
				PR_FREEIF(rv);
				rv = NULL;
				list_ptr = net_cookie_list;
				first = TRUE; /* reset first */
				continue;
			  }

			if(first)
				first = FALSE;
			else
				StrAllocCat(rv, "; ");
			
			if(cookie_s->name && *cookie_s->name != '\0')
			  {
				cookie_s->last_accessed = cur_time;
            	StrAllocCopy(name, cookie_s->name);
            	StrAllocCat(name, "=");

#ifdef PREVENT_DUPLICATE_NAMES
				/* make sure we don't have a previous
				 * name mapping already in the string
				 */
				if(!rv || !PL_strstr(rv, name))
			      {	
            	    StrAllocCat(rv, name);
            	    StrAllocCat(rv, cookie_s->cookie);
				  }
#else
            	StrAllocCat(rv, name);
                StrAllocCat(rv, cookie_s->cookie);
#endif /* PREVENT_DUPLICATE_NAMES */
			  }
			else
			  {
            	StrAllocCat(rv, cookie_s->cookie);
			  }
          }
	  }

	  net_unlock_cookie_list();
	PR_FREEIF(name);
	PR_Free(path);
	PR_Free(host);

	/* may be NULL */
	return(rv);
}

#if defined(CookieManagement)
void
net_AddCookiePermission
	(char *host_from_header, Bool userHasAccepted, Bool save) {
    net_CookiePermissionStruct * cookie_permission;
    char * host_from_header2=NULL;

    /*
     * This routine should only be called while holding the
     * cookie permission list lock
     */

    cookie_permission = PR_NEW(net_CookiePermissionStruct);
    if (cookie_permission) {
	XP_List * list_ptr = net_cookie_permission_list;

	StrAllocCopy(host_from_header2, host_from_header);
	cookie_permission->host = host_from_header2;
	cookie_permission->permission = userHasAccepted;

	if(!net_cookie_permission_list) {
	    net_cookie_permission_list = XP_ListNew();
	    if(!net_cookie_permission_list) {
		PR_Free(cookie_permission->host);
		return;
	    }
	}

#ifdef alphabetize
	/* add it to the list in alphabetical order */
	{
	    net_CookiePermissionStruct * tmp_cookie_permission;
	    Bool permissionAdded = FALSE;
	    while((tmp_cookie_permission = (net_CookiePermissionStruct *)
					   XP_ListNextObject(list_ptr))!=0) {
		if (PL_strcmp
			(cookie_permission->host,tmp_cookie_permission->host)<0) {
		    XP_ListInsertObject
			(net_cookie_permission_list,
			tmp_cookie_permission,
			cookie_permission);
		    permissionAdded = TRUE;
		    break;
		}
	    }
	    if (!permissionAdded) {
		XP_ListAddObjectToEnd
		    (net_cookie_permission_list, cookie_permission);
	    }
	}
#else
	/* add it to the list in alphabetical order */
	XP_ListAddObjectToEnd (net_cookie_permission_list, cookie_permission);
#endif

	if (save) {
	    cookie_permissions_changed = TRUE;
	    net_SaveCookiePermissions(NULL);
	}

    //	RDF_AddCookiePermissionResource (
    //	    cookie_permission->host, cookie_permission->permission);
    }
}
#endif


/* Java script is calling NET_SetCookieString, netlib is calling 
** this via NET_SetCookieStringFromHttp.
*/
PR_PUBLIC_API(void) RDF_AddCookieResource(char* name, char* path, char* host, char* expires) ;

PRIVATE void
net_IntSetCookieString(MWContext * context, 
					char * cur_url,
					char * set_cookie_header,
					time_t timeToExpire)
{
	net_CookieStruct * prev_cookie;
	char *path_from_header=NULL, *host_from_header=NULL;
	char *name_from_header=NULL, *cookie_from_header=NULL;
	time_t expires=0, max_age=0;
	char *cur_path = NET_ParseURL(cur_url, GET_PATH_PART);
	char *cur_host = NET_ParseURL(cur_url, GET_HOST_PART);
	char *semi_colon, *ptr, *equal;
	const char *script_name;
	PRBool set_secure=FALSE, is_domain=FALSE, ask=FALSE, accept=FALSE;
	MWContextType type;

	net_StripCookiePort(cur_host);

	if(!context) {
		PR_Free(cur_path);
		PR_Free(cur_host);
		return;
	}

	/* Only allow cookies to be set in the listed contexts. We
	 * don't want cookies being set in html mail. 
	 */
	type = context->type;
	if(!( (type == MWContextBrowser)
		|| (type == MWContextHTMLHelp)
		|| (type == MWContextPane) )) {
		PR_Free(cur_path);
		PR_Free(cur_host);
		return;
	}
	
	if(NET_GetCookieBehaviorPref() == NET_DontUse) {
		PR_Free(cur_path);
		PR_Free(cur_host);
		return;
	}

	/* terminate at any carriage return or linefeed */
	for(ptr=set_cookie_header; *ptr; ptr++)
		if(*ptr == LF || *ptr == CR) {
			*ptr = '\0';
			break;
		}

	/* The attributes, after the first semicolon: each "name" or
	 * "name=value", the name in any case, and the last of a name wins
	 * (RFC 6265 5.2). Unknown ones are skipped.
	 */
	semi_colon = PL_strchr(set_cookie_header, ';');

	if(semi_colon)
	  {
		char *attr, *next, *value, *domain_from_header=NULL;

		/* truncate at semi-colon and advance 
		 */
		*semi_colon++ = '\0';

		for(attr = semi_colon; attr; attr = next) {
			next = PL_strchr(attr, ';');
			if(next)
				*next++ = '\0';
			value = PL_strchr(attr, '=');
			if(value) {
				*value++ = '\0';
				value = XP_StripLine(value);
			  }
			attr = XP_StripLine(attr);

			if(value && PL_strlen(value) > MAX_COOKIE_ATTR_BYTES)
				continue;
			if(!PL_strcasecmp(attr, "secure")) {
				set_secure = TRUE;
			  } else if(!value) {
				continue;
			  } else if(!PL_strcasecmp(attr, "path")) {
				/* one not starting with a slash means the default */
				PR_FREEIF(path_from_header);
				if(*value == '/')
					StrAllocCopy(path_from_header, value);
			  } else if(!PL_strcasecmp(attr, "domain")) {
				/* a leading dot is ignored; an empty one is skipped */
				while(*value == '.')
					value++;
				PR_FREEIF(domain_from_header);
				if(*value)
					StrAllocCopy(domain_from_header, value);
			  } else if(!PL_strcasecmp(attr, "max-age")) {
				/* seconds, wins over expires; 0 or less deletes */
				char *p = value + (*value == '-');
				long age;

				if(*p < '0' || *p > '9')
					continue;
				while(*p >= '0' && *p <= '9')
					p++;
				if(*p)
					continue;
				if(*value == '-')
					age = 0;
				else if(PL_strlen(value) > 9)
					age = MAX_COOKIE_AGE;
				else
					age = atol(value);
				if(age > MAX_COOKIE_AGE)
					age = MAX_COOKIE_AGE;
				max_age = age <= 0 ? 1 : time(NULL) + age;
			  } else if(!PL_strcasecmp(attr, "expires")) {
				if(timeToExpire)
					expires = timeToExpire;
				else
					expires = NET_ParseDate(value);
				TRACEMSG(("Have expires date: %ld", expires));
			  }
		  }

        if(domain_from_header) {
			/* RFC 6265 5.3: the page's host must be the domain or within
			 * it, and not an IP address; and a public suffix ("com",
			 * "co.uk") is refused, unless it is the host itself, when the
			 * cookie is for that host alone.
			 */
			PRBool same = !PL_strcasecmp(domain_from_header, cur_host);

			if(!same && (net_CookieHostIsIP(cur_host)
					|| net_CookieIsPublicSuffix(domain_from_header)
					|| !net_CookieDomainWithin(cur_host, domain_from_header)))
			  {
				TRACEMSG(("DOMAIN refused. Domain: %s, Host: %s",
						  domain_from_header, cur_host));
				PR_Free(domain_from_header);
				PR_FREEIF(path_from_header);
				PR_Free(cur_path);
				PR_Free(cur_host);
				return;
              }

			if(same && (net_CookieHostIsIP(cur_host)
					|| net_CookieIsPublicSuffix(domain_from_header))) {
				PR_Free(domain_from_header);
			} else {
				/* stored with the leading dot, as in the cookie file */
				host_from_header = PR_smprintf(".%s", domain_from_header);
				PR_Free(domain_from_header);
				if(!host_from_header) {
					PR_FREEIF(path_from_header);
					PR_Free(cur_path);
					PR_Free(cur_host);
					return;
				}
				is_domain = TRUE;
				TRACEMSG(("Accepted domain: %s", host_from_header));
			}
          }
	  }

	if(!path_from_header) {
        /* strip down everything after the last slash
         * to get the path.
         */
        char * slash = PL_strrchr(cur_path, '/');
        if(slash)
            *slash = '\0';

		path_from_header = cur_path;
	  } else {
		PR_Free(cur_path);
	  }

	if(!host_from_header)
		host_from_header = cur_host;
	else
		PR_Free(cur_host);

	if(max_age)
		expires = max_age;

	/* separate the name from the cookie */
	equal = PL_strchr(set_cookie_header, '=');

	if(equal) {
		*equal = '\0';
		StrAllocCopy(name_from_header, XP_StripLine(set_cookie_header));
		StrAllocCopy(cookie_from_header, XP_StripLine(equal+1));
	  } else {
		TRACEMSG(("Warning: no name found for cookie"));
		StrAllocCopy(cookie_from_header, XP_StripLine(set_cookie_header));
		StrAllocCopy(name_from_header, "");
	  }

	/* a cookie too big to keep whole is refused, not cut short */
	if(name_from_header && cookie_from_header
		&& PL_strlen(name_from_header) + PL_strlen(cookie_from_header)
			> MAX_BYTES_PER_COOKIE) {
		TRACEMSG(("Cookie %s too big", name_from_header));
		PR_FREEIF(path_from_header);
		PR_FREEIF(host_from_header);
		PR_FREEIF(name_from_header);
		PR_FREEIF(cookie_from_header);
		return;
	}

	/* Secure cookies (RFC 6265bis 4.1.3 and 5.7): only an https page may
	 * set one, or overwrite one; a name starting "__Secure-" must be
	 * secure, and one starting "__Host-" also for this host alone (no
	 * domain) and the path "/".
	 */
	if(name_from_header && cookie_from_header
		&& path_from_header && host_from_header) {
		PRBool from_https = !PL_strncasecmp(cur_url, "https:", 6);
		PRBool bad = (PRBool)(set_secure && !from_https);

		if(!PL_strncasecmp(name_from_header, "__Secure-", 9) && !set_secure)
			bad = PR_TRUE;
		if(!PL_strncasecmp(name_from_header, "__Host-", 7)
			&& (!set_secure || is_domain || PL_strcmp(path_from_header, "/")))
			bad = PR_TRUE;
		if(!bad && !from_https) {
			net_lock_cookie_list();
			bad = net_ShadowsSecureCookie(path_from_header, host_from_header,
										  name_from_header);
			net_unlock_cookie_list();
		}
		if(bad) {
			TRACEMSG(("Secure cookie rules refused %s", name_from_header));
			PR_FREEIF(path_from_header);
			PR_FREEIF(host_from_header);
			PR_FREEIF(name_from_header);
			PR_FREEIF(cookie_from_header);
			return;
		}
	}

    /* If there's a script, call it now */
    script_name = NET_GetCookieScriptPref();
    if( (const char *)0 != script_name ) {
        JSCFCookieData *cd;
        Bool changed = FALSE;
        JSCFResult result;

        cd = PR_NEWZAP(JSCFCookieData);
        if( (JSCFCookieData *)0 == cd ) {
            PR_FREEIF(path_from_header);
            PR_FREEIF(host_from_header);
            PR_FREEIF(name_from_header);
            PR_FREEIF(cookie_from_header);
            /* FREEIF(cur_path); */
            /* FREEIF(cur_host); */
            return;
        }

        cd->path_from_header = path_from_header;
        cd->host_from_header = host_from_header;
        cd->name_from_header = name_from_header;
        cd->cookie_from_header = cookie_from_header;
        cd->expires = expires;
        cd->url = cur_url;
        cd->secure = set_secure;
        cd->domain = is_domain;
        cd->prompt = NET_GetCookieWarningPref();
        cd->preference = NET_GetCookieBehaviorPref();

	/*
	 * This probably is only safe to do from the mozilla thread
	 *   since it might do file I/O and uses the preferences
	 *   global context + objects
	 * XXX chouck
	 */
        result = JSCF_Execute(context, script_name, cd, &changed);
		if( result != JSCF_error) {
			if( changed ) {
				if( cd->path_from_header != path_from_header ) {
					PR_FREEIF(path_from_header);
					path_from_header = PL_strdup(cd->path_from_header);
				}
				if( cd->host_from_header != host_from_header ) {
					PR_FREEIF(host_from_header);
					host_from_header = PL_strdup(cd->host_from_header);
				}
				if( cd->name_from_header != name_from_header ) {
					PR_FREEIF(name_from_header);
					name_from_header = PL_strdup(cd->name_from_header);
				}
				if( cd->cookie_from_header != cookie_from_header ) {
					PR_FREEIF(cookie_from_header);
				  cookie_from_header = PL_strdup(cd->cookie_from_header);
			  }
			  if( cd->expires != expires )
				  expires = cd->expires;
			  if( cd->domain != is_domain )
				  /* lets hope the luser remembered to change the domain field */
				  is_domain = cd->domain;
			  if( cd->secure != set_secure )
				  set_secure = cd->secure;
			}
			switch( result ) {
				case JSCF_reject:
					PR_FREEIF(path_from_header);
					PR_FREEIF(host_from_header);
					PR_FREEIF(name_from_header);
					PR_FREEIF(cookie_from_header);
					PR_Free(cd);
					/* FREEIF(cur_path); */
					/* FREEIF(cur_host); */
				return;
				case JSCF_accept:
					accept=TRUE;
					break;
				case JSCF_error:
				case JSCF_ask:
					ask=TRUE;
				case JSCF_whatever:
				break;
			}
		}
		PR_Free(cd);
#if defined(CookieManagement)
    } else {
	net_CookiePermissionStruct * cookie_permission;
	cookie_permission = net_CheckForCookiePermission(host_from_header);
	if (cookie_permission != NULL) {
	    if (cookie_permission->permission == FALSE) {
		PR_FREEIF(path_from_header);
		PR_FREEIF(host_from_header);
		PR_FREEIF(name_from_header);
		PR_FREEIF(cookie_from_header);
		return;
	    } else {
		accept = TRUE;
            }
	}
#endif
    }
 

	/* An expiry already past (Max-Age=0, or an Expires date gone by)
	 * deletes the cookie; it's how sites log out (RFC 6265 5.3).
	 */
	if(expires && expires <= time(NULL)) {
		net_CookieStruct *old;

		net_lock_cookie_list();
		old = net_CheckForPrevCookie(path_from_header, host_from_header,
									 name_from_header);
		if(old) {
			net_FreeCookie(old);
			NET_SaveCookies(NULL);
		}
		net_unlock_cookie_list();
		PR_FREEIF(path_from_header);
		PR_FREEIF(host_from_header);
		PR_FREEIF(name_from_header);
		PR_FREEIF(cookie_from_header);
		return;
	}

	if( (NET_GetCookieWarningPref() || ask) && !accept ) {
		/* the user wants to know about cookies so let them
		 * know about every one that is set and give them
		 * the choice to accept it or not
		 */
		char * new_string=0;
		char * tmp_host = NET_ParseURL(cur_url, GET_HOST_PART);
#if defined(CookieManagement)
		XP_List * list_ptr;
		net_CookieStruct * cookie;
		int count = 0;

		/* find out how many cookies this host has already set */
		net_lock_cookie_list();
		list_ptr = net_cookie_list;
		while((cookie = (net_CookieStruct *)
				XP_ListNextObject(list_ptr))!=0) {
		    if (host_from_header && cookie->host &&
			    PL_strcmp(host_from_header, cookie->host) == 0) {
			count++;
		    }
		}
		net_unlock_cookie_list();

		if (count>1) {
		    new_string = PR_smprintf(
			XP_GetString(MK_ACCESS_COOKIES_WISHESN),
                        tmp_host ? tmp_host : "",
			count);
		} else if (count==1){
		    new_string = PR_smprintf(
			XP_GetString(MK_ACCESS_COOKIES_WISHES1),
                        tmp_host ? tmp_host : "");
		} else {
		    new_string = PR_smprintf(
			XP_GetString(MK_ACCESS_COOKIES_WISHES0),
                        tmp_host ? tmp_host : "");
		}
		PR_Free(tmp_host);
#else
        StrAllocCopy(new_string, XP_GetString(MK_ACCESS_COOKIES_THE_SERVER));
        StrAllocCat(new_string, tmp_host ? tmp_host : "");
        StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_WISHES));

		StrAllocCopy(new_string, XP_GetString(MK_ACCESS_COOKIES_THE_SERVER));
		StrAllocCat(new_string, tmp_host ? tmp_host : "");
		StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_WISHES));

		PR_Free(tmp_host);

		if(is_domain) {
			StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_TOANYSERV));
			StrAllocCat(new_string, host_from_header);
		  } else {
			StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_TOSELF));
		  }

		StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_NAME_AND_VAL));

		StrAllocCat(new_string, name_from_header);
		StrAllocCat(new_string, "=");
		StrAllocCat(new_string, cookie_from_header);
		StrAllocCat(new_string, "\n");

		if(expires) {
			StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_COOKIE_WILL_PERSIST));
			StrAllocCat(new_string, ctime(&expires));
		  }

		StrAllocCat(new_string, XP_GetString(MK_ACCESS_COOKIES_SET_IT));
#endif

		/* 
		 * Who knows what thread we are on.  Only the mozilla thread
		 *   is allowed to post dialogs so, if need be, go over there
		 */
#if defined(CookieManagement)

	    {
		Bool userHasAccepted =
			ET_PostMessageBox(context, new_string, TRUE);
		Bool userWantsRemembered =
			ET_PostMessageBox
			    (context,
			     XP_GetString(MK_ACCESS_COOKIES_REMEMBER),
			     TRUE);

		net_lock_cookie_permission_list();
		if (userWantsRemembered) {
			net_AddCookiePermission
			    (host_from_header, userHasAccepted, TRUE);
		}
		net_unlock_cookie_permission_list();
		if (!userHasAccepted) {
			PR_FREEIF(new_string);
			return;
		}
	    }
#else
		if(!ET_PostMessageBox(context, new_string, TRUE)) {
			PR_FREEIF(new_string);
			return;
		}
#endif
		PR_FREEIF(new_string);
	  }

	TRACEMSG(("mkaccess.c: Setting cookie: %s for host: %s for path: %s",
					cookie_from_header, host_from_header, path_from_header));

	/* 
	 * We have decided we are going to insert a cookie into the list
	 *   Get the cookie lock so that we can munge on the list
	 */
	net_lock_cookie_list();

    prev_cookie = net_CheckForPrevCookie(path_from_header, 
								   		 host_from_header, 
								   		 name_from_header);

	/* a new cookie may push out the oldest, from this host or any */
	if(!prev_cookie) {
		net_CheckForMaxCookiesFromHost(host_from_header);
		if(XP_ListCount(net_cookie_list) > MAX_NUMBER_OF_COOKIES-1)
			net_remove_oldest_cookie();
	}

    if(prev_cookie) {
        prev_cookie->expires = expires;
        PR_FREEIF(prev_cookie->cookie);
        PR_FREEIF(prev_cookie->path);
        PR_FREEIF(prev_cookie->host);
        PR_FREEIF(prev_cookie->name);
        prev_cookie->cookie = cookie_from_header;
        prev_cookie->path = path_from_header;
        prev_cookie->host = host_from_header;
        prev_cookie->name = name_from_header;
        prev_cookie->secure = set_secure;
        prev_cookie->is_domain = is_domain;
		prev_cookie->last_accessed = time(NULL);
      }	else {
		XP_List * list_ptr = net_cookie_list;
		net_CookieStruct * tmp_cookie_ptr;
		size_t new_len;

        /* construct a new cookie_struct
         */
        prev_cookie = PR_NEW(net_CookieStruct);
        if(!prev_cookie) {
			PR_FREEIF(path_from_header);
			PR_FREEIF(host_from_header);
			PR_FREEIF(name_from_header);
			PR_FREEIF(cookie_from_header);
			net_unlock_cookie_list();
            return;
          }
    
        /* copy
         */
        prev_cookie->cookie  = cookie_from_header;
        prev_cookie->name    = name_from_header;
        prev_cookie->path    = path_from_header;
        prev_cookie->host    = host_from_header;
        prev_cookie->expires = expires;
        prev_cookie->secure  = set_secure;
        prev_cookie->is_domain = is_domain;
		prev_cookie->last_accessed = time(NULL);

		if(!net_cookie_list) {
			net_cookie_list = XP_ListNew();
		    if(!net_cookie_list) {
				PR_FREEIF(path_from_header);
				PR_FREEIF(name_from_header);
				PR_FREEIF(host_from_header);
				PR_FREEIF(cookie_from_header);
				PR_Free(prev_cookie);
				net_unlock_cookie_list();
				return;
			  }
		  }		

		/* add it to the list so that it is before any strings of
		 * smaller length
		 */
		new_len = PL_strlen(prev_cookie->path);
		while((tmp_cookie_ptr = (net_CookieStruct *) XP_ListNextObject(list_ptr))!=0) { 
			if(new_len > PL_strlen(tmp_cookie_ptr->path)) {
				RDF_AddCookieResource
				    (prev_cookie->name,
				    prev_cookie->path,
				    prev_cookie->host,
				    ctime(&(prev_cookie->expires)));
				XP_ListInsertObject(net_cookie_list, tmp_cookie_ptr, prev_cookie);
				cookies_changed = TRUE;
				NET_SaveCookies(NULL);
				net_unlock_cookie_list();
				return;
			  }
		  }
		/* no shorter strings found in list */
		RDF_AddCookieResource
		    (prev_cookie->name,
		     prev_cookie->path,
		     prev_cookie->host,
		     ctime(&(prev_cookie->expires)));
		XP_ListAddObjectToEnd(net_cookie_list, prev_cookie);
	  }

	/* At this point we know a cookie has changed. Write the cookies to file. */
	cookies_changed = TRUE;
	NET_SaveCookies(NULL);
	net_unlock_cookie_list();
	return;
}

PUBLIC void
NET_SetCookieString(MWContext * context, 
					char * cur_url,
					char * set_cookie_header) {
	net_IntSetCookieString(context, cur_url, set_cookie_header, 0);
}

/* Determines whether the inlineHost is in the same domain as the currentHost. For use with rfc 2109
 * compliance/non-compliance. */
PRIVATE int
NET_SameDomain(char * currentHost, char * inlineHost)
{
	char * dot = 0;
	char * currentDomain = 0;
	char * inlineDomain = 0;

	if(!currentHost || !inlineHost)
		return 0;

	/* case insensitive compare */
	if(PL_strcasecmp(currentHost, inlineHost) == 0)
		return 1;

	currentDomain = PL_strchr(currentHost, '.');
	inlineDomain = PL_strchr(inlineHost, '.');

	if(!currentDomain || !inlineDomain)
		return 0;
	
	/* check for at least two dots before continuing, if there are
	   not two dots we don't have enough information to determine
	   whether or not the inlineDomain is within the currentDomain */
	dot = PL_strchr(inlineDomain, '.');
	if(dot)
		dot = PL_strchr(dot+1, '.');
	else
		return 0;

	/* handle .com. case */
	if(!dot || (*(dot+1) == '\0') )
		return 0;

	if(!PL_strcasecmp(inlineDomain, currentDomain))
		return 1;
	return 0;
}

/* This function wrapper wraps NET_SetCookieString for the purposes of 
** determining whether or not a cookie is inline (we need the URL struct, 
** and outputFormat to do so).  this is called from NET_ParseMimeHeaders 
** in mkhttp.c
** This routine does not need to worry about the cookie lock since all of
**   the work is handled by sub-routines
*/
PUBLIC void
NET_SetCookieStringFromHttp(FO_Present_Types outputFormat,
							URL_Struct * URL_s,
							MWContext * context, 
							char * cur_url,
							char * set_cookie_header)
{
	/* If the outputFormat is not PRESENT (the url is not going to the screen), and not
	*  SAVE AS (shift-click) then 
	*  the cookie being set is defined as inline so we need to do what the user wants us
	*  to based on his preference to deal with foreign cookies. If it's not inline, just set
	*  the cookie. */
	char *ptr=NULL;
	time_t gmtCookieExpires=0, expires=0;

	if(CLEAR_CACHE_BIT(outputFormat) != FO_PRESENT && CLEAR_CACHE_BIT(outputFormat) != FO_SAVE_AS)
	{
		if (NET_GetCookieBehaviorPref() == NET_DontAcceptForeign)
		{
			/* the user doesn't want foreign cookies, check to see if its foreign */
			char * curSessionHistHost = 0;
			char * theColon = 0;
			char * curHost = NET_ParseURL(cur_url, GET_HOST_PART);
			History_entry * shistEntry = SHIST_GetCurrent(&context->hist);
			if (shistEntry) {
			curSessionHistHost = NET_ParseURL(shistEntry->address, GET_HOST_PART);
			}
			if(!curHost || !curSessionHistHost)
			{
				PR_FREEIF(curHost);
				PR_FREEIF(curSessionHistHost);
				return;
			}

			/* strip ports */
			theColon = PL_strchr(curHost, ':');
			if(theColon)
			   *theColon = '\0';
			theColon = PL_strchr(curSessionHistHost, ':');
			if(theColon)
				*theColon = '\0';

			/* if it's foreign, get out of here after a little clean up */
			if(!NET_SameDomain(curHost, curSessionHistHost))
			{
				PR_FREEIF(curHost);	
				PR_FREEIF(curSessionHistHost);
				return;
			}
			PR_FREEIF(curHost);	
			PR_FREEIF(curSessionHistHost);
		}
	}

	/* Determine when the cookie should expire. This is done by taking the difference between 
	   the server time and the time the server wants the cookie to expire, and adding that 
	   difference to the client time. This localizes the client time regardless of whether or
	   not the TZ environment variable was set on the client. */

	/* Get the time the cookie is supposed to expire according to the attribute*/
	ptr = PL_strcasestr(set_cookie_header, "expires=");
	if(ptr)
	{
		char *date =  ptr+8;
		char origLast = '\0';
		for(ptr=date; *ptr != '\0'; ptr++)
			if(*ptr == ';')
			  {
				origLast = ';';
				*ptr = '\0';
				break;
			  }
		expires = NET_ParseDate(date);
		*ptr=origLast;
	}
	if( URL_s->server_date && expires )
	{
		/* An expiry already past deletes the cookie. */
		if( expires < URL_s->server_date )
		{
			gmtCookieExpires = 1;
		}
		else
		{
			gmtCookieExpires = expires - URL_s->server_date + time(NULL);
			/* if overflow */
			if( gmtCookieExpires < time(NULL) )
				gmtCookieExpires = (((unsigned) (~0) << 1) >> 1); /* max int */
		}
	}

	net_IntSetCookieString(context, cur_url, set_cookie_header, gmtCookieExpires);
}

#if defined(CookieManagement)
/* saves the HTTP cookies permissions to disk
 * the parameter passed in on entry is ignored
 * returns 0 on success -1 on failure.
 */
PRIVATE int
net_SaveCookiePermissions(char * filename)
{
    XP_List * list_ptr;
    net_CookiePermissionStruct * cookie_permission_s;
    XP_File fp;
    int32 len = 0;

    if(NET_GetCookieBehaviorPref() == NET_DontUse) {
	return(-1);
    }

    if(!cookie_permissions_changed) {
	return(-1);
    }

    net_lock_cookie_permission_list();
    list_ptr = net_cookie_permission_list;

    if(XP_ListIsEmpty(net_cookie_permission_list)) {
	net_unlock_cookie_permission_list();
	return(-1);
    }

    if(!(fp = XP_FileOpen(filename, xpHTTPCookiePermission, XP_FILE_WRITE))) {
	net_unlock_cookie_permission_list();
	return(-1);
    }
    len = XP_FileWrite("# Netscape HTTP Cookie Permission File" LINEBREAK
                 "# http://www.netscape.com/newsref/std/cookie_spec.html"
                  LINEBREAK "# This is a generated file!  Do not edit."
		  LINEBREAK LINEBREAK, -1, fp);

    if (len < 0) {
	XP_FileClose(fp);
	net_unlock_cookie_permission_list();
	return -1;
    }

    /* format shall be:
     * host \t permission
     */
    while((cookie_permission_s = (net_CookiePermissionStruct *)
	    XP_ListNextObject(list_ptr)) != NULL) {
	len = XP_FileWrite(cookie_permission_s->host, -1, fp);
	if (len < 0) {
	    XP_FileClose(fp);
	    net_unlock_cookie_permission_list();
	    return -1;
	}

        XP_FileWrite("\t", 1, fp);

	if(cookie_permission_s->permission) {
            XP_FileWrite("TRUE", -1, fp);
	} else {
            XP_FileWrite("FALSE", -1, fp);
	}

	len = XP_FileWrite(LINEBREAK, -1, fp);
	if (len < 0) {
	    XP_FileClose(fp);
	    net_unlock_cookie_permission_list();
	    return -1;
	}
    }

    cookie_permissions_changed = FALSE;
    XP_FileClose(fp);
    net_unlock_cookie_permission_list();
    return(0);
}

/* reads the HTTP cookies permission from disk
 * the parameter passed in on entry is ignored
 * returns 0 on success -1 on failure.
 *
 */
#define PERMISSION_LINE_BUFFER_SIZE 4096

PRIVATE int
net_ReadCookiePermissions(char * filename)
{
    XP_File fp;
    char buffer[PERMISSION_LINE_BUFFER_SIZE];
    char *host, *permission;

    if(!(fp = XP_FileOpen(filename, xpHTTPCookiePermission, XP_FILE_READ)))
	return(-1);

    /* format is:
     * host \t permission
     * if this format isn't respected we move onto the next line in the file.
     */

    net_lock_cookie_permission_list();
    while(XP_FileReadLine(buffer, PERMISSION_LINE_BUFFER_SIZE, fp)) {
        if (*buffer == '#' || *buffer == CR || *buffer == LF || *buffer == 0) {
	    continue;
	}
	host = buffer;

        if( !(permission = PL_strchr(host, '\t')) ) {
	    continue;
	}
        *permission++ = '\0';
	if(*permission == CR || *permission == LF || *permission == 0) {
	    continue;
	}
        XP_StripLine(permission); /* remove '\n' from end of permission */

        if(!PL_strcmp(permission, "TRUE")) {
	    net_AddCookiePermission(host, TRUE, FALSE);
	} else {
	    net_AddCookiePermission(host, FALSE, FALSE);
	}
    }

    net_unlock_cookie_permission_list();
    XP_FileClose(fp);
    cookie_permissions_changed = FALSE;
    return(0);
}
#endif

/* saves out the HTTP cookies to disk
 *
 * on entry pass in the name of the file to save
 *
 * returns 0 on success -1 on failure.
 *
 */
PUBLIC int
NET_SaveCookies(char * filename)
{
    XP_List * list_ptr;
    net_CookieStruct * cookie_s;
	time_t cur_date = time(NULL);
	XP_File fp;
	int32 len = 0;
	char date_string[36];

	if(NET_GetCookieBehaviorPref() == NET_DontUse)
	  return(-1);

	if(!cookies_changed)
	  return(-1);

	net_lock_cookie_list();
	list_ptr = net_cookie_list;
	if(XP_ListIsEmpty(list_ptr)) {
		net_unlock_cookie_list();
		return(-1);
	}

	if(!(fp = XP_FileOpen(filename, xpHTTPCookie, XP_FILE_WRITE))) {
		net_unlock_cookie_list();
		return(-1);
	}

	len = XP_FileWrite("# Netscape HTTP Cookie File" LINEBREAK
				 "# http://www.netscape.com/newsref/std/cookie_spec.html"
				 LINEBREAK "# This is a generated file!  Do not edit."
				 LINEBREAK LINEBREAK,
				 -1, fp);
	if (len < 0)
	{
		XP_FileClose(fp);
		net_unlock_cookie_list();
		return -1;
	}

	/* format shall be:
 	 *
	 * host \t is_domain \t path \t secure \t expires \t name \t cookie
	 *
	 * is_domain is TRUE or FALSE
	 * secure is TRUE or FALSE  
	 * expires is a time_t integer
	 * cookie can have tabs
	 */
    while((cookie_s = (net_CookieStruct *) XP_ListNextObject(list_ptr)) != NULL)
      {
		if(cookie_s->expires < cur_date)
			continue;  /* don't write entry if cookie has expired 
						* or has no expiration date
						*/

		len = XP_FileWrite(cookie_s->host, -1, fp);
		if (len < 0)
		{
			XP_FileClose(fp);
			net_unlock_cookie_list();
			return -1;
		}
		XP_FileWrite("\t", 1, fp);
		
		if(cookie_s->is_domain)
			XP_FileWrite("TRUE", -1, fp);
		else
			XP_FileWrite("FALSE", -1, fp);
		XP_FileWrite("\t", 1, fp);

		XP_FileWrite(cookie_s->path, -1, fp);
		XP_FileWrite("\t", 1, fp);

		if(cookie_s->secure)
		    XP_FileWrite("TRUE", -1, fp);
		else
		    XP_FileWrite("FALSE", -1, fp);
		XP_FileWrite("\t", 1, fp);

		/* time_t is 64 bits in Retro68's newlib. */
		PR_snprintf(date_string, sizeof(date_string), "%lu",
			    (unsigned long)cookie_s->expires);
		XP_FileWrite(date_string, -1, fp);
		XP_FileWrite("\t", 1, fp);

		XP_FileWrite(cookie_s->name, -1, fp);
		XP_FileWrite("\t", 1, fp);

		XP_FileWrite(cookie_s->cookie, -1, fp);
 		len = XP_FileWrite(LINEBREAK, -1, fp);
		if (len < 0)
		{
			XP_FileClose(fp);
			net_unlock_cookie_list();
			return -1;
		}
      }

	cookies_changed = FALSE;

	XP_FileClose(fp);
	net_unlock_cookie_list();
    return(0);
}

PUBLIC void
NET_InitRDFCookieResources (void) {
  XP_List *tmpList = net_cookie_list;
  net_CookieStruct * item=NULL;
  net_lock_cookie_list();
  while ( (item=XP_ListNextObject(tmpList)) ) {
    RDF_AddCookieResource
      (item->name,
      item->path,
      item->host,
      "" /* item->expires */) ;
  }
  net_unlock_cookie_list();
}
    
/* reads HTTP cookies from disk
 *
 * on entry pass in the name of the file to read
 *
 * returns 0 on success -1 on failure.
 *
 *
 */
#define LINE_BUFFER_SIZE 4096

PUBLIC int
NET_ReadCookies(char * filename)
{
    XP_List * list_ptr;
    net_CookieStruct *new_cookie, *tmp_cookie_ptr;
	size_t new_len;
    XP_File fp;
	char buffer[LINE_BUFFER_SIZE];
	char *host, *is_domain, *path, *secure, *expires, *name, *cookie;
	Bool added_to_list;

#if defined(CookieManagement)
    net_ReadCookiePermissions(NULL);
#endif

    if(!(fp = XP_FileOpen(filename, xpHTTPCookie, XP_FILE_READ)))
        return(-1);

    net_lock_cookie_list();
	list_ptr = net_cookie_list;

    /* format is:
     *
     * host \t is_domain \t path \t secure \t expires \t name \t cookie
     *
	 * if this format isn't respected we move onto the next line in the file.
     * is_domain is TRUE or FALSE	-- defaulting to FALSE
     * secure is TRUE or FALSE   -- should default to TRUE
     * expires is a time_t integer
     * cookie can have tabs
     */
    while(XP_FileReadLine(buffer, LINE_BUFFER_SIZE, fp))
      {
		added_to_list = FALSE;

		if (*buffer == '#' || *buffer == CR || *buffer == LF || *buffer == 0)
		  continue;

		host = buffer;
		
		if( !(is_domain = PL_strchr(host, '\t')) )
			continue;
		*is_domain++ = '\0';
		if(*is_domain == CR || *is_domain == LF || *is_domain == 0)
			continue;
		
		/* saved before cookies ignored the port */
		net_StripCookiePort(host);

		if( !(path = PL_strchr(is_domain, '\t')) )
			continue;
		*path++ = '\0';
		if(*path == CR || *path == LF || *path == 0)
			continue;

		if( !(secure = PL_strchr(path, '\t')) )
			continue;
		*secure++ = '\0';
		if(*secure == CR || *secure == LF || *secure == 0)
			continue;

		if( !(expires = PL_strchr(secure, '\t')) )
			continue;
		*expires++ = '\0';
		if(*expires == CR || *expires == LF || *expires == 0)
			continue;

        if( !(name = PL_strchr(expires, '\t')) )
			continue;
		*name++ = '\0';
		if(*name == CR || *name == LF || *name == 0)
			continue;

        if( !(cookie = PL_strchr(name, '\t')) )
			continue;
		*cookie++ = '\0';
		if(*cookie == CR || *cookie == LF || *cookie == 0)
			continue;

		/* remove the '\n' from the end of the cookie */
		XP_StripLine(cookie);

        /* construct a new cookie_struct
         */
        new_cookie = PR_NEW(net_CookieStruct);
        if(!new_cookie)
          {
			net_unlock_cookie_list();
            return(-1);
          }

		memset(new_cookie, 0, sizeof(net_CookieStruct));
    
        /* copy
         */
        StrAllocCopy(new_cookie->cookie, cookie);
        StrAllocCopy(new_cookie->name, name);
        StrAllocCopy(new_cookie->path, path);
        StrAllocCopy(new_cookie->host, host);
        new_cookie->expires = atol(expires);
		if(!PL_strcmp(secure, "FALSE"))
        	new_cookie->secure = FALSE;
		else
        	new_cookie->secure = TRUE;
        if(!PL_strcmp(is_domain, "TRUE"))
        	new_cookie->is_domain = TRUE;
        else
            new_cookie->is_domain = FALSE;

        if(!net_cookie_list)
		  {
			net_cookie_list = XP_ListNew();
		    if(!net_cookie_list)
			  {
				net_unlock_cookie_list();
				return(-1);
			  }
		  }		

		/* add it to the list so that it is before any strings of
		 * smaller length
		 */
		new_len = PL_strlen(new_cookie->path);
		while((tmp_cookie_ptr = (net_CookieStruct *) XP_ListNextObject(list_ptr)) != NULL)
		  { 
			if(new_len > PL_strlen(tmp_cookie_ptr->path))
			  {
				XP_ListInsertObject(net_cookie_list, tmp_cookie_ptr, new_cookie);
				added_to_list = TRUE;
				break;
			  }
		  }

		/* no shorter strings found in list */	
		if(!added_to_list)
		    XP_ListAddObjectToEnd(net_cookie_list, new_cookie);
	  }

    XP_FileClose(fp);
	net_unlock_cookie_list();

	cookies_changed = FALSE;

    return(0);
}


#ifdef SIMPLE_MD5
/*
 * Turns binary data of given lenght into a newly-allocated HEX string.
 *
 *
 */
PRIVATE char *
bin2hex(unsigned char *data, int len)
{
    char *buf = (char *)PR_Malloc(2 * len + 1);
    char *p = buf;

	if(!buf)
		return NULL;

    while (len-- > 0) {
		sprintf(p, "%02x", *data);
		p += 2;
		data++;
    }
    *p = '\0';
    return buf;
}
#endif


#ifdef SIMPLE_MD5
/* ---------- New stuff: SimpleMD5 Authentication for proxies -------------- */

PRIVATE void do_md5(unsigned char *stuff, unsigned char digest[16])
{
	MD5Context *cx = MD5_NewContext();
	unsigned int len;

	if (!cx)
		return;

	MD5_Begin(cx);
	MD5_Update(cx, stuff, strlen((char*)stuff));
	MD5_End(cx, digest, &len, 16);	/* len had better be 16 when returned! */

	MD5_DestroyContext(cx, (DSBool)TRUE);
}


/*
 * Generate a response for a SimpleMD5 challenge.
 *
 *	HEX( MD5("challenge password method url"))
 *
 */
char *net_generate_md5_challenge_response(char *challenge,
										  char *password,
										  int   method,
										  char *url)
{
    unsigned char digest[16];
    unsigned char *cookie =
	  (unsigned char *)PR_Malloc(strlen(challenge) + strlen(password) +
								strlen(url) + 10);

	if(!cookie)
		return NULL;

    sprintf((char *)cookie, "%s %s %s %s", challenge, password,
			(method==URL_POST_METHOD ? "POST" :
			 method==URL_HEAD_METHOD ? "HEAD" : "GET"),
			url);
    do_md5(cookie, digest);
    return bin2hex(digest, 16);
}


#define SIMPLEMD5_AUTHORIZATION_FMT "SimpleMD5\
 username=\"%s\",\
 realm=\"%s\",\
 nonce=\"%s\",\
 response=\"%s\",\
 opaque=\"%s\""

#endif /* SIMPLE_MD5 */

PRIVATE
char *net_generate_auth_string(URL_Struct *url_s,
							   net_AuthStruct *auth_s)
{
	(void)url_s;
	if (!auth_s)
		return NULL;

	switch (auth_s->auth_type) {

	  case AUTH_INVALID:
		break;

	  case AUTH_BASIC:
		if (!auth_s->auth_string) {
			int len;
			char *u_pass_string = NULL;

			StrAllocCopy(u_pass_string, auth_s->username);
			StrAllocCat (u_pass_string, ":");
			StrAllocCat (u_pass_string, auth_s->password);

			len = PL_strlen(u_pass_string);
			if (!(auth_s->auth_string = (char*) PR_Malloc((((len+1)*4)/3)+20)))
			  {
				  return NULL;
			  }

			PL_strcpy(auth_s->auth_string, "Basic ");
			NET_UUEncode((unsigned char *)u_pass_string,
						 (unsigned char *)&auth_s->auth_string[6],
						 len);

			PR_Free(u_pass_string);
		}
		break;

#ifdef SIMPLE_MD5
	  case AUTH_SIMPLEMD5:
	    if (auth_s->username && auth_s->password &&
			auth_s->nonce    && auth_s->opaque   &&
			url_s            && url_s->address)
		  {
			  char *resp;

			  PR_FREEIF(auth_s->auth_string);
			  auth_s->auth_string = NULL;

			  if ((resp = net_generate_md5_challenge_response(auth_s->nonce,
															  auth_s->password,
															  url_s->method,
															  url_s->address)))
				{
					if ((auth_s->auth_string =
						 (char *)PR_Malloc(PL_strlen(auth_s->username) +
										  PL_strlen(auth_s->realm)    +
										  PL_strlen(auth_s->nonce)    +
										  PL_strlen(resp)             +
										  PL_strlen(auth_s->opaque)   +
										  100)))
					  {
						  sprintf(auth_s->auth_string,
								  SIMPLEMD5_AUTHORIZATION_FMT,
								  auth_s->username,
								  auth_s->realm,
								  auth_s->nonce,
								  resp,
								  auth_s->opaque);
					  }
					PR_Free(resp);
				}
		  }
		break;
#endif /* SIMPLE_MD5 */
		/* Handle the FORTEZZA case        */
	        case AUTH_FORTEZZA:
		  if (auth_s->signature && auth_s->challenge && 
		      auth_s->certChain && auth_s->clientRan) {
		          int len;

			  PR_FREEIF(auth_s->auth_string);
			  auth_s->auth_string = NULL;

			  len = PL_strlen(auth_s->signature) + PL_strlen(auth_s->challenge)
			        + PL_strlen(auth_s->certChain) + PL_strlen(auth_s->clientRan) + 100;
			  auth_s->auth_string = (char *)PR_Malloc(len);
			  if (auth_s->auth_string) {
				sprintf(auth_s->auth_string,"signature=\"%s\" challenge=\"%s\" "
					"clientRan=\"%s\" certChain=\"%s\"",auth_s->signature,
					auth_s->challenge, auth_s->clientRan, auth_s->certChain);
			  }
		  }
		  break;
		/* Done Handling the FORTEZZA case */
    }

	return auth_s->auth_string;
}


/* --------------- New stuff: client-proxy authentication --------------- */

PRIVATE net_AuthStruct *
net_CheckForProxyAuth(char * proxy_addr)
{
	XP_List * lp = net_proxy_auth_list;
	net_AuthStruct * s;

	while ((s = (net_AuthStruct *)XP_ListNextObject(lp)) != NULL)
      {
		  if (!PL_strcasecmp(s->proxy_addr, proxy_addr))
			  return s;
	  }

    return NULL;
}


/*
 * returns a proxy authorization string if one is required, otherwise
 * returns NULL
 */
PUBLIC char *
NET_BuildProxyAuthString(MWContext * context,
						 URL_Struct * url_s,
						 char * proxy_addr,
						 const char *request, size_t request_len)
{
	net_AuthStruct * auth_s = net_CheckForProxyAuth(proxy_addr);
	(void)context;

	if (auth_s && auth_s->digest) {
		PR_FREEIF(auth_s->auth_string);
		auth_s->auth_string = net_digest_header(auth_s, request, request_len);
		return auth_s->auth_string;
	}
	return auth_s ? net_generate_auth_string(url_s, auth_s) : NULL;
}


/*
 * Returns FALSE if the user wishes to cancel proxy authorization
 * and TRUE if the user wants to continue with a new authorization
 * string.
 */
#define INVALID_AUTH_HEADER XP_GetString( XP_PROXY_REQUIRES_UNSUPPORTED_AUTH_SCHEME )

#define LOOPING_OLD_NONCES XP_GetString( XP_LOOPING_OLD_NONCES )

PUBLIC PRBool
NET_AskForProxyAuth(MWContext * context,
					URL_Struct * URL_s,
					char *   proxy_addr,
					char *   pauth_params,
					PRBool  already_sent_auth)
{
	net_Challenge chal;
	net_AuthStruct * prev;
	PRBool new_entry, ok = FALSE;
	char * username = NULL;
	char * password = NULL;
	char * buf;
	int32  len;

	TRACEMSG(("Entering NET_AskForProxyAuth"));

	if (!proxy_addr || !*proxy_addr || !pauth_params || !*pauth_params)
		return FALSE;

	memset(&chal, 0, sizeof chal);
	net_parse_challenges(pauth_params, &chal);
	if (!chal.rank) {
		FE_Alert(context, INVALID_AUTH_HEADER);
		net_free_challenge(&chal);
		return FALSE;
	}

	prev = net_CheckForProxyAuth(proxy_addr);
	new_entry = !prev;
	if (new_entry) {
		if (!(prev = PR_NEWZAP(net_AuthStruct))) {
			net_free_challenge(&chal);
			return FALSE;
		}
		StrAllocCopy(prev->proxy_addr, proxy_addr);
	}
	prev->auth_type = AUTH_BASIC;
	StrAllocCopy(prev->realm, chal.realm && *chal.realm ? chal.realm :
				 XP_GetString( XP_UNIDENTIFIED_PROXY_SERVER ) );

	if (!new_entry) {
		if (!already_sent_auth) {
			/* somehow the mapping changed since the time we sent
			 * the authorization.
			 * This happens sometimes because of the parrallel
			 * nature of the requests.
			 * In this case we want to just retry the connection
			 * since it will probably succeed now.
			 */
			ok = TRUE;
		}
		else if (prev->digest && chal.rank >= 2 && chal.stale
				 && prev->d_stale_url != (void *) URL_s) {
			/* the password was right but the nonce had expired: answer
			 * the new one without asking, once a load
			 */
			prev->d_stale_url = (void *) URL_s;
			ok = TRUE;
		}
		else if (!FE_Confirm(context,
							 XP_GetString(XP_CONFIRM_PROXYAUTHOR_FAIL))) {
			/* We already sent the authorization string and it failed. */
			net_auth_set_challenge(prev, &chal);
			PR_FREEIF(prev->auth_string);
			net_free_challenge(&chal);
			return FALSE;
		}
	}
	net_auth_set_challenge(prev, &chal);
	PR_FREEIF(prev->auth_string);	/* Generate a new one */
	net_free_challenge(&chal);
	if (ok)
		return TRUE;

	username = prev->username;
	len = PL_strlen(prev->realm) + PL_strlen(proxy_addr) + 50;
	buf = (char*)PR_Malloc(len*sizeof(char));
	if (buf) {
		PR_snprintf(buf, len*sizeof(char), XP_GetString( XP_PROXY_AUTH_REQUIRED_FOR ), prev->realm, proxy_addr);

		NET_Progress(context, XP_GetString( XP_CONNECT_PLEASE_ENTER_PASSWORD_FOR_PROXY ) );
		/* The front end fills in a new name without freeing the one it
		 * was offered.
		 */
		ok = FE_PromptUsernameAndPassword(context, buf,
										  &username, &password);
		PR_Free(buf);
	}

	if (!ok || !username || !password) {
		TRACEMSG(("User canceled login!!!"));
		if (username != prev->username)
			PR_FREEIF(username);
		PR_FREEIF(password);
		if (new_entry)
			net_free_auth_struct(prev);
		return FALSE;
	}
	if (username != prev->username) {
		PR_FREEIF(prev->username);
		prev->username = username;
	}
	PR_FREEIF(prev->password);
	prev->password = password;

	if (new_entry) {
		if (!net_proxy_auth_list)
			net_proxy_auth_list = XP_ListNew();
		if (!net_proxy_auth_list) {
			net_free_auth_struct(prev);
			return FALSE;
		}
		XP_ListAddObjectToEnd(net_proxy_auth_list, prev);
	}

	return TRUE;
}


#if defined(CookieManagement)
#include "htmldlgs.h"
extern int XP_EMPTY_STRINGS;
extern int SA_VIEW_BUTTON_LABEL;
extern int SA_REMOVE_BUTTON_LABEL;

#define BUFLEN 5000

#define FLUSH_BUFFER			\
    if (buffer) {			\
	StrAllocCat(buffer2, buffer);	\
	g = 0;				\
    }

MODULE_PRIVATE void 
net_DisplayCookieDetailsAsHTML(MWContext *context,
    char* cookie_path, char* cookie_host,
    char* cookie_name, char* cookie_cookie,
    time_t cookie_expires, Bool cookie_secure, Bool cookie_is_domain)
{
    char *buffer = (char*)PR_Malloc(BUFLEN);
    char *buffer2 = 0;
    int g = 0;
    XP_List *list=net_cookie_list;
    char *expireDate = NULL;

    static XPDialogInfo dialogInfo = {
	XP_DIALOG_OK_BUTTON,
	NULL,
	600,
	300
    };

    XPDialogStrings* strings;
    StrAllocCopy(buffer2, "");

    /* Write out cookie details */

    g += PR_snprintf(buffer+g, BUFLEN-g,
        "<TABLE>");

    g += PR_snprintf(buffer+g, BUFLEN-g,
        "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_NAME), cookie_name);
    FLUSH_BUFFER

    g += PR_snprintf(buffer+g, BUFLEN-g,
        "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_VALUE), cookie_cookie);
    FLUSH_BUFFER

    g += PR_snprintf(buffer+g, BUFLEN-g,
        "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_HOST), cookie_host);
    FLUSH_BUFFER

    if (cookie_is_domain) {
	g += PR_snprintf(buffer+g, BUFLEN-g,
            "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_SEND_TO_HOST),
	    XP_GetString(MK_ACCESS_IS_DOMAIN));
    } else {
	g += PR_snprintf(buffer+g, BUFLEN-g,
            "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_SEND_TO_HOST),
	    XP_GetString(MK_ACCESS_IS_NOT_DOMAIN));
    }
    FLUSH_BUFFER

    g += PR_snprintf(buffer+g, BUFLEN-g,
        "<TR><TD><b>%s</b></TD> <TD>%s %s</TD></TR>", XP_GetString(MK_ACCESS_SEND_TO_PATH),
	cookie_path, XP_GetString(MK_ACCESS_AND_BELOW));
    FLUSH_BUFFER

    if(cookie_secure) {
	g += PR_snprintf(buffer+g, BUFLEN-g,
            "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_SECURE),
            "Yes"); /* bad -- needs i18n */
    } else {
	g += PR_snprintf(buffer+g, BUFLEN-g,
            "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_SECURE),
            "No"); /* bad -- needs i18n */
    }
    FLUSH_BUFFER

    if(cookie_expires) {
	expireDate=ctime(&(cookie_expires));
	if (expireDate) {
	    g += PR_snprintf(buffer+g, BUFLEN-g,
                "<TR><TD><b>%s</b></TD> <TD>%s %s</TD></TR>", XP_GetString(MK_ACCESS_EXPIRES),
		expireDate);
	} else {
	    g += PR_snprintf(buffer+g, BUFLEN-g,
                "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_EXPIRES),
                "");
	}
    } else {
	g += PR_snprintf(buffer+g, BUFLEN-g,
            "<TR><TD><b>%s</b></TD> <TD>%s</TD></TR>", XP_GetString(MK_ACCESS_EXPIRES),
	    XP_GetString(MK_ACCESS_END_OF_SESSION));
    }

    g += PR_snprintf(buffer+g, BUFLEN-g,"</TABLE>");
    FLUSH_BUFFER

    /* free buffer since it is no longer needed */
    if (buffer) {
	PR_Free(buffer);
    }

    /* do html dialog */
    strings = XP_GetDialogStrings(XP_EMPTY_STRINGS);
    if (!strings) {
	if (buffer2) {
	    PR_Free(buffer2);
	}
	return;
    }
    if (buffer2) {
	XP_CopyDialogString(strings, 0, buffer2);
	PR_Free(buffer2);
	buffer2 = NULL;
    }
    XP_MakeHTMLDialog(context, &dialogInfo, MK_ACCESS_YOUR_COOKIES,
		strings, context, PR_FALSE);

    return;
}

/* return TRUE if "number" is in sequence of comma-separated numbers */
Bool net_InSequence(char* sequence, int number) {
    char* ptr;
    char* endptr;
    char* undo = NULL;
    Bool retval = FALSE;
    int i;

    /* not necessary -- routine will work even with null sequence */
    if (!*sequence) {
	return FALSE;
    }

    for (ptr = sequence ; ptr ; ptr = endptr) {

	/* get to next comma */
        endptr = PL_strchr(ptr, ',');

	/* if comma found, set it to null */
	if (endptr) {

	    /* restore last comma-to-null back to comma */
	    if (undo) {
                *undo = ',';
	    }
	    undo = endptr;
            *endptr++ = '\0';
	}

        /* if there is a number before the comma, compare it with "number" */
	if (*ptr) {
	    i = atoi(ptr);
	    if (i == number) {

                /* "number" was in the sequence so return TRUE */
		retval = TRUE;
		break;
	    }
	}
    }

    if (undo) {
        *undo = ',';
    }
    return retval;
}

PR_STATIC_CALLBACK(PRBool)
net_AboutCookiesDialogDone(XPDialogState* state, char** argv, int argc,
						unsigned int button)
{
    XP_List *list;
    net_CookieStruct *cookie;
    net_CookiePermissionStruct *cookiePermission;
    char *buttonName, *cookieNumberAsString;
    int cookieNumber;
    net_CookieStruct *cookieToDelete = 0;
    net_CookiePermissionStruct *cookiePermissionToDelete = 0;

    char* gone;

    buttonName = XP_FindValueInArgs("button", argv, argc);
    if (buttonName &&
	    !PL_strcasecmp(buttonName, XP_GetString(SA_VIEW_BUTTON_LABEL))) {

	/* view button was pressed */

        /* get "selname" value in argv list */
        if (cookieNumberAsString = XP_FindValueInArgs("selname", argv, argc)) {

            /* convert "selname" value from string to an integer */
	    cookieNumber = atoi(cookieNumberAsString);

	    /* get the cookie corresponding to that integer */
	    list=net_cookie_list;
	    while (cookieNumber-- >= 0) {
		cookie=(net_CookieStruct *) XP_ListNextObject(list);
	    }

	    /* display the details for that cookie */
	    net_DisplayCookieDetailsAsHTML
		((MWContext *)(state->arg),
		cookie->path, cookie->host,
		cookie->name, cookie->cookie,
		cookie->expires, cookie->secure, cookie->is_domain);

	}
	return(PR_TRUE);
    }

    if (button != XP_DIALOG_OK_BUTTON) {
	/* OK button not pressed (must be cancel button that was pressed) */
	return PR_FALSE;
    }

    /* OK was pressed, do the deletions */

    /* get the comma-separated sequence of cookies to be deleted */
    gone = XP_FindValueInArgs("goneC", argv, argc);
    PR_ASSERT(gone);
    if (!gone) {
	return PR_FALSE;
    }

    /*
     * walk through the cookie list, deleting the designated cookies
     * Note: we can't delete cookie while "list" is pointing to it because
     * that would destroy "list".  So we do a lazy deletion
     */
    list = net_cookie_list;
    cookieNumber = 0;
    while ( (cookie=(net_CookieStruct *) XP_ListNextObject(list)) ) {
	if (net_InSequence(gone, cookieNumber)) {
	    if (cookieToDelete) {
		net_FreeCookie(cookieToDelete);
	    }
	    cookieToDelete = cookie;
	}
	cookieNumber++;
    }

    if (cookieToDelete) {
	net_FreeCookie(cookieToDelete);
    }

    /* get the comma-separated sequence of permissions to be deleted */
    gone = XP_FindValueInArgs("goneP", argv, argc);
    PR_ASSERT(gone);
    if (!gone) {
	return PR_FALSE;
    }

    /*
     * walk through the cookie permission list, deleting the designated permissions
     * Note: we can't delete permissions while "list" is pointing to it because
     * that would destroy "list".  So we do a lazy deletion
     */
    net_lock_cookie_permission_list();
    list = net_cookie_permission_list;
    cookieNumber = 0;
    while ( (cookiePermission=(net_CookiePermissionStruct *) XP_ListNextObject(list)) ) {
	if (net_InSequence(gone, cookieNumber)) {
	    if (cookiePermissionToDelete) {
		net_FreeCookiePermission(cookiePermissionToDelete, TRUE);
	    }
	    cookiePermissionToDelete = cookiePermission;
	}
	cookieNumber++;
    }

    if (cookiePermissionToDelete) {
	net_FreeCookiePermission(cookiePermissionToDelete, TRUE);
    }

    net_unlock_cookie_permission_list();
    return PR_FALSE;
}

MODULE_PRIVATE void
NET_DisplayCookieInfoAsHTML(ActiveEntry * cur_entry)
{
    char *buffer = (char*)PR_Malloc(BUFLEN);
    char *buffer2 = 0;
    int g = 0, numOfCookies, cookieNum;
    XP_List *cookie_list=net_cookie_list;
    XP_List *cookie_permission_list=net_cookie_permission_list;
    net_CookieStruct *cookie;
    net_CookiePermissionStruct *cookperm;
    MWContext *context = cur_entry->window_id;

    static XPDialogInfo dialogInfo = {
	XP_DIALOG_OK_BUTTON | XP_DIALOG_CANCEL_BUTTON,
	net_AboutCookiesDialogDone,
	600,
	420
    };

    XPDialogStrings* strings;
    StrAllocCopy(buffer2, "");

    /* Write out the javascript */
    g += PR_snprintf(buffer+g, BUFLEN-g,
"<script>\n"
"function DeleteCookieSelected() {\n"
"  selname = document.theform.selname;\n"
"  goneC = document.theform.goneC;\n"
"  var p;\n"
"  var i;\n"
"  for (i=selname.options.length-1 ; i>=0 ; i--) {\n"
"    if (selname.options[i].selected) {\n"
"      selname.options[i].selected = 0;\n"
"      goneC.value = goneC.value + \",\" + selname.options[i].value;\n"
"      for (j=i ; j<selname.options.length ; j++) {\n"
"        selname.options[j] = selname.options[j+1];\n"
"      }\n"
"    }\n"
"  }\n"
"}\n"
"function DeleteCookiePermissionSelected() {\n"
"  selname2 = document.theform.selname2;\n"
"  goneP = document.theform.goneP;\n"
"  var p;\n"
"  var i;\n"
"  for (i=selname2.options.length-1 ; i>=0 ; i--) {\n"
"    if (selname2.options[i].selected) {\n"
"      selname2.options[i].selected = 0;\n"
"      goneP.value = goneP.value + \",\" + selname2.options[i].value;\n"
"      for (j=i ; j<selname2.options.length ; j++) {\n"
"        selname2.options[j] = selname2.options[j+1];\n"
"      }\n"
"    }\n"
"  }\n"
"}\n"
"</script>\n"
	);
    FLUSH_BUFFER

    /* Get rid of any expired cookies now so user doesn't
     * think/see that we're keeping cookies in memory.
     */
    net_lock_cookie_list();
    net_remove_expired_cookies();
    numOfCookies=XP_ListCount(net_cookie_list);

    /* Write out the initial statistics. */
goto after_stats;

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<h2>%s</h2>\n"
"<TABLE>\n"
"<TR>\n",
	XP_GetString(MK_ACCESS_YOUR_COOKIES));

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<TD ALIGN=RIGHT><b>%s</TD>\n"
"<TD>%ld</TD>\n"
"</TR>\n"
"<TR>\n",
	XP_GetString(MK_ACCESS_MAXIMUM_COOKS),
	MAX_NUMBER_OF_COOKIES);

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<TD ALIGN=RIGHT><b>%s</TD>\n"
"<TD>%ld</TD>\n"
"</TR>\n"
"<TR>\n",
	XP_GetString(MK_ACCESS_COOK_COUNT),
	numOfCookies);

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<TD ALIGN=RIGHT><b>%s</TD>\n"
"<TD>%ld</TD>\n"
"</TR>\n"
"<TR>\n",
	XP_GetString(MK_ACCESS_MAXIMUM_COOKS_PER_SERV),
	MAX_COOKIES_PER_SERVER);

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<TD ALIGN=RIGHT><b>%s</TD>\n"
"<TD>%ld</TD>\n"
"</TR>\n"
"</TABLE>\n",
	XP_GetString(MK_ACCESS_MAXIMUM_COOK_SIZE),
	MAX_BYTES_PER_COOKIE);
    FLUSH_BUFFER
after_stats:

    /* Write out each cookie */
    g += PR_snprintf(buffer+g, BUFLEN-g,
"<FORM><TABLE COLS=2>\n"
"<TH><CENTER>%s<BR></CENTER><CENTER><SELECT NAME=\"selname\" MULTIPLE SIZE=15>\n",
	XP_GetString(MK_ACCESS_COOKIES_ACCEPTED));
    FLUSH_BUFFER
    cookieNum = 0;
    while ( (cookie=(net_CookieStruct *) XP_ListNextObject(cookie_list)) ) {
	g += PR_snprintf(buffer+g, BUFLEN-g,
"<OPTION VALUE=%d>%s: %s</OPTION>",
	    cookieNum, cookie->host, cookie->name);
	FLUSH_BUFFER
	cookieNum++;
    }
    g += PR_snprintf(buffer+g, BUFLEN-g,
"</SELECT></CENTER>\n"
	);
    FLUSH_BUFFER

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<CENTER>\n"
"<INPUT TYPE=\"BUTTON\" VALUE=%s ONCLICK=\"DeleteCookieSelected();\">\n"
"<INPUT TYPE=\"BUTTON\" NAME=\"view\" VALUE=%s ONCLICK=\"parent.clicker(this,window.parent)\">\n"
"<INPUT TYPE=\"HIDDEN\" NAME=\"goneC\" VALUE=\"\">\n"
"</CENTER></TH>\n",
	XP_GetString(SA_REMOVE_BUTTON_LABEL),
	XP_GetString(SA_VIEW_BUTTON_LABEL) );
    FLUSH_BUFFER
    net_unlock_cookie_list();

    /* Write out each cookie permission */
    net_lock_cookie_permission_list();
    g += PR_snprintf(buffer+g, BUFLEN-g,
"<TH><CENTER>%s<BR></CENTER><CENTER><SELECT NAME=\"selname2\" MULTIPLE SIZE=15>\n",
	XP_GetString(MK_ACCESS_COOKIES_PERMISSION));
    FLUSH_BUFFER
    cookieNum = 0;
    while ( (cookperm=(net_CookiePermissionStruct *)
		      XP_ListNextObject(cookie_permission_list)) ) {
        char permit = cookperm->permission ? '+' : '-';
	g += PR_snprintf(buffer+g, BUFLEN-g,
"<OPTION VALUE=%d>%c %s</OPTION>",
	    cookieNum, permit, cookperm->host);
	FLUSH_BUFFER
	cookieNum++;
    }
    g += PR_snprintf(buffer+g, BUFLEN-g,
"</SELECT></CENTER>\n"
	);
    FLUSH_BUFFER

    g += PR_snprintf(buffer+g, BUFLEN-g,
"<CENTER>\n"
"<INPUT TYPE=\"BUTTON\" VALUE=%s ONCLICK=\"DeleteCookiePermissionSelected();\">\n"
"<INPUT TYPE=\"HIDDEN\" NAME=\"goneP\" VALUE=\"\">\n"
"</CENTER></TH>\n"
"</TABLE></FORM>\n",
	XP_GetString(SA_REMOVE_BUTTON_LABEL) );
    FLUSH_BUFFER
    net_unlock_cookie_permission_list();

    /* free buffer since it is no longer needed */
    if (buffer) {
	PR_Free(buffer);
    }

    /* do html dialog */
    strings = XP_GetDialogStrings(XP_EMPTY_STRINGS);
    if (!strings) {
	if (buffer2) {
	    PR_Free(buffer2);
	}
	return;
    }
    if (buffer2) {
	XP_CopyDialogString(strings, 0, buffer2);
	PR_Free(buffer2);
	buffer2 = NULL;
    }
    XP_MakeHTMLDialog(context, &dialogInfo, MK_ACCESS_YOUR_COOKIES,
		strings, context, PR_FALSE);

    return;
}

#else
MODULE_PRIVATE void
NET_DisplayCookieInfoAsHTML(ActiveEntry * cur_entry)
{
	(void)cur_entry;
}
#endif
