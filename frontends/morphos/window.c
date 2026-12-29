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
 * Browser windows with tabs, implementing the core's gui_window operations.
 *
 * The core destroys windows from within its own callbacks, possibly while a
 * method of the very MUI object is running. So destroying only marks a page
 * as dead and the main loop disposes of it in ns_windows_reap().
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libraries/gadtools.h>
#include <proto/dos.h>
#include <proto/utility.h>

#include "utils/log.h"
#include "utils/file.h"
#include "utils/messages.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/utils.h"
#include "netsurf/browser_window.h"
#include "netsurf/clipboard.h"
#include "netsurf/content.h"
#include "netsurf/fetch.h"
#include "netsurf/keypress.h"
#include "netsurf/plotters.h"
#include "netsurf/search.h"
#include "netsurf/utf8.h"
#include "netsurf/window.h"
#include "content/hlcache.h"
#include "desktop/browser_history.h"
#include "desktop/hotlist.h"
#include "desktop/save_complete.h"
#include "desktop/save_text.h"
#include "desktop/search.h"
#include "desktop/searchweb.h"

#include "morphos/bitmap.h"
#include "morphos/gui.h"
#include "morphos/iconclass.h"
#include "morphos/muiutil.h"
#include "morphos/viewclass.h"

/** time between the frames of the loading animation */
#define THROBBER_MS 100

/** width and height of the pictures in the tabs */
#define ICON_SIZE 16

/** how long after loading a site's icon may arrive before the old one goes */
#define ICON_WAIT_MS 1500

struct ns_window {
	struct ns_window *next;
	Object *win;
	Object *back, *forward, *reload, *stop, *home;
	Object *url, *status, *throbber;
	Object *pages, *title;
	Object *findbar, *find, *findprev, *findnext, *findcase;
	Object *menu;
	int id;			/**< MUI remembers the position by this */

	/** in the same order as in the page group, may contain dead ones */
	struct gui_window *tabs;
	char *wintitle;		/**< MUI does not copy it */
	int frame;		/**< of the throbber, 0 when not loading */
	bool closing;		/**< being taken apart */
};

struct gui_window {
	struct gui_window *next;
	struct ns_window *parent;
	struct browser_window *bw;	/**< NULL once dead */
	struct ns_view *view;
	Object *tabtitle;		/**< group of the next two */
	Object *tabicon, *tabtext;
	struct ns_image icon;
	uint32_t icon_pixels[ICON_SIZE * ICON_SIZE];
	lwc_string *icon_host;	/**< where it is from, NULL if not shown */
	bool icon_old;		/**< it is the previous page's */
	char *title;		/**< in system encoding */
	char *status;
	bool busy;
	/** target of the context menu */
	struct nsurl *ctx_link, *ctx_object;
};

enum menu_id {
	M_NONE = 0,
	M_NEW_WINDOW, M_NEW_TAB, M_OPEN_FILE,
	M_SAVE_SOURCE, M_SAVE_TEXT, M_SAVE_COMPLETE,
	M_CLOSE_TAB, M_CLOSE_WINDOW, M_ABOUT, M_ABOUT_MUI, M_QUIT,
	M_CUT, M_COPY, M_PASTE, M_SELECT_ALL, M_CLEAR, M_UNDO, M_REDO, M_FIND,
	M_BACK, M_FORWARD, M_UP, M_RELOAD, M_STOP, M_HOME,
	M_SCALE_INC, M_SCALE_DEC, M_SCALE_NORM,
	M_LOCAL_HISTORY, M_HISTORY, M_PAGE_INFO, M_VIEW_SOURCE,
	M_HOTLIST_ADD, M_HOTLIST, M_COOKIES,
	M_PREFS, M_PREFS_MUI,
	/* context menu */
	M_LINK_TAB, M_LINK_WINDOW, M_LINK_COPY, M_LINK_SAVE,
	M_OBJECT_COPY, M_OBJECT_SAVE,
};

static struct ns_window *windows;
static struct ns_window *current;	/* the last active one */
static struct MUI_CustomClass *title_class;
static Object *ctx_menu;

static struct gui_window *active_tab(struct ns_window *w);
static void update_buttons(struct ns_window *w);
static void menu_action(void *pw, ULONG id);

/* ------------------------------------------------------------------ */
/* the tab bar */

static ULONG title_dispatch(struct IClass *cl, Object *obj, Msg msg);
NS_DISPATCHER(title_dispatch);

static ULONG title_dispatch(struct IClass *cl, Object *obj, Msg msg)
{
	struct ns_window *w;
	struct gui_window *gw;

	switch (msg->MethodID) {
	case MUIM_Title_Close: {
		Object *tab = (Object *)((struct MUIP_Title_Close *)msg)->tito;

		for (w = windows; w != NULL; w = w->next) {
			for (gw = w->tabs; gw != NULL; gw = gw->next) {
				if (gw->tabtitle == tab && gw->bw != NULL) {
					browser_window_destroy(gw->bw);
					return 0;
				}
			}
		}
		return 0;
	}
	case MUIM_Title_New:
		for (w = windows; w != NULL; w = w->next) {
			if (w->title == obj) {
				current = w;
				ns_open_home(true);
				break;
			}
		}
		return 0;
	}
	return DoSuperMethodA(cl, obj, msg);
}

/* ------------------------------------------------------------------ */
/* helpers */

static struct gui_window *active_tab(struct ns_window *w)
{
	struct gui_window *gw = w->tabs;
	LONG n = ns_getv(w->pages, MUIA_Group_ActivePage);

	while (gw != NULL && n-- > 0) {
		gw = gw->next;
	}
	return gw != NULL && gw->bw != NULL ? gw : NULL;
}

static bool is_active(struct gui_window *gw)
{
	return active_tab(gw->parent) == gw;
}

static void set_window_title(struct ns_window *w, const char *title)
{
	char *t = malloc(strlen(title) + sizeof(" - NetSurf"));

	if (t == NULL) {
		return;
	}
	sprintf(t, "%s%sNetSurf", title, *title ? " - " : "");
	set(w->win, MUIA_Window_Title, (ULONG)t);
	free(w->wintitle);
	w->wintitle = t;
}

static void update_url(struct ns_window *w)
{
	struct gui_window *gw = active_tab(w);
	struct nsurl *url;

	if (gw != NULL &&
	    browser_window_get_url(gw->bw, true, &url) == NSERROR_OK) {
		SetAttrs(w->url, MUIA_NoNotify, TRUE,
				MUIA_String_Contents, (ULONG)nsurl_access(url),
				TAG_DONE);
		nsurl_unref(url);
	}
}

