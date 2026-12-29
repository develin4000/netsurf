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
 * Start up, main loop and shut down of NetSurf for MorphOS.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <devices/timer.h>
#include <dos/dos.h>
#include <libraries/locale.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/locale.h>
#include <proto/openurl.h>


#include "utils/log.h"
#include "utils/file.h"
#include "utils/messages.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/utils.h"
#include "netsurf/bitmap.h"
#include "netsurf/browser.h"
#include "netsurf/browser_window.h"
#include "netsurf/cookie_db.h"
#include "netsurf/misc.h"
#include "netsurf/netsurf.h"
#include "netsurf/utf8.h"
#include "netsurf/url_db.h"
#include "content/backing_store.h"
#include "desktop/bitmap.h"
#include "desktop/cookie_manager.h"
#include "desktop/gui_table.h"
#include "desktop/hotlist.h"
#include "desktop/searchweb.h"

#include "morphos/font.h"
#include "morphos/gui.h"
#include "morphos/muiutil.h"
#include "morphos/viewclass.h"

/** Stack size, read by the system when it starts the program. Layout and
 * JavaScript recurse deeply.
 */
LONG __stack = 2 * 1024 * 1024;

__attribute__((used)) static const char version[] =
		"$VER: NetSurf 3.14 (MorphOS MUI)";

Object *ns_app;
struct Library *OpenURLBase;

/* shown on the desktop while the program is iconified */
static struct DiskObject *app_icon;

const char *ns_languages[8];

static bool quit;
static struct MsgPort *timer_port;
static struct timerequest *timer_req;

/* ------------------------------------------------------------------ */
/* resources and languages */

static void find_languages(void)
{
	static const struct {
		const char *name, *code;
	} known[] = {
		{ "deutsch", "de" }, { "english", "en" },
		{ "fran\xe7" "ais", "fr" }, { "francais", "fr" },
		{ "italiano", "it" }, { "nederlands", "nl" },
	};
	struct Locale *locale = OpenLocale(NULL);
	size_t i, k;
	int n = 0;

	if (locale != NULL) {
		for (i = 0; i < 10 && locale->loc_PrefLanguages[i] != NULL;
		     i++) {
			const char *lang = (const char *)
					locale->loc_PrefLanguages[i];

			for (k = 0; k < sizeof(known) / sizeof(known[0]) &&
			     n < 6; k++) {
				/* may have a suffix like .language */
				if (strncasecmp(lang, known[k].name,
						strlen(known[k].name)) == 0) {
					ns_languages[n++] = known[k].code;
					break;
				}
			}
		}
		CloseLocale(locale);
	}
	if (n == 0 || strcmp(ns_languages[n - 1], "en") != 0) {
		ns_languages[n++] = "en";
	}
	ns_languages[n] = NULL;
}

static bool exists(const char *path)
{
	BPTR lock = Lock((STRPTR)path, ACCESS_READ);

	if (lock != 0) {
		UnLock(lock);
	}
	return lock != 0;
}

bool ns_find_resource(const char *name, char *buf, size_t size)
{
	int i;

	for (i = 0; ns_languages[i] != NULL; i++) {
		if (snprintf(buf, size, NS_RES_DIR "/%s/%s", ns_languages[i],
				name) < (int)size && exists(buf)) {
			return true;
		}
	}
	return snprintf(buf, size, NS_RES_DIR "/%s", name) < (int)size &&
			exists(buf);
}

