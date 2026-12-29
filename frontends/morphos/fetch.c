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

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <sys/types.h>
#include <sys/socket.h>
#include <proto/socket.h>

#include "utils/errors.h"
#include "utils/file.h"
#include "utils/nsurl.h"
#include "netsurf/fetch.h"

#include "morphos/gui.h"

static const struct {
	const char *ext, *mime;
} types[] = {
	{ "css", "text/css" },
	{ "htm", "text/html" },
	{ "html", "text/html" },
	{ "xhtml", "application/xhtml+xml" },
	{ "txt", "text/plain" },
	{ "readme", "text/plain" },
	{ "guide", "text/plain" },
	{ "c", "text/plain" },
	{ "h", "text/plain" },
	{ "js", "application/javascript" },
	{ "json", "application/json" },
	{ "gif", "image/gif" },
	{ "png", "image/png" },
	{ "jpg", "image/jpeg" },
	{ "jpeg", "image/jpeg" },
	{ "bmp", "image/bmp" },
	{ "ico", "image/x-icon" },
	{ "svg", "image/svg+xml" },
	{ "webp", "image/webp" },
	{ "pdf", "application/pdf" },
	{ "zip", "application/zip" },
	{ "lha", "application/x-lha" },
	{ "lzx", "application/x-lzx" },
	{ "mp3", "audio/mpeg" },
	{ "iso", "application/octet-stream" },
};

static const char *fetch_filetype(const char *path)
{
	const char *ext = strrchr(path, '.');
	size_t i;

	if (ext != NULL) {
		for (i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
			if (strcasecmp(ext + 1, types[i].ext) == 0) {
				return types[i].mime;
			}
		}
	}
	/* file names without a known extension are common on Amigas */
	return "text/plain";
}

static struct nsurl *fetch_resource_url(const char *path)
{
	char buf[256];
	struct nsurl *url = NULL;

	if (strcmp(path, "favicon.ico") == 0 ||
	    strcmp(path, "default.ico") == 0) {
		path = "favicon.png";
	}
	if (ns_find_resource(path, buf, sizeof(buf))) {
		netsurf_path_to_nsurl(buf, &url);
	}
	return url;
}

/*
 * Sockets come from bsdsocket.library and have their own numbers. The core's
 * default handler uses close(), which would leave the socket open and close
 * the file that happens to have the same number instead.
 */
static int fetch_socket_open(int domain, int type, int protocol)
{
	return socket(domain, type, protocol);
}

static int fetch_socket_close(int fd)
{
	return CloseSocket(fd);
}

static struct gui_fetch_table fetch_table = {
	.filetype = fetch_filetype,
	.get_resource_url = fetch_resource_url,
	.socket_open = fetch_socket_open,
	.socket_close = fetch_socket_close,
};

struct gui_fetch_table *ns_fetch_table = &fetch_table;
