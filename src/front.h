/* Front end for the Berkeley Spice3f5 core: replaces Nutmeg. */
#ifndef FRONT_H
#define FRONT_H
#include <stddef.h>

#define SP_MAXSIG 40            /* signals named on .plot/.print/.save */

typedef struct sp_plot {
    struct sp_plot *next;
    char *type;                 /* analysis name */
    char *refname;              /* "time", "frequency"..., or NULL */
    int nvars, npts, cap, stride, skip;
    int complex, xlog;
    char **names;
    double *ref;                /* npts, or NULL */
    double *data;               /* npts * nvars * (complex ? 2 : 1) */
    int *src;                   /* index in the simulator's row; -1: @dev */
    int ncols;
} sp_plot;

/* A displayable signal: v(a), v(a,b), i(v1), vdb(a), vp(a), @m1[id]... */
typedef struct {
    char label[40];
    char func;                  /* 0 default, m d p r i */
    char a[40], b[40];
    char kind[8];               /* tran, ac, dc, noise... or "" */
} sp_signal;

typedef struct {
    /* Return a file allocated with sp_malloc, for .include, or NULL. */
    char *(*read_file)(const char *name);
    /* Fraction done, or -1 when unknown. Nonzero return aborts. */
    int (*progress)(double fraction, const char *what);
} sp_callbacks;

/* Call once at startup. 0 on success. */
int sp_init(void *pool, size_t size, const sp_callbacks *cb);
/* Parses and runs everything in the netlist. 0: ok, 1: error, 2: stopped.
   Results stay valid until the next call. */
int sp_simulate(const char *netlist);

const char *sp_log(void);
sp_plot *sp_plots(void);
int sp_make_signal(const char *text, sp_signal *out);
int sp_bind(const sp_plot *p, const sp_signal *s, int *ca, int *cb);
void sp_nice_name(const sp_plot *p, const char *name, char *out, int size);
double sp_value(const sp_plot *p, const sp_signal *s, int ca, int cb,
    int point);
#endif
