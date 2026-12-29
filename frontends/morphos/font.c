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
 * Text measurement and font selection using ttengine.library.
 */

#include <stdlib.h>
#include <string.h>

#include <graphics/rastport.h>
#include <graphics/rpattr.h>
#include <libraries/ttengine.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/ttengine.h>

#include "utils/log.h"
#include "utils/nsoption.h"
#include "utils/utf8.h"
#include "netsurf/browser.h"
#include "netsurf/layout.h"
#include "netsurf/plot_style.h"

#include "morphos/font.h"
#include "morphos/gui.h"

#define MAX_FAMILIES 8
#define MAX_FONTS 48

struct font {
	struct font *next;	/* most recently used first */
	unsigned long id;	/* never reused, unlike addresses */
	APTR tt;
	lwc_string *families[MAX_FAMILIES];
	int nfamilies;
	plot_font_generic_family_t generic;
	int size, weight;
	bool italic;
};

static struct font *fonts;
static unsigned long next_id = 1;
static struct RastPort measure_rp;
static unsigned long measure_font;
static bool initialised;

/* Always present on MorphOS come the DejaVu fonts; the generic names are
 * resolved by the TTEngine configuration and are the last resort.
 */
static const char * const generic_names[PLOT_FONT_FAMILY_COUNT][3] = {
	[PLOT_FONT_FAMILY_SANS_SERIF] = { "DejaVu Sans", "Bitstream Vera Sans", "sans" },
	[PLOT_FONT_FAMILY_SERIF] = { "DejaVu Serif", "Bitstream Vera Serif", "serif" },
	[PLOT_FONT_FAMILY_MONOSPACE] = { "DejaVu Sans Mono", "Bitstream Vera Sans Mono", "mono" },
	[PLOT_FONT_FAMILY_CURSIVE] = { "Comic Sans MS", "DejaVu Serif", "serif" },
	[PLOT_FONT_FAMILY_FANTASY] = { "Impact", "DejaVu Sans", "sans" },
};

static const char *option_name(plot_font_generic_family_t generic)
{
	switch (generic) {
	case PLOT_FONT_FAMILY_SERIF:
		return nsoption_charp(font_serif);
	case PLOT_FONT_FAMILY_MONOSPACE:
		return nsoption_charp(font_mono);
	case PLOT_FONT_FAMILY_CURSIVE:
		return nsoption_charp(font_cursive);
	case PLOT_FONT_FAMILY_FANTASY:
		return nsoption_charp(font_fantasy);
	default:
		return nsoption_charp(font_sans);
	}
}

static void font_free(struct font *f)
{
	int i;

	if (f->tt != NULL) {
		TT_CloseFont(f->tt);
	}
	for (i = 0; i < f->nfamilies; i++) {
		lwc_string_unref(f->families[i]);
	}
	free(f);
}

static struct font *font_open(const plot_font_style_t *fstyle, int size)
{
	const char *table[MAX_FAMILIES + 6];
	const char *opt;
	struct font *f;
	int i, n = 0;

	f = calloc(1, sizeof(*f));
	if (f == NULL) {
		return NULL;
	}
	if (fstyle->families != NULL) {
		while (f->nfamilies < MAX_FAMILIES &&
		       fstyle->families[f->nfamilies] != NULL) {
			lwc_string *s = fstyle->families[f->nfamilies];

			f->families[f->nfamilies++] = lwc_string_ref(s);
			/* lwc strings are always terminated */
			table[n++] = lwc_string_data(s);
		}
	}
	f->generic = fstyle->family < PLOT_FONT_FAMILY_COUNT ?
			fstyle->family : PLOT_FONT_FAMILY_SANS_SERIF;
	f->size = size;
	f->weight = fstyle->weight;
	f->italic = (fstyle->flags & (FONTF_ITALIC | FONTF_OBLIQUE)) != 0;

	opt = option_name(f->generic);
	if (opt != NULL && *opt != '\0') {
		table[n++] = opt;
	}
	for (i = 0; i < 3; i++) {
		table[n++] = generic_names[f->generic][i];
	}
	table[n++] = "sans";
	table[n] = NULL;

	f->tt = TT_OpenFont(TT_FamilyTable, (ULONG)table,
			TT_FontSize, size,
			TT_FontWeight, f->weight,
			TT_FontStyle, f->italic ? TT_FontStyle_Italic :
					TT_FontStyle_Regular,
			TAG_DONE);
	if (f->tt == NULL) {
		NSLOG(netsurf, WARNING, "no font for %s size %d",
				table[0], size);
		font_free(f);
		return NULL;
	}
	f->id = next_id++;
	return f;
}

static bool font_matches(const struct font *f,
		const plot_font_style_t *fstyle, int size)
{
	int i = 0;

	if (f->size != size || f->weight != fstyle->weight ||
	    f->generic != fstyle->family ||
	    f->italic != ((fstyle->flags &
				(FONTF_ITALIC | FONTF_OBLIQUE)) != 0)) {
		return false;
	}
	if (fstyle->families != NULL) {
		for (; i < MAX_FAMILIES && fstyle->families[i] != NULL; i++) {
			/* interned, so pointers identify the string */
			if (i >= f->nfamilies ||
			    f->families[i] != fstyle->families[i]) {
				return false;
			}
		}
	}
	return i == f->nfamilies;
}

