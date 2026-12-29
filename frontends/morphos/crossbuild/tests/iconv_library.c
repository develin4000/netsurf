/* Stands in for iconv.library: the host's iconv, but errno is useless. */
#include <dlfcn.h>
#include <errno.h>
#include <stddef.h>

#define REAL(name) dlsym(RTLD_NEXT, name)

void *library_stub_open(const char *to, const char *from);
size_t library_stub_iconv(void *cd, char **in, size_t *il, char **out, size_t *ol);
int library_stub_close(void *cd);

void *library_stub_open(const char *to, const char *from)
{
	void *(*f)(const char *, const char *) = REAL("iconv_open");
	void *cd = f(to, from);
	errno = 0;
	return cd;
}

size_t library_stub_iconv(void *cd, char **in, size_t *il, char **out, size_t *ol)
{
	size_t (*f)(void *, char **, size_t *, char **, size_t *) =
			REAL("iconv");
	size_t r = f(cd, in, il, out, ol);
	errno = 0;
	return r;
}

int library_stub_close(void *cd)
{
	int (*f)(void *) = REAL("iconv_close");
	return f(cd);
}
