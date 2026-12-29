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
 * The system clipboard, IFF FTXT with a CSET chunk to mark UTF-8.
 */

#include <stdlib.h>
#include <string.h>

#include <devices/clipboard.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/iffparse.h>

#include "utils/errors.h"
#include "netsurf/clipboard.h"
#include "netsurf/utf8.h"

#include "morphos/gui.h"
#include "morphos/muiutil.h"

#define NS_ID_FTXT MAKE_ID('F', 'T', 'X', 'T')
#define NS_ID_CHRS MAKE_ID('C', 'H', 'R', 'S')
#define NS_ID_CSET MAKE_ID('C', 'S', 'E', 'T')

#define CODESET_UTF8 1

struct cset {
	LONG codeset;
	LONG reserved[7];
};

static struct IFFHandle *clip_open(LONG mode)
{
	struct IFFHandle *iff = AllocIFF();

	if (iff == NULL) {
		return NULL;
	}
	iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP);
	if (iff->iff_Stream != 0) {
		InitIFFasClip(iff);
		if (OpenIFF(iff, mode) == 0) {
			return iff;
		}
		CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
	}
	FreeIFF(iff);
	return NULL;
}

static void clip_close(struct IFFHandle *iff)
{
	CloseIFF(iff);
	CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
	FreeIFF(iff);
}

static void clipboard_get(char **buffer, size_t *length)
{
	struct IFFHandle *iff = clip_open(IFFF_READ);
	LONG codeset = 0;
	char *text = NULL;
	size_t len = 0;

	*buffer = NULL;
	*length = 0;
	if (iff == NULL) {
		return;
	}

	if (StopChunk(iff, NS_ID_FTXT, NS_ID_CHRS) == 0 &&
	    StopChunk(iff, NS_ID_FTXT, NS_ID_CSET) == 0) {
		while (ParseIFF(iff, IFFPARSE_SCAN) == 0) {
			struct ContextNode *cn = CurrentChunk(iff);

			if (cn == NULL) {
				continue;
			}
			if (cn->cn_ID == NS_ID_CSET) {
				LONG set;

				if (ReadChunkBytes(iff, &set, sizeof(set)) ==
						sizeof(set)) {
					codeset = set;
				}
			} else if (cn->cn_ID == NS_ID_CHRS && cn->cn_Size > 0) {
				/* there may be several of these */
				char *t = realloc(text, len + cn->cn_Size + 1);
				LONG got;

				if (t == NULL) {
					break;
				}
				text = t;
				got = ReadChunkBytes(iff, text + len,
						cn->cn_Size);
				if (got > 0) {
					len += got;
				}
				text[len] = '\0';
			}
		}
	}
	clip_close(iff);

	if (text != NULL && len > 0 && codeset != CODESET_UTF8) {
		char *utf8;

		if (ns_utf8_table->local_to_utf8(text, len, &utf8) !=
				NSERROR_OK) {
			utf8 = NULL;
		}
		free(text);
		text = utf8;
		len = utf8 ? strlen(utf8) : 0;
	}
	if (len == 0) {
		free(text);
		return;
	}
	*buffer = text;
	*length = len;
}

static bool write_chunk(struct IFFHandle *iff, LONG id, const void *data,
		LONG size)
{
	return PushChunk(iff, 0, id, size) == 0 &&
		WriteChunkBytes(iff, (APTR)data, size) == size &&
		PopChunk(iff) == 0;
}

static void clipboard_set(const char *buffer, size_t length,
		nsclipboard_styles styles[], int n_styles)
{
	static const struct cset utf8_set = { CODESET_UTF8, { 0 } };
	struct IFFHandle *iff;
	size_t i;

	if (length == 0) {
		return;
	}
	iff = clip_open(IFFF_WRITE);
	if (iff == NULL) {
		return;
	}
	/* leave out the CSET for ASCII, not everything understands it */
	for (i = 0; i < length && !(buffer[i] & 0x80); i++) {
	}
	if (PushChunk(iff, NS_ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN) == 0 &&
	    (i == length || write_chunk(iff, NS_ID_CSET, &utf8_set,
				sizeof(utf8_set))) &&
	    write_chunk(iff, NS_ID_CHRS, buffer, length)) {
		PopChunk(iff);
	}
	clip_close(iff);
}

static struct gui_clipboard_table clipboard_table = {
	.get = clipboard_get,
	.set = clipboard_set,
};

struct gui_clipboard_table *ns_clipboard_table = &clipboard_table;
