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

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "morphos/raster.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void ns_poly_init(struct ns_poly *p)
{
	memset(p, 0, sizeof(*p));
}

void ns_poly_fini(struct ns_poly *p)
{
	free(p->pts);
	free(p->ends);
	ns_poly_init(p);
}

void ns_poly_point(struct ns_poly *p, float x, float y)
{
	if (p->npts == p->apts) {
		int n = p->apts ? p->apts * 2 : 64;
		float *t = realloc(p->pts, n * 2 * sizeof(float));
		if (t == NULL) {
			p->failed = true;
			return;
		}
		p->pts = t;
		p->apts = n;
	}
	p->pts[p->npts * 2] = x;
	p->pts[p->npts * 2 + 1] = y;
	p->npts++;
}

void ns_poly_end(struct ns_poly *p)
{
	int start = p->nends ? p->ends[p->nends - 1] : 0;

	if (p->npts == start) {
		return;
	}
	if (p->nends == p->aends) {
		int n = p->aends ? p->aends * 2 : 16;
		int *t = realloc(p->ends, n * sizeof(int));
		if (t == NULL) {
			p->failed = true;
			return;
		}
		p->ends = t;
		p->aends = n;
	}
	p->ends[p->nends++] = p->npts;
}

void ns_poly_bezier(struct ns_poly *p, float x0, float y0, float x1, float y1,
		float x2, float y2, float x3, float y3)
{
	float len = hypotf(x1 - x0, y1 - y0) + hypotf(x2 - x1, y2 - y1) +
			hypotf(x3 - x2, y3 - y2);
	int i, n = 2 + (int)(sqrtf(len) * 1.5f);

	if (!(len < 1e6f) || n > 200) {
		n = 200;
	}
	for (i = 1; i <= n; i++) {
		float t = (float)i / n, u = 1 - t;
		float a = u * u * u, b = 3 * u * u * t;
		float c = 3 * u * t * t, d = t * t * t;

		ns_poly_point(p, a * x0 + b * x1 + c * x2 + d * x3,
				a * y0 + b * y1 + c * y2 + d * y3);
	}
}

void ns_poly_arc(struct ns_poly *p, float cx, float cy, float radius,
		float a1, float a2)
{
	int i, n;

	while (a2 <= a1) {
		a2 += 360;
	}
	n = 4 + (int)(sqrtf(radius) * (a2 - a1) / 45);
	if (n > 720) {
		n = 720;
	}
	for (i = 0; i <= n; i++) {
		float a = (a1 + (a2 - a1) * i / n) * (float)M_PI / 180;

		ns_poly_point(p, cx + radius * cosf(a), cy - radius * sinf(a));
	}
}

void ns_poly_segment(struct ns_poly *p, float x0, float y0,
		float x1, float y1, float width)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = hypotf(dx, dy);
	float nx, ny;

	if (len < 1e-6f) {
		return;
	}
	if (width < 1) {
		width = 1;
	}
	nx = -dy / len * width / 2;
	ny = dx / len * width / 2;

	ns_poly_point(p, x0 + nx, y0 + ny);
	ns_poly_point(p, x1 + nx, y1 + ny);
	ns_poly_point(p, x1 - nx, y1 - ny);
	ns_poly_point(p, x0 - nx, y0 - ny);
	ns_poly_end(p);
}

struct edge {
	float x0, y0, y1;	/* y0 < y1 */
	float slope;
	int dir;
};

struct crossing {
	float x;
	int dir;
};

static int edge_cmp(const void *a, const void *b)
{
	const struct edge *ea = a, *eb = b;

	return (ea->y0 > eb->y0) - (ea->y0 < eb->y0);
}

/* first pixel whose centre is at or right of x, clamped */
static int pixel_at(float x, const struct ns_clip *clip)
{
	if (x <= clip->x0) {
		return clip->x0;
	}
	if (x >= clip->x1) {
		return clip->x1;
	}
	return (int)ceilf(x - 0.5f);
}

