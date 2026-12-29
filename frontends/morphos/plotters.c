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
 * Plotters drawing through CyberGraphX and TTEngine to an offscreen bitmap.
 *
 * The CyberGraphX pixel calls take unsigned coordinates so everything is
 * clipped here first; the layer's clip region is for text only.
 */

#include <stdlib.h>
#include <string.h>

#include <graphics/gfx.h>
#include <graphics/layers.h>
#include <graphics/rpattr.h>
#include <cybergraphx/cybergraphics.h>
#include <libraries/ttengine.h>
#include <proto/cybergraphics.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/ttengine.h>

#include "utils/utf8.h"
#include "utils/utils.h"

#include "morphos/bitmap.h"
#include "morphos/font.h"
#include "morphos/plotters.h"
#include "morphos/raster.h"

/* NetSurf colours are 0x00BBGGRR */
#define TO_RGB(c) ((ULONG)colour_rb_swap(c))

#define RENDERER(ctx) ((struct ns_renderer *)(ctx)->priv)

/* anything further out than this cannot be visible, and WORDs would wrap */
#define FAR_AWAY 16000

struct ns_renderer *ns_renderer_create(int width, int height,
		struct BitMap *friendbm)
{
	struct ns_renderer *r = calloc(1, sizeof(*r));

	if (r == NULL) {
		return NULL;
	}
	r->width = width;
	r->height = height;
	r->layerinfo = NewLayerInfo();
	r->region = NewRegion();
	/* not displayable, so it can live in main memory where reading back
	 * for blending is fast
	 */
	r->bm = AllocBitMap(width, height, 32,
			BMF_MINPLANES | (friendbm ? 0 :
				BMF_SPECIALFMT | SHIFT_PIXFMT(PIXFMT_ARGB32)),
			friendbm);
	if (r->layerinfo == NULL || r->region == NULL || r->bm == NULL) {
		ns_renderer_destroy(r);
		return NULL;
	}
	r->layer = CreateUpfrontHookLayer(r->layerinfo, r->bm, 0, 0,
			width - 1, height - 1, LAYERSIMPLE,
			LAYERS_NOBACKFILL, NULL);
	if (r->layer == NULL) {
		ns_renderer_destroy(r);
		return NULL;
	}
	r->rp = r->layer->rp;
	SetDrMd(r->rp, JAM1);
	FillPixelArray(r->rp, 0, 0, width, height, 0xffffff);

	r->clip.x1 = width;
	r->clip.y1 = height;
	return r;
}

void ns_renderer_destroy(struct ns_renderer *r)
{
	if (r->layer != NULL) {
		InstallClipRegion(r->layer, NULL);
		TT_DoneRastPort(r->rp);
		DeleteLayer(0, r->layer);
	}
	if (r->region != NULL) {
		DisposeRegion(r->region);
	}
	if (r->bm != NULL) {
		FreeBitMap(r->bm);
	}
	if (r->layerinfo != NULL) {
		DisposeLayerInfo(r->layerinfo);
	}
	free(r);
}

/* fill in target coordinates */
static void fill(struct ns_renderer *r, int x0, int y0, int x1, int y1,
		ULONG rgb)
{
	x0 = max(x0, r->clip.x0);
	y0 = max(y0, r->clip.y0);
	x1 = min(x1, r->clip.x1);
	y1 = min(y1, r->clip.y1);
	if (x0 < x1 && y0 < y1) {
		FillPixelArray(r->rp, x0, y0, x1 - x0, y1 - y0, rgb);
	}
}

struct span_ctx {
	struct ns_renderer *r;
	ULONG rgb;
};

static void plot_span(void *pw, int x0, int x1, int y)
{
	struct span_ctx *s = pw;

	FillPixelArray(s->r->rp, x0, y, x1 - x0, 1, s->rgb);
}

static nserror fill_poly(struct ns_renderer *r, struct ns_poly *poly,
		colour c)
{
	struct ns_clip clip = {
		r->clip.x0, r->clip.y0, r->clip.x1, r->clip.y1
	};
	struct span_ctx s = { r, TO_RGB(c) };
	bool ok = ns_poly_fill(poly, &clip, plot_span, &s);

	ns_poly_fini(poly);
	return ok ? NSERROR_OK : NSERROR_NOMEM;
}

static int stroke_width(const plot_style_t *style)
{
	int w = plot_style_fixed_to_int(style->stroke_width);

	return w < 1 ? 1 : w;
}

