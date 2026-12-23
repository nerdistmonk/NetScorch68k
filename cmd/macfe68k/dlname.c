/* dlname: the name and Mac file type a download is saved with. */
#include "xp.h"
#include "net.h"
#include "prefapi.h"
#include "dlname.h"

#define DL_FALLBACK_NAME "Download"

static int dl_hex(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static XP_Bool dl_is_utf8(const unsigned char *s)
{
	while (*s) {
		int n;

		if (*s < 0x80) {
			s++;
			continue;
		}
		if (*s >= 0xC2 && *s <= 0xDF)
			n = 1;
		else if (*s >= 0xE0 && *s <= 0xEF)
			n = 2;
		else if (*s >= 0xF0 && *s <= 0xF4)
			n = 3;
		else
			return FALSE;
		s++;
		while (n--) {
			if ((*s & 0xC0) != 0x80)
				return FALSE;
			s++;
		}
	}
	return TRUE;
}

/* The last part of the URL's path, %XX decoded, as UTF-8 (bytes that
 * aren't UTF-8 are taken as Latin-1). */
static char *dl_name_from_url(const char *address)
{
	const char *start, *end, *p;
	char *raw, *out;
	size_t n, i;

	if (!address)
		return NULL;
	end = address + strcspn(address, "?#");
	start = address;
	p = strstr(address, "://");
	if (p && p < end) {
		start = p + 3;
		start += strcspn(start, "/");
		if (start > end)
			start = end;
	}
	for (p = start; p < end; p++)
		if (*p == '/')
			start = p + 1;
	raw = XP_ALLOC((size_t)(end - start) + 1);
	if (!raw)
		return NULL;
	n = 0;
	for (p = start; p < end; p++) {
		int hi, lo;

		if (*p == '%' && p + 2 < end
		    && (hi = dl_hex(p[1])) >= 0 && (lo = dl_hex(p[2])) >= 0
		    && (hi | lo)) {
			raw[n++] = (char)(hi << 4 | lo);
			p += 2;
		} else
			raw[n++] = *p;
	}
	raw[n] = '\0';
	if (dl_is_utf8((unsigned char *)raw))
		return raw;
	out = XP_ALLOC(n * 2 + 1);
	if (out) {
		char *o = out;

		for (i = 0; i < n; i++) {
			unsigned char c = (unsigned char)raw[i];

			if (c < 0x80)
				*o++ = (char)c;
			else {
				*o++ = (char)(0xC0 | c >> 6);
				*o++ = (char)(0x80 | (c & 0x3F));
			}
		}
		*o = '\0';
	}
	XP_FREE(raw);
	return out;
}

/* Take out folder parts, colons (the Mac's folder separator), control
 * characters, and leading dots and spaces (a name starting with a dot is
 * a driver's on the Mac); trailing spaces and dots go too. */
static void dl_clean(char *name)
{
	char *base = name, *p, *o;

	for (p = name; *p; p++)
		if (*p == '/' || *p == '\\')
			base = p + 1;
	o = name;
	for (p = base; *p; p++) {
		unsigned char c = (unsigned char)*p;

		if (c < 0x20 || c == 0x7F)
			continue;
		if (o == name && (c == '.' || c == ' '))
			continue;
		*o++ = c == ':' ? '-' : (char)c;
	}
	while (o > name && (o[-1] == ' ' || o[-1] == '.'))
		o--;
	*o = '\0';
}

char *DL_SuggestName(URL_Struct *url)
{
	char *name = NULL;

	if (url->content_name && *url->content_name)
		name = XP_STRDUP(url->content_name);
	else
		name = dl_name_from_url(url->address);
	if (name)
		dl_clean(name);
	if (!name || !*name) {
		XP_FREEIF(name);
		name = XP_STRDUP(DL_FALLBACK_NAME);
	}
	return name;
}

void DL_FitName(char *name, size_t max, XP_Bool utf8)
{
	size_t len = strlen(name), extlen = 0, keep;
	char *dot = strrchr(name, '.');

	if (len <= max)
		return;
	if (dot && dot != name) {
		char *dot2;

		extlen = len - (size_t)(dot - name);
		/* .tar.gz and the like */
		*dot = '\0';
		dot2 = strrchr(name, '.');
		*dot = '.';
		if (dot2 && dot2 != name && dot - dot2 <= 4
		    && len - (size_t)(dot2 - name) < max / 2)
			extlen = len - (size_t)(dot2 - name);
		if (extlen >= max / 2)
			extlen = 0;
	}
	keep = max - extlen;
	if (utf8)
		while (keep > 0 && ((unsigned char)name[keep] & 0xC0) == 0x80)
			keep--;
	memmove(name + keep, name + len - extlen, extlen + 1);
}

static XP_Bool dl_ostype(const char *s, uint32 *t)
{
	if (!s || strlen(s) != 4)
		return FALSE;
	*t = (uint32)(unsigned char)s[0] << 24 | (uint32)(unsigned char)s[1] << 16
	     | (uint32)(unsigned char)s[2] << 8 | (unsigned char)s[3];
	return TRUE;
}

void DL_ServerTypes(URL_Struct *url, uint32 *type, uint32 *creator)
{
	uint32 t;

	/* "????" says the server doesn't know */
	if (dl_ostype(url->x_mac_type, &t) && t != 0x3F3F3F3FUL)
		*type = t;
	if (dl_ostype(url->x_mac_creator, &t) && t != 0x3F3F3F3FUL)
		*creator = t;
}

static char *dl_child_pref(const char *child, size_t len, const char *leaf)
{
	char *key = PR_smprintf("%.*s.%s", (int)len, child, leaf);
	char *value = NULL;

	if (key) {
		if (PREF_CopyCharPref(key, &value) != PREF_NOERROR)
			value = NULL;
		XP_FREE(key);
	}
	return value;
}

/* Whether ext is in list, a comma-separated list of extensions (some with
 * a leading dot in macprefsNav.js, as ".Z"). */
static XP_Bool dl_ext_in(const char *list, const char *ext, XP_Bool exact)
{
	size_t elen = strlen(ext);

	while (*list) {
		size_t n;

		while (*list == ' ' || *list == ',')
			list++;
		if (*list == '.')
			list++;
		n = strcspn(list, ", ");
		if (n && n == elen && (exact ? !strncmp(list, ext, n)
				       : !strncasecomp(list, ext, n)))
			return TRUE;
		list += n;
	}
	return FALSE;
}

/* Look the mime.* helper table up by MIME type (ext NULL) or extension.
 * The child list is walked by hand: PREF_NextChild uses strtok. */
static XP_Bool dl_lookup(const char *mime, const char *ext, XP_Bool exact,
			 uint32 *type, uint32 *creator, int32 *action)
{
	char *list = NULL, *p;
	XP_Bool found = FALSE;

	if (PREF_CreateChildList("mime", &list) != PREF_NOERROR || !list)
		return FALSE;
	for (p = list; *p && !found; ) {
		size_t n = strcspn(p, ";");
		char *key = dl_child_pref(p, n, ext ? "extension" : "mimetype");

		if (key && (ext ? dl_ext_in(key, ext, exact)
			    : !strcasecomp(key, mime))) {
			char *ft = dl_child_pref(p, n, "mac_filetype");
			char *cr = dl_child_pref(p, n, "mac_appsig");
			uint32 t, c;

			if (dl_ostype(ft, &t) && dl_ostype(cr, &c)) {
				char *key2 = PR_smprintf("%.*s.load_action",
							 (int)n, p);

				/* SimpleText's read-only type, for text/plain */
				*type = t == 0x7474726FUL ? 0x54455854UL : t;
				*creator = c;
				*action = DL_ACTION_SAVE;
				if (key2) {
					PREF_GetIntPref(key2, action);
					XP_FREE(key2);
				}
				found = TRUE;
			}
			XP_FREEIF(ft);
			XP_FREEIF(cr);
		}
		XP_FREEIF(key);
		p += n;
		if (*p == ';')
			p++;
	}
	XP_FREE(list);
	return found;
}

int32 DL_FileTypes(URL_Struct *url, const char *name,
		   uint32 *type, uint32 *creator)
{
	const char *dot = name ? strrchr(name, '.') : NULL;
	const char *content_type = url->content_type;
	int32 action = DL_ACTION_SAVE;

	if (url->content_encoding && *url->content_encoding)
		content_type = NULL;

	if (content_type && *content_type
	    && strcasecomp(content_type, APPLICATION_OCTET_STREAM)
	    && dl_lookup(content_type, NULL, FALSE, type, creator, &action))
		return action;
	if (dot && dot[1]
	    && (dl_lookup(NULL, dot + 1, TRUE, type, creator, &action)
		|| dl_lookup(NULL, dot + 1, FALSE, type, creator, &action)))
		return action;
	if (content_type && !strcasecomp(content_type, TEXT_HTML)) {
		*type = 0x54455854UL;		/* 'TEXT' */
		*creator = 0x4E535243UL;	/* 'NSRC', NetScorch */
	} else if (content_type && !strncasecomp(content_type, "text/", 5)) {
		*type = 0x54455854UL;		/* 'TEXT' */
		*creator = 0x74747874UL;	/* 'ttxt', SimpleText */
	} else {
		*type = 0x3F3F3F3FUL;		/* '????' */
		*creator = 0x3F3F3F3FUL;
	}
	return DL_ACTION_SAVE;
}
