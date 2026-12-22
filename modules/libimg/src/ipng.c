/* -*- Mode: C; tab-width: 4 -*-
 *
 * ipng.c --- PNG images, decoded by libpng's progressive reader
 * (modules/libpng) as the data arrives, a row at a time.
 *
 * Every PNG is expanded to 8-bit RGB, or RGBA if it has an alpha channel
 * or a tRNS chunk, and handed to il_emit_row like a JPEG's rows; RGBA
 * rows set the image's interleaved-alpha flag, and il_emit_row makes the
 * mask from the alpha (see scale.c). An interlaced image is assembled in
 * a buffer, each pass drawn blocky over the last. Shown smaller (opened
 * on its own, or sized by the page), the buffer keeps only the pixels
 * il_emit_row samples, the last source row of each output row and the
 * columns il_scale_RGB_row picks, so a 4000x3000 image opened on its own
 * needs 3 MB, not 46.
 * gAMA, sRGB, iCCP and cHRM are ignored, as are the ancillary chunks
 * libpng isn't built to read (see modules/libpng/VENDOR.txt).
 */

#include "if.h"
#include "merrors.h"
#include "png.h"

typedef struct ipng_struct {
    il_container *ic;
    png_structp png;
    png_infop info;
    uint8 *rowbuf;          /* il_emit_row's row, which it changes */
    uint8 *image;           /* if interlaced, the pixels kept, by row */
    size_t rowbytes;
    size_t channels;
    uint32 cols, lines;     /* columns and rows kept in image */
    int status;             /* libimg error to return, if not lossage */
    PRBool rows;            /* any rows drawn */
    PRBool done;            /* finished, or stopped by bad data */
} ipng_struct;

static void PNGCBAPI
ipng_error(png_structp png, png_const_charp msg)
{
    ILTRACE(1, ("il:png: %s", msg));
    (void)msg;
    png_longjmp(png, 1);
}

static void PNGCBAPI
ipng_warning(png_structp png, png_const_charp msg)
{
    (void)png;
    (void)msg;
    ILTRACE(2, ("il:png: warning: %s", msg));
}

static void PNGCBAPI
ipng_info(png_structp png, png_infop info)
{
    ipng_struct *ps = (ipng_struct *)png_get_progressive_ptr(png);
    il_container *ic = ps->ic;
    png_uint_32 width, height;
    int depth, type, interlace, status;
    size_t channels;

    png_get_IHDR(png, info, &width, &height, &depth, &type, &interlace,
                 NULL, NULL);

    /* Palette, gray below 8 bits and tRNS become 8-bit RGB(A). */
    png_set_expand(png);
    if (depth == 16)
        png_set_scale_16(png);
    if (!(type & PNG_COLOR_MASK_COLOR))
        png_set_gray_to_rgb(png);
    if (interlace != PNG_INTERLACE_NONE)
        (void)png_set_interlace_handling(png);
    png_read_update_info(png, info);

    channels = png_get_channels(png, info);
    if (channels != 3 && channels != 4)
        png_error(png, "unexpected channels");
    ps->rowbytes = (size_t)width * channels;
    ps->channels = channels;

    ic->src_header->width = width;
    ic->src_header->height = height;
    ic->image->header.is_interleaved_alpha = (channels == 4);
    if ((status = il_size(ic)) != 0) {
        ps->status = status;
        png_error(png, "il_size");
    }
    il_setup_color_space_converter(ic);

    /* Plain calloc: host DEBUG builds' XP_CALLOC asserts on anything over
       Win16's 64 KB. Sizes are at most 8000 (PNG_USER_*_MAX and
       MAX_IMAGE_*), so these can't overflow. */
    if (!(ps->rowbuf = (uint8 *)calloc(1, ps->rowbytes)))
        png_error(png, "no memory");
    if (interlace != PNG_INTERLACE_NONE) {
        NI_PixmapHeader *img = &ic->image->header;

        ps->cols = img->width < width ? img->width : width;
        ps->lines = img->height < height ? img->height : height;
        if (!(ps->image = (uint8 *)calloc(ps->lines, ps->cols * channels)))
            png_error(png, "no memory");
    }
}

/* Copy the kept columns between a whole row and a row of image: the
   ones il_scale_RGB_row and il_alpha_mask read, by the same steps. */
static void
ipng_kept_columns(ipng_struct *ps, uint8 *whole, uint8 *kept, PRBool out)
{
    uint32 width = ps->ic->src_header->width, n = 0, i;
    size_t c = ps->channels;

    for (i = 0; i < ps->cols; i++) {
        if (out)
            XP_MEMCPY(kept, whole, c);
        else
            XP_MEMCPY(whole, kept, c);
        kept += c;
        n += width;
        while (n >= ps->cols) {
            whole += c;
            n -= ps->cols;
        }
    }
}

