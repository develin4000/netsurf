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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libraries/asl.h>
#include <proto/asl.h>
#include <proto/dos.h>

#include "utils/messages.h"
#include "netsurf/utf8.h"

#include "morphos/muiutil.h"
#include "morphos/gui.h"

/* parameters behind the hook in MUIM_CallHook */
struct notify_params {
	ns_callback fn;
	void *pw;
	ULONG arg;
};

static ULONG notify_trap(void)
{
	struct notify_params *p = (struct notify_params *)REG_A1;

	p->fn(p->pw, p->arg);
	return 0;
}

static struct EmulLibEntry notify_gate = {
	TRAP_LIB, 0, (void (*)(void))notify_trap
};

static struct Hook notify_hook = {
	.h_Entry = (HOOKFUNC)&notify_gate,
};

struct msg_entry {
	struct msg_entry *next;
	char *text;
	char key[1];
};
static struct msg_entry *msgs;

void ns_notify(Object *obj, ULONG attr, ULONG value, ns_callback fn,
		void *pw, ULONG arg)
{
	DoMethod(obj, MUIM_Notify, attr, value, (ULONG)MUIV_Notify_Self, 5,
			MUIM_CallHook, (ULONG)&notify_hook,
			(ULONG)fn, (ULONG)pw, arg);
}

ULONG ns_getv(Object *obj, ULONG attr)
{
	ULONG value = 0;

	GetAttr(attr, obj, &value);
	return value;
}

char *ns_to_local(const char *utf8)
{
	char *out = NULL, *p;

	if (utf8 == NULL) {
		utf8 = "";
	}
	if (ns_utf8_table->utf8_to_local(utf8, strlen(utf8), &out) !=
			NSERROR_OK) {
		return NULL;
	}
	/* This is often text from web pages. MUI interprets escape sequences,
	 * one of which even contains the address of an object to draw.
	 */
	for (p = out; *p != '\0'; p++) {
		if ((unsigned char)*p < ' ' && *p != '\n') {
			*p = ' ';
		}
	}
	return out;
}

const char *ns_msg(const char *key)
{
	struct msg_entry *m;

	for (m = msgs; m != NULL; m = m->next) {
		if (strcmp(m->key, key) == 0) {
			return m->text;
		}
	}
	m = malloc(sizeof(*m) + strlen(key));
	if (m == NULL) {
		return key;
	}
	strcpy(m->key, key);
	m->text = ns_to_local(messages_get(key));
	if (m->text == NULL) {
		free(m);
		return key;
	}
	m->next = msgs;
	msgs = m;
	return m->text;
}

void ns_msg_free(void)
{
	while (msgs != NULL) {
		struct msg_entry *m = msgs;

		msgs = m->next;
		free(m->text);
		free(m);
	}
}

Object *ns_button(const char *label, const char *help)
{
	Object *obj = MUI_MakeObject(MUIO_Button, (ULONG)label);

	if (obj != NULL) {
		SetAttrs(obj, MUIA_CycleChain, TRUE,
				help ? MUIA_ShortHelp : TAG_IGNORE, (ULONG)help,
				TAG_DONE);
	}
	return obj;
}

Object *ns_label(const char *label)
{
	return MUI_MakeObject(MUIO_Label, (ULONG)label,
			MUIO_Label_DoubleFrame);
}

void ns_warn(const char *title, const char *detail)
{
	ULONG args[] = { (ULONG)title, (ULONG)(detail ? detail : "") };

	/* works without an application too, for errors during start up */
	MUI_RequestA(ns_app, NULL, 0, (char *)"NetSurf", (char *)"*_OK",
			(char *)"%s\n%s", args);
}

char *ns_ask_file(Object *win, const char *title, const char *drawer,
		const char *file, bool save)
{
	struct FileRequester *req;
	char *path = NULL;

	req = MUI_AllocAslRequestTags(ASL_FileRequest, TAG_DONE);
	if (req == NULL) {
		return NULL;
	}

	set(ns_app, MUIA_Application_Sleep, TRUE);
	if (MUI_AslRequestTags(req,
			win && ns_getv(win, MUIA_Window_Window) ?
					ASLFR_Window : TAG_IGNORE,
			win ? ns_getv(win, MUIA_Window_Window) : 0,
			ASLFR_TitleText, (ULONG)title,
			ASLFR_DoSaveMode, save,
			ASLFR_RejectIcons, TRUE,
			drawer ? ASLFR_InitialDrawer : TAG_IGNORE, (ULONG)drawer,
			file ? ASLFR_InitialFile : TAG_IGNORE, (ULONG)file,
			TAG_DONE) && req->fr_File[0] != '\0') {
		size_t size = strlen(req->fr_Drawer) + strlen(req->fr_File) + 2;

		path = malloc(size);
		if (path != NULL) {
			strcpy(path, req->fr_Drawer);
			AddPart(path, req->fr_File, size);
		}
	}
	set(ns_app, MUIA_Application_Sleep, FALSE);

	MUI_FreeAslRequest(req);
	return path;
}

bool ns_may_overwrite(Object *win, const char *path)
{
	BPTR lock = Lock(path, ACCESS_READ);
	char gadgets[64];
	ULONG args[1] = { (ULONG)path };

	if (lock == 0) {
		return true;
	}
	UnLock(lock);

	snprintf(gadgets, sizeof(gadgets), "_%s|*_%s",
			ns_msg("Yes"), ns_msg("No"));
	return MUI_RequestA(ns_app, win, 0, (char *)"NetSurf", gadgets,
			(char *)"%s\nalready exists. Replace it?", args) == 1;
}
