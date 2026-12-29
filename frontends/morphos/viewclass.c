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

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <graphics/gfx.h>
#include <intuition/intuimessageclass.h>
#include <intuition/pointerclass.h>
#include <proto/graphics.h>
#include <proto/utility.h>

#include <nsutils/time.h>

#include "utils/utils.h"
#include "utils/errors.h"
#include "netsurf/keypress.h"
#include "netsurf/plotters.h"
#include "netsurf/plot_style.h"

#include "morphos/plotters.h"
#include "morphos/viewclass.h"

#define MA_View (TAG_USER | 0x7ace0001)	/* I.. struct ns_view * */

#define DRAG_THRESHOLD 5
#define MULTI_CLICK_MS 500
#define WHEEL_STEP 80
#define KEY_STEP 40

struct class_data {
	struct ns_view *view;
};

static struct MUI_CustomClass *view_class;
static struct ns_view *views;

static void bars_update(struct ns_view *v)
{
	SetAttrs(v->hbar, MUIA_Prop_Entries, max(v->cwidth, 1),
			MUIA_Prop_Visible, max(v->width, 1),
			MUIA_Prop_First, v->sx, TAG_DONE);
	SetAttrs(v->vbar, MUIA_Prop_Entries, max(v->cheight, 1),
			MUIA_Prop_Visible, max(v->height, 1),
			MUIA_Prop_First, v->sy, TAG_DONE);
}

/* add to the dirty area, view coordinates */
static void add_dirty(struct ns_view *v, int x0, int y0, int x1, int y1)
{
	x0 = max(x0, 0);
	y0 = max(y0, 0);
	x1 = min(x1, v->width);
	y1 = min(y1, v->height);
	if (x0 >= x1 || y0 >= y1) {
		return;
	}
	if (v->redraw) {
		x0 = min(x0, v->dirty.x0);
		y0 = min(y0, v->dirty.y0);
		x1 = max(x1, v->dirty.x1);
		y1 = max(y1, v->dirty.y1);
	}
	v->dirty.x0 = x0;
	v->dirty.y0 = y0;
	v->dirty.x1 = x1;
	v->dirty.y1 = y1;
	v->redraw = true;
}

void ns_view_invalidate(struct ns_view *v, const struct rect *r)
{
	if (r == NULL) {
		add_dirty(v, 0, 0, v->width, v->height);
	} else {
		add_dirty(v, r->x0 - v->sx, r->y0 - v->sy,
				r->x1 - v->sx, r->y1 - v->sy);
	}
}

void ns_view_scroll_to(struct ns_view *v, int x, int y)
{
	int dx, dy;

	x = max(min(x, v->cwidth - v->width), 0);
	y = max(min(y, v->cheight - v->height), 0);
	dx = x - v->sx;
	dy = y - v->sy;
	if (dx == 0 && dy == 0) {
		return;
	}
	v->sx = x;
	v->sy = y;

	if (v->renderer == NULL || v->in_draw ||
	    v->renderer->width != v->width ||
	    v->renderer->height != v->height ||
	    abs(dx) >= v->width || abs(dy) >= v->height) {
		add_dirty(v, 0, 0, v->width, v->height);
	} else {
		/* keep what stays visible, only draw what comes into view */
		int w = v->width - abs(dx), h = v->height - abs(dy);

		BltBitMap(v->renderer->bm, max(dx, 0), max(dy, 0),
				v->renderer->bm, max(-dx, 0), max(-dy, 0),
				w, h, 0xc0, 0xff, NULL);
		WaitBlit();
		if (v->redraw) {
			struct rect d = v->dirty;

			/* outstanding areas have moved as well */
			v->redraw = false;
			add_dirty(v, d.x0 - dx, d.y0 - dy,
					d.x1 - dx, d.y1 - dy);
		}
		if (dy > 0) {
			add_dirty(v, 0, h, v->width, v->height);
		} else if (dy < 0) {
			add_dirty(v, 0, 0, v->width, -dy);
		}
		if (dx > 0) {
			add_dirty(v, w, 0, v->width, v->height);
		} else if (dx < 0) {
			add_dirty(v, 0, 0, -dx, v->height);
		}
		v->reblit = true;
	}
	/* notifications caused by this find nothing left to do */
	SetAttrs(v->hbar, MUIA_Prop_First, x, TAG_DONE);
	SetAttrs(v->vbar, MUIA_Prop_First, y, TAG_DONE);
}

