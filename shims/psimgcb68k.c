/* The PostScript printing image callbacks (lib/xlate) drag in the whole
 * print translator, which this port does not use. The Image Library still
 * links against them, so they are no-ops here. */

#define JMC_INIT_PSIMGCB_ID
#include "libimg.h"
#include "il_util.h"
#include "MPSIMGCB.h"

JMC_PUBLIC_API(void)
_PSIMGCB_init(struct PSIMGCB * /*self*/, JMCException ** /*exception*/)
{
}

JMC_PUBLIC_API(void *)
_PSIMGCB_getBackwardCompatibleInterface(struct PSIMGCB * /*self*/,
					const JMCInterfaceID * /*iid*/,
					JMCException ** /*exception*/)
{
	return NULL;
}

JMC_PUBLIC_API(void)
_PSIMGCB_NewPixmap(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, jint /*width*/,
		   jint /*height*/, IL_Pixmap * /*image*/, IL_Pixmap * /*mask*/)
{
}

JMC_PUBLIC_API(void)
_PSIMGCB_UpdatePixmap(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, IL_Pixmap * /*pixmap*/,
		      jint /*x_offset*/, jint /*y_offset*/, jint /*width*/, jint /*height*/)
{
}

JMC_PUBLIC_API(void)
_PSIMGCB_ControlPixmapBits(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/,
			   IL_Pixmap * /*pixmap*/, IL_PixmapControl /*message*/)
{
}

JMC_PUBLIC_API(void)
_PSIMGCB_DestroyPixmap(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, IL_Pixmap * /*pixmap*/)
{
}

JMC_PUBLIC_API(void)
_PSIMGCB_DisplayPixmap(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, IL_Pixmap * /*image*/,
		       IL_Pixmap * /*mask*/, jint /*x*/, jint /*y*/, jint /*x_offset*/,
		       jint /*y_offset*/, jint /*width*/, jint /*height*/, jint /*req_w*/,
		       jint /*req_h*/)
{
}

JMC_PUBLIC_API(void)
_PSIMGCB_GetIconDimensions(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, int *width,
			   int *height, jint /*icon_number*/)
{
	*width = 0;
	*height = 0;
}

JMC_PUBLIC_API(void)
_PSIMGCB_DisplayIcon(PSIMGCB * /*img_cb*/, jint /*op*/, void * /*dpy_cx*/, jint /*x*/, jint /*y*/,
		     jint /*icon_number*/)
{
}