static void update_buttons(struct ns_window *w)
{
	struct gui_window *gw = active_tab(w);

	if (gw == NULL) {
		return;
	}
	set(w->back, MUIA_Disabled, !browser_window_back_available(gw->bw));
	set(w->forward, MUIA_Disabled,
			!browser_window_forward_available(gw->bw));
	set(w->reload, MUIA_Disabled,
			!browser_window_reload_available(gw->bw));
	set(w->stop, MUIA_Disabled, !browser_window_stop_available(gw->bw));
}

/* scheduled for as long as the page in front is loading */
static void animate(void *pw)
{
	struct ns_window *w = pw;

	/* frame 0 is the one at rest */
	w->frame = w->frame % (NS_THROBBER_FRAMES - 1) + 1;
	ns_throbber_set_frame(w->throbber, w->frame);
	ns_schedule(THROBBER_MS, animate, w);
}

static void update_busy(struct ns_window *w)
{
	struct gui_window *gw = active_tab(w);

	if (gw == NULL || gw->busy == (w->frame != 0)) {
		return;
	}
	if (gw->busy) {
		animate(w);
	} else {
		ns_schedule(-1, animate, w);
		w->frame = 0;
		ns_throbber_set_frame(w->throbber, 0);
	}
}

/* another page came to the front */
static void page_changed(void *pw, ULONG arg)
{
	struct ns_window *w = pw;
	struct gui_window *gw = active_tab(w);

	if (gw == NULL || w->closing) {
		return;
	}
	set_window_title(w, gw->title ? gw->title : "");
	set(w->status, MUIA_Text_Contents, (ULONG)(gw->status ? gw->status : ""));
	update_url(w);
	update_buttons(w);
	update_busy(w);
	ns_view_activate(gw->view);
}

static void window_activated(void *pw, ULONG arg)
{
	current = pw;
}

static void close_window(struct ns_window *w)
{
	struct gui_window *gw, *next;

	for (gw = w->tabs; gw != NULL; gw = next) {
		next = gw->next;
		if (gw->bw != NULL) {
			browser_window_destroy(gw->bw);
		}
	}
}

static void close_request(void *pw, ULONG arg)
{
	struct ns_window *w = pw;
	struct gui_window *gw;
	int n = 0;

	for (gw = w->tabs; gw != NULL; gw = gw->next) {
		n += gw->bw != NULL;
	}
	if (n > 1 && MUI_RequestA(ns_app, w->win, 0, (char *)"NetSurf",
			(char *)"_OK|*_Cancel",
			(char *)"Close this window and all its tabs?",
			NULL) != 1) {
		return;
	}
	close_window(w);
}

