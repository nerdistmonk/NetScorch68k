/*
 * The page shown in place of a document whose server's certificate failed
 * its check (see tlsio.h), with a "load anyway" link when the user may
 * trust the certificate.
 */
#include <string.h>

#include "xp.h"
#include "plstr.h"
#include "prmem.h"
#include "prprf.h"
#include "net.h"
#include "netutils.h"
#include "mkgeturl.h"
#include "mkstream.h"
#include "xpgetstr.h"
#include "tlsio.h"

extern int MK_TLS_CERT_UNTRUSTED;
extern int MK_TLS_CERT_WRONG_NAME;
extern int MK_TLS_CERT_EXPIRED;
extern int MK_TLS_CERT_BAD;
extern int XP_TLS_PAGE_TITLE;
extern int XP_TLS_PAGE_RISK;
extern int XP_TLS_PAGE_CONTINUE;
extern int XP_TLS_PAGE_NO_CONTINUE;
extern int XP_TLS_PAGE_CLOCK;
extern int XP_TLS_PAGE_DETAIL;

/* t (seconds since 1970) as "YYYY-MM-DD HH:MM". */
static void
format_utc(time_t t, char *out, size_t size)
{
	long days = (long)(t / 86400), secs = (long)(t % 86400);
	long era, doe, yoe, doy, mp, y, m, d;

	if (secs < 0) {
		secs += 86400;
		days--;
	}
	/* Civil from days (H. Hinnant's algorithm). */
	days += 719468;
	era = (days >= 0 ? days : days - 146096) / 146097;
	doe = days - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	m = mp < 10 ? mp + 3 : mp - 9;
	if (m <= 2)
		y++;
	PR_snprintf(out, (PRUint32)size, "%04ld-%02ld-%02ld %02ld:%02ld",
		    y, m, d, secs / 3600, secs / 60 % 60);
}

/* host's name, without :port (an IPv6 literal keeps its brackets). */
static char *
name_of(const char *host)
{
	char *name = PL_strdup(host);
	char *colon;

	if (name && *name != '[' && (colon = PL_strchr(name, ':')) != NULL)
		*colon = '\0';
	return name;
}

char *
NET_TLSErrorPage(PRFileDesc *sock, int code, const char *host,
		 const char *url)
{
	unsigned char hash[32];
	char fp[32 * 3 + 1], when[32];
	char *reason, *h_reason = NULL, *name, *h_name = NULL, *risk = NULL;
	char *clock = NULL, *detail = NULL, *choice, *token, *page = NULL;
	unsigned i;

	fp[0] = '\0';
	if (NET_TLSCertHash(sock, hash)) {
		for (i = 0; i < sizeof hash; i++)
			PR_snprintf(fp + 3 * i, 4, "%02X:", hash[i]);
		fp[3 * sizeof hash - 1] = '\0';
	}
	reason = NET_ExplainErrorDetails(code, host, NET_TLSError(sock));
	name = name_of(host);
	token = NET_TLSOffer(sock, url);
	if (reason)
		h_reason = NET_EscapeHTML(reason);
	if (name)
		h_name = NET_EscapeHTML(name);
	if (h_name)
		risk = PR_smprintf(XP_GetString(XP_TLS_PAGE_RISK), h_name);
	if (code == MK_TLS_CERT_EXPIRED) {
		format_utc(FE_UTCTime(), when, sizeof when);
		clock = PR_smprintf(XP_GetString(XP_TLS_PAGE_CLOCK), when);
	}
	detail = PR_smprintf(XP_GetString(XP_TLS_PAGE_DETAIL),
			     NET_TLSError(sock), fp[0] ? fp : "-");
	if (token && risk)
		choice = PR_smprintf("<p>%s</p>\n<p><a href=\""
				     "about:tls-continue?%s\">%s</a></p>\n",
				     risk, token,
				     XP_GetString(XP_TLS_PAGE_CONTINUE));
	else
		choice = PR_smprintf("<p>%s</p>\n",
				     XP_GetString(XP_TLS_PAGE_NO_CONTINUE));
	if (h_reason && detail && choice &&
	    (clock || code != MK_TLS_CERT_EXPIRED))
		page = PR_smprintf(
			"<!DOCTYPE html>\n<html><head><title>%s</title></head>"
			"<body>\n<h2>%s</h2>\n<p>%s</p>\n%s%s%s%s"
			"<p><small>%s</small></p>\n</body></html>\n",
			XP_GetString(XP_TLS_PAGE_TITLE),
			XP_GetString(XP_TLS_PAGE_TITLE), h_reason,
			clock ? "<p>" : "", clock ? clock : "",
			clock ? "</p>\n" : "", choice, detail);
	PR_FREEIF(reason);
	PR_FREEIF(h_reason);
	PR_FREEIF(name);
	PR_FREEIF(h_name);
	PR_FREEIF(risk);
	PR_FREEIF(clock);
	PR_FREEIF(detail);
	PR_FREEIF(choice);
	PR_FREEIF(token);
	return page;
}

XP_Bool
NET_TLSShowErrorPage(ActiveEntry *ce, PRFileDesc *sock, int status,
		     const char *host)
{
	NET_StreamClass *stream;
	char *page;
	int rv;

	if ((status != MK_TLS_CERT_UNTRUSTED &&
	     status != MK_TLS_CERT_WRONG_NAME &&
	     status != MK_TLS_CERT_EXPIRED && status != MK_TLS_CERT_BAD) ||
	    CLEAR_CACHE_BIT(ce->format_out) != FO_PRESENT)
		return FALSE;
	page = NET_TLSErrorPage(sock, status, host, ce->URL_s->address);
	if (!page)
		return FALSE;
	StrAllocCopy(ce->URL_s->content_type, TEXT_HTML);
	ce->format_out = CLEAR_CACHE_BIT(ce->format_out);
	stream = NET_StreamBuilder(ce->format_out, ce->URL_s, ce->window_id);
	if (!stream) {
		PR_Free(page);
		return FALSE;
	}
	rv = (*stream->put_block)(stream, page, (int32)PL_strlen(page));
	if (rv < 0)
		(*stream->abort)(stream, rv);
	else
		(*stream->complete)(stream);
	PR_Free(stream);
	PR_Free(page);
	return TRUE;
}