static struct font *font_get(const plot_font_style_t *fstyle)
{
	struct font **link, *f;
	int size, count = 0;

	/* points to pixels */
	size = (int)(((int64_t)fstyle->size * browser_get_dpi() / 72 +
			PLOT_STYLE_SCALE / 2) >> PLOT_STYLE_RADIX);
	if (size < 1) {
		size = 1;
	} else if (size > 500) {
		size = 500;
	}

	for (link = &fonts; (f = *link) != NULL; link = &f->next) {
		if (font_matches(f, fstyle, size)) {
			*link = f->next;
			f->next = fonts;
			fonts = f;
			return f;
		}
	}

	f = font_open(fstyle, size);
	if (f == NULL) {
		return NULL;
	}
	f->next = fonts;
	fonts = f;

	/* Drop the least recently used. Rastports keep the font they have
	 * selected alive only by our ids, so a closed font is never used:
	 * ids do not match and a new one is set before any drawing.
	 */
	for (link = &fonts; *link != NULL; link = &(*link)->next) {
		if (++count > MAX_FONTS) {
			struct font *old = *link;

			*link = NULL;
			while (old != NULL) {
				struct font *next = old->next;

				font_free(old);
				old = next;
			}
			break;
		}
	}
	return f;
}

bool ns_font_select(struct RastPort *rp, unsigned long *current,
		const plot_font_style_t *fstyle)
{
	struct font *f = font_get(fstyle);

	if (f == NULL) {
		return false;
	}
	if (*current != f->id) {
		if (!TT_SetFont(rp, f->tt)) {
			*current = 0;
			return false;
		}
		TT_SetAttrs(rp, TT_Antialias, TT_Antialias_On,
				TT_Encoding, TT_Encoding_UTF8, TAG_DONE);
		*current = f->id;
	}
	return true;
}

void ns_font_flush(void)
{
	while (fonts != NULL) {
		struct font *f = fonts;

		fonts = f->next;
		font_free(f);
	}
}

bool ns_font_init(void)
{
	InitRastPort(&measure_rp);
	measure_font = 0;
	initialised = true;
	return true;
}

void ns_font_fini(void)
{
	if (initialised) {
		TT_DoneRastPort(&measure_rp);
		initialised = false;
	}
	measure_font = 0;
	ns_font_flush();
}

/* TTEngine counts characters where NetSurf counts bytes */

static int text_width(const char *string, size_t bytes)
{
	size_t chars = utf8_bounded_length(string, bytes);

	return chars ? (int)TT_TextLength(&measure_rp, (APTR)string, chars) : 0;
}

/* the number of bytes whose characters fit entirely in the width */
static size_t text_fit(const char *string, size_t length, int x)
{
	struct TextExtent te;
	size_t chars = utf8_bounded_length(string, length);
	ULONG fit;

	if (x <= 0 || chars == 0) {
		return 0;
	}
	if (chars > 0xffff) {
		chars = 0xffff;
	}
	fit = TT_TextFit(&measure_rp, (APTR)string, chars, &te, NULL, 1,
			x > 32767 ? 32767 : x, 32767);
	return utf8_bounded_byte_length(string, length, fit);
}

static nserror font_width(const plot_font_style_t *fstyle, const char *string,
		size_t length, int *width)
{
	*width = 0;
	if (length == 0) {
		return NSERROR_OK;
	}
	if (!ns_font_select(&measure_rp, &measure_font, fstyle)) {
		return NSERROR_INVALID;
	}
	*width = text_width(string, length);
	return NSERROR_OK;
}

static nserror font_position(const plot_font_style_t *fstyle,
		const char *string, size_t length, int x,
		size_t *char_offset, int *actual_x)
{
	size_t off;
	int w;

	*char_offset = 0;
	*actual_x = 0;
	if (length == 0) {
		return NSERROR_OK;
	}
	if (!ns_font_select(&measure_rp, &measure_font, fstyle)) {
		return NSERROR_INVALID;
	}

	off = text_fit(string, length, x);
	w = text_width(string, off);
	if (off < length) {
		/* the boundary after the next character may be closer */
		size_t next = utf8_next(string, length, off);
		int nw = text_width(string, next);

		if (nw - x < x - w) {
			off = next;
			w = nw;
		}
	}
	*char_offset = off;
	*actual_x = w;
	return NSERROR_OK;
}

static nserror font_split(const plot_font_style_t *fstyle,
		const char *string, size_t length, int x,
		size_t *char_offset, int *actual_x)
{
	size_t off, i;

	*char_offset = length;
	*actual_x = 0;
	if (length == 0) {
		return NSERROR_OK;
	}
	if (!ns_font_select(&measure_rp, &measure_font, fstyle)) {
		return NSERROR_INVALID;
	}

	off = text_fit(string, length, x);
	if (off < length) {
		/* the last space that fits, a space may itself overhang */
		for (i = off; i > 0 && string[i] != ' '; i--) {
		}
		if (i == 0) {
			/* nothing fits: overflow up to the first space */
			for (i = off > 0 ? off : 1;
			     i < length && string[i] != ' '; i++) {
			}
		}
		off = i;
	}
	*char_offset = off;
	*actual_x = text_width(string, off);
	return NSERROR_OK;
}

static struct gui_layout_table layout_table = {
	.width = font_width,
	.position = font_position,
	.split = font_split,
};

struct gui_layout_table *ns_layout_table = &layout_table;