static nserror navigate(struct gui_window *gw, struct nsurl *url)
{
	return browser_window_navigate(gw->bw, url, NULL,
			BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
}

static void report(nserror err, const char *what)
{
	if (err != NSERROR_OK) {
		char *text = ns_to_local(messages_get_errorcode(err));

		ns_warn(text ? text : "", what);
		free(text);
	}
}

static void url_entered(void *pw, ULONG arg)
{
	struct ns_window *w = pw;
	struct gui_window *gw = active_tab(w);
	const char *text = (const char *)ns_getv(w->url, MUIA_String_Contents);
	struct nsurl *url;
	char *utf8;
	nserror err;

	if (gw == NULL || text == NULL || *text == '\0') {
		return;
	}
	if (ns_utf8_table->local_to_utf8(text, strlen(text), &utf8) !=
			NSERROR_OK) {
		return;
	}
	err = search_web_omni(utf8, SEARCH_WEB_OMNI_NONE, &url);
	free(utf8);
	if (err == NSERROR_OK) {
		err = navigate(gw, url);
		nsurl_unref(url);
	}
	report(err, text);
	ns_view_activate(gw->view);
}

/* ------------------------------------------------------------------ */
/* searching in the page */

static void find_status(bool found, void *p)
{
	struct ns_window *w = p;

	set(w->status, MUIA_Text_Contents,
			(ULONG)(found ? "" : ns_msg("NotFound")));
}

static void find_forward(bool active, void *p)
{
	set(((struct ns_window *)p)->findnext, MUIA_Disabled, !active);
}

static void find_back(bool active, void *p)
{
	set(((struct ns_window *)p)->findprev, MUIA_Disabled, !active);
}

static struct gui_search_table search_table = {
	.status = find_status,
	.forward_state = find_forward,
	.back_state = find_back,
};

struct gui_search_table *ns_search_table = &search_table;

static void find_text(void *pw, ULONG forwards)
{
	struct ns_window *w = pw;
	struct gui_window *gw = active_tab(w);
	const char *text = (const char *)ns_getv(w->find, MUIA_String_Contents);
	search_flags_t flags;
	char *utf8;

	if (gw == NULL || text == NULL || *text == '\0' ||
	    !browser_window_can_search(gw->bw)) {
		return;
	}
	if (ns_utf8_table->local_to_utf8(text, strlen(text), &utf8) !=
			NSERROR_OK) {
		return;
	}
	flags = forwards ? SEARCH_FLAG_FORWARDS : SEARCH_FLAG_BACKWARDS;
	if (ns_getv(w->findcase, MUIA_Selected)) {
		flags |= SEARCH_FLAG_CASE_SENSITIVE;
	}
	browser_window_search(gw->bw, w, flags, utf8);
	free(utf8);
}

static void find_close(void *pw, ULONG arg)
{
	struct ns_window *w = pw;
	struct gui_window *gw;

	for (gw = w->tabs; gw != NULL; gw = gw->next) {
		if (gw->bw != NULL) {
			browser_window_search_clear(gw->bw);
		}
	}
	set(w->findbar, MUIA_ShowMe, FALSE);
	gw = active_tab(w);
	if (gw != NULL) {
		ns_view_activate(gw->view);
	}
}

/* ------------------------------------------------------------------ */
/* menus */

#define ITEM(label, key, id) \
	{ NM_ITEM, (STRPTR)(label), (STRPTR)(key), 0, 0, (APTR)(id) }
#define SUBITEM(label, key, id) \
	{ NM_SUB, (STRPTR)(label), (STRPTR)(key), 0, 0, (APTR)(id) }
#define TITLE(label) { NM_TITLE, (STRPTR)(label), 0, 0, 0, 0 }
#define BAR { NM_ITEM, NM_BARLABEL, 0, 0, 0, 0 }

static Object *make_menu(void)
{
	struct NewMenu nm[] = {
		TITLE(ns_msg("Project")),
		ITEM(ns_msg("NewWindowNS"), "N", M_NEW_WINDOW),
		ITEM(ns_msg("NewTab"), "T", M_NEW_TAB),
		BAR,
		ITEM(ns_msg("OpenFile"), "O", M_OPEN_FILE),
		{ NM_ITEM, (STRPTR)ns_msg("SaveAsNS"), 0, 0, 0, 0 },
		SUBITEM(ns_msg("SaveSource"), "S", M_SAVE_SOURCE),
		SUBITEM("Text", NULL, M_SAVE_TEXT),
		SUBITEM(ns_msg("SaveCompNS"), NULL, M_SAVE_COMPLETE),
		BAR,
		ITEM(ns_msg("CloseTab"), "W", M_CLOSE_TAB),
		ITEM(ns_msg("CloseWindow"), NULL, M_CLOSE_WINDOW),
		BAR,
		ITEM(ns_msg("About"), "?", M_ABOUT),
		ITEM("MUI...", NULL, M_ABOUT_MUI),
		BAR,
		ITEM(ns_msg("Quit"), "Q", M_QUIT),

		TITLE(ns_msg("Edit")),
		ITEM(ns_msg("Undo"), "Z", M_UNDO),
		ITEM(ns_msg("Redo"), "Y", M_REDO),
		BAR,
		ITEM(ns_msg("CutNS"), "X", M_CUT),
		ITEM(ns_msg("CopyNS"), "C", M_COPY),
		ITEM(ns_msg("PasteNS"), "V", M_PASTE),
		BAR,
		ITEM(ns_msg("SelectAllNS"), "A", M_SELECT_ALL),
		ITEM(ns_msg("ClearNS"), NULL, M_CLEAR),
		BAR,
		ITEM(ns_msg("FindTextNS"), "F", M_FIND),

		TITLE(ns_msg("Navigate")),
		ITEM(ns_msg("Back"), "[", M_BACK),
		ITEM(ns_msg("Forward"), "]", M_FORWARD),
		ITEM("Up", NULL, M_UP),
		ITEM(ns_msg("ObjReload"), "R", M_RELOAD),
		ITEM(ns_msg("Stop"), ".", M_STOP),
		ITEM(ns_msg("Home"), NULL, M_HOME),
		BAR,
		{ NM_ITEM, (STRPTR)ns_msg("ScaleNS"), 0, 0, 0, 0 },
		SUBITEM(ns_msg("ScaleInc"), "+", M_SCALE_INC),
		SUBITEM(ns_msg("ScaleDec"), "-", M_SCALE_DEC),
		SUBITEM(ns_msg("ScaleNorm"), "=", M_SCALE_NORM),
		BAR,
		ITEM("Tab history...", NULL, M_LOCAL_HISTORY),
		ITEM(ns_msg("GlobalHistory"), "H", M_HISTORY),
		ITEM(ns_msg("Cookies"), NULL, M_COOKIES),
		ITEM(ns_msg("PageInfo"), "I", M_PAGE_INFO),

		TITLE(ns_msg("Hotlist")),
		ITEM(ns_msg("HotlistAdd"), "D", M_HOTLIST_ADD),
		ITEM(ns_msg("HotlistShowNS"), "B", M_HOTLIST),

		TITLE(ns_msg("Settings")),
		ITEM(ns_msg("SettingsEdit"), "P", M_PREFS),
		ITEM("MUI...", NULL, M_PREFS_MUI),
		{ NM_END, 0, 0, 0, 0, 0 }
	};

	return (Object *)MUI_MakeObject(MUIO_MenustripNM, (ULONG)nm,
			MUIO_Menuitem_CopyStrings);
}

static Object *make_context_menu(void)
{
	struct NewMenu nm[] = {
		TITLE("NetSurf"),
		ITEM(ns_msg("LinkNewTab"), NULL, M_LINK_TAB),
		ITEM(ns_msg("LinkNewWin"), NULL, M_LINK_WINDOW),
		ITEM(ns_msg("CopyURL"), NULL, M_LINK_COPY),
		ITEM(ns_msg("LinkDload"), NULL, M_LINK_SAVE),
		BAR,
		ITEM("Copy image URL", NULL, M_OBJECT_COPY),
		ITEM("Save image...", NULL, M_OBJECT_SAVE),
		BAR,
		ITEM(ns_msg("CutNS"), NULL, M_CUT),
		ITEM(ns_msg("CopyNS"), NULL, M_COPY),
		ITEM(ns_msg("PasteNS"), NULL, M_PASTE),
		ITEM(ns_msg("SelectAllNS"), NULL, M_SELECT_ALL),
		BAR,
		ITEM(ns_msg("Back"), NULL, M_BACK),
		ITEM(ns_msg("Forward"), NULL, M_FORWARD),
		ITEM(ns_msg("ObjReload"), NULL, M_RELOAD),
		BAR,
		ITEM(ns_msg("HotlistAdd"), NULL, M_HOTLIST_ADD),
		ITEM(ns_msg("PageInfo"), NULL, M_PAGE_INFO),
		{ NM_END, 0, 0, 0, 0, 0 }
	};

	return (Object *)MUI_MakeObject(MUIO_MenustripNM, (ULONG)nm,
			MUIO_Menuitem_CopyStrings);
}

static void copy_url(struct nsurl *url)
{
	const char *s = nsurl_access(url);

	(ns_clipboard_table->set)(s, strlen(s), NULL, 0);
}

static bool write_file(const char *path, const void *data, size_t size)
{
	BPTR fh = Open(path, MODE_NEWFILE);
	bool ok;

	if (fh == 0) {
		return false;
	}
	ok = Write(fh, (APTR)data, size) == (LONG)size;
	/* closing writes out buffers and may fail as well */
	return Close(fh) && ok;
}

/* let the user save the page (or an object in it) in some form */
static void save_content(struct gui_window *gw, struct hlcache_handle *h,
		enum menu_id how)
{
	const char *ext = how == M_SAVE_TEXT ? ".txt" : "";
	char *name = NULL, *path, *file = NULL;
	bool ok = true;

	if (h == NULL) {
		return;
	}
	if (nsurl_nice(hlcache_handle_get_url(h), &name,
			how == M_SAVE_TEXT || how == M_SAVE_COMPLETE) !=
			NSERROR_OK) {
		name = NULL;
	}
	file = malloc((name ? strlen(name) : 4) + strlen(ext) + 1);
	if (file != NULL) {
		sprintf(file, "%s%s", name ? name : "page", ext);
	}
	path = ns_ask_file(gw->parent->win, ns_msg("SaveAsNS"),
			nsoption_charp(download_dir), file, true);
	free(name);
	free(file);
	if (path == NULL) {
		return;
	}

	if (how == M_SAVE_COMPLETE) {
		/* this makes a drawer full of files */
		BPTR lock = Lock(path, ACCESS_READ);

		if (lock == 0) {
			lock = CreateDir(path);
		}
		ok = lock != 0;
		if (ok) {
			UnLock(lock);
			ok = save_complete(h, path, NULL) == NSERROR_OK;
		}
	} else if (ns_may_overwrite(gw->parent->win, path)) {
		if (how == M_SAVE_TEXT) {
			save_as_text(h, path);
		} else {
			size_t size;
			const uint8_t *data =
					content_get_source_data(h, &size);

			ok = data != NULL && write_file(path, data, size);
		}
	}
	if (!ok) {
		ns_warn(ns_msg("SaveError"), path);
	}
	free(path);
}

static void open_file(struct gui_window *gw)
{
	char *path = ns_ask_file(gw->parent->win, ns_msg("OpenFile"),
			NULL, NULL, false);
	struct nsurl *url;
	nserror err;

	if (path == NULL) {
		return;
	}
	err = ns_file_table->path_to_nsurl(path, &url);
	if (err == NSERROR_OK) {
		err = navigate(gw, url);
		nsurl_unref(url);
	}
	report(err, path);
	free(path);
}

static nserror new_browser(struct nsurl *url, struct nsurl *referrer,
		struct gui_window *from, bool tab, bool foreground)
{
	enum browser_window_create_flags flags = BW_CREATE_HISTORY;

	if (tab) {
		flags |= BW_CREATE_TAB;
	}
	if (foreground) {
		flags |= BW_CREATE_FOREGROUND;
	}
	return browser_window_create(flags, url, referrer,
			from ? from->bw : NULL, NULL);
}

static void about(void)
{
	struct nsurl *url;

	if (nsurl_create("about:credits", &url) == NSERROR_OK) {
		ns_open_url(url, true);
		nsurl_unref(url);
	}
}

static void page_action(struct gui_window *gw, ULONG id)
{
	struct ns_window *w = gw->parent;
	struct browser_window *bw = gw->bw;
	struct nsurl *page = browser_window_access_url(bw);

	switch (id) {
	case M_NEW_WINDOW:
		ns_open_home(false);
		break;
	case M_NEW_TAB:
		ns_open_home(true);
		break;
	case M_OPEN_FILE:
		open_file(gw);
		break;
	case M_SAVE_SOURCE:
	case M_SAVE_TEXT:
	case M_SAVE_COMPLETE:
		save_content(gw, browser_window_get_content(bw), id);
		break;
	case M_CLOSE_TAB:
		browser_window_destroy(bw);
		break;
	case M_CLOSE_WINDOW:
		close_request(w, 0);
		break;

	case M_UNDO:
		browser_window_key_press(bw, NS_KEY_UNDO);
		break;
	case M_REDO:
		browser_window_key_press(bw, NS_KEY_REDO);
		break;
	case M_CUT:
		browser_window_key_press(bw, NS_KEY_CUT_SELECTION);
		break;
	case M_COPY:
		browser_window_key_press(bw, NS_KEY_COPY_SELECTION);
		break;
	case M_PASTE:
		browser_window_key_press(bw, NS_KEY_PASTE);
		break;
	case M_SELECT_ALL:
		browser_window_key_press(bw, NS_KEY_SELECT_ALL);
		break;
	case M_CLEAR:
		browser_window_key_press(bw, NS_KEY_CLEAR_SELECTION);
		break;
	case M_FIND:
		set(w->findbar, MUIA_ShowMe, TRUE);
		set(w->win, MUIA_Window_ActiveObject, (ULONG)w->find);
		break;

	case M_BACK:
		if (browser_window_history_back_available(bw)) {
			browser_window_history_back(bw, false);
		}
		break;
	case M_FORWARD:
		if (browser_window_history_forward_available(bw)) {
			browser_window_history_forward(bw, false);
		}
		break;
	case M_UP:
		browser_window_navigate_up(bw, false);
		break;
	case M_RELOAD:
		browser_window_reload(bw, true);
		break;
	case M_STOP:
		browser_window_stop(bw);
		break;
	case M_HOME: {
		const char *home = nsoption_charp(homepage_url);
		struct nsurl *url;

		if (nsurl_create(home && *home ? home : NETSURF_HOMEPAGE,
				&url) == NSERROR_OK) {
			navigate(gw, url);
			nsurl_unref(url);
		}
		break;
	}

	case M_SCALE_INC:
		browser_window_set_scale(bw, 0.1f, false);
		break;
	case M_SCALE_DEC:
		browser_window_set_scale(bw, -0.1f, false);
		break;
	case M_SCALE_NORM:
		browser_window_set_scale(bw, 1.0f, true);
		break;

	case M_LOCAL_HISTORY:
		ns_corewindow_open(NS_CW_LOCAL_HISTORY, bw);
		break;
	case M_PAGE_INFO:
		ns_corewindow_open(NS_CW_PAGE_INFO, bw);
		break;
	case M_HOTLIST_ADD:
		if (page != NULL) {
			hotlist_add_url(page);
		}
		break;

	case M_LINK_TAB:
	case M_LINK_WINDOW:
		if (gw->ctx_link != NULL) {
			new_browser(gw->ctx_link, page, gw, id == M_LINK_TAB,
					nsoption_bool(foreground_new));
		}
		break;
	case M_LINK_COPY:
		if (gw->ctx_link != NULL) {
			copy_url(gw->ctx_link);
		}
		break;
	case M_LINK_SAVE:
	case M_OBJECT_SAVE: {
		struct nsurl *url = id == M_LINK_SAVE ?
				gw->ctx_link : gw->ctx_object;

		if (url != NULL) {
			browser_window_navigate(bw, url, page,
					BW_NAVIGATE_DOWNLOAD, NULL, NULL,
					NULL);
		}
		break;
	}
	case M_OBJECT_COPY:
		if (gw->ctx_object != NULL) {
			copy_url(gw->ctx_object);
		}
		break;
	}
}

static void menu_action(void *pw, ULONG id)
{
	struct ns_window *w = pw;
	struct gui_window *gw;

	switch (id) {
	case M_NONE:
		return;
	case M_ABOUT:
		about();
		return;
	case M_ABOUT_MUI:
		DoMethod(ns_app, MUIM_Application_AboutMUI, (ULONG)w->win);
		return;
	case M_QUIT:
		ns_request_quit();
		return;
	case M_HISTORY:
		ns_corewindow_open(NS_CW_HISTORY, NULL);
		return;
	case M_COOKIES:
		ns_corewindow_open(NS_CW_COOKIES, NULL);
		return;
	case M_HOTLIST:
		ns_corewindow_open(NS_CW_HOTLIST, NULL);
		return;
	case M_PREFS:
		ns_prefs_open();
		return;
	case M_PREFS_MUI:
		DoMethod(ns_app, MUIM_Application_OpenConfigWindow, 0, 0);
		return;
	}

	gw = active_tab(w);
	if (gw != NULL) {
		page_action(gw, id);
	}
}

/* ------------------------------------------------------------------ */
/* view callbacks, pw is a gui_window */

static void gw_redraw(void *pw, const struct rect *clip,
		const struct redraw_context *ctx)
{
	browser_window_redraw(((struct gui_window *)pw)->bw, 0, 0, clip, ctx);
}

static void gw_mouse_click(void *pw, browser_mouse_state state, int x, int y)
{
	browser_window_mouse_click(((struct gui_window *)pw)->bw, state, x, y);
}

static void gw_mouse_track(void *pw, browser_mouse_state state, int x, int y)
{
	browser_window_mouse_track(((struct gui_window *)pw)->bw, state, x, y);
}

static bool gw_key(void *pw, uint32_t key)
{
	return browser_window_key_press(((struct gui_window *)pw)->bw, key);
}

static void gw_resize(void *pw, int width, int height)
{
	browser_window_schedule_reformat(((struct gui_window *)pw)->bw);
}

static bool gw_scroll(void *pw, int x, int y, int dx, int dy)
{
	return browser_window_scroll_at_point(((struct gui_window *)pw)->bw,
			x, y, dx, dy);
}

static void enable_item(ULONG id, bool enabled)
{
	Object *item = (Object *)DoMethod(ctx_menu, MUIM_FindUData, id);

	if (item != NULL) {
		set(item, MUIA_Menuitem_Enabled, enabled);
	}
}

static void set_url_ref(struct nsurl **ref, struct nsurl *url)
{
	if (url != NULL) {
		nsurl_ref(url);
	}
	if (*ref != NULL) {
		nsurl_unref(*ref);
	}
	*ref = url;
}

static Object *gw_menu(void *pw, int x, int y)
{
	struct gui_window *gw = pw;
	struct browser_window_features f;
	browser_editor_flags edit = browser_window_get_editor_flags(gw->bw);

	if (ctx_menu == NULL) {
		return NULL;
	}
	memset(&f, 0, sizeof(f));
	browser_window_get_features(gw->bw, x, y, &f);
	set_url_ref(&gw->ctx_link, f.link);
	set_url_ref(&gw->ctx_object,
			f.object ? hlcache_handle_get_url(f.object) : NULL);

	enable_item(M_LINK_TAB, f.link != NULL);
	enable_item(M_LINK_WINDOW, f.link != NULL);
	enable_item(M_LINK_COPY, f.link != NULL);
	enable_item(M_LINK_SAVE, f.link != NULL);
	enable_item(M_OBJECT_COPY, f.object != NULL);
	enable_item(M_OBJECT_SAVE, f.object != NULL);
	enable_item(M_CUT, (edit & BW_EDITOR_CAN_CUT) != 0);
	enable_item(M_COPY, (edit & BW_EDITOR_CAN_COPY) != 0);
	enable_item(M_PASTE, (edit & BW_EDITOR_CAN_PASTE) != 0);
	enable_item(M_BACK, browser_window_back_available(gw->bw));
	enable_item(M_FORWARD, browser_window_forward_available(gw->bw));
	enable_item(M_RELOAD, browser_window_reload_available(gw->bw));
	return ctx_menu;
}

static void gw_menu_choice(void *pw, ULONG id)
{
	page_action(pw, id);
}

static const struct ns_view_ops gw_view_ops = {
	.redraw = gw_redraw,
	.mouse_click = gw_mouse_click,
	.mouse_track = gw_mouse_track,
	.key = gw_key,
	.resize = gw_resize,
	.scroll = gw_scroll,
	.menu = gw_menu,
	.menu_choice = gw_menu_choice,
};

/* ------------------------------------------------------------------ */
/* creation and destruction */

static struct ns_window *window_create(void)
{
	struct ns_window *w = calloc(1, sizeof(*w)), **link;
	Object *findclose;

	if (w == NULL) {
		return NULL;
	}

	/* use the first free id, so start again whenever one is taken */
	for (link = &windows; *link != NULL;) {
		if ((*link)->id == w->id) {
			w->id++;
			link = &windows;
		} else {
			link = &(*link)->next;
		}
	}

	w->menu = make_menu();
	w->win = MUI_NewObject((char *)MUIC_Window,
		MUIA_Window_Title, (ULONG)"NetSurf",
		MUIA_Window_ScreenTitle, (ULONG)"NetSurf",
		MUIA_Window_ID, MAKE_ID('N', 'S', 'W', '0' + w->id % 10),
		MUIA_Window_Width, MUIV_Window_Width_Visible(75),
		MUIA_Window_Height, MUIV_Window_Height_Visible(85),
		w->menu ? MUIA_Window_Menustrip : TAG_IGNORE, (ULONG)w->menu,
		MUIA_Window_RootObject, (ULONG)MUI_NewObject((char *)MUIC_Group,
			MUIA_Group_Child, (ULONG)MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_Group_Child, (ULONG)(w->back = ns_icon_button(NS_ICON_BACK, ns_msg("Back"))),
				MUIA_Group_Child, (ULONG)(w->forward = ns_icon_button(NS_ICON_FORWARD, ns_msg("Forward"))),
				MUIA_Group_Child, (ULONG)(w->reload = ns_icon_button(NS_ICON_RELOAD, ns_msg("ObjReload"))),
				MUIA_Group_Child, (ULONG)(w->stop = ns_icon_button(NS_ICON_STOP, ns_msg("Stop"))),
				MUIA_Group_Child, (ULONG)(w->home = ns_icon_button(NS_ICON_HOME, ns_msg("Home"))),
				MUIA_Group_Child, (ULONG)(w->url = MUI_NewObject((char *)MUIC_String,
					MUIA_Frame, MUIV_Frame_String,
					MUIA_CycleChain, TRUE,
					MUIA_String_MaxLen, 8192,
					MUIA_Weight, 1000,
					TAG_DONE)),
				MUIA_Group_Child, (ULONG)(w->throbber = ns_throbber()),
				TAG_DONE),
			MUIA_Group_Child, (ULONG)(w->pages = MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_PageMode, TRUE,
				MUIA_Frame, MUIV_Frame_Register,
				MUIA_Background, MUII_RegisterBack,
				MUIA_Group_Child, (ULONG)(w->title = NewObject(title_class->mcc_Class, NULL,
					MUIA_Title_Closable, TRUE,
					MUIA_Title_Newable, TRUE,
					MUIA_Title_Sortable, FALSE,
					TAG_DONE)),
				TAG_DONE)),
			MUIA_Group_Child, (ULONG)(w->findbar = MUI_NewObject((char *)MUIC_Group,
				MUIA_Group_Horiz, TRUE,
				MUIA_ShowMe, FALSE,
				MUIA_Group_Child, (ULONG)ns_label(ns_msg("FindTextNS")),
				MUIA_Group_Child, (ULONG)(w->find = MUI_NewObject((char *)MUIC_String,
					MUIA_Frame, MUIV_Frame_String,
					MUIA_CycleChain, TRUE,
					MUIA_String_MaxLen, 256,
					TAG_DONE)),
				MUIA_Group_Child, (ULONG)(w->findprev = ns_button(ns_msg("Prev"), NULL)),
				MUIA_Group_Child, (ULONG)(w->findnext = ns_button(ns_msg("Next"), NULL)),
				MUIA_Group_Child, (ULONG)(w->findcase = MUI_MakeObject(MUIO_Checkmark, 0)),
				MUIA_Group_Child, (ULONG)ns_label(ns_msg("CaseSens")),
				MUIA_Group_Child, (ULONG)(findclose = ns_button("X", NULL)),
				TAG_DONE)),
			MUIA_Group_Child, (ULONG)(w->status = MUI_NewObject((char *)MUIC_Text,
				MUIA_Frame, MUIV_Frame_Text,
				MUIA_Background, MUII_TextBack,
				MUIA_Text_SetMin, FALSE,
				TAG_DONE)),
			TAG_DONE),
		TAG_DONE);
	if (w->win == NULL) {
		NSLOG(netsurf, ERROR, "no window object, MUI error %ld",
				(long)MUI_Error());
		free(w);
		return NULL;
	}

	ns_notify(w->win, MUIA_Window_CloseRequest, TRUE, close_request, w, 0);
	ns_notify(w->win, MUIA_Window_Activate, TRUE, window_activated, w, 0);
	ns_notify(w->win, MUIA_Window_MenuAction, MUIV_EveryTime,
			menu_action, w, MUIV_TriggerValue);
	ns_notify(w->back, MUIA_Pressed, FALSE, menu_action, w, M_BACK);
	ns_notify(w->forward, MUIA_Pressed, FALSE, menu_action, w, M_FORWARD);
	ns_notify(w->reload, MUIA_Pressed, FALSE, menu_action, w, M_RELOAD);
	ns_notify(w->stop, MUIA_Pressed, FALSE, menu_action, w, M_STOP);
	ns_notify(w->home, MUIA_Pressed, FALSE, menu_action, w, M_HOME);
	ns_notify(w->url, MUIA_String_Acknowledge, MUIV_EveryTime,
			url_entered, w, 0);
	ns_notify(w->pages, MUIA_Group_ActivePage, MUIV_EveryTime,
			page_changed, w, 0);
	ns_notify(w->find, MUIA_String_Acknowledge, MUIV_EveryTime,
			find_text, w, TRUE);
	ns_notify(w->findnext, MUIA_Pressed, FALSE, find_text, w, TRUE);
	ns_notify(w->findprev, MUIA_Pressed, FALSE, find_text, w, FALSE);
	ns_notify(findclose, MUIA_Pressed, FALSE, find_close, w, 0);

	DoMethod(ns_app, OM_ADDMEMBER, (ULONG)w->win);

	*link = w;
	return w;
}

