/* just enough of the OS for host tests, see logic_test.c */
#ifndef STUB_AMIGA_H
#define STUB_AMIGA_H
#include <stdint.h>
#include <stddef.h>
typedef uint32_t ULONG; typedef int32_t LONG; typedef void *APTR; typedef char *STRPTR; typedef long BPTR;
#define TAG_DONE 0
#define ACCESS_READ -2
struct RastPort { int x; }; struct TextExtent { int x; };
BPTR Lock(const char *, LONG); void UnLock(BPTR); BPTR CreateDir(const char *);
int NameFromLock(BPTR, char *, LONG); char *FilePart(const char *);
#define TT_OpenFont(...) ((APTR)1)
#define TT_CloseFont(f) ((void)(f))
#define TT_SetFont(rp, f) 1
#define TT_SetAttrs(...) 0
#define TT_DoneRastPort(rp) ((void)0)
#define InitRastPort(rp) ((void)0)
/* every character is 10 pixels wide */
#define TT_TextLength(rp, s, n) ((ULONG)(n) * 10)
#define TT_TextFit(rp, s, n, te, c, d, w, h) \
	((ULONG)(w) / 10 < (ULONG)(n) ? (ULONG)(w) / 10 : (ULONG)(n))
#endif
