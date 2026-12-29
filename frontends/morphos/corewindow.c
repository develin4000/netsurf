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

/**
 * \file
 * Windows whose contents are drawn by the core: hotlist, history, cookies...
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "utils/log.h"
#include "netsurf/core_window.h"
#include "netsurf/keypress.h"
#include "netsurf/plotters.h"
#include "desktop/cookie_manager.h"
#include "desktop/global_history.h"
#include "desktop/hotlist.h"
#include "desktop/local_history.h"
#include "desktop/page-info.h"

#include "morphos/gui.h"
#include "morphos/muiutil.h"
#include "morphos/viewclass.h"

struct core_window {
	struct core_window *next;
	enum ns_cw_type type;
	Object *win;
	struct ns_view *view;
	struct browser_window *bw;
	union {
		struct local_history_session *history;
		struct page_info *info;
	} u;
	bool ready;		/**< the core has initialised it */
	bool dead;		/**< to be disposed of by the main loop */
};

static struct core_window *cws;

enum action {
	A_NEW_FOLDER, A_EDIT, A_DELETE, A_EXPAND, A_COLLAPSE
};

static void cw_redraw(void *pw, const struct rect *r,
		const struct redraw_context *ctx)
{
	struct core_window *cw = pw;
	struct rect clip = *r;

	if (!cw->ready) {
		return;
	}
	switch (cw->type) {
	case NS_CW_HOTLIST:
		hotlist_redraw(0, 0, &clip, ctx);
		break;
	case NS_CW_HISTORY:
		global_history_redraw(0, 0, &clip, ctx);
		break;
	case NS_CW_COOKIES:
		cookie_manager_redraw(0, 0, &clip, ctx);
		break;
	case NS_CW_LOCAL_HISTORY:
		local_history_redraw(cw->u.history, 0, 0, &clip, ctx);
		break;
	case NS_CW_PAGE_INFO:
		page_info_redraw(cw->u.info, 0, 0, &clip, ctx);
		break;
	default:
		break;
	}
}

static void cw_mouse(void *pw, browser_mouse_state state, int x, int y)
{
	struct core_window *cw = pw;
	bool done = false;

	if (!cw->ready) {
		return;
	}
	switch (cw->type) {
	case NS_CW_HOTLIST:
		hotlist_mouse_action(state, x, y);
		break;
	case NS_CW_HISTORY:
		global_history_mouse_action(state, x, y);
		break;
	case NS_CW_COOKIES:
		cookie_manager_mouse_action(state, x, y);
		break;
	case NS_CW_LOCAL_HISTORY:
		local_history_mouse_action(cw->u.history, state, x, y);
		break;
	case NS_CW_PAGE_INFO:
		if (page_info_mouse_action(cw->u.info, state, x, y, &done) ==
				NSERROR_OK && done) {
			cw->dead = true;
		}
		break;
	default:
		break;
	}
}

static bool cw_key(void *pw, uint32_t key)
{
	struct core_window *cw = pw;

	if (!cw->ready) {
		return false;
	}
	switch (cw->type) {
	case NS_CW_HOTLIST:
		return hotlist_keypress(key);
	case NS_CW_HISTORY:
		return global_history_keypress(key);
	case NS_CW_COOKIES:
		return cookie_manager_keypress(key);
	case NS_CW_LOCAL_HISTORY:
		return local_history_keypress(cw->u.history, key);
	case NS_CW_PAGE_INFO:
		return page_info_keypress(cw->u.info, key);
	default:
		return false;
	}
}

static void cw_resize(void *pw, int width, int height)
{
	ns_view_invalidate(((struct core_window *)pw)->view, NULL);
}

static const struct ns_view_ops cw_view_ops = {
	.redraw = cw_redraw,
	.mouse_click = cw_mouse,
	.mouse_track = cw_mouse,
	.key = cw_key,
	.resize = cw_resize,
};

static nserror core_invalidate(struct core_window *cw, const struct rect *r)
{
	ns_view_invalidate(cw->view, r);
	return NSERROR_OK;
}

static nserror core_set_extent(struct core_window *cw, int width, int height)
{
	ns_view_set_extent(cw->view, width < 0 ? cw->view->cwidth : width,
			height < 0 ? cw->view->cheight : height);
	return NSERROR_OK;
}

static nserror core_set_scroll(struct core_window *cw, int x, int y)
{
	ns_view_scroll_to(cw->view, x, y);
	return NSERROR_OK;
}

static nserror core_get_scroll(const struct core_window *cw, int *x, int *y)
{
	*x = cw->view->sx;
	*y = cw->view->sy;
	return NSERROR_OK;
}