void ns_view_reveal(struct ns_view *v, const struct rect *r)
{
	int x = v->sx, y = v->sy;

	if (r->x1 > x + v->width) {
		x = r->x1 - v->width;
	}
	if (r->x0 < x) {
		x = r->x0;
	}
	if (r->y1 > y + v->height) {
		y = r->y1 - v->height;
	}
	if (r->y0 < y) {
		y = r->y0;
	}
	ns_view_scroll_to(v, x, y);
}

void ns_view_set_extent(struct ns_view *v, int width, int height)
{
	if (width == v->cwidth && height == v->cheight) {
		return;
	}
	v->cwidth = width;
	v->cheight = height;
	/* stay inside the new size */
	ns_view_scroll_to(v, v->sx, v->sy);
	bars_update(v);
}

static void caret_damage(struct ns_view *v)
{
	struct rect r = {
		v->caret_x, v->caret_y,
		v->caret_x + 1, v->caret_y + v->caret_h
	};

	if (v->caret) {
		ns_view_invalidate(v, &r);
	}
}

void ns_view_set_caret(struct ns_view *v, int x, int y, int height)
{
	if (v->caret && v->caret_x == x && v->caret_y == y &&
	    v->caret_h == height) {
		return;
	}
	caret_damage(v);
	v->caret = true;
	v->caret_x = x;
	v->caret_y = y;
	v->caret_h = height;
	caret_damage(v);
}

void ns_view_remove_caret(struct ns_view *v)
{
	caret_damage(v);
	v->caret = false;
}

static void pointer_apply(struct ns_view *v)
{
	if (v->shown) {
		SetAttrs((Object *)_window(v->area), WA_PointerType,
				v->inside ? v->pointer : POINTERTYPE_NORMAL,
				TAG_DONE);
	}
}

void ns_view_set_pointer(struct ns_view *v, enum gui_pointer_shape shape)
{
	ULONG type;

	switch (shape) {
	case GUI_POINTER_POINT:
		type = POINTERTYPE_SELECTLINK;
		break;
	case GUI_POINTER_CARET:
		type = POINTERTYPE_SELECTTEXT;
		break;
	case GUI_POINTER_MENU:
		type = POINTERTYPE_ALTERNATIVECHOICE;
		break;
	case GUI_POINTER_UP:
	case GUI_POINTER_DOWN:
		type = POINTERTYPE_VERTICALRESIZE;
		break;
	case GUI_POINTER_LEFT:
	case GUI_POINTER_RIGHT:
		type = POINTERTYPE_HORIZONTALRESIZE;
		break;
	case GUI_POINTER_LU:
	case GUI_POINTER_RD:
		type = POINTERTYPE_DIAGONALRESIZE1;
		break;
	case GUI_POINTER_RU:
	case GUI_POINTER_LD:
		type = POINTERTYPE_DIAGONALRESIZE2;
		break;
	case GUI_POINTER_CROSS:
		type = POINTERTYPE_AIMING;
		break;
	case GUI_POINTER_MOVE:
		type = POINTERTYPE_MOVE;
		break;
	case GUI_POINTER_WAIT:
		type = POINTERTYPE_BUSY;
		break;
	case GUI_POINTER_HELP:
		type = POINTERTYPE_HELP;
		break;
	case GUI_POINTER_NO_DROP:
	case GUI_POINTER_NOT_ALLOWED:
		type = POINTERTYPE_NOTAVAILABLE;
		break;
	case GUI_POINTER_PROGRESS:
		type = POINTERTYPE_WORKING;
		break;
	default:
		type = POINTERTYPE_NORMAL;
		break;
	}
	if (type != v->pointer) {
		v->pointer = type;
		pointer_apply(v);
	}
}