static nserror set_defaults(struct nsoption_s *defaults)
{
	static const struct {
		enum nsoption_e option;
		colour c;
	} colours[] = {
		{ NSOPTION_sys_colour_AccentColor, 0x00666666 },
		{ NSOPTION_sys_colour_AccentColorText, 0x00ffffff },
		{ NSOPTION_sys_colour_ActiveText, 0x000000ee },
		{ NSOPTION_sys_colour_ButtonBorder, 0x00aaaaaa },
		{ NSOPTION_sys_colour_ButtonFace, 0x00dddddd },
		{ NSOPTION_sys_colour_ButtonText, 0x00000000 },
		{ NSOPTION_sys_colour_Canvas, 0x00ffffff },
		{ NSOPTION_sys_colour_CanvasText, 0x00000000 },
		{ NSOPTION_sys_colour_Field, 0x00ffffff },
		{ NSOPTION_sys_colour_FieldText, 0x00000000 },
		{ NSOPTION_sys_colour_GrayText, 0x00777777 },
		{ NSOPTION_sys_colour_Highlight, 0x00ee0000 },
		{ NSOPTION_sys_colour_HighlightText, 0x00ffffff },
		{ NSOPTION_sys_colour_LinkText, 0x00ee0000 },
		{ NSOPTION_sys_colour_Mark, 0x0000ffff },
		{ NSOPTION_sys_colour_MarkText, 0x00000000 },
		{ NSOPTION_sys_colour_SelectedItem, 0x00e48435 },
		{ NSOPTION_sys_colour_SelectedItemText, 0x00ffffff },
		{ NSOPTION_sys_colour_VisitedText, 0x008b1a55 },
	};
	static const struct {
		enum nsoption_e option;
		const char *value;
	} strings[] = {
		{ NSOPTION_cookie_file, NS_CONF_DIR "/Cookies" },
		{ NSOPTION_cookie_jar, NS_CONF_DIR "/Cookies" },
		{ NSOPTION_ca_bundle, NS_RES_DIR "/ca-bundle" },
		{ NSOPTION_download_dir, "RAM:" },
	};
	char languages[64] = "";
	size_t i;

	for (i = 0; i < sizeof(colours) / sizeof(colours[0]); i++) {
		defaults[colours[i].option].value.c = colours[i].c;
	}
	for (i = 0; i < sizeof(strings) / sizeof(strings[0]); i++) {
		char *s = strdup(strings[i].value);

		if (s == NULL) {
			return NSERROR_NOMEM;
		}
		nsoption_set_tbl_charp(defaults, strings[i].option, s);
	}
	for (i = 0; ns_languages[i] != NULL; i++) {
		if (i > 0) {
			strcat(languages, ", ");
		}
		strcat(languages, ns_languages[i]);
	}
	nsoption_set_tbl_charp(defaults, NSOPTION_accept_language,
			strdup(languages));

	/* the core has no way to show a native menu here */
	defaults[NSOPTION_core_select_menu].value.b = true;
	defaults[NSOPTION_disc_cache_size].value.u = 64 * 1024 * 1024;
	return NSERROR_OK;
}

/* ------------------------------------------------------------------ */
/* operations for the core */

void ns_request_quit(void)
{
	if (!quit && ns_downloads_active() > 0 && MUI_RequestA(ns_app, NULL, 0,
			(char *)"NetSurf", (char *)"_OK|*_Cancel",
			(char *)ns_msg("QuitDownload"), NULL) != 1) {
		return;
	}
	quit = true;
}

static nserror launch_url(struct nsurl *url)
{
	/* mailto: and the like, for the programs set up in the system */
	if (OpenURLBase == NULL) {
		OpenURLBase = OpenLibrary("openurl.library", 6);
	}
	if (OpenURLBase == NULL ||
	    !URL_OpenA((STRPTR)nsurl_access(url), NULL)) {
		return NSERROR_NO_FETCH_HANDLER;
	}
	return NSERROR_OK;
}

static nserror present_cookies(const char *search_term)
{
	nserror err = ns_corewindow_open(NS_CW_COOKIES, NULL);

	if (err == NSERROR_OK && search_term != NULL) {
		err = cookie_manager_set_search_string(search_term);
	}
	return err;
}

static struct gui_misc_table misc_table = {
	.schedule = ns_schedule,
	.quit = ns_request_quit,
	.launch_url = launch_url,
	.present_cookies = present_cookies,
};

/* ------------------------------------------------------------------ */
/* main loop */

static bool timer_open(void)
{
	timer_port = CreateMsgPort();
	if (timer_port == NULL) {
		return false;
	}
	timer_req = (struct timerequest *)CreateIORequest(timer_port,
			sizeof(*timer_req));
	if (timer_req == NULL) {
		return false;
	}
	if (OpenDevice("timer.device", UNIT_MICROHZ,
			(struct IORequest *)timer_req, 0) != 0) {
		DeleteIORequest((struct IORequest *)timer_req);
		timer_req = NULL;
		return false;
	}
	return true;
}

static void timer_close(void)
{
	if (timer_req != NULL) {
		CloseDevice((struct IORequest *)timer_req);
		DeleteIORequest((struct IORequest *)timer_req);
	}
	if (timer_port != NULL) {
		DeleteMsgPort(timer_port);
	}
}

/* wait for signals for at most ms milliseconds, forever if negative */
static ULONG wait_signals(ULONG mask, int ms)
{
	ULONG timer_mask = 1UL << timer_port->mp_SigBit;
	ULONG got;

	if (ms == 0) {
		return SetSignal(0, mask) & mask;
	}
	if (ms < 0) {
		return Wait(mask);
	}
	timer_req->tr_node.io_Command = TR_ADDREQUEST;
	timer_req->tr_time.tv_secs = ms / 1000;
	timer_req->tr_time.tv_micro = ms % 1000 * 1000;
	SendIO((struct IORequest *)timer_req);

	got = Wait(mask | timer_mask);

	if (!CheckIO((struct IORequest *)timer_req)) {
		AbortIO((struct IORequest *)timer_req);
	}
	WaitIO((struct IORequest *)timer_req);
	SetSignal(0, timer_mask);
	return got & mask;
}

