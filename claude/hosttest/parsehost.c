/*
 * parsehost: runs HTML files through lib/libparse as netlib would, reading
 * every attribute of every tag as layout does. Each file is fed in pieces of
 * 1, 7 and 4096 bytes and whole.
 *   parsehost [-p] file.html ...     (-p prints the tags of the whole feed)
 */
#include "xp.h"
#include "pa_parse.h"
#include "net.h"
#include "libi18n.h"
#include "libmocha.h"
#include "hk_funcs.h"
#include "nethost.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int print;
static unsigned long tags, bytes;

/* What the parser needs from the rest of the browser. JavaScript is off,
   as on the Mac. */
void
nethost_alert(const char *msg)
{
    fprintf(stderr, "alert: %s\n", msg);
}

intn
HK_CallHook(int32 id, void *extra, int32 window_id, char *str, char **ret)
{
    (void)id; (void)extra; (void)window_id; (void)str; (void)ret;
    return 0;
}

Bool LO_CheckForUnload(MWContext *cx) { (void)cx; return FALSE; }
void LO_NetlibComplete(MWContext *cx) { (void)cx; }
void LO_StreamEnded(MWContext *cx) { (void)cx; }
JSBool LM_GetMochaEnabled(void) { return JS_FALSE; }
JSBool LM_AttemptLockJS(JSLockReleaseFunc fn, void *data)
{
    (void)fn; (void)data;
    return JS_FALSE;
}
void LM_UnlockJS(void) {}
char *LM_EvaluateAttribute(MWContext *cx, char *expr, uint lineno)
{
    (void)cx; (void)expr; (void)lineno;
    return NULL;
}

const char *INTL_NonBreakingSpace(uint16 csid) { (void)csid; return "\240"; }

void
INTL_UnicodeToStr(INTL_Encoding_ID csid, INTL_Unicode *ustr, uint32 ustrlen,
                  unsigned char *dest, uint32 destlen)
{
    (void)csid;
    if (destlen >= 2) {
        dest[0] = ustrlen && ustr[0] < 256 ? (unsigned char)ustr[0] : '?';
        dest[1] = 0;
    }
}

static intn
parsed(void *data_object, PA_Tag *tag, intn status)
{
    char *wanted[] = { "href", "src", "name", "value", "style", "alt" };
    char *found[6] = { NULL }, **names, **values;
    int32 i, n;

    (void)data_object;
    if (status != PA_PARSED || !tag)
        return 0;
    tags++;
    bytes += (unsigned long)tag->data_len;
    if (print)
        printf("tag %d%s [%.*s]\n", tag->type, tag->is_end ? " end" : "",
               (int)tag->data_len, tag->data ? (char *)tag->data : "");
    if (tag->type != P_TEXT) {
        n = PA_FetchAllNameValues(tag, &names, &values, CS_LATIN1);
        for (i = 0; i < n; i++) {
            if (print)
                printf("  %s=%s\n", names[i], values[i] ? values[i] : "");
            XP_FREEIF(names[i]);
            XP_FREEIF(values[i]);
        }
        /* the lists come back allocated even when empty */
        XP_FREEIF(names);
        XP_FREEIF(values);
        PA_FetchRequestedNameValues(tag, wanted, 6, found, CS_LATIN1);
        for (i = 0; i < 6; i++)
            XP_FREEIF(found[i]);
        PA_TagHasParams(tag);
    }
    PA_FreeTag(tag);
    return 1;
}

static void
parse(const char *buf, long len, long step, int xhtml)
{
    static MWContext *context;
    PA_InitData init;
    URL_Struct *url = NET_CreateURLStruct("http://h/", NET_DONT_RELOAD);
    NET_StreamClass *stream;
    long off;

    if (!context)
        context = nethost_new_context();
    init.output_func = parsed;
    url->xhtml = xhtml;
    stream = PA_BeginParseMDL(FO_PRESENT, &init, url, context);
    if (!stream) {
        printf("no stream\n");
        exit(1);
    }
    for (off = 0; off < len; off += step) {
        long n = len - off < step ? len - off : step;
        /* netlib's buffer is only good for the length it gives */
        char *piece = malloc((size_t)n);

        if (!piece) {
            printf("out of memory\n");
            exit(1);
        }
        memcpy(piece, buf + off, (size_t)n);
        if (stream->put_block(stream, piece, (int32)n) < 0)
            off = len;
        free(piece);
    }
    stream->complete(stream);
    XP_FREE(stream);
    NET_FreeURLStruct(url);
}

int
main(int argc, char **argv)
{
    static const long steps[] = { 0, 1, 7, 4096 };
    static PA_Functions funcs;
    int i;

    funcs.PA_ParsedTag = parsed;
    PA_ParserInit(&funcs);
    for (i = 1; i < argc; i++) {
        FILE *f;
        char *buf;
        long len;
        size_t s;

        if (!strcmp(argv[i], "-p")) {
            print = 1;
            continue;
        }
        f = fopen(argv[i], "rb");
        if (!f || fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 ||
            fseek(f, 0, SEEK_SET) || !(buf = malloc((size_t)len + 1)) ||
            fread(buf, 1, (size_t)len, f) != (size_t)len) {
            printf("%s: can't read\n", argv[i]);
            return 2;
        }
        fclose(f);
        for (s = 0; s < (print ? 1 : sizeof steps / sizeof steps[0]); s++) {
            parse(buf, len, steps[s] ? steps[s] : len ? len : 1, 0);
            parse(buf, len, steps[s] ? steps[s] : len ? len : 1, 1);
        }
        printf("%s: %lu tags %lu bytes\n", argv[i], tags, bytes);
        tags = bytes = 0;
        free(buf);
    }
    return 0;
}
