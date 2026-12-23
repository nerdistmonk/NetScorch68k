/* nethost: fetch URLs through NetScorch's netlib, natively on Linux.
 *
 *   nethost [-c DIR] [-p NAME=VALUE] [-o PREFIX] [-t SECS]
 *           [-m dont|normal|super] [-d DATA] [-l USER:PASS]
 *           [-x HOST:PORT] [-s BYTES] [-i] [-a FILE] [-n] [-T SECS]
 *           [-P N] [-y TYPE] URL|-k ...
 *
 * The URLs are fetched one after another in one netlib session, so later
 * ones can come from the memory cache, as Back does in the browser. -m sets
 * how the URLs after it are loaded: dont (a link or Back, the default),
 * normal (Reload) or super (shift-Reload). -d POSTs DATA (as
 * application/x-www-form-urlencoded) to the next URL only. -l answers
 * login prompts for the URLs after it ("login: ..." lines; - cancels, the
 * default; three tries a URL at most). -x sends the http URLs after it
 * through the proxy at HOST:PORT (- for none, the default). -s stops the
 * next URL only, as the Stop button does, once BYTES of its body are in.
 * -i loads the next URL only as an image in a page is loaded
 * (FO_CACHE_AND_INTERNAL_IMAGE), rather than as a document. -x also
 * sends https URLs through the proxy, in a CONNECT tunnel. -P loads the
 * next N URLs (at most 8) at once, as a page's images are, and prints
 * their lines sorted when all are in (without secs, and with no masking
 * of certificate error pages). -y loads the next URL only with its type
 * preset to TYPE and must_cache, as layout fetches a style sheet.
 *
 * TLS's random pool is filled from /dev/urandom at the start; -n empties
 * it for the URLs after it (https then fails, as on a Mac with no entropy
 * yet). -a trusts the certificates in FILE (DER or PEM; may be repeated)
 * as well as the built-in roots, as the Mac's Trusted Certificates
 * folder does. -T sets the clock certificate dates are checked against
 * for the URLs after it, in seconds since 1970 (0, the default, for the
 * real time). -k, in place of a URL, loads the previous page's certificate
 * error "load anyway" link (about:tls-continue?none if it had none).
 * For each URL
 * one line goes to stdout:
 *
 *   url=... status=1 http=200 type=text/html enc=- len=13369 bytes=68882
 *       sum=5f43e952 secs=0.01
 *
 * status is what netlib's exit routine got (negative is an error, its code
 * from merrors.h); http is the server's status, 0 if the page came from the
 * cache without asking (304 if the cache copy was revalidated); type, enc
 * and len are the URL_Struct's after the load; bytes and sum (FNV-1a) are
 * of the body that reached FO_PRESENT or FO_SAVE_AS, decoded (on a
 * certificate error page, with its token and fingerprint as x's, as they
 * differ each run). " secure" follows when netlib marked the page
 * secure (security_on: TLS with its certificate passing the check). -o writes
 * each body to PREFIX.N. Alerts netlib raises go to stdout as "alert: ..."
 * lines (confirms are answered yes). The exit status is 0 if every URL
 * loaded with status >= 0.
 *
 * The disk cache is in DIR (default nethost-cache in the current
 * directory, made if missing), and persists between runs, as the Mac's
 * "Cache" folder does. -p sets a preference (a value written as in
 * all.js: -p 'browser.cache.disk_cache_size=0'). -t is the time allowed
 * per URL (default 30 s).
 *
 * The converters are registered as in cmd/macfe68k/browser.c's
 * start_engine, with the page converters (charset, parser) replaced by a
 * sink that counts and saves the body. A document saved to disk (one the
 * browser can't show, or a Content-Disposition attachment) first prints
 *
 *   save: name="report.pdf" fit="report.pdf" type=???? creator=????
 *
 * the name the Save dialog would offer (UTF-8), that name cut to the
 * Mac's 31 bytes, and the Finder type and creator (cmd/macfe68k/dlname.c).
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "mkgeturl.h"
#include "mkstream.h"
#include "cvchunk.h"
#include "cvunzip.h"
#include "nspr.h"
#include "nethost.h"
#include "dlname.h"
#include "tlsrand.h"
#include "tlsio.h"
#include "bearssl.h"

typedef struct {
	FILE *fp;
	int32 bytes;
	uint32 sum;
	URL_Struct *url;
} Sink;

/* -P: the URLs being loaded together. */
#define GROUP_MAX 8
static struct grp {
	URL_Struct *url;
	int32 bytes;
	uint32 sum;
	int done;
	char line[1200];
} group[GROUP_MAX];
static int group_n;

