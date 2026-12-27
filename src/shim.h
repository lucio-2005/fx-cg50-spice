/* Force-included when compiling the Berkeley core. Sends its memory use,
   messages and fatal exits to our front end. */
#ifndef SHIM_H
#define SHIM_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <stddef.h>
void *sp_malloc(size_t);
void *sp_realloc(void *, size_t);
void *sp_calloc(size_t, size_t);
void sp_free(void *);
void sp_exit(int) __attribute__((noreturn));
int sp_fprintf(void *stream, const char *fmt, ...);
int sp_printf(const char *fmt, ...);
FILE *sp_nofile(const char *, const char *);
void sp_poll(void);
/* Not declared by every C library; called with an int exponent. */
#undef scalb
#define scalb(x, n) scalbn(x, n)
double scalbn(double, int);
double logb(double);
#define malloc sp_malloc
#define realloc sp_realloc
#define calloc sp_calloc
#define free sp_free
#define exit sp_exit
#define abort() sp_exit(1)
#define fprintf sp_fprintf
#define printf sp_printf
#define fopen sp_nofile
#undef putchar
#define putchar(c) sp_printf("%c", c)
#undef putc
#define putc(c, f) sp_printf("%c", c)
#undef stderr
#undef stdout
#define stderr ((FILE *)0)
#define stdout ((FILE *)0)
#define fflush(f) 0
#define fclose(f) 0
#endif