static void window_destroy(struct ns_window *w)
{
	struct ns_window **link;

	for (link = &windows; *link != NULL; link = &(*link)->next) {
		if (*link == w) {
			*link = w->next;
			break;
		}
	}
	if (current == w) {
		current = windows;
	}
	w->closing = true;
	ns_schedule(-1, animate, w);
	set(w->win, MUIA_Window_Open, FALSE);
	DoMethod(ns_app, OM_REMMEMBER, (ULONG)w->win);
	/* takes the menu and all pages along */
	MUI_DisposeObject(w->win);
	while (w->tabs != NULL) {
		struct gui_window *gw = w->tabs;

		w->tabs = gw->next;
		ns_view_free(gw->view);
		free(gw->title);
		free(gw->status);
		free(gw);
	}
	free(w->wintitle);
	free(w);
}

static void tab_dispose(struct ns_window *w, struct gui_window *gw)
{
	struct gui_window **link;
	LONG active = ns_getv(w->pages, MUIA_Group_ActivePage), n = 0;

	for (link = &w->tabs; *link != gw; link = &(*link)->next) {
		n++;
	}

	DoMethod(w->pages, MUIM_Group_InitChange);
	DoMethod(w->title, MUIM_Group_InitChange);
	DoMethod(w->pages, OM_REMMEMBER, (ULONG)gw->view->group);
	DoMethod(w->title, OM_REMMEMBER, (ULONG)gw->tabtitle);
	*link = gw->next;
	DoMethod(w->title, MUIM_Group_ExitChange);
	DoMethod(w->pages, MUIM_Group_ExitChange);

	/* the page that was visible stays, or else its right hand neighbour */
	if (active > n || (active == n && gw->next == NULL)) {
		active--;
	}
	set(w->pages, MUIA_Group_ActivePage, max(active, 0));

	MUI_DisposeObject(gw->view->group);
	MUI_DisposeObject(gw->tabtitle);
	ns_view_free(gw->view);
	free(gw->title);
	free(gw->status);
	free(gw);

	page_changed(w, 0);
}