void ns_view_activate(struct ns_view *v)
{
	Object *win = (Object *)ns_getv(v->area, MUIA_WindowObject);

	if (win != NULL) {
		/* MUI would draw a border around the page if it was the
		 * active object, see has_keyboard()
		 */
		set(win, MUIA_Window_ActiveObject,
				MUIV_Window_ActiveObject_None);
	}
}

void ns_view_flush(void)
{
	struct ns_view *v;

	for (v = views; v != NULL; v = v->next) {
		if (v->shown && v->ops != NULL && (v->redraw || v->reblit)) {
			MUI_Redraw(v->area, MADF_DRAWUPDATE);
		}
	}
}

/* bring the offscreen bitmap up to date, returns the area that changed */
static bool render(struct ns_view *v, struct rect *area)
{
	struct redraw_context ctx = {
		.interactive = true,
		.background_images = true,
		.plot = &ns_plotters,
	};
	struct rect clip;

	if (v->renderer != NULL && (v->renderer->width != v->width ||
				    v->renderer->height != v->height)) {
		ns_renderer_destroy(v->renderer);
		v->renderer = NULL;
	}
	if (v->renderer == NULL) {
		v->renderer = ns_renderer_create(v->width, v->height,
				_screen(v->area)->RastPort.BitMap);
		if (v->renderer == NULL) {
			return false;
		}
		add_dirty(v, 0, 0, v->width, v->height);
	}
	if (!v->redraw || v->ops == NULL) {
		memset(area, 0, sizeof(*area));
		return true;
	}

	/* the core may invalidate more while drawing */
	*area = v->dirty;
	v->redraw = false;

	ctx.priv = v->renderer;
	v->renderer->ox = -v->sx;
	v->renderer->oy = -v->sy;
	clip.x0 = area->x0 + v->sx;
	clip.y0 = area->y0 + v->sy;
	clip.x1 = area->x1 + v->sx;
	clip.y1 = area->y1 + v->sy;

	v->in_draw = true;
	ns_plotters.clip(&ctx, &clip);
	v->ops->redraw(v->pw, &clip, &ctx);
	if (v->caret) {
		struct rect r = {
			v->caret_x, v->caret_y,
			v->caret_x + 1, v->caret_y + v->caret_h
		};
		plot_style_t style = {
			.stroke_type = PLOT_OP_TYPE_NONE,
			.fill_type = PLOT_OP_TYPE_SOLID,
			.fill_colour = 0x0000ff,
		};

		ns_plotters.clip(&ctx, &clip);
		ns_plotters.rectangle(&ctx, &style, &r);
	}
	v->in_draw = false;
	return true;
}

static ULONG view_draw(struct IClass *cl, Object *obj, struct MUIP_Draw *msg)
{
	struct ns_view *v = ((struct class_data *)INST_DATA(cl, obj))->view;
	struct rect r;

	DoSuperMethodA(cl, obj, (Msg)msg);
	if (!(msg->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) ||
	    v->width <= 0 || v->height <= 0 || v->in_draw) {
		return 0;
	}

	if (!render(v, &r)) {
		return 0;
	}
	if ((msg->flags & MADF_DRAWOBJECT) || v->reblit) {
		r.x0 = r.y0 = 0;
		r.x1 = v->width;
		r.y1 = v->height;
		v->reblit = false;
	}
	if (r.x0 < r.x1 && r.y0 < r.y1) {
		BltBitMapRastPort(v->renderer->bm, r.x0, r.y0, _rp(obj),
				_mleft(obj) + r.x0, _mtop(obj) + r.y0,
				r.x1 - r.x0, r.y1 - r.y0, 0xc0);
	}
	return 0;
}

static ULONG view_show(struct IClass *cl, Object *obj, Msg msg)
{
	struct ns_view *v = ((struct class_data *)INST_DATA(cl, obj))->view;
	int w, h;

	if (!DoSuperMethodA(cl, obj, msg)) {
		return FALSE;
	}
	v->shown = true;
	w = _mwidth(obj);
	h = _mheight(obj);
	if (w != v->width || h != v->height) {
		v->width = w;
		v->height = h;
		if (v->ops != NULL && v->ops->resize != NULL) {
			v->ops->resize(v->pw, w, h);
		}
		ns_view_scroll_to(v, v->sx, v->sy);
		bars_update(v);
	}
	add_dirty(v, 0, 0, w, h);

	v->ehnode.ehn_Object = obj;
	v->ehnode.ehn_Class = cl;
	v->ehnode.ehn_Flags = MUI_EHF_GUIMODE;
	v->ehnode.ehn_Priority = 0;
	v->ehnode.ehn_Events = IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS |
			IDCMP_MOUSEMOVE;
	DoMethod(_win(obj), MUIM_Window_AddEventHandler, (ULONG)&v->ehnode);
	return TRUE;
}

