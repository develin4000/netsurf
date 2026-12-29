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
 * The settings window.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos/dos.h>
#include <proto/dos.h>

#include "utils/log.h"
#include "utils/nsoption.h"

#include "morphos/font.h"
#include "morphos/gui.h"
#include "morphos/muiutil.h"

enum field_type { F_STRING, F_NUMBER, F_BOOL };

/* font sizes are stored in tenths of a point */
static const struct field {
	enum field_type type;
	enum nsoption_e option;
	const char *label;
	int scale;
	const char *group;	/* starts a new group */
} fields[] = {
	{ F_STRING, NSOPTION_homepage_url, "Home page", 1, "General" },
	{ F_STRING, NSOPTION_download_dir, "Download drawer", 1, NULL },
	{ F_STRING, NSOPTION_accept_language, "Accepted languages", 1, NULL },
	{ F_BOOL, NSOPTION_enable_javascript, "JavaScript", 1, "Content" },
	{ F_BOOL, NSOPTION_foreground_images, "Images", 1, NULL },
	{ F_BOOL, NSOPTION_background_images, "Background images", 1, NULL },
	{ F_BOOL, NSOPTION_block_advertisements, "Hide advertisements", 1, NULL },
	{ F_BOOL, NSOPTION_foreground_new, "Show new tabs at once", 1, NULL },
	{ F_STRING, NSOPTION_font_sans, "Sans serif", 1, "Fonts" },
	{ F_STRING, NSOPTION_font_serif, "Serif", 1, NULL },
	{ F_STRING, NSOPTION_font_mono, "Monospaced", 1, NULL },
	{ F_NUMBER, NSOPTION_font_size, "Default size (pt)", 10, NULL },
	{ F_NUMBER, NSOPTION_font_min_size, "Minimum size (pt)", 10, NULL },
	{ F_BOOL, NSOPTION_http_proxy, "Use HTTP proxy", 1, "Network" },
	{ F_STRING, NSOPTION_http_proxy_host, "Proxy host", 1, NULL },
	{ F_NUMBER, NSOPTION_http_proxy_port, "Proxy port", 1, NULL },
};
#define NFIELDS (sizeof(fields) / sizeof(fields[0]))

static Object *win;	/* created when first used, belongs to the app */
static Object *objs[NFIELDS];

#define CHOICES NS_CONF_DIR "/Choices"
#define CHOICES_NEW NS_CONF_DIR "/Choices.new"

/* Write a new file and swap it in, so that a failure does not lose the old
 * settings. Returns 0 or a DOS error code.
 */
static LONG save(void)
{
	BPTR fh, lock;
	LONG err;

	lock = CreateDir(NS_CONF_DIR);	/* fails if it exists */
	if (lock != 0) {
		UnLock(lock);
	}

	/* the C library does not reliably keep the reason of a failure */
	fh = Open(CHOICES_NEW, MODE_NEWFILE);
	if (fh == 0) {
		err = IoErr();
		NSLOG(netsurf, ERROR, "cannot create %s, DOS error %d",
				CHOICES_NEW, (int)err);
		return err ? err : ERROR_OBJECT_NOT_FOUND;
	}
	Close(fh);
	if (nsoption_write(CHOICES_NEW, nsoptions, nsoptions_default) !=
			NSERROR_OK) {
		NSLOG(netsurf, ERROR, "cannot write %s", CHOICES_NEW);
		DeleteFile(CHOICES_NEW);
		return ERROR_WRITE_PROTECTED;
	}

	if (!DeleteFile(CHOICES)) {
		err = IoErr();
		if (err != ERROR_OBJECT_NOT_FOUND) {
			NSLOG(netsurf, ERROR, "cannot replace %s, DOS error %d",
					CHOICES, (int)err);
			DeleteFile(CHOICES_NEW);
			return err;
		}
	}
	if (!Rename(CHOICES_NEW, CHOICES)) {
		err = IoErr();
		NSLOG(netsurf, ERROR, "cannot rename %s, DOS error %d",
				CHOICES_NEW, (int)err);
		return err;
	}
	NSLOG(netsurf, INFO, "settings saved");
	return 0;
}

static void load(void)
{
	size_t i;

	for (i = 0; i < NFIELDS; i++) {
		struct nsoption_s *o = &nsoptions[fields[i].option];

		switch (fields[i].type) {
		case F_STRING:
			set(objs[i], MUIA_String_Contents,
					(ULONG)(o->value.s ? o->value.s : ""));
			break;
		case F_NUMBER:
			set(objs[i], MUIA_String_Integer,
					o->value.i / fields[i].scale);
			break;
		case F_BOOL:
			set(objs[i], MUIA_Selected, o->value.b);
			break;
		}
	}
}