static nserror plot_clip(const struct redraw_context *ctx,
		const struct rect *clip)
{
	struct ns_renderer *r = RENDERER(ctx);
	struct Region *old;

	r->clip.x0 = max(clip->x0 + r->ox, 0);
	r->clip.y0 = max(clip->y0 + r->oy, 0);
	r->clip.x1 = min(clip->x1 + r->ox, r->width);
	r->clip.y1 = min(clip->y1 + r->oy, r->height);

	/* a region must not be changed while it is installed */
	old = InstallClipRegion(r->layer, NULL);
	(void)old;
	ClearRegion(r->region);
	if (r->clip.x0 < r->clip.x1 && r->clip.y0 < r->clip.y1) {
		struct Rectangle rect = {
			.MinX = r->clip.x0, .MinY = r->clip.y0,
			.MaxX = r->clip.x1 - 1, .MaxY = r->clip.y1 - 1,
		};
		OrRectRegion(r->region, &rect);
	} else {
		/* make sure an empty clip stays empty */
		r->clip.x1 = r->clip.x0;
		r->clip.y1 = r->clip.y0;
	}
	InstallClipRegion(r->layer, r->region);
	return NSERROR_OK;
}

static nserror plot_rectangle(const struct redraw_context *ctx,
		const plot_style_t *style, const struct rect *rect);

static nserror plot_line(const struct redraw_context *ctx,
		const plot_style_t *style, const struct rect *line)
{
	struct ns_renderer *r = RENDERER(ctx);
	int w = stroke_width(style), half = w / 2;
	int x0 = line->x0 + r->ox, y0 = line->y0 + r->oy;
	int x1 = line->x1 + r->ox, y1 = line->y1 + r->oy;
	int on = 0, off = 0;

	if (style->stroke_type == PLOT_OP_TYPE_NONE) {
		return NSERROR_OK;
	}
	if (style->stroke_type == PLOT_OP_TYPE_DOT) {
		on = off = w;
	} else if (style->stroke_type == PLOT_OP_TYPE_DASH) {
		on = off = w * 3;
	}

	if (x0 == x1 || y0 == y1) {
		bool horiz = y0 == y1;
		int a = horiz ? min(x0, x1) : min(y0, y1);
		int b = horiz ? max(x0, x1) : max(y0, y1);
		int lo = horiz ? r->clip.x0 : r->clip.y0;
		int hi = horiz ? r->clip.x1 : r->clip.y1;
		int cross = (horiz ? y0 : x0) - half;
		ULONG rgb = TO_RGB(style->stroke_colour);

		if (on == 0) {
			on = b - a;
		} else if (a < lo) {
			/* skip whole periods that are clipped */
			a += (lo - a) / (on + off) * (on + off);
		}
		for (; a < b && a < hi; a += on + off) {
			int e = min(a + on, b);

			if (horiz) {
				fill(r, a, cross, e, cross + w, rgb);
			} else {
				fill(r, cross, a, cross + w, e, rgb);
			}
		}
	} else {
		struct ns_poly poly;
		float dx = x1 - x0, dy = y1 - y0;
		int steps = 1, i;

		ns_poly_init(&poly);
		if (on != 0) {
			int len = max(abs(x1 - x0), abs(y1 - y0));

			steps = min(max(len / on, 1), 2000);
		}
		for (i = 0; i < steps; i += 2) {
			ns_poly_segment(&poly,
				x0 + dx * i / steps + 0.5f,
				y0 + dy * i / steps + 0.5f,
				x0 + dx * (i + 1) / steps + 0.5f,
				y0 + dy * (i + 1) / steps + 0.5f, w);
		}
		return fill_poly(r, &poly, style->stroke_colour);
	}
	return NSERROR_OK;
}

static nserror plot_rectangle(const struct redraw_context *ctx,
		const plot_style_t *style, const struct rect *rect)
{
	struct ns_renderer *r = RENDERER(ctx);

	if (style->fill_type != PLOT_OP_TYPE_NONE) {
		fill(r, rect->x0 + r->ox, rect->y0 + r->oy,
				rect->x1 + r->ox, rect->y1 + r->oy,
				TO_RGB(style->fill_colour));
	}
	if (style->stroke_type != PLOT_OP_TYPE_NONE) {
		struct rect top = { rect->x0, rect->y0, rect->x1, rect->y0 };
		struct rect bottom = { rect->x0, rect->y1, rect->x1 + 1, rect->y1 };
		struct rect left = { rect->x0, rect->y0, rect->x0, rect->y1 };
		struct rect right = { rect->x1, rect->y0, rect->x1, rect->y1 };

		plot_line(ctx, style, &top);
		plot_line(ctx, style, &bottom);
		plot_line(ctx, style, &left);
		plot_line(ctx, style, &right);
	}
	return NSERROR_OK;
}

