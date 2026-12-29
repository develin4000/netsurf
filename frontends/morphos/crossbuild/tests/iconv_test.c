/* Reads text through libparserutils and the iconv wrapper of the port. */
#include <errno.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <parserutils/input/inputstream.h>

#define BAD "\xef\xbf\xbd"
static int failed;

/* feed data in pieces, return everything the parser gets to see */
static size_t read_all(const char *enc, const char *data, size_t len,
		size_t piece, char *out, size_t max)
{
	parserutils_inputstream *s;
	size_t pos = 0, n = 0, clen;
	const uint8_t *c;
	parserutils_error e;
	int ended = 0;

	if (parserutils_inputstream_create(enc, 1, NULL, &s) != PARSERUTILS_OK)
		return 0;
	for (;;) {
		e = parserutils_inputstream_peek(s, 0, &c, &clen);
		if (e == PARSERUTILS_OK) {
			if (n + clen > max)
				break;
			memcpy(out + n, c, clen);
			n += clen;
			parserutils_inputstream_advance(s, clen);
		} else if (e == PARSERUTILS_NEEDDATA && pos < len) {
			size_t l = len - pos < piece ? len - pos : piece;
			parserutils_inputstream_append(s,
					(const uint8_t *)data + pos, l);
			pos += l;
		} else if (e == PARSERUTILS_NEEDDATA && !ended) {
			ended = 1;
			parserutils_inputstream_append(s, NULL, 0);
		} else {
			break;
		}
	}
	parserutils_inputstream_destroy(s);
	return n;
}

static void check(const char *name, const char *enc, const char *in,
		const char *want)
{
	static char big[300000], expect[300000], out[400000];
	size_t il = strlen(in), wl = strlen(want), piece, n, i;

	for (piece = 1; piece <= il; piece++) {
		n = read_all(enc, in, il, piece, out, sizeof(out));
		if (n != wl || memcmp(out, want, wl) != 0) {
			printf("FAIL %s, pieces of %zu: %zu bytes, not %zu\n",
					name, piece, n, wl);
			failed = 1;
			return;
		}
	}
	/* much more than fits into the buffers */
	for (i = 0; i < 2000; i++) {
		memcpy(big + i * il, in, il);
		memcpy(expect + i * wl, want, wl);
	}
	for (piece = 997; piece <= 2000 * il; piece *= 7) {
		n = read_all(enc, big, 2000 * il, piece, out, sizeof(out));
		if (n != 2000 * wl || memcmp(out, expect, n) != 0) {
			printf("FAIL %s, long, pieces of %zu: %zu, not %zu\n",
					name, piece, n, 2000 * wl);
			failed = 1;
			return;
		}
	}
}

static void check_errno(const char *name, const char *from, const char *to,
		const char *in, size_t outlen, int want)
{
	char buf[64], *out = buf;
	size_t il = strlen(in), r;
	iconv_t cd = iconv_open(to, from);
	char *i = (char *)in;

	r = iconv(cd, &i, &il, &out, &outlen);
	if (r != (size_t)-1 || errno != want) {
		printf("FAIL %s: result %zd errno %d, not %d\n", name,
				(ssize_t)r, errno, want);
		failed = 1;
	}
	iconv_close(cd);
}

int main(int argc, char **argv)
{
	if (argc > 1) { /* convert a file, to compare it by hand */
		static char in[1000000], out[4000000];
		FILE *f = fopen(argv[1], "rb");
		size_t n = f ? fread(in, 1, sizeof(in), f) : 0;
		fwrite(out, 1, read_all("UTF-8", in, n, 4096, out,
				sizeof(out)), stdout);
		return 0;
	}

	check("plain", "UTF-8", "hello world, page", "hello world, page");
	check("valid", "UTF-8", "a\xc3\xa5 \xe2\x82\xac \xf0\x9f\x98\x80 z",
			"a\xc3\xa5 \xe2\x82\xac \xf0\x9f\x98\x80 z");
	/* as on amigaworld.net */
	check("stray byte", "UTF-8", "<td>\xbb</td><td>more</td>",
			"<td>" BAD "</td><td>more</td>");
	check("latin-1 letters", "UTF-8", "sm\xf6rg\xe5s och mj\xf6lk.",
			"sm" BAD "rg" BAD "s och mj" BAD "lk.");
	check("latin-1", "ISO-8859-1", "sm\xf6rg\xe5s", "sm\xc3\xb6rg\xc3\xa5s");
	check("shift-jis", "Shift_JIS", "a\x93\xfa\x96\x7b z",
			"a\xe6\x97\xa5\xe6\x9c\xac z");

	check_errno("cut", "UTF-8", "UTF-16BE", "a\xe2\x82", 64, EINVAL);
	check_errno("invalid", "UTF-8", "UTF-16BE", "a\xbb", 64, EILSEQ);
	check_errno("no such letter", "UTF-8", "ISO-8859-1", "\xe2\x82\xac",
			64, EILSEQ);
	check_errno("full", "UTF-8", "UTF-16BE", "abcdef", 4, E2BIG);
	errno = 0;
	if (iconv_open("UTF-8", "no-such-charset") != (iconv_t)-1 ||
			errno != EINVAL) {
		printf("FAIL unknown charset\n");
		failed = 1;
	}
	puts(failed ? "iconv: FAILED" : "iconv: all tests passed");
	return failed;
}
