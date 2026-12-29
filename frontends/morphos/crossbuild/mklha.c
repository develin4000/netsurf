/*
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
 * Packs a drawer into an LhA archive, on the host.
 *
 * Usage: mklha archive.lha drawer
 *
 * Most systems only have programs that unpack these. The headers are like
 * those of LhA on MorphOS: level 0, backslashes in paths and the protection
 * bits of the Amiga as attributes. Empty drawers are not stored.
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define WINDOW 8192		/* of lh5 */
#define MINMATCH 3
#define MAXMATCH 256
#define CHAIN 1024		/* how many earlier places to compare */
#define BLOCK 32768		/* symbols that share their codes */
#define NC (256 + MAXMATCH - MINMATCH + 1)
#define NP 14
#define NT 19
#define MAXBITS 16
#define PROT_NOEXEC 2

static void fail(const char *what, const char *name)
{
	fprintf(stderr, "mklha: %s: %s\n", what, name);
	exit(1);
}

static void *get(size_t size)
{
	void *p = calloc(1, size ? size : 1);
	if (p == NULL)
		fail("no memory", "");
	return p;
}

/* ---- bit output ---- */

static uint8_t *out;
static size_t out_len, out_max;
static unsigned int bit_buf, bit_count;

static void put(int n, unsigned int value)
{
	while (n-- > 0) {
		bit_buf = bit_buf << 1 | (value >> n & 1);
		if (++bit_count == 8) {
			if (out_len < out_max)
				out[out_len] = bit_buf;
			out_len++;
			bit_buf = bit_count = 0;
		}
	}
}

/* ---- Huffman codes ---- */

struct codes {
	int n;			/**< number of symbols */
	int used;		/**< symbols that occur */
	int only;		/**< one that does */
	uint8_t len[NC];
	uint16_t code[NC];
};

static void make_codes(struct codes *c, const unsigned int *freq, int n)
{
	unsigned int f[2 * NC], next = 0;
	int parent[2 * NC], i, l, nodes, max;

	memset(c, 0, sizeof(*c));
	c->n = n;
	for (i = 0; i < n; i++) {
		f[i] = freq[i];
		if (f[i] != 0) {
			c->used++;
			c->only = i;
		}
	}
	if (c->used < 2)
		return;		/* sent without any bits */

	do {
		unsigned int left[2 * NC];

		memcpy(left, f, n * sizeof(*f));
		memset(parent, 0, sizeof(parent));
		nodes = n;
		for (;;) {
			int a = -1, b = -1;	/* the two rarest */
			for (i = 0; i < nodes; i++) {
				if (left[i] == 0)
					continue;
				if (a < 0 || left[i] < left[a]) {
					b = a;
					a = i;
				} else if (b < 0 || left[i] < left[b]) {
					b = i;
				}
			}
			if (b < 0)
				break;
			left[nodes] = left[a] + left[b];
			left[a] = left[b] = 0;
			parent[a] = parent[b] = nodes++;
		}
		max = 0;
		for (i = 0; i < n; i++) {
			int p = i;
			for (l = 0; f[i] != 0 && p != nodes - 1; l++)
				p = parent[p];
			c->len[i] = l;
			if (l > max)
				max = l;
		}
		/* too long: make the frequencies more alike */
		for (i = 0; i < n; i++)
			f[i] = (f[i] + 1) / 2;
	} while (max > MAXBITS);

	for (l = 1; l <= MAXBITS; l++, next <<= 1)
		for (i = 0; i < n; i++)
			if (c->len[i] == l)
				c->code[i] = next++;
}

static void put_symbol(const struct codes *c, int symbol)
{
	put(c->len[symbol], c->code[symbol]);
}

/** Lengths of the codes for positions, or for the lengths of the main codes. */
static void put_lengths(const struct codes *c, int bits, int special)
{
	int i = 0, n = c->n;

	if (c->used < 2) {
		put(bits, 0);
		put(bits, c->only);
		return;
	}
	while (c->len[n - 1] == 0)
		n--;
	put(bits, n);
	while (i < n) {
		int l = c->len[i++];
		if (l <= 6)
			put(3, l);
		else
			put(l - 3, (1u << (l - 3)) - 2);
		if (i == special) {
			while (i < 6 && c->len[i] == 0)
				i++;
			put(2, i - 3);
		}
	}
}

