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
 * Platform independent polygon filling, path flattening and image scaling.
 *
 * Nothing in here depends on MorphOS so it can be tested on any host.
 */

#ifndef NETSURF_MORPHOS_RASTER_H
#define NETSURF_MORPHOS_RASTER_H

#include <stdbool.h>
#include <stdint.h>

/** a set of closed contours */
struct ns_poly {
	float *pts;	/**< x,y pairs */
	int npts;	/**< number of points */
	int apts;	/**< allocated points */
	int *ends;	/**< index one past the last point of each contour */
	int nends;
	int aends;
	bool failed;	/**< an allocation failed */
};

/** half open clip rectangle */
struct ns_clip {
	int x0, y0, x1, y1;
};

/** receives horizontal runs [x0, x1) already clipped */
typedef void (*ns_span_fn)(void *pw, int x0, int x1, int y);

void ns_poly_init(struct ns_poly *p);
void ns_poly_fini(struct ns_poly *p);
void ns_poly_point(struct ns_poly *p, float x, float y);
/** finish the current contour, if it has any points */
void ns_poly_end(struct ns_poly *p);
void ns_poly_bezier(struct ns_poly *p, float x0, float y0, float x1, float y1,
		float x2, float y2, float x3, float y3);
/** add an arc, angles in degrees anticlockwise from three o'clock */
void ns_poly_arc(struct ns_poly *p, float cx, float cy, float radius,
		float a1, float a2);
/** add the outline of a thick line segment as a contour */
void ns_poly_segment(struct ns_poly *p, float x0, float y0,
		float x1, float y1, float width);

/** fill the contours using the nonzero winding rule */
bool ns_poly_fill(const struct ns_poly *p, const struct ns_clip *clip,
		ns_span_fn span, void *pw);

/**
 * Scale a window of an ARGB image.
 *
 * Produces the ww x wh pixels at wx,wy of src scaled to dw x dh. Box
 * filtering is used when shrinking, nearest neighbour when enlarging.
 * Strides are in pixels.
 */
bool ns_scale_argb(const uint32_t *src, int sw, int sh, int sstride,
		int dw, int dh, int wx, int wy, int ww, int wh,
		uint32_t *dst, int dstride);

/**
 * Work out the transparency of a picture that was drawn twice, on white and
 * on black.
 */
void ns_find_alpha(const uint32_t *white, const uint32_t *black,
		uint32_t *argb, size_t count);

#endif
