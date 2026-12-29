/* Host test of file.c, schedule.c and font.c with a stubbed OS. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libwapcaplet/libwapcaplet.h>
#include "utils/nsurl.h"
#include "utils/nsoption.h"
#include "netsurf/layout.h"
#include "netsurf/plot_style.h"
#include "utils/file.h"
#include "morphos/font.h"
#include "morphos/gui.h"
#include "amiga.h"

/* OS: PROGDIR: is Work:Net Surf, every path exists except missing ones */
static char locked[256], created[256];
BPTR Lock(const char *p, LONG m) {
	if (strstr(p, "missing") && !strstr(created, p)) return 0;
	strcpy(locked, p); return 1; }
void UnLock(BPTR l) { }
BPTR CreateDir(const char *p) { strcat(strcat(created, p), "|"); return 1; }
int NameFromLock(BPTR l, char *b, LONG n) {
	if (!strncmp(locked, "PROGDIR:", 8)) snprintf(b, n, "Work:Net Surf/%s", locked + 8);
	else snprintf(b, n, "%s", locked);
	return 1; }
char *FilePart(const char *p) { const char *s = strrchr(p, '/'), *c = strrchr(p, ':');
	return (char *)(s ? s + 1 : c ? c + 1 : p); }
static uint64_t now = 1000;
int nsu_getmonotonic_ms(uint64_t *t) { *t = now; return 0; }

/* core */
struct nsoption_s options_store[NSOPTION_LISTEND]; struct nsoption_s *nsoptions = options_store;
bool verbose_log; void nslog_log(const char *f, const char *u, int l, const char *m, ...) { }
int browser_get_dpi(void); int browser_get_dpi(void) { return 96; }
lwc_string *corestring_lwc_file;
struct nsurl { char s[512]; };
nserror nsurl_create(const char * const u, nsurl **o) { *o = calloc(1, sizeof(**o)); strcpy((*o)->s, u); return NSERROR_OK; }
lwc_string *nsurl_get_component(const nsurl *u, nsurl_component c) {
	lwc_string *r; const char *p = c == NSURL_SCHEME ? "file" : u->s + 7;
	assert(!strncmp(u->s, "file://", 7));
	lwc_intern_string(p, strlen(p), &r); return r; }

static void path(const char *in, const char *url, const char *back) {
	nsurl *u; char *p;
	assert(ns_file_table->path_to_nsurl(in, &u) == NSERROR_OK);
	if (strcmp(u->s, url)) { printf("url: %s != %s\n", u->s, url); exit(1); }
	assert(ns_file_table->nsurl_to_path(u, &p) == NSERROR_OK);
	if (strcmp(p, back)) { printf("path: %s != %s\n", p, back); exit(1); }
	free(p); free(u); }
static nserror mk(char **s, size_t *n, size_t c, ...) { va_list a; nserror e;
	va_start(a, c); e = ns_file_table->mkpath(s, n, c, a); va_end(a); return e; }

static char order[64]; static int depth;
static void cb(void *p) { strcat(order, p); }
static void again(void *p) { if (depth++ < 5) ns_schedule(0, again, p); strcat(order, "r"); now++; }

static void split(const char *s, int x, size_t off, int ax) {
	plot_font_style_t f = { .family = PLOT_FONT_FAMILY_SANS_SERIF, .size = 12 * PLOT_STYLE_SCALE, .weight = 400 };
	size_t o; int a;
	assert(ns_layout_table->split(&f, s, strlen(s), x, &o, &a) == NSERROR_OK);
	if (o != off || a != ax) { printf("split '%s' %d: %zu %d\n", s, x, o, a); exit(1); } }
static void pos(const char *s, int x, size_t off, int ax) {
	plot_font_style_t f = { .family = PLOT_FONT_FAMILY_SERIF, .size = 12 * PLOT_STYLE_SCALE, .weight = 700 };
	size_t o; int a;
	assert(ns_layout_table->position(&f, s, strlen(s), x, &o, &a) == NSERROR_OK);
	if (o != off || a != ax) { printf("pos '%s' %d: %zu %d\n", s, x, o, a); exit(1); } }

int main(void) {
	char *s = NULL, buf[16]; size_t n;
	lwc_intern_string("file", 4, &corestring_lwc_file);

	path("PROGDIR:Resources/default.css", "file:///Work/Net%20Surf/Resources/default.css", "Work:Net Surf/Resources/default.css");
	path("RAM:", "file:///RAM/", "RAM:");
	path("Work:a/b#c%d", "file:///Work/a/b%23c%25d", "Work:a/b#c%d");
	assert(mk(&s, NULL, 3, "PROGDIR:Cache", "a", "b") == NSERROR_OK && !strcmp(s, "PROGDIR:Cache/a/b")); free(s);
	s = NULL; assert(mk(&s, &n, 2, "RAM:", "x") == NSERROR_OK && !strcmp(s, "RAM:x")); free(s);
	s = buf; n = sizeof(buf); assert(mk(&s, &n, 2, "RAM:", "xy") == NSERROR_OK && !strcmp(buf, "RAM:xy"));
	n = 4; assert(mk(&s, &n, 2, "RAM:", "xy") == NSERROR_NOSPACE);
	assert(ns_file_table->mkdir_all("PROGDIR:missing/0/f") == NSERROR_OK);
	assert(!strcmp(created, "PROGDIR:missing|PROGDIR:missing/0|"));

	assert(ns_schedule_run() == -1);
	ns_schedule(50, cb, "b"); ns_schedule(10, cb, "a"); ns_schedule(50, cb, "c"); ns_schedule(20, cb, "x");
	ns_schedule(-1, cb, "x");
	assert(ns_schedule_run() == 10 && !order[0]);
	now += 60; assert(ns_schedule_run() == -1 && !strcmp(order, "abc"));
	order[0] = 0; ns_schedule(0, again, "r");
	while (ns_schedule_run() != -1) now++;
	assert(!strcmp(order, "rrrrrr"));

	assert(ns_font_init());
	split("hello big world", 95, 9, 90);	/* exactly up to the space */
	split("hello big world", 80, 5, 50);
	split("hello world", 20, 5, 50);	/* overflows to the first space */
	split("hello", 20, 5, 50);		/* cannot be split */
	split("hello", 500, 5, 50);
	split(" ab", 5, 3, 30);
	split("\xc3\xa5\xc3\xa4 \xc3\xb6x", 45, 4, 20);	/* offsets are bytes */
	pos("hello", 0, 0, 0); pos("hello", 14, 1, 10); pos("hello", 16, 2, 20); pos("hello", 900, 5, 50);
	pos("\xc3\xa5\xc3\xa4", 16, 4, 20); pos("hello", -5, 0, 0);
	ns_font_fini();
	puts("logic_test: PASS"); return 0;
}