static ULONG view_hide(struct IClass *cl, Object *obj, Msg msg)
{
	struct ns_view *v = ((struct class_data *)INST_DATA(cl, obj))->view;

	DoMethod(_win(obj), MUIM_Window_RemEventHandler, (ULONG)&v->ehnode);
	if (v->inside) {
		v->inside = false;
		pointer_apply(v);
	}
	v->shown = false;
	v->button = 0;
	v->dragging = false;
	/* tabs in the background should not hold on to big bitmaps */
	if (v->renderer != NULL) {
		ns_renderer_destroy(v->renderer);
		v->renderer = NULL;
	}
	return DoSuperMethodA(cl, obj, msg);
}

static browser_mouse_state modifiers(UWORD qualifier)
{
	browser_mouse_state state = 0;

	if (qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) {
		state |= BROWSER_MOUSE_MOD_1;
	}
	if (qualifier & IEQUALIFIER_CONTROL) {
		state |= BROWSER_MOUSE_MOD_2;
	}
	if (qualifier & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) {
		state |= BROWSER_MOUSE_MOD_3;
	}
	return state;
}

static uint32_t translate_key(struct IntuiMessage *imsg)
{
	bool shift = imsg->Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT);
	bool ctrl = imsg->Qualifier & IEQUALIFIER_CONTROL;

	switch (imsg->Code) {
	case RAWKEY_UP:
		return ctrl ? NS_KEY_TEXT_START :
				shift ? NS_KEY_PAGE_UP : NS_KEY_UP;
	case RAWKEY_DOWN:
		return ctrl ? NS_KEY_TEXT_END :
				shift ? NS_KEY_PAGE_DOWN : NS_KEY_DOWN;
	case RAWKEY_LEFT:
		return ctrl ? NS_KEY_LINE_START :
				shift ? NS_KEY_WORD_LEFT : NS_KEY_LEFT;
	case RAWKEY_RIGHT:
		return ctrl ? NS_KEY_LINE_END :
				shift ? NS_KEY_WORD_RIGHT : NS_KEY_RIGHT;
	case RAWKEY_HOME:
		return ctrl ? NS_KEY_TEXT_START : NS_KEY_LINE_START;
	case RAWKEY_END:
		return ctrl ? NS_KEY_TEXT_END : NS_KEY_LINE_END;
	case RAWKEY_PAGEUP:
		return NS_KEY_PAGE_UP;
	case RAWKEY_PAGEDOWN:
		return NS_KEY_PAGE_DOWN;
	case RAWKEY_DELETE:
		return shift ? NS_KEY_DELETE_LINE_END : NS_KEY_DELETE_RIGHT;
	case RAWKEY_BACKSPACE:
		return shift ? NS_KEY_DELETE_LINE_START : NS_KEY_DELETE_LEFT;
	case RAWKEY_TAB:
		return shift ? NS_KEY_SHIFT_TAB : NS_KEY_TAB;
	case RAWKEY_RETURN:
	case RAWKEY_KP_ENTER:
		return NS_KEY_NL;
	case RAWKEY_ESCAPE:
		return NS_KEY_ESCAPE;
	default:
		return ns_getv((Object *)imsg, IMSGA_UCS4);
	}
}

static void wheel(struct ns_view *v, int dx, int dy)
{
	if (v->ops->scroll != NULL &&
	    v->ops->scroll(v->pw, v->mouse_x, v->mouse_y, dx, dy)) {
		return;
	}
	ns_view_scroll_to(v, v->sx + dx, v->sy + dy);
}