static void main_loop(void)
{
	ULONG signals = 0;

	while (!quit) {
		int timeout;

		if (DoMethod(ns_app, MUIM_Application_NewInput,
				(ULONG)&signals) ==
				(ULONG)MUIV_Application_ReturnID_Quit) {
			ns_request_quit();
		}
		timeout = ns_schedule_run();

		/* this is the only place where objects go away */
		ns_corewindow_reap();
		ns_downloads_reap();
		ns_windows_reap();
		ns_view_flush();

		if (quit || (ns_windows_count() == 0 &&
			     ns_downloads_active() == 0)) {
			break;
		}
		/* without signals to wait for MUI has more to do now */
		if (signals != 0) {
			signals = wait_signals(signals | SIGBREAKF_CTRL_C,
					timeout);
			if (signals & SIGBREAKF_CTRL_C) {
				quit = true;
			}
		}
	}
}

/* ------------------------------------------------------------------ */

/* open what was given on the command line, either a file or an address */
static nserror open_argument(const char *arg, bool tab)
{
	struct nsurl *url = NULL;
	char *utf8;
	nserror err;

	if (exists(arg)) {
		err = ns_file_table->path_to_nsurl(arg, &url);
	} else {
		err = ns_utf8_table->local_to_utf8(arg, strlen(arg), &utf8);
		if (err == NSERROR_OK) {
			err = search_web_omni(utf8, SEARCH_WEB_OMNI_NONE,
					&url);
			free(utf8);
		}
	}
	if (err == NSERROR_OK) {
		err = ns_open_url(url, tab);
		nsurl_unref(url);
	}
	return err;
}

static void open_initial(int argc, char **argv, struct WBStartup *wb)
{
	bool opened = false;
	int i;

	if (wb != NULL) {
		/* the first argument is the program itself */
		for (i = 1; i < wb->sm_NumArgs; i++) {
			struct WBArg *arg = &wb->sm_ArgList[i];
			char path[1024];

			if (arg->wa_Lock != 0 &&
			    NameFromLock(arg->wa_Lock, path, sizeof(path)) &&
			    AddPart(path, arg->wa_Name, sizeof(path)) &&
			    open_argument(path, opened) == NSERROR_OK) {
				opened = true;
			}
		}
	} else {
		for (i = 1; i < argc; i++) {
			if (open_argument(argv[i], opened) == NSERROR_OK) {
				opened = true;
			}
		}
	}
	if (!opened) {
		nserror err = ns_open_home(false);

		if (err != NSERROR_OK) {
			ns_warn(messages_get_errorcode(err), NULL);
		}
	}
}

static int fail(const char *what, nserror err)
{
	ns_warn(what, err != NSERROR_OK ? messages_get_errorcode(err) : NULL);
	return RETURN_FAIL;
}

