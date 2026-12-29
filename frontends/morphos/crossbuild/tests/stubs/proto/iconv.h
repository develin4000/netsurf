/* iconv.library as seen by a program: it cannot set the program's errno */
#include <stddef.h>

typedef void *iconv_t;
iconv_t library_stub_open(const char *to, const char *from);
size_t library_stub_iconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft);
int library_stub_close(iconv_t cd);

iconv_t libiconv_open(const char *to, const char *from);
size_t libiconv(iconv_t cd, const char **in, size_t *inleft,
		char **out, size_t *outleft);
int libiconv_close(iconv_t cd);

#define libiconv_open(a, b) library_stub_open(a, b)
#define libiconv(a, b, c, d, e) library_stub_iconv(a, b, c, d, e)
#define libiconv_close(a) library_stub_close(a)
