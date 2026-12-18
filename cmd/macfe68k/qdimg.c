/* QuickDraw display front end for the Image Library (the IMGCB callbacks).
 *
 * The front end must create its image display context with a 16-bit direct
 * (1-5-5-5) true-colour colorspace; pixmaps then match QuickDraw's 16-bit
 * format and CopyBits does the conversion to the screen depth. Scaling is not
 * handled here, so the Image Library scales into the destination size.
 * Transparency masks are 1 bit per pixel with 1 meaning opaque, which is what
 * CopyMask expects. */

#define JMC_INIT_IMGCB_ID
#include "libimg.h"
#include "il_util.h"
#include "MIMGCB.h"
#include "structs.h"
#include "qdfe.h"
#include "il_icons.h"
#include <stdlib.h>
#include <string.h>
#include <Quickdraw.h>
#include <Icons.h>

#define ROUNDUP4(n) (((n) + 3) & ~3)

static long image_row_bytes(const IL_Pixmap *p, long width)
{
	return ROUNDUP4((width * p->header.color_space->pixmap_depth + 7) / 8);
}

JMC_PUBLIC_API(void)
_IMGCB_init(struct IMGCB * /*self*/, JMCException ** /*exception*/)
{
}

JMC_PUBLIC_API(void *)
_IMGCB_getBackwardCompatibleInterface(struct IMGCB * /*self*/,
				      const JMCInterfaceID * /*iid*/,
				      JMCException ** /*exception*/)
{
	return NULL;
}

JMC_PUBLIC_API(void)
_IMGCB_NewPixmap(IMGCB * /*img_cb*/, jint /*op*/, void *dpy_cx, jint width, jint height,
		 IL_Pixmap *image, IL_Pixmap *mask)
{
	IL_ColorSpace *display = ((MWContext *)dpy_cx)->color_space;

	/* The Image Library starts the image in the source's own colorspace
	 * and picks its pixel converter after this call, so switching to the
	 * display colorspace here makes it decode straight into 16-bit pixels. */
	if (display && image->header.color_space != display) {
		IL_ReleaseColorSpace(image->header.color_space);
		image->header.color_space = display;
		IL_AddRefToColorSpace(display);
	}

	/* No scaling support: the pixmaps take the target size. */
	image->header.width = width;
	image->header.height = height;
	image->header.widthBytes = image_row_bytes(image, width);
	image->bits = calloc(image->header.widthBytes * height, 1);

	if (mask) {
		mask->header.width = width;
		mask->header.height = height;
		mask->header.widthBytes = ROUNDUP4((width + 7) / 8);
		mask->bits = calloc(mask->header.widthBytes * height, 1);
	}
}

JMC_PUBLIC_API(void)
_IMGCB_UpdatePixmap(IMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, IL_Pixmap * /*pixmap*/,
		    jint /*x_offset*/, jint /*y_offset*/, jint /*width*/, jint /*height*/)
{
}

JMC_PUBLIC_API(void)
_IMGCB_ControlPixmapBits(IMGCB * /*img_cb*/, jint /*op*/, void *dpy_cx,
			 IL_Pixmap * /*pixmap*/, IL_PixmapControl message)
{
	/* Without a compositor, layout draws images only when the page is
	 * repainted, so repaint once an image has finished decoding. */
	if (message == IL_RELEASE_BITS)
		qdfe_invalidate((MWContext *)dpy_cx);
}

JMC_PUBLIC_API(void)
_IMGCB_DestroyPixmap(IMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, IL_Pixmap *pixmap)
{
	free(pixmap->bits);
	pixmap->bits = NULL;
}

static const BitMap *current_dest(void)
{
	GrafPtr port;

	GetPort(&port);
	if (port->portBits.rowBytes & 0xC000)
		return (const BitMap *)*((CGrafPtr)port)->portPixMap;
	return &port->portBits;
}

