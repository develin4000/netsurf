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

#include <stdlib.h>
#include <string.h>

#include <stdbool.h>
#include <stdint.h>

#include <graphics/gfx.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/cybergraphics.h>
#include <proto/exec.h>

#include "utils/errors.h"
#include "netsurf/bitmap.h"
#include "netsurf/content.h"
#include "netsurf/plotters.h"
#include "utils/utils.h"
#include "content/content.h"
#include "content/hlcache.h"

#include "morphos/bitmap.h"
#include "morphos/gui.h"
#include "morphos/plotters.h"
#include "morphos/raster.h"

/** do not cache scaled versions larger than this many pixels */
#define SCALED_MAX (2048 * 2048)

static void *bitmap_create(int width, int height, enum gui_bitmap_flags flags)
{
	struct bitmap *bm;

	if (width <= 0 || height <= 0 ||
	    (size_t)width > SIZE_MAX / 8 / (size_t)height) {
		return NULL;
	}
	bm = calloc(1, sizeof(*bm));
	if (bm == NULL) {
		return NULL;
	}
	bm->pixels = calloc((size_t)width * height, sizeof(uint32_t));
	if (bm->pixels == NULL) {
		free(bm);
		return NULL;
	}
	bm->width = width;
	bm->height = height;
	bm->opaque = (flags & BITMAP_OPAQUE) != 0;
	return bm;
}

static void bitmap_modified(void *vbm)
{
	struct bitmap *bm = vbm;

	free(bm->scaled);
	bm->scaled = NULL;
}

static void bitmap_destroy(void *vbm)
{
	struct bitmap *bm = vbm;

	if (bm != NULL) {
		free(bm->scaled);
		free(bm->pixels);
		free(bm);
	}
}

static void bitmap_set_opaque(void *vbm, bool opaque)
{
	((struct bitmap *)vbm)->opaque = opaque;
}

static bool bitmap_get_opaque(void *vbm)
{
	return ((struct bitmap *)vbm)->opaque;
}

static unsigned char *bitmap_get_buffer(void *vbm)
{
	return (unsigned char *)((struct bitmap *)vbm)->pixels;
}

static size_t bitmap_get_rowstride(void *vbm)
{
	return ((struct bitmap *)vbm)->width * sizeof(uint32_t);
}

static int bitmap_get_width(void *vbm)
{
	return ((struct bitmap *)vbm)->width;
}

static int bitmap_get_height(void *vbm)
{
	return ((struct bitmap *)vbm)->height;
}

const uint32_t *ns_bitmap_scaled(struct bitmap *bm, int width, int height)
{
	if (width == bm->width && height == bm->height) {
		return bm->pixels;
	}
	if (bm->scaled != NULL && bm->swidth == width &&
	    bm->sheight == height) {
		return bm->scaled;
	}
	if (width <= 0 || height <= 0 || width > SCALED_MAX / height) {
		return NULL;
	}

	bitmap_modified(bm);
	bm->scaled = malloc((size_t)width * height * sizeof(uint32_t));
	if (bm->scaled == NULL) {
		return NULL;
	}
	if (!ns_scale_argb(bm->pixels, bm->width, bm->height, bm->width,
			width, height, 0, 0, width, height,
			bm->scaled, width)) {
		bitmap_modified(bm);
		return NULL;
	}
	bm->swidth = width;
	bm->sheight = height;
	return bm->scaled;
}

/* used for thumbnails in the local history */
static nserror bitmap_render(struct bitmap *bm, struct hlcache_handle *content)
{
	struct ns_renderer *r;
	struct redraw_context ctx = {
		.interactive = false,
		.background_images = true,
		.plot = &ns_plotters,
	};
	struct rect all = { 0, 0, bm->width, bm->height };

	r = ns_renderer_create(bm->width, bm->height, NULL);
	if (r == NULL) {
		return NSERROR_NOMEM;
	}
	ctx.priv = r;
	ns_plotters.clip(&ctx, &all);
	content_scaled_redraw(content, bm->width, bm->height, &ctx);

	ReadPixelArray(bm->pixels, 0, 0, bm->width * sizeof(uint32_t),
			r->rp, 0, 0, bm->width, bm->height, RECTFMT_ARGB);
	bm->opaque = true;
	bitmap_modified(bm);

	ns_renderer_destroy(r);
	return NSERROR_OK;
}

