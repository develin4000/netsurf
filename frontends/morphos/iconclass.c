/*
 * Copyright 2009 Ilkka Lehtoranta <ilkleht@isoveli.org>
 * Copyright 2026 The NetSurf MorphOS port contributors
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <cybergraphx/cybergraphics.h>
#include <proto/cybergraphics.h>
#include <proto/utility.h>

#include "morphos/iconclass.h"
#include "morphos/muiutil.h"

/* private attributes, only for OM_NEW */
#define MA_Image	(TAG_USER | 0x4e530010)
#define MA_Disabled	(TAG_USER | 0x4e530011)

struct class_data {
	const struct ns_image *image, *disabled;
};

static struct MUI_CustomClass *icon_class;

static ULONG icon_draw(struct IClass *cl, Object *obj, struct MUIP_Draw *msg)
{
	struct class_data *d = INST_DATA(cl, obj);
	const struct ns_image *im;

	/* the frame and the background */
	DoSuperMethodA(cl, obj, (Msg)msg);
	if (!(msg->flags & MADF_DRAWOBJECT)) {
		return 0;
	}
	im = ns_getv(obj, MUIA_Disabled) ? d->disabled : d->image;
	WritePixelArrayAlpha((APTR)im->pixels, 0, 0,
			im->width * sizeof(uint32_t), _rp(obj),
			_mleft(obj) + (_mwidth(obj) - im->width) / 2,
			_mtop(obj) + (_mheight(obj) - im->height) / 2,
			im->width, im->height, 0xffffffff);
	return 0;
}

static ULONG icon_dispatch(struct IClass *cl, Object *obj, Msg msg);
NS_DISPATCHER(icon_dispatch);

static ULONG icon_dispatch(struct IClass *cl, Object *obj, Msg msg)
{
	switch (msg->MethodID) {
	case OM_NEW: {
		struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;

		obj = (Object *)DoSuperMethodA(cl, obj, msg);
		if (obj != NULL) {
			struct class_data *d = INST_DATA(cl, obj);

			d->image = (const struct ns_image *)
					GetTagData(MA_Image, 0, tags);
			d->disabled = (const struct ns_image *)
					GetTagData(MA_Disabled, 0, tags);
		}
		return (ULONG)obj;
	}
	case MUIM_AskMinMax: {
		struct class_data *d = INST_DATA(cl, obj);
		struct MUI_MinMax *mm;

		DoSuperMethodA(cl, obj, msg);
		mm = ((struct MUIP_AskMinMax *)msg)->MinMaxInfo;
		mm->MinWidth += d->image->width;
		mm->DefWidth += d->image->width;
		mm->MaxWidth += d->image->width;
		mm->MinHeight += d->image->height;
		mm->DefHeight += d->image->height;
		mm->MaxHeight += d->image->height;
		return 0;
	}
	case MUIM_Draw:
		return icon_draw(cl, obj, (struct MUIP_Draw *)msg);
	}
	return DoSuperMethodA(cl, obj, msg);
}

bool ns_icon_class_init(void)
{
	icon_class = MUI_CreateCustomClass(NULL, (char *)MUIC_Area, NULL,
			sizeof(struct class_data), &icon_dispatch_gate);
	return icon_class != NULL;
}

void ns_icon_class_fini(void)
{
	if (icon_class != NULL) {
		MUI_DeleteCustomClass(icon_class);
		icon_class = NULL;
	}
}

Object *ns_icon_button(enum ns_icon icon, const char *help)
{
	return NewObject(icon_class->mcc_Class, NULL,
			MA_Image, (ULONG)&ns_icon_images[icon][0],
			MA_Disabled, (ULONG)&ns_icon_images[icon][1],
			MUIA_Frame, MUIV_Frame_ImageButton,
			MUIA_Background, MUII_ButtonBack,
			MUIA_InputMode, MUIV_InputMode_RelVerify,
			help ? MUIA_ShortHelp : TAG_IGNORE, (ULONG)help,
			TAG_DONE);
}

Object *ns_picture(const struct ns_image *image)
{
	return NewObject(icon_class->mcc_Class, NULL,
			MA_Image, (ULONG)image,
			MA_Disabled, (ULONG)image,
			TAG_DONE);
}

Object *ns_throbber(void)
{
	return ns_picture(&ns_throbber_images[0]);
}

void ns_throbber_set_frame(Object *obj, int frame)
{
	struct class_data *d = INST_DATA(icon_class->mcc_Class, obj);

	d->image = &ns_throbber_images[frame];
	/* does nothing unless the object is visible */
	MUI_Redraw(obj, MADF_DRAWOBJECT);
}
