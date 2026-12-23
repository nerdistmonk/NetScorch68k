/*
 * gifhost: decodes GIF files with modules/libimg/src/gif.c as the Mac build
 * has it, standing in for the rest of libimg and for netlib. Data is fed in
 * pieces of 1, 7 and 4096 bytes and whole, honouring il_gif_write_ready() as
 * netlib does; a frame delay's timeout fires once the decoder stops taking
 * data. All four feeds must give the same result. Prints, per file, the
 * screen size, the number of frames and a CRC-32 of the last frame drawn
 * (RGB), or the error; check.sh compares that with gifexpected.txt.
 *   gifhost file.gif ...
 */
#include "if.h"
#include "merrors.h"
#include "zlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int il_debug;                   /* for ILTRACE */
int MK_OUT_OF_MEMORY = -207;
static uint8 *canvas;           /* RGB, what il_emit_row was given */
static uint32 rows, frames;
static uint32 cw, ch;           /* canvas size */
static TimeoutCallbackFunction timer_func;
static void *timer_closure;

void
XP_Trace(const char *fmt, ...)
{
    (void)fmt;
}

char *
NET_BACat(char **dest, size_t dest_length, const char *src, size_t src_length)
{
    char *grown;

    if (!src_length)
        return *dest;
    grown = realloc(*dest, dest_length + src_length);
    if (!grown) {
        free(*dest);
        *dest = NULL;
        return NULL;
    }
    memmove(grown + dest_length, src, src_length);
    return *dest = grown;
}

void *
FE_SetTimeout(TimeoutCallbackFunction func, void *closure, uint32 msecs)
{
    (void)msecs;
    if (timer_func) {
        printf("second timeout set while one is pending\n");
        exit(1);
    }
    timer_func = func;
    timer_closure = closure;
    return &timer_func;
}

void
FE_ClearTimeout(void *timer_id)
{
    if (timer_id == &timer_func)
        timer_func = NULL;
}

/* Fires the pending timeout, if any; returns whether there was one. */
static int
fire_timeout(void)
{
    TimeoutCallbackFunction func = timer_func;

    if (!func)
        return 0;
    timer_func = NULL;
    func(timer_closure);
    return 1;
}

int
il_size(il_container *ic)
{
    uint32 w = ic->src_header->width, h = ic->src_header->height;

    if (w == 0 || h == 0 || w > MAX_IMAGE_WIDTH || h > MAX_IMAGE_HEIGHT)
        return MK_IMAGE_LOSSAGE;
    if (canvas && w == cw && h == ch)
        return 0;
    /* A later frame growing the image isn't supported here. */
    if (canvas && frames)
        return MK_IMAGE_LOSSAGE;
    free(canvas);
    cw = w;
    ch = h;
    canvas = calloc((size_t)w * h, 3);
    return canvas ? 0 : MK_IMAGE_LOSSAGE;
}

PRBool
il_setup_color_space_converter(il_container *ic)
{
    (void)ic;
    return PR_TRUE;
}

/* gif.c only ever has one image transparent pixel at a time. */
static IL_IRGB image_trans_pixel;

int
il_init_image_transparent_pixel(il_container *ic)
{
    ic->image->header.transparent_pixel = &image_trans_pixel;
    return 1;
}

void
il_destroy_image_transparent_pixel(il_container *ic)
{
    ic->image->header.transparent_pixel = NULL;
}

void
il_reset_palette(il_container *ic)
{
    (void)ic;
}

void
il_flush_image_data(il_container *ic)
{
    (void)ic;
}

void
il_emit_row(il_container *ic, uint8 *cbuf, uint8 *rgbbuf, int x, int len,
            int row, int dup, il_draw_mode mode, int pass)
{
    uint32 w = ic->src_header->width, h = ic->src_header->height;
    IL_IRGB *trans;
    IL_RGB *map;
    int i;

    (void)pass;
    (void)rgbbuf;
    if (x < 0 || len < 0 || row < 0 || dup < 1 || (uint32)(x + len) > w ||
        (uint32)row + (uint32)dup > h) {
        printf("bad il_emit_row call: row %d x %d len %d dup %d\n",
               row, x, len, dup);
        exit(1);
    }
    /* Like scale.c: opaque pixels are drawn; transparent ones are left
       alone (ilOverlay) or reset to the background, white here (ilErase). */
    trans = ic->src_header->transparent_pixel;
    map = ic->src_header->color_space->cmap.map;
    for (i = 0; i < dup; i++) {
        uint8 *o = canvas + (((size_t)row + i) * w + x) * 3;
        int j;

        for (j = 0; j < len; j++, o += 3) {
            if (!trans || cbuf[j] != trans->index) {
                o[0] = map[cbuf[j]].red;
                o[1] = map[cbuf[j]].green;
                o[2] = map[cbuf[j]].blue;
            } else if (mode == ilErase) {
                memset(o, 0xff, 3);
            }
        }
    }
    rows++;
}