/* Lines in order, so the output doesn't depend on which finished first. */
static int group_cmp(const void *a, const void *b)
{
	return strcmp(((const struct grp *)a)->line,
		      ((const struct grp *)b)->line);
}

static int group_slot(URL_Struct *url)
{
	int i;

	for (i = 0; i < group_n; i++)
		if (group[i].url == url)
			return i;
	return -1;
}

static int done;
static int32 last_bytes;
static long stop_at;	/* -s: stop the next URL at this many bytes */
static uint32 last_sum;
static const char *out_prefix;
static int url_index;
static char last_body[16384];	/* the start of the last body, for -k */
static size_t last_len;

static int sink_write(NET_StreamClass *stream, const char *s, int32 len)
{
	Sink *k = stream->data_object;
	int32 i;

	for (i = 0; i < len; i++) {
		k->sum ^= (unsigned char)s[i];
		k->sum *= 16777619u;
	}
	if (len > 0 && last_len < sizeof last_body - 1) {
		size_t n = (size_t)len;

		if (n > sizeof last_body - 1 - last_len)
			n = sizeof last_body - 1 - last_len;
		memcpy(last_body + last_len, s, n);
		last_len += n;
		last_body[last_len] = '\0';
	}
	k->bytes += len;
	last_bytes = k->bytes;
	if (k->fp && len > 0)
		fwrite(s, 1, (size_t)len, k->fp);
	return 0;
}

static unsigned int sink_ready(NET_StreamClass *stream)
{
	(void)stream;
	return MAX_WRITE_READY;
}

/* Overwrites n bytes after each tag in body with x's. */
static void mask_after(char *body, const char *tag, size_t n)
{
	char *p = body;

	while ((p = strstr(p, tag))) {
		p += strlen(tag);
		if (strlen(p) < n)
			break;
		memset(p, 'x', n);
	}
}

static void sink_end(Sink *k)
{
	int g = group_slot(k->url);

	if (g >= 0) {
		group[g].bytes = k->bytes;
		group[g].sum = k->sum;
	}
	last_bytes = k->bytes;
	last_sum = k->sum;
	/* A certificate error page: its token is random and check.sh's
	 * certificates new each run, so the sum leaves them out. */
	if ((size_t)k->bytes == last_len &&
	    strstr(last_body, "about:tls-continue?")) {
		static char copy[sizeof last_body];
		size_t i;

		memcpy(copy, last_body, last_len + 1);
		mask_after(copy, "about:tls-continue?", 32);
		mask_after(copy, "fingerprint is ", 32 * 3 - 1);
		last_sum = 2166136261u;
		for (i = 0; i < last_len; i++) {
			last_sum ^= (unsigned char)copy[i];
			last_sum *= 16777619u;
		}
	}
	if (k->fp)
		fclose(k->fp);
	free(k);
}

static void sink_complete(NET_StreamClass *stream)
{
	sink_end(stream->data_object);
}

static void sink_abort(NET_StreamClass *stream, int status)
{
	(void)status;
	sink_end(stream->data_object);
}