/* use keys the content did not want for scrolling */
static bool key_scroll(struct ns_view *v, uint32_t key)
{
	int page = max(v->height - KEY_STEP, KEY_STEP);

	switch (key) {
	case NS_KEY_UP:
		ns_view_scroll_to(v, v->sx, v->sy - KEY_STEP);
		return true;
	case NS_KEY_DOWN:
		ns_view_scroll_to(v, v->sx, v->sy + KEY_STEP);
		return true;
	case NS_KEY_LEFT:
		ns_view_scroll_to(v, v->sx - KEY_STEP, v->sy);
		return true;
	case NS_KEY_RIGHT:
		ns_view_scroll_to(v, v->sx + KEY_STEP, v->sy);
		return true;
	case NS_KEY_PAGE_UP:
		ns_view_scroll_to(v, v->sx, v->sy - page);
		return true;
	case NS_KEY_PAGE_DOWN:
	case ' ':
		ns_view_scroll_to(v, v->sx, v->sy + page);
		return true;
	case NS_KEY_TEXT_START:
	case NS_KEY_LINE_START:
		ns_view_scroll_to(v, v->sx, 0);
		return true;
	case NS_KEY_TEXT_END:
	case NS_KEY_LINE_END:
		ns_view_scroll_to(v, v->sx, INT_MAX);
		return true;
	}
	return false;
}

/* the page gets what is typed while no gadget in the window is active */
static bool has_keyboard(struct ns_view *v)
{
	Object *active = (Object *)ns_getv(_win(v->area),
			MUIA_Window_ActiveObject);

	return active == NULL || active == v->area;
}

static ULONG handle_key(struct ns_view *v, struct IntuiMessage *imsg)
{
	uint32_t key;

	/* the wheel works wherever the pointer is */
	if (imsg->Code >= RAWKEY_NM_WHEEL_UP &&
	    imsg->Code <= RAWKEY_NM_WHEEL_RIGHT) {
		if (!v->inside) {
			return 0;
		}
		switch (imsg->Code) {
		case RAWKEY_NM_WHEEL_UP:
			wheel(v, 0, -WHEEL_STEP);
			break;
		case RAWKEY_NM_WHEEL_DOWN:
			wheel(v, 0, WHEEL_STEP);
			break;
		case RAWKEY_NM_WHEEL_LEFT:
			wheel(v, -WHEEL_STEP, 0);
			break;
		case RAWKEY_NM_WHEEL_RIGHT:
			wheel(v, WHEEL_STEP, 0);
			break;
		}
		return MUI_EventHandlerRC_Eat;
	}

	/* typing belongs to the active object, and leave menu shortcuts and
	 * key releases alone
	 */
	if ((imsg->Code & IECODE_UP_PREFIX) ||
	    (imsg->Qualifier & (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)) ||
	    !has_keyboard(v)) {
		return 0;
	}
	key = translate_key(imsg);
	if (key == 0) {
		return 0;
	}
	if (v->ops->key(v->pw, key)) {
		return MUI_EventHandlerRC_Eat;
	}
	/* that may have closed the page */
	if (v->ops != NULL && key_scroll(v, key)) {
		return MUI_EventHandlerRC_Eat;
	}
	return 0;
}

static ULONG handle_buttons(struct ns_view *v, struct IntuiMessage *imsg,
		int x, int y)
{
	browser_mouse_state mods = modifiers(imsg->Qualifier);
	uint64_t now;

	switch (imsg->Code) {
	case SELECTDOWN:
	case MIDDLEDOWN:
		if (!v->inside) {
			return 0;
		}
		ns_view_activate(v);
		v->button = imsg->Code == SELECTDOWN ? 1 : 2;
		v->dragging = false;
		v->press_x = x;
		v->press_y = y;
		v->ops->mouse_click(v->pw, mods | (v->button == 1 ?
				BROWSER_MOUSE_PRESS_1 : BROWSER_MOUSE_PRESS_2),
				x, y);
		return MUI_EventHandlerRC_Eat;

	case SELECTUP:
	case MIDDLEUP:
		if (v->button != (imsg->Code == SELECTUP ? 1 : 2)) {
			return 0;
		}
		if (v->dragging) {
			/* no buttons held ends the drag */
			v->button = 0;
			v->dragging = false;
			v->ops->mouse_track(v->pw, mods, x, y);
			return MUI_EventHandlerRC_Eat;
		}
		mods |= v->button == 1 ? BROWSER_MOUSE_CLICK_1 :
				BROWSER_MOUSE_CLICK_2;
		v->button = 0;

		nsu_getmonotonic_ms(&now);
		if (now < v->click_time + MULTI_CLICK_MS &&
		    v->click_count < 3) {
			v->click_count++;
		} else {
			v->click_count = 1;
		}
		v->click_time = now;
		if (v->click_count == 2) {
			mods |= BROWSER_MOUSE_DOUBLE_CLICK;
		} else if (v->click_count == 3) {
			mods |= BROWSER_MOUSE_TRIPLE_CLICK;
		}
		v->ops->mouse_click(v->pw, mods, x, y);
		return MUI_EventHandlerRC_Eat;
	}
	return 0;
}

