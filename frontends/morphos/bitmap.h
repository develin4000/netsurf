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

#ifndef NETSURF_MORPHOS_BITMAP_H
#define NETSURF_MORPHOS_BITMAP_H

#include <stdbool.h>
#include <stdint.h>

struct bitmap {
	uint32_t *pixels;	/**< ARGB, not premultiplied */
	int width, height;
	bool opaque;

	/** most recent scaled version, kept because pages redraw a lot */
	uint32_t *scaled;
	int swidth, sheight;
};

/** pixels scaled to the size, owned by the bitmap; NULL if out of memory */
const uint32_t *ns_bitmap_scaled(struct bitmap *bm, int width, int height);

struct hlcache_handle;

/**
 * Make an icon of size x size pixels from an image content.
 *
 * \return false if that is not possible, the pixels are undefined then
 */
bool ns_icon_from_content(struct hlcache_handle *content, uint32_t *pixels,
		int size);

#endif
