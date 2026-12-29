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
 * A scrollable MUI area showing something drawn by the NetSurf core.
 */

#ifndef NETSURF_MORPHOS_VIEWCLASS_H
#define NETSURF_MORPHOS_VIEWCLASS_H

#include <stdbool.h>
#include <stdint.h>

#include "netsurf/mouse.h"
#include "netsurf/types.h"

#include "morphos/muiutil.h"

struct redraw_context;
struct ns_renderer;

/** what a view shows; all coordinates are relative to the content */
struct ns_view_ops {
	/** draw at the origin, may not be NULL */
	void (*redraw)(void *pw, const struct rect *clip,
			const struct redraw_context *ctx);
	/** a mouse press, click or start of a drag */
	void (*mouse_click)(void *pw, browser_mouse_state state, int x, int y);
	/** mouse movement */
	void (*mouse_track)(void *pw, browser_mouse_state state, int x, int y);
	/** returns true if the key was used */
	bool (*key)(void *pw, uint32_t key);
	/** the visible size changed; optional */
	void (*resize)(void *pw, int width, int height);
	/** scroll something inside the content; optional */
	bool (*scroll)(void *pw, int x, int y, int dx, int dy);
	/** return the menu for a position or NULL; optional */
	Object *(*menu)(void *pw, int x, int y);
	void (*menu_choice)(void *pw, ULONG id);
};

struct ns_view {
	struct ns_view *next;
	const struct ns_view_ops *ops;	/**< NULL once detached */
	void *pw;

	Object *group;		/**< the area and its scrollers */
	Object *area, *hbar, *vbar;
	struct MUI_EventHandlerNode ehnode;

	struct ns_renderer *renderer;	/**< exists while visible */
	bool shown;
	int width, height;		/**< visible size */
	int cwidth, cheight;		/**< content size */
	int sx, sy;			/**< scroll position */

	struct rect dirty;		/**< needs drawing, in view coords */
	bool redraw;			/**< dirty is not empty */
	bool reblit;			/**< all of the bitmap moved */
	bool in_draw;

	bool caret;
	int caret_x, caret_y, caret_h;

	ULONG pointer;			/**< POINTERTYPE_ */
	bool inside;			/**< mouse is over the view */
	int mouse_x, mouse_y;		/**< last known, in content coords */
	int button;			/**< button held down, 0 if none */
	bool dragging;
	int press_x, press_y;
	uint64_t click_time;
	int click_count;
};

bool ns_view_class_init(void);
void ns_view_class_fini(void);

/** the group must be put into a window or disposed of by the caller */
struct ns_view *ns_view_create(const struct ns_view_ops *ops, void *pw);
/** stop all callbacks */
void ns_view_detach(struct ns_view *v);
/** call after the MUI objects have been disposed of */
void ns_view_free(struct ns_view *v);

void ns_view_set_extent(struct ns_view *v, int width, int height);
void ns_view_scroll_to(struct ns_view *v, int x, int y);
/** scroll as little as possible to make an area visible */
void ns_view_reveal(struct ns_view *v, const struct rect *r);
/** content area to redraw, everything if NULL */
void ns_view_invalidate(struct ns_view *v, const struct rect *r);
void ns_view_set_caret(struct ns_view *v, int x, int y, int height);
void ns_view_remove_caret(struct ns_view *v);
void ns_view_set_pointer(struct ns_view *v, enum gui_pointer_shape shape);
void ns_view_activate(struct ns_view *v);

/** draw everything outstanding; called by the main loop */
void ns_view_flush(void);

#endif
