/*
 * pnghost: decodes PNG files with modules/libimg/src/ipng.c and libpng as
 * the Mac build has them, standing in for the rest of libimg. Each file is
 * fed in pieces of 1, 7 and 4096 bytes and whole, as netlib might hand it
 * over; all four must give the same image. Prints, per file, the size,
 * whether it has alpha and a CRC-32 of the image (RGBA, opaque if no
 * alpha), or the error; check.sh compares that with pngexpected.txt.
 * With -s, the image is shown at WxH (as when a page sizes it, or it is
 * opened on its own), each row and column picked as scale.c picks them,
 * and the CRC is of that.
 *   pnghost [-s WxH] file.png ...
 */
#include "if.h"
#include "merrors.h"
#include "zlib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int il_debug;                   /* for ILTRACE */
static uint8 *canvas;           /* RGBA, what il_emit_row was given */
static uint32 rows;
static unsigned show_w, show_h; /* -s, else 0 */

void
XP_Trace(const char *fmt, ...)
{
    (void)fmt;
}

int
il_size(il_container *ic)
{
    uint32 w = ic->src_header->width, h = ic->src_header->height;

    if (w == 0 || h == 0 || w > MAX_IMAGE_WIDTH || h > MAX_IMAGE_HEIGHT)
        return MK_IMAGE_LOSSAGE;
    if (show_w) {
        w = show_w;
        h = show_h;
    }
    ic->image->header.width = w;
    ic->image->header.height = h;
    free(canvas);
    canvas = calloc((size_t)w * h, 4);
    return canvas ? 0 : MK_IMAGE_LOSSAGE;
}

PRBool
il_setup_color_space_converter(il_container *ic)
{
    (void)ic;
    return PR_TRUE;
}

void
il_emit_row(il_container *ic, uint8 *cbuf, uint8 *rgbbuf, int x, int len,
            int row, int dup, il_draw_mode mode, int pass)
{
    int alpha = ic->image->header.is_interleaved_alpha;
    uint32 sw = ic->src_header->width, sh = ic->src_header->height;
    uint32 dw = ic->image->header.width, dh = ic->image->header.height;
    uint32 d0, d1, d, j;

    (void)mode;
    (void)pass;
    if (cbuf || dup != 1 || x != 0 || row < 0 ||
        (uint32)row >= ic->src_header->height ||
        (uint32)len != ic->src_header->width) {
        printf("bad il_emit_row call: row %d x %d len %d dup %d\n",
               row, x, len, dup);
        exit(1);
    }
    /* As scale.c: a source row is drawn over output rows d0 to d1 - 1;
       one sharing its output row with the next isn't drawn, unless it is
       the last. Output column j is source column j * sw / dw. */
    d0 = (uint32)row * dh / sh;
    d1 = (uint32)(row + 1) * dh / sh;
    if (d0 == d1 && (uint32)row == sh - 1)
        d1 = d0 + 1;
    for (d = d0; d < d1 && d < dh; d++)
        for (j = 0; j < dw; j++) {
            uint8 *o = canvas + ((size_t)d * dw + j) * 4;
            uint8 *p = rgbbuf + (size_t)j * sw / dw * (alpha ? 4 : 3);

            o[0] = p[0];
            o[1] = p[1];
            o[2] = p[2];
            o[3] = alpha ? p[3] : 0xff;
        }
    /* The real il_emit_row rewrites the row in place. */
    memset(rgbbuf, 0x5a, (size_t)(alpha ? 4 : 3) * len);
    rows++;
}

void
il_image_complete(il_container *ic)
{
    (void)ic;
}

void
il_frame_complete_notify(il_container *ic)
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
    long off;
    int status = 0;

    memset(&cs, 0, sizeof cs);
    memset(&src, 0, sizeof src);
    memset(&image, 0, sizeof image);
    memset(&ic, 0, sizeof ic);
    src.color_space = &cs;
    ic.src_header = &src;
    ic.image = &image;
    free(canvas);
    canvas = NULL;
    rows = 0;

    if (!il_png_init(&ic)) {
        snprintf(out, outlen, "init failed");
        return;
    }
    for (off = 0; off < len && status >= 0; off += step) {
        long n = len - off < step ? len - off : step;

        if (!ic.ds) {
            status = MK_IMAGE_LOSSAGE;
            break;
        }
        status = il_png_write(&ic, buf + off, (int32)n);
    }
    if (status < 0) {
        if (ic.ds) {
            snprintf(out, outlen, "error %d left the decoder", status);
            il_png_abort(&ic);
        } else
            snprintf(out, outlen, "error %d", status);
        return;
    }
    il_png_complete(&ic);
    if (ic.ds) {
        snprintf(out, outlen, "complete left the decoder");
        return;
    }
    if (!canvas) {
        snprintf(out, outlen, "no image");
        return;
    }
    snprintf(out, outlen, "%lux%lu %s crc %08lx%s",
             (unsigned long)src.width, (unsigned long)src.height,
             image.header.is_interleaved_alpha ? "rgba" : "rgb",
             crc32(0, canvas, (uInt)(image.header.width *
                                     image.header.height * 4)),
             rows ? "" : " no rows");
}

int
main(int argc, char **argv)
{
    static const long steps[] = { 1, 7, 4096 };
    int i = 1, fail = 0;

    if (argc > 2 && !strcmp(argv[1], "-s")) {
        if (sscanf(argv[2], "%ux%u", &show_w, &show_h) != 2 || !show_w ||
            !show_h) {
            printf("bad -s %s\n", argv[2]);
            return 2;
        }
        i = 3;
    }
    for (; i < argc; i++) {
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