static NET_StreamClass *sink_converter(FO_Present_Types format_out,
				       void *data_obj, URL_Struct *url,
				       MWContext *cx)
{
	Sink *k = calloc(1, sizeof *k);
	char path[1024];

	(void)format_out;
	(void)data_obj;
	if (!k)
		return NULL;
	k->url = url;
	k->sum = 2166136261u;
	if (out_prefix) {
		snprintf(path, sizeof path, "%s.%d", out_prefix, url_index);
		k->fp = fopen(path, "wb");
	}
	return NET_NewStream("nethost sink", sink_write, sink_complete,
			     sink_abort, sink_ready, k, cx);
}

static void ostype_str(uint32 t, char *out)
{
	int i;

	for (i = 0; i < 4; i++) {
		unsigned char c = (unsigned char)(t >> (24 - 8 * i));

		out[i] = c >= 0x20 && c < 0x7F ? (char)c : '?';
	}
	out[4] = '\0';
}

/* FO_SAVE_AS, the Mac's download converter: prints what the Save dialog
 * would offer, then takes the body as the page sink does. */
static NET_StreamClass *save_converter(FO_Present_Types format_out,
				       void *data_obj, URL_Struct *url,
				       MWContext *cx)
{
	char *name = DL_SuggestName(url);
	uint32 type, creator;
	char ts[5], cs[5];

	if (name) {
		DL_FileTypes(url, name, &type, &creator);
		DL_ServerTypes(url, &type, &creator);
		ostype_str(type, ts);
		ostype_str(creator, cs);
		printf("save: name=\"%s\"", name);
		DL_FitName(name, 31, TRUE);
		printf(" fit=\"%s\" type=%s creator=%s\n", name, ts, cs);
		free(name);
	}
	return sink_converter(format_out, data_obj, url, cx);
}

static void url_exit(URL_Struct *url, int status, MWContext *cx)
{
	int g = group_slot(url);

	(void)cx;
	/* As browser.c's exit routine. */
	if (status < 0 && url->error_msg)
		nethost_alert(url->error_msg);
	nethost_history_add(url);
	if (g >= 0) {
		snprintf(group[g].line, sizeof group[g].line,
			 "url=%s status=%d http=%d type=%s enc=%s len=%ld "
			 "bytes=%ld sum=%08x", url->address, status,
			 url->server_status,
			 url->content_type ? url->content_type : "-",
			 url->content_encoding ? url->content_encoding : "-",
			 (long)url->content_length, (long)group[g].bytes,
			 (unsigned)group[g].sum);
		if (url->security_on > 0)
			strncat(group[g].line, " secure",
				sizeof group[g].line - strlen(group[g].line) - 1);
		group[g].url = NULL;
		group[g].done = status < 0 ? -1 : 1;
		if (status != MK_CHANGING_CONTEXT)
			NET_FreeURLStruct(url);
		return;
	}
	printf("url=%s status=%d http=%d type=%s enc=%s len=%ld bytes=%ld "
	       "sum=%08x", url->address, status, url->server_status,
	       url->content_type ? url->content_type : "-",
	       url->content_encoding ? url->content_encoding : "-",
	       (long)url->content_length, (long)last_bytes,
	       (unsigned)last_sum);
	if (url->content_name)
		printf(" name=\"%s\"", url->content_name);
	if (url->security_on > 0)
		printf(" secure");
	if (url->refresh_url)
		printf(" refresh=%lu,%s", (unsigned long)url->refresh,
		       url->refresh_url);
	if (status != MK_CHANGING_CONTEXT)
		NET_FreeURLStruct(url);
	done = status < 0 ? -1 : 1;
}

void nethost_alert(const char *msg)
{
	char *m = strdup(msg ? msg : "");
	char *nl;

	if (!m)
		return;
	while ((nl = strchr(m, '\n')))
		*nl = ' ';
	printf("alert: %s\n", m);
	free(m);
}

