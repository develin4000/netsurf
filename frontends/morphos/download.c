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
 * Saving downloads, with a progress window for each.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <proto/dos.h>

#include <nsutils/time.h>

#include "utils/nsoption.h"
#include "utils/string.h"
#include "netsurf/download.h"
#include "desktop/download.h"

#include "morphos/gui.h"
#include "morphos/muiutil.h"

#define UPDATE_MS 250

struct gui_download_window {
	struct gui_download_window *next;
	struct download_context *ctx;	/**< NULL once finished */
	Object *win, *gauge, *text, *button;
	char *path;
	BPTR fh;
	uint64_t received, total;	/* total is 0 if unknown */
	uint64_t updated;
	bool finished;		/**< no more data will come */
	bool failed;
	bool close;		/**< the window should go */
	char progress[128];
};

static struct gui_download_window *downloads;

static void show_progress(struct gui_download_window *dw)
{
	/* human_friendly_bytesize() has a small ring of static buffers */
	if (dw->total > 0) {
		uint64_t percent = dw->received * 100 / dw->total;

		set(dw->gauge, MUIA_Gauge_Current,
				percent > 100 ? 100 : (ULONG)percent);
		snprintf(dw->progress, sizeof(dw->progress), "%s / %s",
				human_friendly_bytesize(dw->received),
				human_friendly_bytesize(dw->total));
	} else {
		snprintf(dw->progress, sizeof(dw->progress), "%s",
				human_friendly_bytesize(dw->received));
	}
	set(dw->text, MUIA_Text_Contents, (ULONG)dw->progress);
}

static void finish(struct gui_download_window *dw, const char *error)
{
	if (dw->finished) {
		return;
	}
	dw->finished = true;
	if (dw->fh != 0) {
		if (!Close(dw->fh) && error == NULL) {
			error = ns_msg("SaveError");
		}
		dw->fh = 0;
	}
	if (error == NULL) {
		dw->close = true;
		return;
	}
	dw->failed = true;
	DeleteFile(dw->path);	/* it is incomplete */
	set(dw->text, MUIA_Text_Contents, (ULONG)error);
	set(dw->button, MUIA_Text_Contents, (ULONG)ns_msg("Close"));
}

static void close_request(void *pw, ULONG arg)
{
	struct gui_download_window *dw = pw;

	if (!dw->finished) {
		download_context_abort(dw->ctx);
		finish(dw, "");
	}
	dw->close = true;
}

static struct gui_download_window *download_create(
		struct download_context *ctx, struct gui_window *parent)
{
	struct gui_download_window *dw;
	char *name, *p;

	dw = calloc(1, sizeof(*dw));
	if (dw == NULL) {
		return NULL;
	}

	/* the server chose the name: do not let it choose a directory */
	name = ns_to_local(download_context_get_filename(ctx));
	for (p = name; p != NULL && *p != '\0'; p++) {
		if (*p == '/' || *p == ':' || (unsigned char)*p < ' ') {
			*p = '_';
		}
	}
	dw->path = ns_ask_file(NULL, ns_msg("SaveAs"),
			nsoption_charp(download_dir), name, true);
	free(name);
	if (dw->path == NULL || !ns_may_overwrite(NULL, dw->path)) {
		goto fail;
	}
	dw->fh = Open(dw->path, MODE_NEWFILE);
	if (dw->fh == 0) {
		ns_warn(ns_msg("SaveError"), dw->path);
		goto fail;
	}

	dw->total = download_context_get_total_length(ctx);
	dw->win = MUI_NewObject((char *)MUIC_Window,
		MUIA_Window_Title, (ULONG)FilePart(dw->path),
		MUIA_Window_ID, MAKE_ID('N', 'S', 'D', 'L'),
		MUIA_Window_RootObject, (ULONG)MUI_NewObject((char *)MUIC_Group,
			MUIA_Group_Child, (ULONG)MUI_NewObject((char *)MUIC_Text,
				MUIA_Text_Contents, (ULONG)dw->path,
				MUIA_Text_SetMin, FALSE,
				TAG_DONE),
			MUIA_Group_Child, (ULONG)(dw->gauge = MUI_NewObject((char *)MUIC_Gauge,
				MUIA_Frame, MUIV_Frame_Gauge,
				MUIA_Gauge_Horiz, TRUE,
				MUIA_Gauge_Max, 100,
				MUIA_FixHeightTxt, (ULONG)"\n",
				TAG_DONE)),
			MUIA_Group_Child, (ULONG)(dw->text = MUI_NewObject((char *)MUIC_Text,
				MUIA_Frame, MUIV_Frame_Text,
				MUIA_Text_Contents, (ULONG)"",
				TAG_DONE)),
			MUIA_Group_Child, (ULONG)(dw->button = ns_button(ns_msg("Abort"), NULL)),
			TAG_DONE),
		TAG_DONE);
	if (dw->win == NULL) {
		Close(dw->fh);
		DeleteFile(dw->path);
		goto fail;
	}
	ns_notify(dw->win, MUIA_Window_CloseRequest, TRUE, close_request,
			dw, 0);
	ns_notify(dw->button, MUIA_Pressed, FALSE, close_request, dw, 0);
	DoMethod(ns_app, OM_ADDMEMBER, (ULONG)dw->win);
	set(dw->win, MUIA_Window_Open, TRUE);

	/* on failure the context stays with the core */
	dw->ctx = ctx;
	dw->next = downloads;
	downloads = dw;
	return dw;

fail:
	free(dw->path);
	free(dw);
	return NULL;
}

static nserror download_data(struct gui_download_window *dw,
		const char *data, unsigned int size)
{
	uint64_t now;

	if (dw->finished) {
		return NSERROR_SAVE_FAILED;
	}
	if (Write(dw->fh, (APTR)data, size) != (LONG)size) {
		finish(dw, ns_msg("SaveError"));
		return NSERROR_SAVE_FAILED;
	}
	dw->received += size;

	nsu_getmonotonic_ms(&now);
	if (now >= dw->updated + UPDATE_MS) {
		dw->updated = now;
		show_progress(dw);
	}
	return NSERROR_OK;
}

static void download_error(struct gui_download_window *dw,
		const char *error_msg)
{
	char *text = ns_to_local(error_msg);

	finish(dw, text ? text : "");
	free(text);
}

static void download_done(struct gui_download_window *dw)
{
	finish(dw, NULL);
}

static struct gui_download_table download_table = {
	.create = download_create,
	.data = download_data,
	.error = download_error,
	.done = download_done,
};

struct gui_download_table *ns_download_table = &download_table;

int ns_downloads_active(void)
{
	struct gui_download_window *dw;
	int n = 0;

	for (dw = downloads; dw != NULL; dw = dw->next) {
		n += !dw->finished;
	}
	return n;
}

void ns_downloads_reap(void)
{
	struct gui_download_window **link = &downloads, *dw;

	while ((dw = *link) != NULL) {
		/* not done earlier as the core still uses it in callbacks */
		if (dw->finished && dw->ctx != NULL) {
			download_context_destroy(dw->ctx);
			dw->ctx = NULL;
		}
		if (!dw->close) {
			link = &dw->next;
			continue;
		}
		*link = dw->next;
		set(dw->win, MUIA_Window_Open, FALSE);
		DoMethod(ns_app, OM_REMMEMBER, (ULONG)dw->win);
		MUI_DisposeObject(dw->win);
		free(dw->path);
		free(dw);
	}
}

void ns_downloads_fini(void)
{
	struct gui_download_window *dw;

	for (dw = downloads; dw != NULL; dw = dw->next) {
		close_request(dw, 0);
	}
	ns_downloads_reap();
}