static ULONG view_event(struct IClass *cl, Object *obj,
		struct MUIP_HandleEvent *msg)
{
	struct ns_view *v = ((struct class_data *)INST_DATA(cl, obj))->view;
	struct IntuiMessage *imsg = msg->imsg;
	browser_mouse_state state;
	bool inside;
	int vx, vy, x, y;

	if (imsg == NULL || v->ops == NULL || !v->shown) {
		return 0;
	}

	vx = imsg->MouseX - _mleft(obj);
	vy = imsg->MouseY - _mtop(obj);
	inside = vx >= 0 && vy >= 0 && vx < v->width && vy < v->height;
	x = vx + v->sx;
	y = vy + v->sy;

	if (inside != v->inside) {
		v->inside = inside;
		pointer_apply(v);
		if (!inside && v->button == 0) {
			v->ops->mouse_track(v->pw, BROWSER_MOUSE_LEAVE, x, y);
			if (v->ops == NULL) {
				return 0;
			}
		}
	}
	v->mouse_x = x;
	v->mouse_y = y;

	switch (imsg->Class) {
	case IDCMP_RAWKEY:
		return handle_key(v, imsg);

	case IDCMP_MOUSEBUTTONS:
		return handle_buttons(v, imsg, x, y);

	case IDCMP_MOUSEMOVE:
		if (!inside && v->button == 0) {
			return 0;
		}
		state = modifiers(imsg->Qualifier);
		if (v->button != 0 && !v->dragging &&
		    (abs(x - v->press_x) > DRAG_THRESHOLD ||
		     abs(y - v->press_y) > DRAG_THRESHOLD)) {
			v->dragging = true;
			v->ops->mouse_click(v->pw, state | (v->button == 1 ?
					BROWSER_MOUSE_DRAG_1 :
					BROWSER_MOUSE_DRAG_2),
					v->press_x, v->press_y);
			if (v->ops == NULL) {
				return 0;
			}
		}
		if (v->dragging) {
			state |= BROWSER_MOUSE_DRAG_ON | (v->button == 1 ?
					BROWSER_MOUSE_HOLDING_1 :
					BROWSER_MOUSE_HOLDING_2);
		}
		v->ops->mouse_track(v->pw, state, x, y);
		/* others want to know about movement too */
		return 0;
	}
	return 0;
}

static ULONG view_dispatch(struct IClass *cl, Object *obj, Msg msg);
NS_DISPATCHER(view_dispatch);

