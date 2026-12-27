/* Memory pool for the simulator. Everything is dropped at once by
   pool_reset(), so stopped or failed runs cannot lose memory. */
#include "pool.h"
#include <string.h>

#define NCLASS 104
typedef struct hdr { unsigned size; unsigned cls; } hdr;
typedef struct node { struct node *next; } node;

static char *base, *top, *end;
static node *bins[NCLASS];

void pool_set(void *p, size_t size)
{
    size_t a = (size_t)p;
    base = (char *)((a + 7) & ~(size_t)7);
    end = (char *)((a + size) & ~(size_t)7);
    pool_reset();
}

void pool_reset(void)
{
    top = base;
    memset(bins, 0, sizeof bins);
}

/* 16-byte steps to 512, then four classes per power of two. */
static unsigned size_class(size_t n, size_t *rounded)
{
    unsigned c = 32;
    size_t s = 512;
    if(n <= 512) {
        c = (n + 15) / 16;
        *rounded = c * 16;
        return c - 1;
    }
    while(1) {
        int q;
        for(q = 1; q <= 4; q++, c++)
            if(n <= s + q * (s / 4)) { *rounded = s + q * (s / 4); return c; }
        s *= 2;
    }
}

void *sp_malloc(size_t n)
{
    size_t r;
    unsigned c, k;
    hdr *h;
    if(n == 0) n = 1;
    if(n > 64u << 20) return 0;
    c = size_class(n, &r);
    if(!bins[c] && (size_t)(end - top) < r + sizeof(hdr)) {
        /* Tight on space: accept a somewhat larger free block. */
        for(k = c + 1; k < NCLASS && k < c + 9; k++) if(bins[k]) break;
        if(k >= NCLASS || k >= c + 9) return 0;
        c = k;
    }
    if(bins[c]) {
        node *p = bins[c];
        bins[c] = p->next;
        return p;
    }
    h = (hdr *)top;
    top += r + sizeof(hdr);
    h->size = r;
    h->cls = c;
    return h + 1;
}

void sp_free(void *p)
{
    hdr *h;
    if(!p) return;
    h = (hdr *)p - 1;
    if((char *)p + h->size == top) { top = (char *)h; return; }
    ((node *)p)->next = bins[h->cls];
    bins[h->cls] = p;
}

void *sp_calloc(size_t a, size_t b)
{
    void *p = sp_malloc(a * b);
    if(p) memset(p, 0, a * b);
    return p;
}

void *sp_realloc(void *p, size_t n)
{
    hdr *h;
    void *q;
    if(!p) return sp_malloc(n);
    h = (hdr *)p - 1;
    if(n <= h->size) return p;
    if((char *)p + h->size == top) {   /* last block: grow in place */
        size_t r;
        unsigned c = size_class(n, &r);
        if((size_t)(end - (char *)p) < r) return 0;
        top = (char *)p + r;
        h->size = r;
        h->cls = c;
        return p;
    }
    q = sp_malloc(n);
    if(!q) return 0;
    memcpy(q, p, h->size);
    sp_free(p);
    return q;
}

size_t pool_used(void) { return top - base; }
size_t pool_total(void) { return end - base; }