bool ns_poly_fill(const struct ns_poly *p, const struct ns_clip *clip,
		ns_span_fn span, void *pw)
{
	struct edge *edges;
	struct crossing *cross;
	int *active;
	int nedges = 0, nactive = 0, next = 0, c, i, j, y, start = 0;

	if (p->failed) {
		return false;
	}
	if (p->npts < 3 || clip->x1 <= clip->x0 || clip->y1 <= clip->y0) {
		return true;
	}

	edges = malloc(p->npts * sizeof(*edges));
	cross = malloc(p->npts * sizeof(*cross));
	active = malloc(p->npts * sizeof(*active));
	if (edges == NULL || cross == NULL || active == NULL) {
		free(edges);
		free(cross);
		free(active);
		return false;
	}

	for (c = 0; c < p->nends; c++) {
		int end = p->ends[c];

		for (i = start; i < end; i++) {
			const float *a = &p->pts[i * 2];
			const float *b = &p->pts[(i + 1 < end ? i + 1 : start) * 2];
			struct edge *e = &edges[nedges];

			/* the negated test also rejects NaNs */
			if (!(a[1] < b[1]) && !(a[1] > b[1])) {
				continue;
			}
			e->dir = a[1] < b[1] ? 1 : -1;
			if (e->dir < 0) {
				const float *t = a;
				a = b;
				b = t;
			}
			if (b[1] <= clip->y0 || a[1] >= clip->y1) {
				continue;
			}
			e->x0 = a[0];
			e->y0 = a[1];
			e->y1 = b[1];
			e->slope = (b[0] - a[0]) / (b[1] - a[1]);
			nedges++;
		}
		start = end;
	}
	qsort(edges, nedges, sizeof(*edges), edge_cmp);

	for (y = clip->y0; y < clip->y1; y++) {
		float sy = y + 0.5f;
		int wind = 0, n = 0;

		if (nactive == 0 && next == nedges) {
			break;
		}
		while (next < nedges && edges[next].y0 <= sy) {
			active[nactive++] = next++;
		}
		for (i = j = 0; i < nactive; i++) {
			const struct edge *e = &edges[active[i]];
			struct crossing cr;
			int k;

			if (e->y1 <= sy) {
				continue;
			}
			active[j++] = active[i];

			cr.x = e->x0 + (sy - e->y0) * e->slope;
			cr.dir = e->dir;
			for (k = n++; k > 0 && cross[k - 1].x > cr.x; k--) {
				cross[k] = cross[k - 1];
			}
			cross[k] = cr;
		}
		nactive = j;

		for (i = 0; i < n; i++) {
			int was = wind;

			wind += cross[i].dir;
			if (was == 0) {
				start = i;
			} else if (wind == 0) {
				int x0 = pixel_at(cross[start].x, clip);
				int x1 = pixel_at(cross[i].x, clip);

				if (x1 > x0) {
					span(pw, x0, x1, y);
				}
			}
		}
	}

	free(edges);
	free(cross);
	free(active);
	return true;
}

bool ns_scale_argb(const uint32_t *src, int sw, int sh, int sstride,
		int dw, int dh, int wx, int wy, int ww, int wh,
		uint32_t *dst, int dstride)
{
	int x, y, *xs;

	if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || ww <= 0 || wh <= 0) {
		return true;
	}

	/* source column range for each output column */
	xs = malloc(ww * 2 * sizeof(int));
	if (xs == NULL) {
		return false;
	}
	for (x = 0; x < ww; x++) {
		int a = (int)((int64_t)(wx + x) * sw / dw);
		int b = (int)((int64_t)(wx + x + 1) * sw / dw);

		xs[x * 2] = a;
		xs[x * 2 + 1] = b > a ? b : a + 1;
	}

	for (y = 0; y < wh; y++) {
		int sy0 = (int)((int64_t)(wy + y) * sh / dh);
		int sy1 = (int)((int64_t)(wy + y + 1) * sh / dh);
		uint32_t *out = dst + y * dstride;

		if (sy1 <= sy0) {
			sy1 = sy0 + 1;
		}
		for (x = 0; x < ww; x++) {
			int sx0 = xs[x * 2], sx1 = xs[x * 2 + 1], sx, sy;
			uint64_t a = 0, r = 0, g = 0, b = 0;
			uint32_t n = (sx1 - sx0) * (sy1 - sy0);

			if (n == 1) {
				out[x] = src[sy0 * sstride + sx0];
				continue;
			}
			for (sy = sy0; sy < sy1; sy++) {
				const uint32_t *row = src + sy * sstride;

				for (sx = sx0; sx < sx1; sx++) {
					uint32_t p = row[sx], pa = p >> 24;

					/* weight colour by its alpha */
					a += pa;
					r += pa * ((p >> 16) & 0xff);
					g += pa * ((p >> 8) & 0xff);
					b += pa * (p & 0xff);
				}
			}
			if (a == 0) {
				out[x] = 0;
			} else {
				out[x] = (uint32_t)((a + n / 2) / n) << 24 |
					(uint32_t)((r + a / 2) / a) << 16 |
					(uint32_t)((g + a / 2) / a) << 8 |
					(uint32_t)((b + a / 2) / a);
			}
		}
	}

	free(xs);
	return true;
}

void ns_find_alpha(const uint32_t *white, const uint32_t *black,
		uint32_t *argb, size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		int least = 255, a, shift;
		uint32_t p = 0;

		/* what is opaque looks the same on both, what is not differs
		 * by the part of the background that is showing
		 */
		for (shift = 0; shift < 24; shift += 8) {
			int diff = (int)(white[i] >> shift & 0xff) -
					(int)(black[i] >> shift & 0xff);

			if (diff < least) {
				least = diff < 0 ? 0 : diff;
			}
		}
		a = 255 - least;
		if (a > 0) {
			for (shift = 0; shift < 24; shift += 8) {
				int c = ((int)(black[i] >> shift & 0xff) * 255 +
						a / 2) / a;

				p |= (uint32_t)(c > 255 ? 255 : c) << shift;
			}
		}
		argb[i] = (uint32_t)a << 24 | p;
	}
}