/** Lengths of the main codes, with runs of zeros shortened. */
static void main_lengths(const struct codes *c, unsigned int *freq,
		const struct codes *t)
{
	int i = 0, n = c->n;

	while (c->len[n - 1] == 0)
		n--;
	if (t != NULL)
		put(9, n);
	while (i < n) {
		int l = c->len[i], run = 1, symbol, bits = 0, extra = 0;

		if (l != 0) {
			symbol = l + 2;
		} else {
			while (c->len[i + run] == 0)
				run++;
			if (run < 3 || run == 19) {
				run = 1;
				symbol = 0;
			} else if (run < 19) {
				symbol = 1, bits = 4, extra = run - 3;
			} else {
				symbol = 2, bits = 9, extra = run - 20;
			}
		}
		if (t != NULL) {
			put_symbol(t, symbol);
			put(bits, extra);
		} else {
			freq[symbol]++;
		}
		i += run;
	}
}

/* ---- lh5 ---- */

static struct {
	uint16_t symbol, distance;
} block[BLOCK];
static int block_len;

static int bits_of(unsigned int v)
{
	int n = 0;
	for (; v != 0; v >>= 1)
		n++;
	return n;
}

static void put_block(void)
{
	unsigned int cf[NC] = { 0 }, pf[NP] = { 0 }, tf[NT] = { 0 };
	struct codes c, p, t;
	int i;

	if (block_len == 0)
		return;
	for (i = 0; i < block_len; i++) {
		cf[block[i].symbol]++;
		if (block[i].symbol >= 256)
			pf[bits_of(block[i].distance)]++;
	}
	make_codes(&c, cf, NC);
	make_codes(&p, pf, NP);

	put(16, block_len);
	if (c.used >= 2) {
		main_lengths(&c, tf, NULL);
		make_codes(&t, tf, NT);
		put_lengths(&t, 5, 3);
		main_lengths(&c, NULL, &t);
	} else {
		put(5, 0);
		put(5, 0);
		put(9, 0);
		put(9, c.only);
	}
	put_lengths(&p, 4, -1);

	for (i = 0; i < block_len; i++) {
		put_symbol(&c, block[i].symbol);
		if (block[i].symbol >= 256) {
			int n = bits_of(block[i].distance);
			put_symbol(&p, n);
			if (n > 1)
				put(n - 1, block[i].distance);
		}
	}
	block_len = 0;
}

static void add(int symbol, int distance)
{
	block[block_len].symbol = symbol;
	block[block_len].distance = distance;
	if (++block_len == BLOCK)
		put_block();
}

static int head[1 << 15], before[WINDOW];

static unsigned int hash(const uint8_t *p)
{
	return ((unsigned int)p[0] << 10 ^ (unsigned int)p[1] << 5 ^ p[2]) &
			0x7fff;
}

static void insert(const uint8_t *in, size_t len, size_t pos)
{
	if (pos + MINMATCH <= len) {
		unsigned int h = hash(in + pos);
		before[pos % WINDOW] = head[h];
		head[h] = pos;
	}
}

static int longest(const uint8_t *in, size_t len, size_t pos, int *distance)
{
	int max = len - pos < MAXMATCH ? (int)(len - pos) : MAXMATCH;
	int best = 0, tries = CHAIN, at;

	if (max < MINMATCH)
		return 0;
	/* the decoders differ in what they do with the full window */
	for (at = head[hash(in + pos)];
			at >= 0 && pos - at < WINDOW && tries-- > 0;
			at = before[at % WINDOW]) {
		int n = 0;
		if (in[at + best] != in[pos + best])
			continue;
		while (n < max && in[at + n] == in[pos + n])
			n++;
		if (n > best) {
			best = n;
			*distance = pos - at - 1;
			if (n == max)
				break;
		}
	}
	return best < MINMATCH ? 0 : best;
}