static int run(int argc, char **argv, struct WBStartup *wb)
{
	struct netsurf_table table = {
		.misc = &misc_table,
		.window = ns_window_table,
		.corewindow = ns_corewindow_table,
		.download = ns_download_table,
		.clipboard = ns_clipboard_table,
		.fetch = ns_fetch_table,
		.file = ns_file_table,
		.utf8 = ns_utf8_table,
		.search = ns_search_table,
		.llcache = filesystem_llcache_table,
		.bitmap = ns_bitmap_table,
		.layout = ns_layout_table,
	};
	char path[256];
	nserror err;
	BPTR lock;

	err = netsurf_register(&table);
	if (err != NSERROR_OK) {
		return fail("Internal error", err);
	}

	nslog_init(NULL, &argc, argv);

	lock = CreateDir(NS_CONF_DIR);	/* fails if it exists */
	if (lock != 0) {
		UnLock(lock);
	}

	find_languages();
	err = nsoption_init(set_defaults, &nsoptions, &nsoptions_default);
	if (err != NSERROR_OK) {
		return fail("Cannot set up the options", err);
	}
	nsoption_read(NS_CONF_DIR "/Choices", nsoptions);
	nsoption_commandline(&argc, argv, nsoptions);

	if (!ns_find_resource("Messages", path, sizeof(path))) {
		return fail("Cannot find " NS_RES_DIR
				". Is NetSurf completely installed?",
				NSERROR_OK);
	}
	err = messages_add_from_file(path);
	if (err != NSERROR_OK) {
		NSLOG(netsurf, ERROR, "messages failed, error %d", err);
		return fail("Cannot read the Messages file", NSERROR_OK);
	}

	/* without it MUI uses the icon from its preferences */
	app_icon = GetDiskObject((STRPTR)"PROGDIR:NetSurf");
	if (app_icon == NULL) {
		NSLOG(netsurf, INFO, "no icon PROGDIR:NetSurf.info");
	}

	NSLOG(netsurf, INFO, "creating the MUI application");
	ns_app = MUI_NewObject((char *)MUIC_Application,
			MUIA_Application_Title, (ULONG)"NetSurf",
			MUIA_Application_Version, (ULONG)version,
			MUIA_Application_Copyright,
					(ULONG)"The NetSurf developers, GPL 2",
			MUIA_Application_Author,
					(ULONG)"The NetSurf developers",
			MUIA_Application_Description, (ULONG)"Web browser",
			MUIA_Application_Base, (ULONG)"NETSURF",
			MUIA_Application_SingleTask, TRUE,
			app_icon ? MUIA_Application_DiskObject : TAG_IGNORE,
					(ULONG)app_icon,
			TAG_DONE);
	if (ns_app == NULL) {
		LONG code = MUI_Error();

		NSLOG(netsurf, ERROR, "no MUI application, error %ld",
				(long)code);
		return fail("MUI could not create the application.\n"
				"Is NetSurf running already?", NSERROR_OK);
	}
	NSLOG(netsurf, INFO, "MUI application created");
	if (!ns_view_class_init()) {
		return fail("Could not create the MUI class", NSERROR_OK);
	}
	NSLOG(netsurf, INFO, "view class created");
	if (!ns_font_init()) {
		return fail("Could not set up fonts", NSERROR_OK);
	}
	if (!timer_open()) {
		return fail("Could not open timer.device", NSERROR_OK);
	}
	NSLOG(netsurf, INFO, "fonts and timer ready, starting the core");

	browser_set_dpi(96);
	bitmap_set_format(&(bitmap_fmt_t) {
		.layout = BITMAP_LAYOUT_ARGB8888,
		.pma = false,
	});
	err = netsurf_init("PROGDIR:Cache");
	if (err != NSERROR_OK) {
		return fail("NetSurf failed to start", err);
	}
	NSLOG(netsurf, INFO, "core started");
	if (ns_find_resource("SearchEngines", path, sizeof(path))) {
		search_web_init(path);
	}
	urldb_load(NS_CONF_DIR "/URLs");
	urldb_load_cookies(nsoption_charp(cookie_file));
	hotlist_init(NS_CONF_DIR "/Hotlist", NS_CONF_DIR "/Hotlist");

	NSLOG(netsurf, INFO, "opening the first window");
	open_initial(argc, argv, wb);
	NSLOG(netsurf, INFO, "entering the main loop, %d windows",
			ns_windows_count());
	main_loop();
	NSLOG(netsurf, INFO, "main loop finished");

	set(ns_app, MUIA_Application_Sleep, TRUE);
	ns_corewindow_fini();
	ns_downloads_fini();
	ns_windows_fini();

	hotlist_fini();
	urldb_save_cookies(nsoption_charp(cookie_jar));
	urldb_save(NS_CONF_DIR "/URLs");
	/* the fonts hold strings netsurf_exit() would report as leaked */
	ns_font_flush();
	netsurf_exit();
	return RETURN_OK;
}

/* undo whatever run() managed to set up */
static void cleanup(void)
{
	ns_schedule_fini();
	timer_close();
	ns_font_fini();
	if (ns_app != NULL) {
		MUI_DisposeObject(ns_app);
		ns_app = NULL;
	}
	/* MUI does not copy the icon */
	if (app_icon != NULL) {
		FreeDiskObject(app_icon);
		app_icon = NULL;
	}
	ns_view_class_fini();
	ns_msg_free();
	if (nsoptions != NULL) {
		nsoption_finalise(nsoptions, nsoptions_default);
	}
	nslog_finalise();
	if (OpenURLBase != NULL) {
		CloseLibrary(OpenURLBase);
	}
}

int main(int argc, char **argv)
{
	static char *no_args[] = { (char *)"NetSurf", NULL };
	struct WBStartup *wb = NULL;
	int rc;

	if (argc == 0) {
		/* started from an icon */
		wb = (struct WBStartup *)argv;
		argc = 1;
		argv = no_args;
	}
	rc = run(argc, argv, wb);
	cleanup();
	return rc;
}
