#ifndef POOL_H
#define POOL_H
#include <stddef.h>
void pool_set(void *p, size_t size);
void pool_reset(void);
void *sp_malloc(size_t n);
void *sp_calloc(size_t a, size_t b);
void *sp_realloc(void *p, size_t n);
void sp_free(void *p);
size_t pool_used(void);
size_t pool_total(void);
#endif