static nserror plot_polygon(const struct redraw_context *ctx,
		const plot_style_t *style, const int *p, unsigned int n)
{
	struct ns_renderer *r = RENDERER(ctx);
	struct ns_poly poly;
	unsigned int i;

	ns_poly_init(&poly);
	for (i = 0; i < n; i++) {
		ns_poly_point(&poly, p[i * 2] + r->ox, p[i * 2 + 1] + r->oy);
	}
	ns_poly_end(&poly);
	return fill_poly(r, &poly, style->fill_colour);
}

/* stroke the contours of a polygon; closed says if they join up */
static nserror stroke_poly(struct ns_renderer *r, struct ns_poly *poly,
		const bool closed, float width, colour c)
{
	struct ns_poly out;
	int i, k, start = 0;

	ns_poly_init(&out);
	for (k = 0; k < poly->nends; k++) {
		int end = poly->ends[k];

		for (i = start; i < end; i++) {
			int j = i + 1;

			if (j == end) {
				if (!closed) {
					break;
				}
				j = start;
			}
			ns_poly_segment(&out,
				poly->pts[i * 2], poly->pts[i * 2 + 1],
				poly->pts[j * 2], poly->pts[j * 2 + 1], width);
		}
		start = end;
	}
	return fill_poly(r, &out, c);
}

static nserror plot_disc(const struct redraw_context *ctx,
		const plot_style_t *style, int x, int y, int radius)
{
	struct ns_renderer *r = RENDERER(ctx);
	struct ns_poly poly;
	nserror res = NSERROR_OK;

	if (style->stroke_type != PLOT_OP_TYPE_NONE) {
		ns_poly_init(&poly);
		ns_poly_arc(&poly, x + r->ox + 0.5f, y + r->oy + 0.5f,
				radius, 0, 360);
		ns_poly_end(&poly);
		res = stroke_poly(r, &poly, true, stroke_width(style),
				style->stroke_colour);
		ns_poly_fini(&poly);
	}
	if (style->fill_type != PLOT_OP_TYPE_NONE) {
		ns_poly_init(&poly);
		ns_poly_arc(&poly, x + r->ox + 0.5f, y + r->oy + 0.5f,
				radius, 0, 360);
		ns_poly_end(&poly);
		res = fill_poly(r, &poly, style->fill_colour);
	}
	return res;
}

static nserror plot_arc(const struct redraw_context *ctx,
		const plot_style_t *style, int x, int y, int radius,
		int angle1, int angle2)
{
	struct ns_renderer *r = RENDERER(ctx);
	struct ns_poly poly;
	nserror res;

	ns_poly_init(&poly);
	ns_poly_arc(&poly, x + r->ox + 0.5f, y + r->oy + 0.5f, radius,
			angle1, angle2);
	ns_poly_end(&poly);
	res = stroke_poly(r, &poly, false, stroke_width(style),
			style->stroke_type != PLOT_OP_TYPE_NONE ?
			style->stroke_colour : style->fill_colour);
	ns_poly_fini(&poly);
	return res;
}

