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
 * Shared declarations of the MorphOS frontend.
 */

#ifndef NETSURF_MORPHOS_GUI_H
#define NETSURF_MORPHOS_GUI_H

#include <stdbool.h>
#include "utils/errors.h"

struct browser_window;
struct nsurl;
struct gui_window;

#define NS_CONF_DIR "PROGDIR:Conf"
#define NS_RES_DIR "PROGDIR:Resources"

/* operation tables */
extern struct gui_window_table *ns_window_table;
extern struct core_window_table *ns_corewindow_table;
extern struct gui_download_table *ns_download_table;
extern struct gui_clipboard_table *ns_clipboard_table;
extern struct gui_fetch_table *ns_fetch_table;
extern struct gui_file_table *ns_file_table;
extern struct gui_utf8_table *ns_utf8_table;
extern struct gui_search_table *ns_search_table;
extern struct gui_bitmap_table *ns_bitmap_table;
extern struct gui_layout_table *ns_layout_table;

/* gui.c */
/** ask the main loop to finish, checking for running downloads */
void ns_request_quit(void);
/** preferred message languages, most wanted first, NULL terminated */
extern const char *ns_languages[];
/** find a file in the resources drawer, preferring translated versions */
bool ns_find_resource(const char *name, char *buf, size_t size);

/* schedule.c */
nserror ns_schedule(int t, void (*callback)(void *p), void *p);
/** run due callbacks, returns ms until the next or -1 if there are none */
int ns_schedule_run(void);
void ns_schedule_fini(void);

/* window.c */
/** dispose of pages the core has destroyed; only call from the main loop */
void ns_windows_reap(void);
/** close everything */
void ns_windows_fini(void);
int ns_windows_count(void);
/** open a url in the current window or a new one */
nserror ns_open_url(struct nsurl *url, bool new_tab);
nserror ns_open_home(bool new_tab);
/** settings changed, reflow everything */
void ns_windows_refresh(void);

/* corewindow.c */
enum ns_cw_type {
	NS_CW_HOTLIST,
	NS_CW_HISTORY,
	NS_CW_COOKIES,
	NS_CW_LOCAL_HISTORY,
	NS_CW_PAGE_INFO,
	NS_CW_COUNT
};
nserror ns_corewindow_open(enum ns_cw_type type, struct browser_window *bw);
void ns_corewindow_reap(void);
/** a browser window is going away */
void ns_corewindow_forget(struct browser_window *bw);
void ns_corewindow_fini(void);

/* download.c */
int ns_downloads_active(void);
void ns_downloads_reap(void);
void ns_downloads_fini(void);

/* prefs.c */
void ns_prefs_open(void);

#endif