void ns_windows_reap(void)
{
	struct ns_window *w, *wnext;
	struct gui_window *gw, *next;

	for (w = windows; w != NULL; w = wnext) {
		bool alive = false, dead = false;

		wnext = w->next;
		for (gw = w->tabs; gw != NULL; gw = gw->next) {
			if (gw->bw != NULL) {
				alive = true;
			} else {
				dead = true;
			}
		}
		if (!alive) {
			window_destroy(w);
			continue;
		}
		if (!dead) {
			continue;
		}
		for (gw = w->tabs; gw != NULL; gw = next) {
			next = gw->next;
			if (gw->bw == NULL) {
				tab_dispose(w, gw);
			}
		}
	}
}

int ns_windows_count(void)
{
	struct ns_window *w;
	int n = 0;

	for (w = windows; w != NULL; w = w->next) {
		n++;
	}
	return n;
}

void ns_windows_fini(void)
{
	struct ns_window *w;

	for (w = windows; w != NULL; w = w->next) {
		close_window(w);
	}
	ns_windows_reap();
	if (ctx_menu != NULL) {
		MUI_DisposeObject(ctx_menu);
		ctx_menu = NULL;
	}
	if (title_class != NULL) {
		MUI_DeleteCustomClass(title_class);
		title_class = NULL;
	}
	ns_icon_class_fini();
}

