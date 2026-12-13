#include <stdio.h>
#include <string.h>
#include "jpeglib.h"
#include "tjpg.h"

static void init_src(j_decompress_ptr c) { (void)c; }
static boolean fill_src(j_decompress_ptr c)
{
	static const unsigned char eoi[2] = { 0xFF, 0xD9 };
	c->src->next_input_byte = eoi;
	c->src->bytes_in_buffer = 2;
	return TRUE;
}
static void skip_src(j_decompress_ptr c, long n)
{
	c->src->next_input_byte += n;
	c->src->bytes_in_buffer -= n;
}
static void term_src(j_decompress_ptr c) { (void)c; }

int main(void)
{
	struct jpeg_decompress_struct cinfo;
	struct jpeg_error_mgr jerr;
	struct jpeg_source_mgr src;
	unsigned char row[32 * 3];
	JSAMPROW rp[1];
	unsigned char px[3][3];
	int y;

	cinfo.err = jpeg_std_error(&jerr);
	jpeg_create_decompress(&cinfo);
	src.next_input_byte = tjpg;
	src.bytes_in_buffer = sizeof(tjpg);
	src.init_source = init_src;
	src.fill_input_buffer = fill_src;
	src.skip_input_data = skip_src;
	src.resync_to_restart = jpeg_resync_to_restart;
	src.term_source = term_src;
	cinfo.src = &src;
	jpeg_read_header(&cinfo, TRUE);
	jpeg_start_decompress(&cinfo);
	printf("68k libjpeg: %ux%u, %d comps\n", (unsigned)cinfo.output_width,
		(unsigned)cinfo.output_height, cinfo.output_components);
	rp[0] = row;
	for (y = 0; y < 32; y++) {
		jpeg_read_scanlines(&cinfo, rp, 1);
		if (y == 0) memcpy(px[0], row, 3);
		if (y == 16) memcpy(px[1], row + 16 * 3, 3);
		if (y == 31) memcpy(px[2], row + 31 * 3, 3);
	}
	jpeg_finish_decompress(&cinfo);
	printf("(0,0)=%d,%d,%d\n(16,16)=%d,%d,%d\n(31,31)=%d,%d,%d\n",
		px[0][0], px[0][1], px[0][2], px[1][0], px[1][1], px[1][2],
		px[2][0], px[2][1], px[2][2]);
	printf("expect 0,2,125 / 127,129,128 / 249,248,132 (+-3)\nDONE\n");
	jpeg_destroy_decompress(&cinfo);
	/* park here so the console stays up; quit with Cmd-Option-Esc */
	for (;;) ;
	return 0;
}