/* fit an image into the icon, small ones are not enlarged */
static bool icon_fit(const uint32_t *src, int w, int h, bool opaque,
		uint32_t *pixels, int size)
{
	int dw = w, dh = h, i;

	if (w > size || h > size) {
		dw = w >= h ? size : max(1, (int)((int64_t)w * size / h));
		dh = h >= w ? size : max(1, (int)((int64_t)h * size / w));
	}
	memset(pixels, 0, (size_t)size * size * sizeof(uint32_t));
	pixels += (size - dh) / 2 * size + (size - dw) / 2;
	if (!ns_scale_argb(src, w, h, w, dw, dh, 0, 0, dw, dh, pixels, size)) {
		return false;
	}
	for (i = 0; opaque && i < dw * dh; i++) {
		pixels[i / dw * size + i % dw] |= 0xff000000;
	}
	return true;
}

/** vector images are drawn this much larger, to get smooth edges */
#define OVERSAMPLE 4

/* contents without a bitmap, that is SVG */
static bool icon_draw(struct hlcache_handle *content, uint32_t *pixels,
		int size)
{
	static const plot_style_t black = {
		.stroke_type = PLOT_OP_TYPE_NONE,
		.fill_type = PLOT_OP_TYPE_SOLID,
		.fill_colour = 0x000000,
	};
	struct redraw_context ctx = {
		.interactive = false,
		.background_images = true,
		.plot = &ns_plotters,
	};
	int big = size * OVERSAMPLE, w, h, i;
	size_t count = (size_t)big * big;
	uint32_t *buf;
	bool ok = false;

	/* it has no size unless it is part of a page as well */
	if (content_get_width(content) <= 0) {
		content_reformat(content, false, big, big);
	}
	w = content_get_width(content);
	h = content_get_height(content);
	if (w <= 0 || h <= 0) {
		return false;
	}

	/* on white, on black, and the result */
	buf = malloc(count * 3 * sizeof(uint32_t));
	if (buf == NULL) {
		return false;
	}
	for (i = 0; i < 2; i++) {
		struct ns_renderer *r = ns_renderer_create(big, big, NULL);
		struct rect all = { 0, 0, big, big };
		struct content_redraw_data data = {
			.width = w >= h ? big : max(1, (int)((int64_t)w * big / h)),
			.height = h >= w ? big : max(1, (int)((int64_t)h * big / w)),
			.background_colour = i ? 0x000000 : 0xffffff,
		};

		if (r == NULL) {
			break;
		}
		data.x = (big - data.width) / 2;
		data.y = (big - data.height) / 2;
		data.scale = (float)data.width / w;
		ctx.priv = r;
		ns_plotters.clip(&ctx, &all);
		if (i == 1) {
			ns_plotters.rectangle(&ctx, &black, &all);
		}
		ok = content_redraw(content, &data, &all, &ctx);
		ReadPixelArray(buf + i * count, 0, 0, big * sizeof(uint32_t),
				r->rp, 0, 0, big, big, RECTFMT_ARGB);
		ns_renderer_destroy(r);
		if (!ok) {
			break;
		}
	}
	if (ok && i == 2) {
		ns_find_alpha(buf, buf + count, buf + 2 * count, count);
		ok = icon_fit(buf + 2 * count, big, big, false, pixels, size);
	} else {
		ok = false;
	}
	free(buf);
	return ok;
}

bool ns_icon_from_content(struct hlcache_handle *content, uint32_t *pixels,
		int size)
{
	struct bitmap *bm = content_get_bitmap(content);

	if (bm != NULL) {
		return icon_fit(bm->pixels, bm->width, bm->height, bm->opaque,
				pixels, size);
	}
	return icon_draw(content, pixels, size);
}

static struct gui_bitmap_table bitmap_table = {
	.create = bitmap_create,
	.destroy = bitmap_destroy,
	.set_opaque = bitmap_set_opaque,
	.get_opaque = bitmap_get_opaque,
	.get_buffer = bitmap_get_buffer,
	.get_rowstride = bitmap_get_rowstride,
	.get_width = bitmap_get_width,
	.get_height = bitmap_get_height,
	.modified = bitmap_modified,
	.render = bitmap_render,
};

struct gui_bitmap_table *ns_bitmap_table = &bitmap_table;
