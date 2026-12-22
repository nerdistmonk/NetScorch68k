/*
 * pngref: the reference for claude/hosttest/pngexpected.txt. Decodes PNG
 * files with the system's libpng (sequential reader, the same transforms
 * as ipng.c) and prints the same lines as pnghost. They agree on every
 * image but the damaged ones whose rows pnghost keeps (see claude/test.md,
 * "pnghost"). Needs libpng-dev:
 *   gcc -O1 -o /tmp/pngref claude/tools/pngref.c -lpng -lz
 * then run it in claude/hosttest/png with the files in pngsuite and
 * crashers as arguments, as check.sh runs pnghost.
 */
#include <png.h>
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *name = strrchr(argv[i], '/'); name = name ? name + 1 : argv[i];
        FILE *f = fopen(argv[i], "rb");
        png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
        png_infop in = png_create_info_struct(p);
        unsigned char *volatile img = NULL, **volatile rows = NULL;
        if (setjmp(png_jmpbuf(p))) { printf("%s: error -277\n", name); goto next; }
#ifdef PNG_IGNORE_ADLER32
        png_set_option(p, PNG_IGNORE_ADLER32, PNG_OPTION_ON);
#endif
        png_set_user_limits(p, 8000, 8000);
        png_init_io(p, f);
        png_read_info(p, in);
        png_uint_32 w, h; int d, t, il;
        png_get_IHDR(p, in, &w, &h, &d, &t, &il, NULL, NULL);
        png_set_expand(p);
        if (d == 16) png_set_scale_16(p);
        if (!(t & PNG_COLOR_MASK_COLOR)) png_set_gray_to_rgb(p);
        png_set_interlace_handling(p);
        png_read_update_info(p, in);
        int ch = png_get_channels(p, in);
        img = malloc((size_t)w * h * ch);
        rows = malloc(h * sizeof *rows);
        for (png_uint_32 y = 0; y < h; y++) rows[y] = img + (size_t)y * w * ch;
        png_read_image(p, rows);
        unsigned char *rgba = malloc((size_t)w * h * 4);
        for (size_t k = 0; k < (size_t)w * h; k++) {
            memcpy(rgba + k * 4, img + k * ch, 3);
            rgba[k * 4 + 3] = ch == 4 ? img[k * ch + 3] : 0xff;
        }
        printf("%s: %lux%lu %s crc %08lx\n", name, (unsigned long)w, (unsigned long)h, ch == 4 ? "rgba" : "rgb",
               crc32(0, rgba, (uInt)(w * h * 4)));
        free(rgba);
    next:
        png_destroy_read_struct(&p, &in, NULL);
        free(img); free(rows); fclose(f);
    }
    return 0;
}