void ns_windows_refresh(void)
{
	struct ns_window *w;
	struct gui_window *gw;

	for (w = windows; w != NULL; w = w->next) {
		for (gw = w->tabs; gw != NULL; gw = gw->next) {
			if (gw->bw != NULL) {
				browser_window_schedule_reformat(gw->bw);
				ns_view_invalidate(gw->view, NULL);
			}
		}
	}
}

nserror ns_open_url(struct nsurl *url, bool new_tab)
{
	struct gui_window *gw = NULL;

	if (current == NULL) {
		current = windows;
	}
	if (current != NULL) {
		gw = active_tab(current);
		set(ns_app, MUIA_Application_Iconified, FALSE);
	}
	return new_browser(url, NULL, gw, new_tab, true);
}

nserror ns_open_home(bool new_tab)
{
	const char *home = nsoption_charp(homepage_url);
	struct nsurl *url;
	nserror err;

	err = nsurl_create(home && *home ? home : NETSURF_HOMEPAGE, &url);
	if (err != NSERROR_OK) {
		err = nsurl_create(NETSURF_HOMEPAGE, &url);
	}
	if (err == NSERROR_OK) {
		err = ns_open_url(url, new_tab);
		nsurl_unref(url);
	}
	return err;
}

/* ------------------------------------------------------------------ */
/* the operations called by the core */