void
il_frame_complete_notify(il_container *ic)
{
    (void)ic;
    frames++;
}

void
il_image_complete(il_container *ic)
{
    (void)ic;
}

/* Decodes buf in pieces of step bytes; writes the result line to out. */
static void
decode(const uint8 *buf, long len, long step, char *out, size_t outlen)
{
    NI_ColorSpace cs;
    NI_PixmapHeader src;
    IL_Pixmap image;
    il_container ic;
    IL_GroupContext img_cx;
    long off = 0;
    int status = 0;

    memset(&cs, 0, sizeof cs);
    memset(&src, 0, sizeof src);
    memset(&image, 0, sizeof image);
    memset(&ic, 0, sizeof ic);
    memset(&img_cx, 0, sizeof img_cx);
    img_cx.progressive_display = PR_TRUE;
    ic.img_cx = &img_cx;
    cs.type = NI_TrueColor;
    cs.pixmap_depth = 24;
    src.color_space = &cs;
    image.header.color_space = &cs;
    ic.src_header = &src;
    ic.image = &image;
    free(canvas);
    canvas = NULL;
    rows = frames = 0;
    timer_func = NULL;

    if (!il_gif_init(&ic)) {
        snprintf(out, outlen, "init failed");
        return;
    }
    while (off < len && status >= 0) {
        long n = len - off < step ? len - off : step;

        if (!il_gif_write_ready(&ic)) {
            if (!fire_timeout()) {
                snprintf(out, outlen, "stalled at byte %ld", off);
                goto done;
            }
            continue;
        }
        status = il_gif_write(&ic, buf + off, (int32)n);
        off += n;
    }
    /* Let any remaining frame delays run out, as they would on screen. */
    while (status >= 0 && fire_timeout())
        ;
    if (status < 0) {
        snprintf(out, outlen, "error %d after %lu frames", status,
                 (unsigned long)frames);
        goto done;
    }
    il_gif_complete(&ic);
    while (fire_timeout())
        ;
    if (!canvas)
        snprintf(out, outlen, "no image");
    else {
        /* A refused frame can leave the decoder's size unlike the canvas's. */
        snprintf(out, outlen, "%lux%lu frames %lu crc %08lx%s",
                 (unsigned long)cw, (unsigned long)ch, (unsigned long)frames,
                 crc32(0, canvas, (uInt)(cw * ch * 3)),
                 rows ? "" : " no rows");
    }

done:
    /* What il_gif_abort leaves is the container's to free. */
    il_gif_abort(&ic);
    free(cs.cmap.map);
    free(ic.comment);
    il_destroy_image_transparent_pixel(&ic);
    free(src.transparent_pixel);
}

int
main(int argc, char **argv)
{
    static const long steps[] = { 1, 7, 4096 };
    int i, fail = 0;

    for (i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        const char *name = strrchr(argv[i], '/');
        char first[200], other[200];
        uint8 *buf;
        long len;
        size_t s;

        if (!f || fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0 ||
            fseek(f, 0, SEEK_SET) || !(buf = malloc((size_t)len + 1)) ||
            fread(buf, 1, (size_t)len, f) != (size_t)len) {
            printf("%s: can't read\n", argv[i]);
            return 2;
        }
        fclose(f);
        name = name ? name + 1 : argv[i];
        decode(buf, len, len ? len : 1, first, sizeof first);
        for (s = 0; s < sizeof steps / sizeof steps[0]; s++) {
            decode(buf, len, steps[s], other, sizeof other);
            if (strcmp(first, other)) {
                printf("%s: in %ld-byte pieces: %s\n", name, steps[s], other);
                fail = 1;
            }
        }
        printf("%s: %s\n", name, first);
        free(buf);
    }
    free(canvas);
    return fail;
}
