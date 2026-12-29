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

#ifndef NETSURF_MORPHOS_PLOTTERS_H
#define NETSURF_MORPHOS_PLOTTERS_H

#include "netsurf/types.h"
#include "netsurf/plotters.h"

struct RastPort;
struct BitMap;
struct Layer;
struct Layer_Info;
struct Region;

/** an offscreen drawing target; pass it to the plotters as ctx->priv */
struct ns_renderer {
	struct RastPort *rp;
	struct BitMap *bm;
	struct Layer *layer;
	struct Layer_Info *layerinfo;
	struct Region *region;	/**< installed in the layer */
	int width, height;
	int ox, oy;		/**< added to all plot coordinates */
	struct rect clip;	/**< in target coordinates, always inside it */
	unsigned long font;	/**< see ns_font_select() */
};

/** the target is initially white; friendbm may be NULL */
struct ns_renderer *ns_renderer_create(int width, int height,
		struct BitMap *friendbm);
void ns_renderer_destroy(struct ns_renderer *r);

extern const struct plotter_table ns_plotters;

#endif