static nserror plot_path(const struct redraw_context *ctx,
		const plot_style_t *style, const float *p, unsigned int n,
		const float transform[6])
{
	struct ns_renderer *r = RENDERER(ctx);
	struct ns_poly poly;
	float x = 0, y = 0;	/* current point, transformed */
	float mx = 0, my = 0;	/* start of the subpath */
	unsigned int i = 0;
	nserror res = NSERROR_OK;

#define TX(a, b) (transform[0] * (a) + transform[2] * (b) + transform[4] + r->ox)
#define TY(a, b) (transform[1] * (a) + transform[3] * (b) + transform[5] + r->oy)

	if (n == 0) {
		return NSERROR_OK;
	}
	ns_poly_init(&poly);
	while (i < n) {
		switch ((int)p[i]) {
		case PLOTTER_PATH_MOVE:
			if (i + 2 >= n) {
				goto bad;
			}
			ns_poly_end(&poly);
			mx = x = TX(p[i + 1], p[i + 2]);
			my = y = TY(p[i + 1], p[i + 2]);
			ns_poly_point(&poly, x, y);
			i += 3;
			break;
		case PLOTTER_PATH_CLOSE:
			ns_poly_point(&poly, mx, my);
			ns_poly_end(&poly);
			x = mx;
			y = my;
			i++;
			/* drawing may continue from the start point */
			if (i < n && (int)p[i] != PLOTTER_PATH_MOVE &&
			    (int)p[i] != PLOTTER_PATH_CLOSE) {
				ns_poly_point(&poly, x, y);
			}
			break;
		case PLOTTER_PATH_LINE:
			if (i + 2 >= n) {
				goto bad;
			}
			x = TX(p[i + 1], p[i + 2]);
			y = TY(p[i + 1], p[i + 2]);
			ns_poly_point(&poly, x, y);
			i += 3;
			break;
		case PLOTTER_PATH_BEZIER:
			if (i + 6 >= n) {
				goto bad;
			}
			ns_poly_bezier(&poly, x, y,
					TX(p[i + 1], p[i + 2]),
					TY(p[i + 1], p[i + 2]),
					TX(p[i + 3], p[i + 4]),
					TY(p[i + 3], p[i + 4]),
					TX(p[i + 5], p[i + 6]),
					TY(p[i + 5], p[i + 6]));
			x = TX(p[i + 5], p[i + 6]);
			y = TY(p[i + 5], p[i + 6]);
			i += 7;
			break;
		default:
			goto bad;
		}
	}
	ns_poly_end(&poly);
#undef TX
#undef TY

	if (style->fill_type != PLOT_OP_TYPE_NONE) {
		struct ns_clip clip = {
			r->clip.x0, r->clip.y0, r->clip.x1, r->clip.y1
		};
		struct span_ctx s = { r, TO_RGB(style->fill_colour) };

		if (!ns_poly_fill(&poly, &clip, plot_span, &s)) {
			res = NSERROR_NOMEM;
		}
	}
	if (style->stroke_type != PLOT_OP_TYPE_NONE && res == NSERROR_OK) {
		res = stroke_poly(r, &poly, false,
				plot_style_fixed_to_float(style->stroke_width),
				style->stroke_colour);
	}
	ns_poly_fini(&poly);
	return res;

bad:
	ns_poly_fini(&poly);
	return NSERROR_INVALID;
}

/* draw pixels whose top left is at x,y in target coordinates */
static void blit(struct ns_renderer *r, const uint32_t *pixels, int stride,
		int x, int y, int w, int h, bool opaque)
{
	int x0 = max(x, r->clip.x0), y0 = max(y, r->clip.y0);
	int x1 = min(x + w, r->clip.x1), y1 = min(y + h, r->clip.y1);
	const uint32_t *src;

	if (x0 >= x1 || y0 >= y1) {
		return;
	}
	/* offset the pointer, source offsets are only WORDs */
	src = pixels + (size_t)(y0 - y) * stride + (x0 - x);
	if (opaque) {
		WritePixelArray((APTR)src, 0, 0, stride * sizeof(uint32_t),
				r->rp, x0, y0, x1 - x0, y1 - y0, RECTFMT_ARGB);
	} else {
		WritePixelArrayAlpha((APTR)src, 0, 0,
				stride * sizeof(uint32_t),
				r->rp, x0, y0, x1 - x0, y1 - y0, 0xffffffff);
	}
}

/* repeat an image over the area x0,y0 to x1,y1, which is inside the clip */
static nserror tile(struct ns_renderer *r, const uint32_t *pixels,
		int w, int h, int x, int y,
		int x0, int y0, int x1, int y1, bool opaque)
{
	/* One buffer is as wide as the area and some whole periods high, to
	 * avoid thousands of calls for the usual tiny background images.
	 */
	int bw = x1 - x0, periods = h < 64 ? (64 + h - 1) / h : 1;
	int bh, row, col, sx, sy;
	uint32_t *buf;

	if (periods > (y1 - y0 + h - 1) / h) {
		periods = (y1 - y0 + h - 1) / h;
	}
	bh = min(periods * h, y1 - y0);
	buf = malloc((size_t)bw * bh * sizeof(uint32_t));
	if (buf == NULL) {
		return NSERROR_NOMEM;
	}

	sx = (x0 - x) % w;
	if (sx < 0) {
		sx += w;
	}
	sy = (y0 - y) % h;
	if (sy < 0) {
		sy += h;
	}
	for (row = 0; row < bh; row++) {
		uint32_t *out = buf + (size_t)row * bw;

		if (row >= h) {
			memcpy(out, out - (size_t)h * bw,
					bw * sizeof(uint32_t));
			continue;
		}
		const uint32_t *in = pixels + (size_t)((sy + row) % h) * w;
		for (col = 0; col < bw;) {
			int from = col ? 0 : sx;
			int len = min(w - from, bw - col);

			memcpy(out + col, in + from, len * sizeof(uint32_t));
			col += len;
		}
	}

	/* the buffer only repeats seamlessly if it holds whole periods; if
	 * not, it covers the area in one go
	 */
	for (; y0 < y1; y0 += bh) {
		blit(r, buf, bw, x0, y0, bw, bh, opaque);
	}
	free(buf);
	return NSERROR_OK;
}