static void register_converters(void)
{
	NET_RegisterContentTypeConverter(TEXT_HTML, FO_PRESENT, NULL,
					 sink_converter);
	NET_RegisterContentTypeConverter(TEXT_PLAIN, FO_PRESENT, NULL,
					 sink_converter);
	NET_RegisterContentTypeConverter(APPLICATION_HTTP_INDEX, FO_PRESENT,
					 NULL, NET_HTTPIndexFormatToHTMLConverter);
	NET_RegisterContentTypeConverter("*", FO_SAVE_AS, NULL,
					 save_converter);
	NET_RegisterContentTypeConverter("*", FO_INTERNAL_IMAGE, NULL,
					 sink_converter);
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_PRESENT, NULL,
					 NET_CacheConverter);
	NET_RegisterContentTypeConverter("*", FO_CACHE_AND_INTERNAL_IMAGE, NULL,
					 NET_CacheConverter);
	/* view-source: as in browser.c, less the charset converter (libi18n
	 * isn't built here): the coloured markup goes to the parser's type. */
	NET_RegisterContentTypeConverter(TEXT_HTML, FO_VIEW_SOURCE, TEXT_HTML,
					 (NET_Converter *)net_ColorHTMLStream);
	NET_RegisterContentTypeConverter("*", FO_VIEW_SOURCE, TEXT_PLAIN,
					 (NET_Converter *)net_ColorHTMLStream);
	NET_RegisterContentTypeConverter(INTERNAL_PARSER, FO_PRESENT, NULL,
					 sink_converter);
	NET_RegisterUniversalEncodingConverter("chunked", NULL,
					       NET_ChunkedDecoderStream);
	NET_RegisterContentDecoder(ENCODING_GZIP, ENCODING_GZIP,
				   NET_UnZipConverter);
	NET_RegisterContentDecoder(ENCODING_GZIP2, ENCODING_GZIP2,
				   NET_UnZipConverter);
	NET_RegisterContentDecoder(ENCODING_DEFLATE, ENCODING_DEFLATE,
				   NET_UnZipConverter);
	NET_RegisterContentDecoder(ENCODING_DEFLATE2, ENCODING_DEFLATE2,
				   NET_UnZipConverter);
}

static double now(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (double)tv.tv_sec + (double)tv.tv_usec / 1e6;
}

extern PRLogModuleInfo *NETLIB;
extern char *FE_CacheDir;

/* -a: trusts the certificates in FILE (DER or PEM), as the Mac trusts the
 * files in its Trusted Certificates folder. */
static void add_trusted(const char *path)
{
	static unsigned char buf[65536];
	FILE *f = fopen(path, "rb");
	size_t n;

	if (!f) {
		perror(path);
		exit(2);
	}
	n = fread(buf, 1, sizeof buf, f);
	fclose(f);
	if (NET_TLSAddTrusted(buf, n) == 0) {
		fprintf(stderr, "nethost: %s: no certificate\n", path);
		exit(2);
	}
}

static void usage(void)
{
	fprintf(stderr, "usage: nethost [-c DIR] [-p NAME=VALUE] [-o PREFIX] [-t SECS] "
		"[-p NAME=VALUE] [-m dont|normal|super] [-d DATA] [-l USER:PASS] "
		"[-x HOST:PORT] [-s BYTES] [-i] [-a FILE] [-n] [-T SECS] [-P N]\n"
		"       [-y TYPE] URL|-k ...\n");
	exit(2);
}