static nserror core_get_dimensions(const struct core_window *cw,
		int *width, int *height)
{
	*width = cw->view->width > 0 ? cw->view->width : 400;
	*height = cw->view->height > 0 ? cw->view->height : 300;
	return NSERROR_OK;
}

static nserror core_drag_status(struct core_window *cw,
		core_window_drag_status ds)
{
	return NSERROR_OK;
}

static struct core_window_table corewindow_table = {
	.invalidate = core_invalidate,
	.set_extent = core_set_extent,
	.set_scroll = core_set_scroll,
	.get_scroll = core_get_scroll,
	.get_dimensions = core_get_dimensions,
	.drag_status = core_drag_status,
};

struct core_window_table *ns_corewindow_table = &corewindow_table;

static void close_request(void *pw, ULONG arg)
{
	((struct core_window *)pw)->dead = true;
}

static void button_pressed(void *pw, ULONG action)
{
	struct core_window *cw = pw;

	switch (action) {
	case A_NEW_FOLDER:
		hotlist_add_folder(NULL, false, 0);
		break;
	case A_EDIT:
		hotlist_edit_selection();
		break;
	case A_DELETE:
		cw_key(cw, NS_KEY_DELETE_LEFT);
		break;
	case A_EXPAND:
	case A_COLLAPSE:
		if (cw->type == NS_CW_HOTLIST) {
			action == A_EXPAND ? hotlist_expand(false) :
					hotlist_contract(true);
		} else if (cw->type == NS_CW_HISTORY) {
			action == A_EXPAND ? global_history_expand(false) :
					global_history_contract(true);
		} else {
			action == A_EXPAND ? cookie_manager_expand(false) :
					cookie_manager_contract(true);
		}
		break;
	}
	ns_view_activate(cw->view);
}

static void add_button(struct core_window *cw, Object *group,
		const char *label, enum action action)
{
	Object *button = ns_button(ns_msg(label), NULL);

	if (button != NULL) {
		DoMethod(group, OM_ADDMEMBER, (ULONG)button);
		ns_notify(button, MUIA_Pressed, FALSE, button_pressed, cw,
				action);
	}
}

static nserror core_init(struct core_window *cw)
{
	nserror err;
	int width, height;

	switch (cw->type) {
	case NS_CW_HOTLIST:
		return hotlist_manager_init(cw);
	case NS_CW_HISTORY:
		return global_history_init(cw);
	case NS_CW_COOKIES:
		return cookie_manager_init(cw);
	case NS_CW_LOCAL_HISTORY:
		return local_history_init(cw, cw->bw, &cw->u.history);
	case NS_CW_PAGE_INFO:
		err = page_info_create(cw, cw->bw, &cw->u.info);
		if (err == NSERROR_OK && page_info_get_size(cw->u.info,
				&width, &height) == NSERROR_OK) {
			ns_view_set_extent(cw->view, width, height);
		}
		return err;
	default:
		return NSERROR_BAD_PARAMETER;
	}
}

static nserror set_target(struct core_window *cw, struct browser_window *bw)
{
	nserror err = NSERROR_OK;
	int width, height;

	cw->bw = bw;
	if (cw->type == NS_CW_LOCAL_HISTORY) {
		err = local_history_set(cw->u.history, bw);
		if (err == NSERROR_OK && local_history_get_size(cw->u.history,
				&width, &height) == NSERROR_OK) {
			ns_view_set_extent(cw->view, width, height);
			local_history_scroll_to_cursor(cw->u.history);
		}
	} else if (cw->type == NS_CW_PAGE_INFO) {
		err = page_info_set(cw->u.info, bw);
		if (err == NSERROR_OK && page_info_get_size(cw->u.info,
				&width, &height) == NSERROR_OK) {
			ns_view_set_extent(cw->view, width, height);
		}
	}
	ns_view_invalidate(cw->view, NULL);
	return err;
}

static void cw_destroy(struct core_window *cw)
{
	struct core_window **link;

	for (link = &cws; *link != NULL; link = &(*link)->next) {
		if (*link == cw) {
			*link = cw->next;
			break;
		}
	}

	if (cw->ready) {
		cw->ready = false;
		switch (cw->type) {
		case NS_CW_HOTLIST:
			hotlist_manager_fini();
			break;
		case NS_CW_HISTORY:
			global_history_fini();
			break;
		case NS_CW_COOKIES:
			cookie_manager_fini();
			break;
		case NS_CW_LOCAL_HISTORY:
			local_history_fini(cw->u.history);
			break;
		case NS_CW_PAGE_INFO:
			page_info_destroy(cw->u.info);
			break;
		default:
			break;
		}
	}
	ns_view_detach(cw->view);
	set(cw->win, MUIA_Window_Open, FALSE);
	DoMethod(ns_app, OM_REMMEMBER, (ULONG)cw->win);
	MUI_DisposeObject(cw->win);
	ns_view_free(cw->view);
	free(cw);
}