static struct gui_window *gui_window_create(struct browser_window *bw,
		struct gui_window *existing, gui_window_create_flags flags)
{
	struct ns_window *w = NULL;
	struct gui_window *gw, **link;
	bool new_window = false;

	if (title_class == NULL) {
		if (!ns_icon_class_init()) {
			return NULL;
		}
		title_class = MUI_CreateCustomClass(NULL, (char *)MUIC_Title,
				NULL, 0, &title_dispatch_gate);
		if (title_class == NULL) {
			ns_icon_class_fini();
			return NULL;
		}
		ctx_menu = make_context_menu();
	}

	gw = calloc(1, sizeof(*gw));
	if (gw == NULL) {
		return NULL;
	}
	gw->bw = bw;
	gw->view = ns_view_create(&gw_view_ops, gw);
	gw->icon.width = gw->icon.height = ICON_SIZE;
	gw->icon.pixels = gw->icon_pixels;
	gw->tabicon = ns_picture(&gw->icon);
	if (gw->tabicon != NULL) {
		set(gw->tabicon, MUIA_ShowMe, FALSE);
	}
	gw->tabtitle = MUI_NewObject((char *)MUIC_Group,
			MUIA_Group_Horiz, TRUE,
			MUIA_Group_Child, (ULONG)gw->tabicon,
			MUIA_Group_Child, (ULONG)(gw->tabtext = MUI_NewObject((char *)MUIC_Text,
				MUIA_Text_Contents, (ULONG)"NetSurf",
				MUIA_Text_Copy, TRUE,
				TAG_DONE)),
			TAG_DONE);
	if (gw->view == NULL || gw->tabtitle == NULL) {
		goto fail;
	}
	if (ctx_menu != NULL) {
		set(gw->view->area, MUIA_ContextMenu, (ULONG)ctx_menu);
	}

	if (flags & GW_CREATE_TAB) {
		w = existing ? existing->parent : current;
	}
	if (w == NULL) {
		w = window_create();
		if (w == NULL) {
			goto fail;
		}
		new_window = true;
	}
	gw->parent = w;

	DoMethod(w->pages, MUIM_Group_InitChange);
	DoMethod(w->title, MUIM_Group_InitChange);
	DoMethod(w->title, OM_ADDMEMBER, (ULONG)gw->tabtitle);
	DoMethod(w->pages, OM_ADDMEMBER, (ULONG)gw->view->group);
	for (link = &w->tabs; *link != NULL; link = &(*link)->next) {
	}
	*link = gw;
	DoMethod(w->title, MUIM_Group_ExitChange);
	DoMethod(w->pages, MUIM_Group_ExitChange);

	if (new_window) {
		NSLOG(netsurf, INFO, "opening window");
		set(w->win, MUIA_Window_Open, TRUE);
		if (!ns_getv(w->win, MUIA_Window_Open)) {
			NSLOG(netsurf, ERROR, "could not open a window");
			/* the page has not been handed to the core yet */
			gw->bw = NULL;
			ns_view_detach(gw->view);
			return NULL;
		}
		current = w;
	}
	if (new_window || (flags & GW_CREATE_FOREGROUND)) {
		set(w->pages, MUIA_Group_ActivePage,
				MUIV_Group_ActivePage_Last);
		if (flags & GW_CREATE_FOCUS_LOCATION) {
			set(w->win, MUIA_Window_ActiveObject, (ULONG)w->url);
		} else {
			ns_view_activate(gw->view);
		}
	}
	return gw;

fail:
	if (gw->view != NULL) {
		MUI_DisposeObject(gw->view->group);
		ns_view_free(gw->view);
	}
	if (gw->tabtitle != NULL) {
		MUI_DisposeObject(gw->tabtitle);
	}
	free(gw);
	return NULL;
}

/* the host of the page, to be unreferenced, or NULL */
static lwc_string *page_host(struct gui_window *gw)
{
	struct nsurl *url;
	lwc_string *host;

	if (browser_window_get_url(gw->bw, false, &url) != NSERROR_OK) {
		return NULL;
	}
	host = nsurl_get_component(url, NSURL_HOST);
	nsurl_unref(url);
	return host;
}

static void icon_hide(struct gui_window *gw)
{
	if (gw->icon_host != NULL) {
		lwc_string_unref(gw->icon_host);
		gw->icon_host = NULL;
		set(gw->tabicon, MUIA_ShowMe, FALSE);
	}
}

/* The new page came without an icon, it is a plain text or an image for
 * example. Or it was a download and the old page is still there.
 */
static void icon_expired(void *pw)
{
	struct gui_window *gw = pw;
	lwc_string *host = page_host(gw);

	if (host != gw->icon_host) {
		icon_hide(gw);
	}
	if (host != NULL) {
		lwc_string_unref(host);
	}
}

static void gui_window_set_icon(struct gui_window *gw,
		struct hlcache_handle *icon)
{
	struct nsurl *std;
	lwc_string *host;
	bool is_std;

	if (icon == NULL) {
		/* A page starts to load. Keep the icon for now, usually the
		 * same one is set again and the tabs would jump about.
		 */
		gw->icon_old = true;
		return;
	}
	gw->icon_old = false;
	ns_schedule(-1, icon_expired, gw);