int main(int argc, char **argv)
{
	MWContext *cx;
	NET_ReloadMethod how = NET_DONT_RELOAD;
	double timeout = 30, t0;
	const char *post = NULL;
	int image = 0;
	const char *preset = NULL;
	char proxy[300];
	int i, j, failed = 0, par = 0;
	unsigned char rnd[32];
	FILE *rf;

	if (argc < 2)
		usage();
	/* As browser.c's start_engine, so requests match the Mac's. */
	XP_AppName = "Netscape";
	XP_AppCodeName = "Mozilla";
	XP_AppVersion = "5.0 [en] (Macintosh; I; 68K)";
	XP_AppLanguage = "EN";
	XP_AppPlatform = "Mac68k";
	PR_Init(PR_USER_THREAD, PR_PRIORITY_NORMAL, 0);
	/* NET_InitNetLib makes netlib's log module, but NET_InitFileFormatTypes
	 * traces first, and net_Trace drops traces until the module exists. */
	NETLIB = PR_NewLogModule("NETLIB");
	NET_InitFileFormatTypes(NULL, NULL);
	nethost_prefs_init();
	/* Preferences and the cache are set up as netlib starts, so these
	 * options are taken first. */
	FE_CacheDir = "nethost-cache";
	for (i = 1; i + 1 < argc; i++) {
		if (!strcmp(argv[i], "-c")) {
			FE_CacheDir = argv[++i];
		} else if (!strcmp(argv[i], "-p")) {
			char *eq = strchr(argv[++i], '=');

			if (!eq)
				usage();
			*eq = 0;
			nethost_set_pref(argv[i], eq + 1);
			*eq = '=';
		} else if (!strcmp(argv[i], "-a")) {
			add_trusted(argv[++i]);
		}
	}
	rf = fopen("/dev/urandom", "rb");
	if (!rf || fread(rnd, 1, sizeof rnd, rf) != sizeof rnd) {
		perror("nethost: /dev/urandom");
		return 2;
	}
	fclose(rf);
	NET_RandAdd(rnd, sizeof rnd, 256);
	/* xp_file.c joins cache file names onto an absolute directory. */
	if ((mkdir(FE_CacheDir, 0777) && errno != EEXIST) ||
	    !(FE_CacheDir = realpath(FE_CacheDir, NULL))) {
		perror("nethost: cache directory");
		return 2;
	}
	cx = nethost_new_context();
	NET_InitNetLib(8192, 4);
	register_converters();
	for (i = 1; i < argc; i++) {
		URL_Struct *url;
		const char *addr = argv[i];
		char link[64];

		if (!strcmp(argv[i], "-o") && i + 1 < argc) {
			out_prefix = argv[++i];
			continue;
		}
		if ((!strcmp(argv[i], "-p") || !strcmp(argv[i], "-c") ||
		     !strcmp(argv[i], "-a")) && i + 1 < argc) {
			i++;
			continue;
		}
		if (!strcmp(argv[i], "-n")) {
			NET_RandClear();
			continue;
		}
		if (!strcmp(argv[i], "-t") && i + 1 < argc) {
			timeout = atof(argv[++i]);
			continue;
		}
		if (!strcmp(argv[i], "-m") && i + 1 < argc) {
			i++;
			if (!strcmp(argv[i], "dont"))
				how = NET_DONT_RELOAD;
			else if (!strcmp(argv[i], "normal"))
				how = NET_NORMAL_RELOAD;
			else if (!strcmp(argv[i], "super"))
				how = NET_SUPER_RELOAD;
			else
				usage();
			continue;
		}
		if (!strcmp(argv[i], "-l") && i + 1 < argc) {
			i++;
			nethost_login = strcmp(argv[i], "-") ? argv[i] : NULL;
			continue;
		}
		if (!strcmp(argv[i], "-x") && i + 1 < argc) {
			char *colon = strrchr(argv[++i], ':');

			if (!strcmp(argv[i], "-")) {
				NET_SelectProxyStyle(PROXY_STYLE_NONE);
				continue;
			}
			if (!colon)
				usage();
			*colon = 0;
			snprintf(proxy, sizeof proxy, "\"%s\"", argv[i]);
			*colon = ':';
			nethost_set_pref("network.proxy.http", proxy);
			nethost_set_pref("network.proxy.http_port", colon + 1);
			nethost_set_pref("network.proxy.ssl", proxy);
			nethost_set_pref("network.proxy.ssl_port", colon + 1);
			NET_SelectProxyStyle(PROXY_STYLE_MANUAL);
			continue;
		}
		if (!strcmp(argv[i], "-T") && i + 1 < argc) {
			nethost_clock = atoll(argv[++i]);
			continue;
		}
		if (!strcmp(argv[i], "-s") && i + 1 < argc) {
			stop_at = atol(argv[++i]);
			continue;
		}
		if (!strcmp(argv[i], "-d") && i + 1 < argc) {
			post = argv[++i];
			continue;
		}
		if (!strcmp(argv[i], "-i")) {
			image = 1;
			continue;
		}
		if (!strcmp(argv[i], "-y") && i + 1 < argc) {
			preset = argv[++i];
			continue;
		}
		if (!strcmp(argv[i], "-P") && i + 1 < argc) {
			par = atoi(argv[++i]);
			if (par < 1 || par > GROUP_MAX)
				usage();
			group_n = 0;
			continue;
		}
		if (!strcmp(argv[i], "-k")) {
			const char *p = strstr(last_body,
					       "\"about:tls-continue?");
			size_t n;

			strcpy(link, "about:tls-continue?none");
			if (p) {
				p++;
				n = strcspn(p, "\"");
				if (n < sizeof link) {
					memcpy(link, p, n);
					link[n] = '\0';
				}
			}
			addr = link;
		} else if (argv[i][0] == '-') {
			usage();
		}
		url = NET_CreateURLStruct(addr, how);
		if (!url) {
			printf("url=%s create failed\n", addr);
			failed = 1;
			continue;
		}
		if (post) {
			char hdr[96];

			url->method = URL_POST_METHOD;
			StrAllocCopy(url->post_data, post);
			url->post_data_size = strlen(post);
			/* As NET_SubmitFormToURL (mkutils.c) does. */
			sprintf(hdr, "Content-type: application/x-www-form-urlencoded\r\n"
				"Content-length: %d\r\n", (int)strlen(post));
			StrAllocCopy(url->post_headers, hdr);
			post = NULL;
		}
		if (par > 0) {
			j = group_n++;
			group[j].url = url;
			group[j].done = 0;
			group[j].bytes = 0;
			group[j].sum = 2166136261u;
			group[j].line[0] = '\0';
			NET_GetURL(url, FO_CACHE_AND_PRESENT, cx, url_exit);
			if (--par > 0)
				continue;
			t0 = now();
			for (;;) {
				for (j = 0; j < group_n && group[j].done; j++)
					;
				if (j == group_n || now() - t0 >= timeout)
					break;
				if (!NET_PollSockets())
					nethost_idle();
				nethost_fire_timeouts();
			}
			if (j < group_n)
				NET_InterruptWindow(cx);
			qsort(group, (size_t)group_n, sizeof group[0], group_cmp);
			for (j = 0; j < group_n; j++) {
				if (group[j].done)
					printf("%s\n", group[j].line);
				else
					printf("url=(group %d) TIMEOUT after %.0f s\n",
					       j, timeout);
				if (group[j].done <= 0)
					failed = 1;
			}
			group_n = 0;
			fflush(stdout);
			url_index++;
			continue;
		}
		done = 0;
		nethost_login_reset();
		last_bytes = 0;
		last_sum = 2166136261u;
		last_len = 0;
		last_body[0] = '\0';
		t0 = now();
		if (preset) {
			url->must_cache = TRUE;
			url->preset_content_type = TRUE;
			StrAllocCopy(url->content_type, preset);
			preset = NULL;
		}
		NET_GetURL(url, image ? FO_CACHE_AND_INTERNAL_IMAGE
				   : FO_CACHE_AND_PRESENT, cx, url_exit);
		image = 0;
		while (!done && now() - t0 < timeout) {
			if (!NET_PollSockets())
				nethost_idle();
			nethost_fire_timeouts();
			if (stop_at && !done && last_bytes >= stop_at)
				NET_InterruptWindow(cx);
		}
		stop_at = 0;
		if (!done) {
			NET_InterruptWindow(cx);
			printf("url=%s TIMEOUT after %.0f s\n", addr, timeout);
			failed = 1;
		} else {
			printf(" secs=%.2f\n", now() - t0);
			if (done < 0)
				failed = 1;
		}
		fflush(stdout);
		url_index++;
	}
	/* So that under ASan a leak report means netlib leaked. */
	XP_DeleteContext(cx);
	return failed;
}
