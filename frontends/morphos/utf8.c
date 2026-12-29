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
 * Conversion between UTF-8 and the system's 8 bit encoding, which is
 * defined by the active keymap on MorphOS.
 */

#include <stdlib.h>
#include <string.h>

#include <proto/keymap.h>

#include "utils/errors.h"
#include "utils/utf8.h"
#include "netsurf/utf8.h"

#include "morphos/gui.h"

static nserror to_local(const char *string, size_t len, char **result)
{
	struct KeyMap *keymap = AskKeyMapDefault();
	size_t in = 0, out = 0;
	char *buf;

	if (len == 0) {
		len = strlen(string);
	}
	buf = malloc(len + 1);
	if (buf == NULL) {
		return NSERROR_NOMEM;
	}
	while (in < len && string[in] != '\0') {
		unsigned char c = string[in];

		if (c < 0x80) {
			buf[out++] = c;
			in++;
		} else {
			uint32_t ucs = utf8_to_ucs4(string + in, len - in);
			char ansi;

			in = utf8_next(string, len, in);
			switch (ucs) {
			case 0x2018: case 0x2019:
				buf[out++] = '\'';
				continue;
			case 0x201c: case 0x201d:
				buf[out++] = '"';
				continue;
			case 0x2010: case 0x2011: case 0x2012:
			case 0x2013: case 0x2014:
				buf[out++] = '-';
				continue;
			case 0x2022:
				buf[out++] = '*';
				continue;
			}
			ansi = ToANSI(ucs, keymap);
			buf[out++] = ansi ? ansi : '?';
		}
	}
	buf[out] = '\0';
	*result = buf;
	return NSERROR_OK;
}

static nserror from_local(const char *string, size_t len, char **result)
{
	struct KeyMap *keymap = AskKeyMapDefault();
	size_t in, out = 0;
	char *buf;

	if (len == 0) {
		len = strlen(string);
	}
	buf = malloc(len * 4 + 1);
	if (buf == NULL) {
		return NSERROR_NOMEM;
	}
	for (in = 0; in < len && string[in] != '\0'; in++) {
		unsigned char c = string[in];

		if (c < 0x80) {
			buf[out++] = c;
		} else {
			out += utf8_from_ucs4(ToUCS4(c, keymap), buf + out);
		}
	}
	buf[out] = '\0';
	*result = buf;
	return NSERROR_OK;
}

static struct gui_utf8_table utf8_table = {
	.utf8_to_local = to_local,
	.local_to_utf8 = from_local,
};

struct gui_utf8_table *ns_utf8_table = &utf8_table;
