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
 * The usual iconv functions on top of the system's iconv.library, for the
 * core and libparserutils.
 *
 * Code compiled with the headers of the SDK calls libiconv instead of iconv,
 * and would get the stubs in libaboxstubs.a which go straight to the library.
 * So the functions exist under both names here.
 *
 * The library cannot set the errno of the program, but the callers need it to
 * tell why a conversion stopped. Without it a page ends at its first invalid
 * byte. The reason is therefore worked out here.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <strings.h>

#include <proto/iconv.h>

/* The inline macros of the header are the only way to the real library here. */
static iconv_t library_open(const char *to, const char *from)
{
	return libiconv_open(to, from);
}

static size_t library_iconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft)
{
	return libiconv(cd, in, inleft, out, outleft);
}

static int library_close(iconv_t cd)
{
	return libiconv_close(cd);
}

#undef iconv_open
#undef iconv
#undef iconv_close
#undef libiconv_open
#undef libiconv
#undef libiconv_close

iconv_t iconv_open(const char *to, const char *from);
size_t iconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft);
int iconv_close(iconv_t cd);
iconv_t libiconv_open(const char *to, const char *from);
size_t libiconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft);
int libiconv_close(iconv_t cd);

/** output space that is enough for any single character */
#define MAX_OUTPUT 8

/** length of the longest character in any encoding */
#define MAX_INPUT 4

/** what the callers get as their iconv_t */
struct converter {
	iconv_t cd; /**< descriptor of the library */
	bool from_utf8; /**< source is UTF-8 */
};

/**
 * check if data is the beginning of a UTF-8 character that continues after it
 */
static bool utf8_is_cut(const uint8_t *s, size_t len)
{
	size_t need, i;

	if (s[0] >= 0xc2 && s[0] <= 0xdf)
		need = 2;
	else if (s[0] >= 0xe0 && s[0] <= 0xef)
		need = 3;
	else if (s[0] >= 0xf0 && s[0] <= 0xf4)
		need = 4;
	else
		return false;

	if (len >= need)
		return false;

	for (i = 1; i < len; i++) {
		if ((s[i] & 0xc0) != 0x80)
			return false;
	}

	/* too long forms, surrogates and values above 0x10ffff */
	if (len > 1 && ((s[0] == 0xe0 && s[1] < 0xa0) ||
			(s[0] == 0xed && s[1] > 0x9f) ||
			(s[0] == 0xf0 && s[1] < 0x90) ||
			(s[0] == 0xf4 && s[1] > 0x8f)))
		return false;

	return true;
}

/**
 * find out why a conversion stopped
 *
 * In doubt this chooses the reason that makes the callers try again with more
 * space or more data, which then settles it.
 */
static int stop_reason(const struct converter *c, const char *in,
		size_t inleft, size_t outleft)
{
	if (outleft < MAX_OUTPUT)
		return E2BIG;

	if (c->from_utf8)
		return (inleft > 0 && utf8_is_cut((const uint8_t *)in, inleft))
				? EINVAL : EILSEQ;

	return (inleft < MAX_INPUT) ? EINVAL : EILSEQ;
}

iconv_t iconv_open(const char *to, const char *from)
{
	struct converter *c = malloc(sizeof(*c));

	if (c == NULL) {
		errno = ENOMEM;
		return (iconv_t)-1;
	}

	c->cd = library_open(to, from);
	if (c->cd == (iconv_t)-1) {
		free(c);
		errno = EINVAL;
		return (iconv_t)-1;
	}
	c->from_utf8 = strcasecmp(from, "UTF-8") == 0 ||
			strcasecmp(from, "UTF8") == 0;

	return (iconv_t)c;
}

size_t iconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft)
{
	struct converter *c = (struct converter *)cd;
	size_t ret = library_iconv(c->cd, in, inleft, out, outleft);

	if (ret == (size_t)-1) {
		if (in == NULL || *in == NULL)
			errno = E2BIG; /* only a reset, which writes little */
		else
			errno = stop_reason(c, *in, *inleft, *outleft);
	}

	return ret;
}

int iconv_close(iconv_t cd)
{
	struct converter *c = (struct converter *)cd;
	int ret = library_close(c->cd);

	free(c);
	return ret;
}

iconv_t libiconv_open(const char *to, const char *from)
{
	return iconv_open(to, from);
}

size_t libiconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft)
{
	return iconv(cd, in, inleft, out, outleft);
}

int libiconv_close(iconv_t cd)
{
	return iconv_close(cd);
}