	/* for sites without an icon the core provides the one of NetSurf */
	std = ns_fetch_table->get_resource_url("favicon.ico");
	is_std = std != NULL && nsurl_compare(std,
			hlcache_handle_get_url(icon), NSURL_COMPLETE);
	if (std != NULL) {
		nsurl_unref(std);
	}
	host = is_std ? NULL : page_host(gw);
	if (host == NULL ||
	    !ns_icon_from_content(icon, gw->icon_pixels, ICON_SIZE)) {
		if (host != NULL) {
			lwc_string_unref(host);
		}
		icon_hide(gw);
		return;
	}
	if (gw->icon_host != NULL) {
		lwc_string_unref(gw->icon_host);
		MUI_Redraw(gw->tabicon, MADF_DRAWOBJECT);
	} else {
		set(gw->tabicon, MUIA_ShowMe, TRUE);
	}
	gw->icon_host = host;
}

static void gui_window_destroy(struct gui_window *gw)
{
	ns_corewindow_forget(gw->bw);
	ns_view_detach(gw->view);
	set_url_ref(&gw->ctx_link, NULL);
	set_url_ref(&gw->ctx_object, NULL);
	ns_schedule(-1, icon_expired, gw);
	if (gw->icon_host != NULL) {
		lwc_string_unref(gw->icon_host);
		gw->icon_host = NULL;
	}
	gw->bw = NULL;
}

static nserror gui_window_invalidate(struct gui_window *gw,
		const struct rect *rect)
{
	ns_view_invalidate(gw->view, rect);
	return NSERROR_OK;
}

static bool gui_window_get_scroll(struct gui_window *gw, int *sx, int *sy)
{
	*sx = gw->view->sx;
	*sy = gw->view->sy;
	return true;
}

static nserror gui_window_set_scroll(struct gui_window *gw,
		const struct rect *rect)
{
	ns_view_scroll_to(gw->view, rect->x0, rect->y0);
	return NSERROR_OK;
}

static nserror gui_window_get_dimensions(struct gui_window *gw,
		int *width, int *height)
{
	struct ns_view *v = gw->view;

	if (v->width <= 0) {
		/* a background tab that was never shown: it will get the
		 * size of the visible one
		 */
		struct gui_window *front = active_tab(gw->parent);

		if (front != NULL && front->view->width > 0) {
			v = front->view;
		}
	}
	*width = v->width > 0 ? v->width : 800;
	*height = v->height > 0 ? v->height : 600;
	return NSERROR_OK;
}

static void update_extent(struct gui_window *gw)
{
	int width, height;

	if (browser_window_get_extents(gw->bw, true, &width, &height) ==
			NSERROR_OK) {
		ns_view_set_extent(gw->view, width, height);
	}
}

static nserror gui_window_event(struct gui_window *gw,
		enum gui_window_event event)
{
	switch (event) {
	case GW_EVENT_UPDATE_EXTENT:
		update_extent(gw);
		break;
	case GW_EVENT_REMOVE_CARET:
		ns_view_remove_caret(gw->view);
		break;
	case GW_EVENT_START_THROBBER:
	case GW_EVENT_STOP_THROBBER:
		gw->busy = event == GW_EVENT_START_THROBBER;
		ns_schedule(gw->icon_old && !gw->busy ? ICON_WAIT_MS : -1,
				icon_expired, gw);
		if (is_active(gw)) {
			update_busy(gw->parent);
			update_buttons(gw->parent);
		}
		break;
	case GW_EVENT_NEW_CONTENT:
		ns_view_remove_caret(gw->view);
		if (is_active(gw)) {
			update_buttons(gw->parent);
		}
		break;
	case GW_EVENT_PAGE_INFO_CHANGE:
		if (is_active(gw)) {
			update_buttons(gw->parent);
		}
		break;
	default:
		break;
	}
	return NSERROR_OK;
}

static void replace(char **p, const char *utf8)
{
	char *t = ns_to_local(utf8);

	if (t != NULL) {
		free(*p);
		*p = t;
	}
}

static void gui_window_set_title(struct gui_window *gw, const char *title)
{
	char shortened[32];
	size_t len;

	replace(&gw->title, title);
	if (gw->title == NULL) {
		return;
	}

	/* many long titles would make the window very wide */
	len = strlen(gw->title);
	snprintf(shortened, sizeof(shortened), "%.24s%s", gw->title,
			len > 24 ? "..." : "");
	SetAttrs(gw->tabtext, MUIA_Text_Contents,
			(ULONG)(len ? shortened : "NetSurf"), TAG_DONE);

	if (is_active(gw)) {
		set_window_title(gw->parent, gw->title);
	}
}

static nserror gui_window_set_url(struct gui_window *gw, struct nsurl *url)
{
	if (is_active(gw)) {
		SetAttrs(gw->parent->url, MUIA_NoNotify, TRUE,
				MUIA_String_Contents, (ULONG)nsurl_access(url),
				TAG_DONE);
		update_buttons(gw->parent);
	}
	return NSERROR_OK;
}

static void gui_window_set_status(struct gui_window *gw, const char *text)
{
	replace(&gw->status, text);
	if (gw->status != NULL && is_active(gw)) {
		set(gw->parent->status, MUIA_Text_Contents, (ULONG)gw->status);
	}
}

static void gui_window_set_pointer(struct gui_window *gw,
		enum gui_pointer_shape shape)
{
	ns_view_set_pointer(gw->view, shape);
}

static void gui_window_place_caret(struct gui_window *gw, int x, int y,
		int height, const struct rect *clip)
{
	ns_view_set_caret(gw->view, x, y, height);
}

static nserror gui_window_save_link(struct gui_window *gw, struct nsurl *url,
		const char *title)
{
	return browser_window_navigate(gw->bw, url, NULL,
			BW_NAVIGATE_DOWNLOAD, NULL, NULL, NULL);
}

static void gui_window_file_gadget_open(struct gui_window *gw,
		struct hlcache_handle *hl, struct form_control *gadget)
{
	char *path = ns_ask_file(gw->parent->win, ns_msg("OpenFile"),
			NULL, NULL, false);

	if (path != NULL) {
		if (gw->bw != NULL) {
			browser_window_set_gadget_filename(gw->bw, gadget,
					path);
		}
		free(path);
	}
}

static struct gui_window_table window_table = {
	.create = gui_window_create,
	.destroy = gui_window_destroy,
	.invalidate = gui_window_invalidate,
	.get_scroll = gui_window_get_scroll,
	.set_scroll = gui_window_set_scroll,
	.get_dimensions = gui_window_get_dimensions,
	.event = gui_window_event,
	.set_title = gui_window_set_title,
	.set_icon = gui_window_set_icon,
	.set_url = gui_window_set_url,
	.set_status = gui_window_set_status,
	.set_pointer = gui_window_set_pointer,
	.place_caret = gui_window_place_caret,
	.save_link = gui_window_save_link,
	.file_gadget_open = gui_window_file_gadget_open,
};

struct gui_window_table *ns_window_table = &window_table;