static void store(void)
{
	size_t i;

	for (i = 0; i < NFIELDS; i++) {
		struct nsoption_s *o = &nsoptions[fields[i].option];

		switch (fields[i].type) {
		case F_STRING: {
			const char *s = (const char *)ns_getv(objs[i],
					MUIA_String_Contents);

			/* takes over the string, empty ones mean unset */
			nsoption_set_tbl_charp(nsoptions, fields[i].option,
					strdup(s ? s : ""));
			break;
		}
		case F_NUMBER: {
			int v = ns_getv(objs[i], MUIA_String_Integer);

			/* keep the fraction if it was not edited */
			if (v > 0 && v != o->value.i / fields[i].scale) {
				o->value.i = v * fields[i].scale;
			}
			break;
		}
		case F_BOOL:
			o->value.b = ns_getv(objs[i], MUIA_Selected) != 0;
			break;
		}
	}
}

static void done(void *pw, ULONG accept)
{
	LONG err;

	set(win, MUIA_Window_Open, FALSE);
	if (!accept) {
		return;
	}
	store();
	ns_font_flush();
	ns_windows_refresh();
	err = save();
	if (err != 0) {
		char reason[100] = "", text[180];

		Fault(err, NULL, reason, sizeof(reason));
		snprintf(text, sizeof(text), "%s\n%s (%d)", CHOICES, reason,
				(int)err);
		ns_warn(ns_msg("SaveError"), text);
	}
}

static Object *make_field(const struct field *f)
{
	switch (f->type) {
	case F_BOOL:
		return MUI_MakeObject(MUIO_Checkmark, 0);
	default:
		return MUI_NewObject((char *)MUIC_String,
				MUIA_Frame, MUIV_Frame_String,
				MUIA_CycleChain, TRUE,
				MUIA_String_MaxLen, 1024,
				f->type == F_NUMBER ? MUIA_String_Accept :
					TAG_IGNORE, (ULONG)"0123456789",
				TAG_DONE);
	}
}

static bool create(void)
{
	static const char *titles[8];
	Object *pages, *page = NULL, *ok, *cancel;
	size_t i, n = 0;

	for (i = 0; i < NFIELDS; i++) {
		if (fields[i].group != NULL) {
			titles[n++] = fields[i].group;
		}
	}
	titles[n] = NULL;

	pages = MUI_NewObject((char *)MUIC_Register,
			MUIA_Register_Titles, (ULONG)titles, TAG_DONE);
	if (pages == NULL) {
		return false;
	}
	for (i = 0; i < NFIELDS; i++) {
		if (fields[i].group != NULL) {
			page = MUI_NewObject((char *)MUIC_Group,
					MUIA_Group_Columns, 2, TAG_DONE);
			if (page == NULL) {
				goto fail;
			}
			DoMethod(pages, OM_ADDMEMBER, (ULONG)page);
		}
		objs[i] = make_field(&fields[i]);
		if (objs[i] == NULL) {
			goto fail;
		}
		DoMethod(page, OM_ADDMEMBER, (ULONG)ns_label(fields[i].label));
		if (fields[i].type == F_BOOL) {
			/* keep the checkmark next to its label */
			Object *row = MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)objs[i],
				MUIA_Group_Child, (ULONG)MUI_NewObject(
					(char *)MUIC_Rectangle, TAG_DONE),
				TAG_DONE);
			if (row == NULL) {
				goto fail;
			}
			DoMethod(page, OM_ADDMEMBER, (ULONG)row);
		} else {
			DoMethod(page, OM_ADDMEMBER, (ULONG)objs[i]);
		}
	}

	win = MUI_NewObject((char *)MUIC_Window,
		MUIA_Window_Title, (ULONG)ns_msg("Settings"),
		MUIA_Window_ID, MAKE_ID('N', 'S', 'P', 'R'),
		MUIA_Window_RootObject, (ULONG)MUI_NewObject((char *)MUIC_Group,
			MUIA_Group_Child, (ULONG)pages,
			MUIA_Group_Child, (ULONG)MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)(ok = ns_button(ns_msg("OK"), NULL)),
				MUIA_Group_Child, (ULONG)(cancel = ns_button(ns_msg("Cancel"), NULL)),
				TAG_DONE),
			TAG_DONE),
		TAG_DONE);
	if (win == NULL) {
		return false;
	}
	ns_notify(win, MUIA_Window_CloseRequest, TRUE, done, NULL, FALSE);
	ns_notify(ok, MUIA_Pressed, FALSE, done, NULL, TRUE);
	ns_notify(cancel, MUIA_Pressed, FALSE, done, NULL, FALSE);
	DoMethod(ns_app, OM_ADDMEMBER, (ULONG)win);
	return true;

fail:
	MUI_DisposeObject(pages);
	return false;
}

void ns_prefs_open(void)
{
	if (win == NULL && !create()) {
		return;
	}
	if (!ns_getv(win, MUIA_Window_Open)) {
		load();
	}
	set(win, MUIA_Window_Open, TRUE);
	set(win, MUIA_Window_Activate, TRUE);
}
