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

#ifndef NETSURF_MORPHOS_FONT_H
#define NETSURF_MORPHOS_FONT_H

#include <stdbool.h>

struct RastPort;
struct plot_font_style;

bool ns_font_init(void);
void ns_font_fini(void);

/** forget cached fonts, for when the font options changed */
void ns_font_flush(void);

/**
 * Select the font for a style into a rastport.
 *
 * \param current the font token last selected into this rastport, updated.
 *                Start with 0.
 */
bool ns_font_select(struct RastPort *rp, unsigned long *current,
		const struct plot_font_style *fstyle);

#endif
