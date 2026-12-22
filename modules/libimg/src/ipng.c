/* -*- Mode: C; tab-width: 4 -*-
 *
 * ipng.c --- PNG images, decoded by libpng's progressive reader
 * (modules/libpng) as the data arrives, a row at a time.
 *
 * Every PNG is expanded to 8-bit RGB, or RGBA if it has an alpha channel
 * or a tRNS chunk, and handed to il_emit_row like a JPEG's rows; RGBA
 * rows set the image's interleaved-alpha flag, and il_emit_row makes the
 * mask from the alpha (see scale.c). An interlaced image is assembled in
 * a buffer of the whole image, each pass drawn blocky over the last.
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
    uint8 *image;           /* the whole image, if interlaced */
    size_t rowbytes;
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

    ic->src_header->width = width;
    ic->src_header->height = height;
    ic->image->header.is_interleaved_alpha = (channels == 4);
    if ((status = il_size(ic)) != 0) {
        ps->status = status;
        png_error(png, "il_size");
    }
    il_setup_color_space_converter(ic);

    if (!(ps->rowbuf = (uint8 *)XP_ALLOC(ps->rowbytes)))
        png_error(png, "no memory");
    /* width and height are at most 8000 (PNG_USER_*_MAX), so this can't
       overflow. Plain calloc: host DEBUG builds' XP_CALLOC asserts on
       anything over Win16's 64 KB. */
    if (interlace != PNG_INTERLACE_NONE &&
        !(ps->image = (uint8 *)calloc(height, ps->rowbytes)))
        png_error(png, "no memory");
}

static void PNGCBAPI
ipng_row(png_structp png, png_bytep new_row, png_uint_32 row, int pass)
{
    ipng_struct *ps = (ipng_struct *)png_get_progressive_ptr(png);
    uint8 *src = new_row;

    (void)pass;
    if (!new_row || row >= ps->ic->src_header->height)
        return;
    if (ps->image) {
        src = ps->image + (size_t)row * ps->rowbytes;
        png_progressive_combine_row(png, src, new_row);
    }
    XP_MEMCPY(ps->rowbuf, src, ps->rowbytes);
    il_emit_row(ps->ic, NULL, ps->rowbuf, 0,
                (int)ps->ic->src_header->width, (int)row, 1, ilErase, 0);
    ps->rows = PR_TRUE;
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
    if (ps->rowbuf)
        XP_FREE(ps->rowbuf);
    if (ps->image)
        XP_FREE(ps->image);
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