static void compress(const uint8_t *in, size_t len)
{
	size_t pos = 0;
	int n, d = 0, n2, d2 = 0;

	out_len = bit_buf = bit_count = 0;
	memset(head, -1, sizeof(head));

	n = longest(in, len, 0, &d);
	while (pos < len) {
		insert(in, len, pos);
		/* a longer one may start at the next byte */
		n2 = pos + 1 < len ? longest(in, len, pos + 1, &d2) : 0;
		if (n == 0 || n2 > n) {
			add(in[pos++], 0);
			n = n2;
			d = d2;
			continue;
		}
		add(256 + n - MINMATCH, d);
		for (pos++; --n > 0; pos++)
			insert(in, len, pos);
		n = pos < len ? longest(in, len, pos, &d) : 0;
	}
	put_block();
	if (bit_count > 0)
		put(8 - bit_count, 0);
}

/* ---- archive ---- */

static void le(uint8_t *p, int bytes, uint32_t value)
{
	for (; bytes-- > 0; value >>= 8)
		*p++ = value;
}

static uint16_t crc16(const uint8_t *p, size_t len)
{
	uint16_t crc = 0;
	int i;

	while (len-- > 0) {
		crc ^= *p++;
		for (i = 0; i < 8; i++)
			crc = crc & 1 ? crc >> 1 ^ 0xa001 : crc >> 1;
	}
	return crc;
}

static void add_file(FILE *archive, const char *name, const struct stat *st)
{
	size_t len = st->st_size, name_len = strlen(name), i;
	uint8_t *in = get(len), h[260] = { 0 }, sum = 0;
	struct tm *t = localtime(&st->st_mtime);
	int packed;
	FILE *f = fopen(name, "rb");

	if (f == NULL || fread(in, 1, len, f) != len)
		fail("cannot read", name);
	fclose(f);
	if (name_len > 230)
		fail("name too long", name);

	out_max = len;
	out = get(out_max);
	compress(in, len);
	packed = out_len < len;

	h[0] = 22 + name_len;
	memcpy(h + 2, packed ? "-lh5-" : "-lh0-", 5);
	le(h + 7, 4, packed ? out_len : len);
	le(h + 11, 4, len);
	le(h + 15, 2, t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2);
	le(h + 17, 2, (t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 |
			t->tm_mday);
	h[19] = st->st_mode & S_IXUSR ? 0 : PROT_NOEXEC;
	h[20] = 0;	/* header level */
	h[21] = name_len;
	for (i = 0; i < name_len; i++)
		h[22 + i] = name[i] == '/' ? '\\' : name[i];
	le(h + 22 + name_len, 2, crc16(in, len));
	for (i = 2; i < 24 + name_len; i++)
		sum += h[i];
	h[1] = sum;

	fwrite(h, 1, 24 + name_len, archive);
	fwrite(packed ? out : in, 1, packed ? out_len : len, archive);
	free(in);
	free(out);
}

static int visible(const struct dirent *e)
{
	return e->d_name[0] != '.';
}

static void add_any(FILE *archive, const char *name)
{
	struct dirent **list;
	struct stat st;
	int n, i;

	if (stat(name, &st) != 0)
		fail("cannot find", name);
	if (!S_ISDIR(st.st_mode)) {
		add_file(archive, name, &st);
		return;
	}
	n = scandir(name, &list, visible, alphasort);
	if (n < 0)
		fail("cannot read", name);
	for (i = 0; i < n; i++) {
		char *path;
		if (asprintf(&path, "%s/%s", name, list[i]->d_name) < 0)
			fail("no memory", name);
		add_any(archive, path);
		free(path);
		free(list[i]);
	}
	free(list);
}

int main(int argc, char **argv)
{
	FILE *archive;

	if (argc != 3)
		fail("usage", "mklha archive.lha drawer");
	archive = fopen(argv[1], "wb");
	if (archive == NULL)
		fail("cannot write", argv[1]);
	add_any(archive, argv[2]);
	fputc(0, archive);
	if (ferror(archive) || fclose(archive) != 0)
		fail("cannot write", argv[1]);
	return 0;
}