JMC_PUBLIC_API(void)
_IMGCB_DisplayPixmap(IMGCB * /*img_cb*/, jint /*op*/, void *dpy_cx, IL_Pixmap *image,
		     IL_Pixmap *mask, jint x, jint y, jint x_offset,
		     jint y_offset, jint width, jint height, jint /*req_w*/,
		     jint /*req_h*/)
{
	long img_w = image->header.width, img_h = image->header.height;
	const NI_ColorSpace *cs = image->header.color_space;
	const BitMap *dst;
	PixMap src;
	BitMap msk;
	long dy;
	int dither;

	if (!image->bits || img_w <= 0 || img_h <= 0 || cs->pixmap_depth != 16)
		return;

	memset(&src, 0, sizeof src);
	src.baseAddr = (Ptr)image->bits;
	src.rowBytes = (short)(image->header.widthBytes | 0x8000);
	SetRect(&src.bounds, 0, 0, (short)img_w, (short)img_h);
	src.hRes = src.vRes = 0x00480000;
	src.pixelType = RGBDirect;
	src.pixelSize = 16;
	src.cmpCount = 3;
	src.cmpSize = 5;

	if (mask && mask->bits) {
		memset(&msk, 0, sizeof msk);
		msk.baseAddr = (Ptr)mask->bits;
		msk.rowBytes = (short)mask->header.widthBytes;
		SetRect(&msk.bounds, 0, 0, (short)img_w, (short)img_h);
	} else
		mask = NULL;

	qdfe_use_port((MWContext *)dpy_cx);
	dst = current_dest();
	/* Below 256 colours a plain copy maps each pixel to the nearest colour,
	 * which in black and white is almost always black. */
	dither = qdfe_depth() < 8;

	/* (x, y) is the image's origin and (x_offset, y_offset) the start of
	 * the area to draw, within the image. The area may be larger than the
	 * image, in which case it is tiled. */
	x += x_offset;
	y += y_offset;
	for (dy = 0; dy < height;) {
		long sy = (y_offset + dy) % img_h;
		long h = img_h - sy;
		long dx;

		if (h > height - dy)
			h = height - dy;
		for (dx = 0; dx < width;) {
			long sx = (x_offset + dx) % img_w;
			long w = img_w - sx;
			Rect from, to;

			if (w > width - dx)
				w = width - dx;
			SetRect(&from, (short)sx, (short)sy, (short)(sx + w), (short)(sy + h));
			SetRect(&to, (short)(x + dx), (short)(y + dy), (short)(x + dx + w),
				(short)(y + dy + h));
			if (mask && dither)
				CopyDeepMask((BitMap *)&src, &msk, dst, &from, &from, &to,
					     srcCopy + ditherCopy, NULL);
			else if (mask)
				CopyMask((BitMap *)&src, &msk, dst, &from, &from, &to);
			else
				CopyBits((BitMap *)&src, dst, &from, &to,
					 dither ? srcCopy + ditherCopy : srcCopy, NULL);
			dx += w;
		}
		dy += h;
	}
}

/* The gopher icons, used for directory listings, are drawn with the system's
 * generic folder and document icons. The icons for images that can't be
 * shown (delayed, not found, broken, insecure) are Netscape's 'cicn's,
 * numbered 300 + the icon number as in its Mac front end (imgicons.r). Other
 * icons (news, editor, security advisor) aren't used by the browser and
 * draw nothing, but still take 16x16: layout waits for the size of a 0x0
 * image, so an icon with no size stops the page laying out past it. */
#define SMALL_ICON_SIZE 16
#define IMAGE_ICON_OFFSET 300

static CIconHandle image_icons[IL_IMAGE_LAST - IL_IMAGE_FIRST + 1];

static int is_gopher_icon(jint icon_number)
{
	return icon_number >= IL_GOPHER_FIRST && icon_number <= IL_GOPHER_LAST;
}

/* Loaded once and kept: there are only four, of about 1.5K each. */
static CIconHandle image_icon(jint icon_number)
{
	CIconHandle *slot;

	/* As in Netscape's front end, an embed that can't be shown gets the
	 * broken image icon. */
	if (icon_number == IL_IMAGE_EMBED)
		icon_number = IL_IMAGE_BAD_DATA;
	if (icon_number < IL_IMAGE_FIRST || icon_number > IL_IMAGE_LAST)
		return NULL;
	slot = &image_icons[icon_number - IL_IMAGE_FIRST];
	if (!*slot)
		*slot = GetCIcon((short)(IMAGE_ICON_OFFSET + icon_number));
	return *slot;
}

JMC_PUBLIC_API(void)
_IMGCB_GetIconDimensions(IMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, int *width,
			 int *height, jint icon_number)
{
	CIconHandle ic = image_icon(icon_number);

	if (ic) {
		const Rect *b = &(*ic)->iconPMap.bounds;

		*width = b->right - b->left;
		*height = b->bottom - b->top;
	} else {
		*width = SMALL_ICON_SIZE;
		*height = SMALL_ICON_SIZE;
	}
}

JMC_PUBLIC_API(void)
_IMGCB_DisplayIcon(IMGCB * /*img_cb*/, jint /*op*/, void *dpy_cx, jint x, jint y,
		   jint icon_number)
{
	CIconHandle ic = image_icon(icon_number);
	Rect r;

	qdfe_use_port((MWContext *)dpy_cx);
	if (ic) {
		const Rect *b = &(*ic)->iconPMap.bounds;

		SetRect(&r, (short)x, (short)y, (short)(x + b->right - b->left),
			(short)(y + b->bottom - b->top));
		PlotCIcon(&r, ic);
	} else if (is_gopher_icon(icon_number)) {
		SetRect(&r, (short)x, (short)y, (short)(x + SMALL_ICON_SIZE),
			(short)(y + SMALL_ICON_SIZE));
		PlotIconID(&r, kAlignNone, kTransformNone,
			   icon_number == IL_GOPHER_FOLDER ? kGenericFolderIconResource
							   : kGenericDocumentIconResource);
	}
}
