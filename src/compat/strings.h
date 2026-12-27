/* fxlibc has no strings.h; these are the parts SPICE uses. */
#ifndef COMPAT_STRINGS_H
#define COMPAT_STRINGS_H
#include <string.h>
#define bzero(p, n) memset(p, 0, n)
#define bcopy(a, b, n) memmove(b, a, n)
#define index strchr
#define rindex strrchr
#endif
