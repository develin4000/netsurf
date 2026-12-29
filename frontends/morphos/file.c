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
 * Path handling. "Volume:dir/file" is file:///Volume/dir/file as a url.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos/dos.h>
#include <proto/dos.h>
#include <proto/exec.h>

#include "utils/corestrings.h"
#include "utils/file.h"
#include "utils/nsurl.h"
#include "utils/url.h"

#include "morphos/gui.h"

static nserror file_mkpath(char **str, size_t *size, size_t nelm, va_list ap)
{
	const char *elm[16];
	size_t i, need = nelm + 1;
	char *path;

	if (nelm == 0 || nelm > 16 || (*str != NULL && size == NULL)) {
		return NSERROR_BAD_PARAMETER;
	}
	for (i = 0; i < nelm; i++) {
		elm[i] = va_arg(ap, const char *);
		if (elm[i] == NULL) {
			return NSERROR_BAD_PARAMETER;
		}
		need += strlen(elm[i]);
	}

	path = *str;
	if (path == NULL) {
		path = malloc(need);
		if (path == NULL) {
			return NSERROR_NOMEM;
		}
	} else if (need > *size) {
		return NSERROR_NOSPACE;
	}

	/* the first element may already be the output buffer */
	memmove(path, elm[0], strlen(elm[0]) + 1);
	for (i = 1; i < nelm; i++) {
		size_t len = strlen(path);

		if (len > 0 && path[len - 1] != ':' && path[len - 1] != '/') {
			path[len++] = '/';
		}
		strcpy(path + len, elm[i]);
	}

	*str = path;
	if (size != NULL) {
		*size = need;
	}
	return NSERROR_OK;
}

static nserror file_basename(const char *path, char **str, size_t *size)
{
	char *name;

	if (path == NULL) {
		return NSERROR_BAD_PARAMETER;
	}
	name = strdup((const char *)FilePart((STRPTR)path));
	if (name == NULL) {
		return NSERROR_NOMEM;
	}
	*str = name;
	if (size != NULL) {
		*size = strlen(name);
	}
	return NSERROR_OK;
}

static nserror file_nsurl_to_path(struct nsurl *url, char **path_out)
{
	lwc_string *part;
	bool match = false;
	char *path, *sep;
	size_t len;
	nserror res;

	if (url == NULL || path_out == NULL) {
		return NSERROR_BAD_PARAMETER;
	}
	part = nsurl_get_component(url, NSURL_SCHEME);
	if (part == NULL) {
		return NSERROR_BAD_PARAMETER;
	}
	if (lwc_string_caseless_isequal(part, corestring_lwc_file, &match) !=
			lwc_error_ok) {
		match = false;
	}
	lwc_string_unref(part);
	if (!match) {
		return NSERROR_BAD_PARAMETER;
	}

	part = nsurl_get_component(url, NSURL_PATH);
	if (part == NULL) {
		return NSERROR_BAD_PARAMETER;
	}
	res = url_unescape(lwc_string_data(part), lwc_string_length(part),
			&len, &path);
	lwc_string_unref(part);
	if (res != NSERROR_OK) {
		return res;
	}

	/* drop the leading slash */
	if (path[0] == '/') {
		memmove(path, path + 1, len);
		len--;
	}
	/* file:///Volume:dir/file is accepted too */
	if (strchr(path, ':') == NULL) {
		sep = strchr(path, '/');
		if (sep != NULL) {
			*sep = ':';
		} else if (len > 0) {
			char *t = realloc(path, len + 2);

			if (t == NULL) {
				free(path);
				return NSERROR_NOMEM;
			}
			path = t;
			strcpy(path + len, ":");
		}
	}

	*path_out = path;
	return NSERROR_OK;
}

static nserror file_path_to_nsurl(const char *path, struct nsurl **url_out)
{
	char full[1024], *escaped, *url, *colon;
	BPTR lock;
	nserror res;

	if (path == NULL || url_out == NULL || *path == '\0') {
		return NSERROR_BAD_PARAMETER;
	}

	/* resolve assigns and relative paths, PROGDIR: in particular */
	lock = Lock((STRPTR)path, ACCESS_READ);
	if (lock != 0) {
		if (!NameFromLock(lock, full, sizeof(full))) {
			full[0] = '\0';
		}
		UnLock(lock);
	} else {
		full[0] = '\0';
	}
	if (full[0] == '\0') {
		if (strlen(path) >= sizeof(full)) {
			return NSERROR_NOSPACE;
		}
		strcpy(full, path);
	}
	colon = strchr(full, ':');
	if (colon != NULL) {
		*colon = '/';
	}

	res = url_escape(full, false, "/", &escaped);
	if (res != NSERROR_OK) {
		return res;
	}
	url = malloc(strlen(escaped) + sizeof("file:///"));
	if (url == NULL) {
		free(escaped);
		return NSERROR_NOMEM;
	}
	sprintf(url, "file:///%s", escaped);
	free(escaped);

	res = nsurl_create(url, url_out);
	free(url);
	return res;
}

/* make the directories leading up to a file */
static nserror file_mkdir_all(const char *fname)
{
	char *path = strdup(fname), *p;
	nserror res = NSERROR_OK;

	if (path == NULL) {
		return NSERROR_NOMEM;
	}
	p = strchr(path, ':');
	p = p ? p + 1 : path;
	while ((p = strchr(p, '/')) != NULL) {
		BPTR lock;

		*p = '\0';
		lock = Lock(path, ACCESS_READ);
		if (lock == 0) {
			lock = CreateDir(path);
		}
		if (lock == 0) {
			res = NSERROR_NOT_FOUND;
			break;
		}
		UnLock(lock);
		*p++ = '/';
	}
	free(path);
	return res;
}

static struct gui_file_table file_table = {
	.mkpath = file_mkpath,
	.basename = file_basename,
	.nsurl_to_path = file_nsurl_to_path,
	.path_to_nsurl = file_path_to_nsurl,
	.mkdir_all = file_mkdir_all,
};

struct gui_file_table *ns_file_table = &file_table;