static void PNGCBAPI
ipng_row(png_structp png, png_bytep new_row, png_uint_32 row, int pass)
{
    ipng_struct *ps = (ipng_struct *)png_get_progressive_ptr(png);
    uint8 *src = new_row;

    uint32 height = ps->ic->src_header->height;

    (void)pass;
    if (!new_row || row >= height)
        return;
    ps->rows = PR_TRUE;
    if (ps->image) {
        uint32 line = row;

        if (ps->lines < height) {
            /* Only the last source row of an output row is drawn (see
               il_emit_row), so only that one is kept. */
            line = (uint32)((uint32)row * ps->lines / height);
            if (row + 1 < height &&
                (uint32)((uint32)(row + 1) * ps->lines / height) == line)
                return;
        }
        src = ps->image + (size_t)line * ps->cols * ps->channels;
        if (ps->cols == ps->ic->src_header->width) {
            png_progressive_combine_row(png, src, new_row);
        } else {
            ipng_kept_columns(ps, ps->rowbuf, src, PR_FALSE);
            png_progressive_combine_row(png, ps->rowbuf, new_row);
            ipng_kept_columns(ps, ps->rowbuf, src, PR_TRUE);
            src = ps->rowbuf;
        }
    }
    if (src != ps->rowbuf)
        XP_MEMCPY(ps->rowbuf, src, ps->rowbytes);
    il_emit_row(ps->ic, NULL, ps->rowbuf, 0,
                (int)ps->ic->src_header->width, (int)row, 1, ilErase, 0);
}

static void PNGCBAPI
ipng_end(png_structp png, png_infop info)
{
    ipng_struct *ps = (ipng_struct *)png_get_progressive_ptr(png);

    (void)info;
    ps->done = PR_TRUE;
}

int
il_png_init(il_container *ic)
{
    NI_ColorSpace *src_color_space = ic->src_header->color_space;
    NI_RGBBits *rgb = &src_color_space->bit_alloc.rgb;
    ipng_struct *ps;

    if (!(ps = XP_NEW_ZAP(ipng_struct)))
        return FALSE;
    ps->ic = ic;
    ic->ds = ps;
    ps->png = png_create_read_struct(PNG_LIBPNG_VER_STRING, ps,
                                     ipng_error, ipng_warning);
    if (ps->png)
        ps->info = png_create_info_struct(ps->png);
    if (!ps->info) {
        il_png_abort(ic);
        return FALSE;
    }
    png_set_progressive_read_fn(ps->png, ps, ipng_info, ipng_row, ipng_end);
    /* As Chrome and Firefox do: no zlib checksum over the image data,
       which also saves the 68k a sum over every decoded byte. */
    (void)png_set_option(ps->png, PNG_IGNORE_ADLER32, PNG_OPTION_ON);

    src_color_space->type = NI_TrueColor;
    src_color_space->pixmap_depth = 24;
    rgb->red_bits = 8;
    rgb->red_shift = 16;
    rgb->green_bits = 8;
    rgb->green_shift = 8;
    rgb->blue_bits = 8;
    rgb->blue_shift = 0;
    return TRUE;
}

int
il_png_write(il_container *ic, const uint8 *buf, int32 len)
{
    ipng_struct *ps = (ipng_struct *)ic->ds;

    if (!ps)
        return MK_IMAGE_LOSSAGE;
    /* Data after IEND, or after bad data that came once rows were
       drawn, is ignored. */
    if (ps->done)
        return 0;
    if (setjmp(png_jmpbuf(ps->png))) {
        int status = ps->status ? ps->status : MK_IMAGE_LOSSAGE;

        /* Bad data partway through: keep what was drawn, as other
           browsers do. */
        if (ps->rows && !ps->status) {
            ps->done = PR_TRUE;
            return 0;
        }
        il_png_abort(ic);
        return status;
    }
    png_process_data(ps->png, ps->info, (png_bytep)buf, (size_t)len);
    return 0;
}

void
il_png_abort(il_container *ic)
{
    ipng_struct *ps = (ipng_struct *)ic->ds;

    if (!ps)
        return;
    png_destroy_read_struct(&ps->png, &ps->info, NULL);
    free(ps->rowbuf);
    free(ps->image);
    XP_FREE(ps);
    ic->ds = NULL;
}

void
il_png_complete(il_container *ic)
{
    il_png_abort(ic);
    il_image_complete(ic);
    il_frame_complete_notify(ic);
}
