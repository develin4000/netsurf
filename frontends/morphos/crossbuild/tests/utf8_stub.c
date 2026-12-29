/* the parts of utils/utf8.c that need no charset library */
#include <stddef.h>
#include <stdint.h>
#include "utils/errors.h"
#include "utils/utf8.h"
size_t utf8_bounded_length(const char *s, size_t l) { size_t n = 0, i; for (i = 0; i < l; i++) n += (s[i] & 0xc0) != 0x80; return n; }
size_t utf8_next(const char *s, size_t l, size_t o) { do o++; while (o < l && (s[o] & 0xc0) == 0x80); return o; }
size_t utf8_bounded_byte_length(const char *s, size_t l, size_t c) { size_t o = 0; while (c-- && o < l) o = utf8_next(s, l, o); return o; }