nserror ns_corewindow_open(enum ns_cw_type type, struct browser_window *bw)
{
	static const char * const titles[NS_CW_COUNT] = {
		"Hotlist", "GlobalHistory", "Cookies", NULL, "PageInfo"
	};
	struct core_window *cw;
	Object *buttons, *root;
	nserror err;

	for (cw = cws; cw != NULL; cw = cw->next) {
		if (cw->type == type && !cw->dead) {
			err = bw ? set_target(cw, bw) : NSERROR_OK;
			set(cw->win, MUIA_Window_Open, TRUE);
			DoMethod(cw->win, MUIM_Window_ToFront);
			set(cw->win, MUIA_Window_Activate, TRUE);
			return err;
		}
	}
	/* the core has only one of these each, so the old one has to go */
	ns_corewindow_reap();

	cw = calloc(1, sizeof(*cw));
	if (cw == NULL) {
		return NSERROR_NOMEM;
	}
	cw->type = type;
	cw->bw = bw;
	cw->view = ns_view_create(&cw_view_ops, cw);
	if (cw->view == NULL) {
		free(cw);
		return NSERROR_NOMEM;
	}

	root = MUI_NewObject((char *)MUIC_Group,
			MUIA_Group_Child, (ULONG)cw->view->group, TAG_DONE);
	if (root != NULL && type <= NS_CW_COOKIES) {
		buttons = MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_Horiz, TRUE, TAG_DONE);
		if (buttons != NULL) {
			if (type == NS_CW_HOTLIST) {
				add_button(cw, buttons, "TreeNewFolder",
						A_NEW_FOLDER);
				add_button(cw, buttons, "Edit", A_EDIT);
			}
			add_button(cw, buttons, "TreeDelete", A_DELETE);
			add_button(cw, buttons, "Expand", A_EXPAND);
			add_button(cw, buttons, "Collapse", A_COLLAPSE);
			DoMethod(root, OM_ADDMEMBER, (ULONG)buttons);
		}
	}
	cw->win = root == NULL ? NULL : MUI_NewObject((char *)MUIC_Window,
			MUIA_Window_Title, (ULONG)(titles[type] ?
					ns_msg(titles[type]) : "Tab history"),
			MUIA_Window_ID, MAKE_ID('N', 'S', 'C', '0' + type),
			MUIA_Window_Width, MUIV_Window_Width_Visible(40),
			MUIA_Window_Height, MUIV_Window_Height_Visible(50),
			MUIA_Window_RootObject, (ULONG)root,
			TAG_DONE);
	if (cw->win == NULL) {
		/* a failing constructor disposes of its children */
		ns_view_free(cw->view);
		free(cw);
		return NSERROR_NOMEM;
	}
	DoMethod(ns_app, OM_ADDMEMBER, (ULONG)cw->win);
	ns_notify(cw->win, MUIA_Window_CloseRequest, TRUE, close_request,
			cw, 0);
	cw->next = cws;
	cws = cw;

	err = core_init(cw);
	if (err == NSERROR_OK) {
		cw->ready = true;
		if (bw != NULL) {
			err = set_target(cw, bw);
		}
	}
	if (err != NSERROR_OK) {
		NSLOG(netsurf, ERROR, "core window %d failed", type);
		cw->dead = true;
		return err;
	}

	set(cw->win, MUIA_Window_Open, TRUE);
	ns_view_activate(cw->view);
	return NSERROR_OK;
}

void ns_corewindow_reap(void)
{
	struct core_window *cw, *next;

	for (cw = cws; cw != NULL; cw = next) {
		next = cw->next;
		if (cw->dead) {
			cw_destroy(cw);
		}
	}
}

void ns_corewindow_forget(struct browser_window *bw)
{
	struct core_window *cw;

	for (cw = cws; cw != NULL; cw = cw->next) {
		if (cw->bw == bw) {
			cw->dead = true;
			ns_view_detach(cw->view);
		}
	}
}

void ns_corewindow_fini(void)
{
	while (cws != NULL) {
		cw_destroy(cws);
	}
}