static ULONG view_dispatch(struct IClass *cl, Object *obj, Msg msg)
{
	switch (msg->MethodID) {
	case OM_NEW: {
		struct opSet *ops = (struct opSet *)msg;

		obj = (Object *)DoSuperMethodA(cl, obj, msg);
		if (obj != NULL) {
			struct class_data *d = INST_DATA(cl, obj);

			d->view = (struct ns_view *)GetTagData(MA_View, 0,
					ops->ops_AttrList);
		}
		return (ULONG)obj;
	}
	case MUIM_AskMinMax: {
		struct MUI_MinMax *mm;

		DoSuperMethodA(cl, obj, msg);
		mm = ((struct MUIP_AskMinMax *)msg)->MinMaxInfo;
		mm->MinWidth += 80;
		mm->MinHeight += 40;
		mm->DefWidth += 640;
		mm->DefHeight += 480;
		mm->MaxWidth += MUI_MAXMAX;
		mm->MaxHeight += MUI_MAXMAX;
		return 0;
	}
	case MUIM_Show:
		return view_show(cl, obj, msg);
	case MUIM_Hide:
		return view_hide(cl, obj, msg);
	case MUIM_Draw:
		return view_draw(cl, obj, (struct MUIP_Draw *)msg);
	case MUIM_HandleEvent:
		return view_event(cl, obj, (struct MUIP_HandleEvent *)msg);
	case MUIM_ContextMenuBuild: {
		struct ns_view *v =
			((struct class_data *)INST_DATA(cl, obj))->view;

		if (v->ops == NULL || v->ops->menu == NULL || !v->inside) {
			return 0;
		}
		return (ULONG)v->ops->menu(v->pw, v->mouse_x, v->mouse_y);
	}
	case MUIM_ContextMenuChoice: {
		struct ns_view *v =
			((struct class_data *)INST_DATA(cl, obj))->view;
		Object *item = (Object *)
			((struct MUIP_ContextMenuChoice *)msg)->item;

		if (v->ops != NULL && v->ops->menu_choice != NULL) {
			v->ops->menu_choice(v->pw,
					ns_getv(item, MUIA_UserData));
		}
		return 0;
	}
	}
	return DoSuperMethodA(cl, obj, msg);
}

bool ns_view_class_init(void)
{
	view_class = MUI_CreateCustomClass(NULL, (char *)MUIC_Area, NULL,
			sizeof(struct class_data), &view_dispatch_gate);
	return view_class != NULL;
}

void ns_view_class_fini(void)
{
	if (view_class != NULL) {
		MUI_DeleteCustomClass(view_class);
		view_class = NULL;
	}
}

static void hbar_moved(void *pw, ULONG pos)
{
	struct ns_view *v = pw;

	ns_view_scroll_to(v, pos, v->sy);
}

static void vbar_moved(void *pw, ULONG pos)
{
	struct ns_view *v = pw;

	ns_view_scroll_to(v, v->sx, pos);
}

struct ns_view *ns_view_create(const struct ns_view_ops *ops, void *pw)
{
	struct ns_view *v = calloc(1, sizeof(*v));

	if (v == NULL) {
		return NULL;
	}
	v->ops = ops;
	v->pw = pw;
	v->pointer = POINTERTYPE_NORMAL;

	v->area = NewObject(view_class->mcc_Class, NULL,
			MA_View, (ULONG)v,
			MUIA_FillArea, FALSE,
			TAG_DONE);
	v->hbar = MUI_NewObject((char *)MUIC_Scrollbar,
			MUIA_Group_Horiz, TRUE, TAG_DONE);
	v->vbar = MUI_NewObject((char *)MUIC_Scrollbar, TAG_DONE);
	/* a group with a NULL child fails and disposes of the others */
	v->group = MUI_NewObject((char *)MUIC_Group,
			MUIA_Group_Spacing, 0,
			MUIA_Group_Child, (ULONG)MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Spacing, 0,
				MUIA_Group_Child, (ULONG)v->area,
				MUIA_Group_Child, (ULONG)v->vbar,
				TAG_DONE),
			MUIA_Group_Child, (ULONG)v->hbar,
			TAG_DONE);
	if (v->group == NULL) {
		free(v);
		return NULL;
	}
	bars_update(v);
	ns_notify(v->hbar, MUIA_Prop_First, MUIV_EveryTime, hbar_moved, v,
			MUIV_TriggerValue);
	ns_notify(v->vbar, MUIA_Prop_First, MUIV_EveryTime, vbar_moved, v,
			MUIV_TriggerValue);

	v->next = views;
	views = v;
	return v;
}

void ns_view_detach(struct ns_view *v)
{
	v->ops = NULL;
}

void ns_view_free(struct ns_view *v)
{
	struct ns_view **link;

	for (link = &views; *link != NULL; link = &(*link)->next) {
		if (*link == v) {
			*link = v->next;
			break;
		}
	}
	free(v);
}
