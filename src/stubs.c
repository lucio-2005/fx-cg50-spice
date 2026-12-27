/* The C library's links to the system. A native module can't reach the
   add-in's, and only code that never runs here refers to them. */
#include <stddef.h>
void *sp_malloc(size_t);
void sp_free(void *);
void sp_exit(int);
int __errno_value;
int *__errno(void) { return &__errno_value; }
void _Exit(int rc) { sp_exit(1); while(1); }
int close(int fd) { return -1; }
int read(int fd, void *p, size_t n) { return -1; }
int write(int fd, const void *p, size_t n) { return -1; }
long lseek(int fd, long off, int whence) { return -1; }
/* printf and strtod work without these */
void *fxlibc_hal_malloc(size_t n) { return sp_malloc(n); }
void fxlibc_hal_free(void *p) { sp_free(p); }
