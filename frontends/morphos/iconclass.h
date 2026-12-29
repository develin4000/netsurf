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
 * Toolbar buttons with pictures and the animation shown while loading.
 */

#ifndef NETSURF_MORPHOS_ICONCLASS_H
#define NETSURF_MORPHOS_ICONCLASS_H

#include <stdbool.h>
#include <stdint.h>

#include <intuition/classusr.h>

struct ns_image {
	int width, height;
	const uint32_t *pixels;	/**< ARGB, not premultiplied */
};

enum ns_icon {
	NS_ICON_BACK,
	NS_ICON_FORWARD,
	NS_ICON_RELOAD,
	NS_ICON_STOP,
	NS_ICON_HOME,
	NS_ICON_COUNT
};

/** the first frame is for when nothing is loading */
#define NS_THROBBER_FRAMES 9

/* images.c */
extern const struct ns_image ns_icon_images[NS_ICON_COUNT][2]; /* 1: disabled */
extern const struct ns_image ns_throbber_images[NS_THROBBER_FRAMES];

bool ns_icon_class_init(void);
void ns_icon_class_fini(void);

/** a button to use like those of ns_button(), help must stay valid */
Object *ns_icon_button(enum ns_icon icon, const char *help);

/** just a picture, which has to stay valid */
Object *ns_picture(const struct ns_image *image);

Object *ns_throbber(void);
void ns_throbber_set_frame(Object *obj, int frame);

#endif