static nserror plot_bitmap(const struct redraw_context *ctx,
		struct bitmap *bm, int x, int y, int width, int height,
		colour bg, bitmap_flags_t flags)
{
	struct ns_renderer *r = RENDERER(ctx);
	const uint32_t *pixels;
	int x0, y0, x1, y1;

	if (width <= 0 || height <= 0) {
		return NSERROR_OK;
	}
	x += r->ox;
	y += r->oy;

	/* the visible part of the area that gets covered */
	x0 = r->clip.x0;
	y0 = r->clip.y0;
	x1 = r->clip.x1;
	y1 = r->clip.y1;
	if (!(flags & BITMAPF_REPEAT_X)) {
		x0 = max(x0, x);
		x1 = min(x1, x + width);
	}
	if (!(flags & BITMAPF_REPEAT_Y)) {
		y0 = max(y0, y);
		y1 = min(y1, y + height);
	}
	if (x0 >= x1 || y0 >= y1) {
		return NSERROR_OK;
	}

	/* solid colours are often done as a stretched pixel */
	if (bm->width == 1 && bm->height == 1) {
		uint32_t p = bm->pixels[0];

		if (bm->opaque || (p >> 24) == 0xff) {
			fill(r, x0, y0, x1, y1, p & 0xffffff);
			return NSERROR_OK;
		}
		if ((p >> 24) == 0) {
			return NSERROR_OK;
		}
	}

	pixels = ns_bitmap_scaled(bm, width, height);
	if (pixels == NULL) {
		/* too large to scale whole, only make the visible part */
		uint32_t *part;
		int w = x1 - x0, h = y1 - y0;

		if (flags & (BITMAPF_REPEAT_X | BITMAPF_REPEAT_Y)) {
			return NSERROR_NOMEM;
		}
		part = malloc((size_t)w * h * sizeof(uint32_t));
		if (part == NULL ||
		    !ns_scale_argb(bm->pixels, bm->width, bm->height,
				bm->width, width, height,
				x0 - x, y0 - y, w, h, part, w)) {
			free(part);
			return NSERROR_NOMEM;
		}
		blit(r, part, w, x0, y0, w, h, bm->opaque);
		free(part);
		return NSERROR_OK;
	}

	if (x0 >= x && x1 <= x + width && y0 >= y && y1 <= y + height) {
		blit(r, pixels, width, x, y, width, height, bm->opaque);
		return NSERROR_OK;
	}
	return tile(r, pixels, width, height, x, y, x0, y0, x1, y1,
			bm->opaque);
}

static nserror plot_text(const struct redraw_context *ctx,
		const plot_font_style_t *fstyle, int x, int y,
		const char *text, size_t length)
{
	struct ns_renderer *r = RENDERER(ctx);

	x += r->ox;
	y += r->oy;
	if (length == 0 || x > r->clip.x1 || x < -FAR_AWAY ||
	    y < -FAR_AWAY || y > FAR_AWAY || r->clip.x0 >= r->clip.x1) {
		return NSERROR_OK;
	}
	if (!ns_font_select(r->rp, &r->font, fstyle)) {
		return NSERROR_INVALID;
	}
	SetRPAttrs(r->rp, RPTAG_PenMode, FALSE,
			RPTAG_FgColor, TO_RGB(fstyle->foreground), TAG_DONE);
	Move(r->rp, x, y);
	TT_Text(r->rp, (APTR)text, utf8_bounded_length(text, length));
	return NSERROR_OK;
}

const struct plotter_table ns_plotters = {
	.clip = plot_clip,
	.arc = plot_arc,
	.disc = plot_disc,
	.line = plot_line,
	.rectangle = plot_rectangle,
	.polygon = plot_polygon,
	.path = plot_path,
	.bitmap = plot_bitmap,
	.text = plot_text,
	.option_knockout = true,
};
