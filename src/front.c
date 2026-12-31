/* Front end for the Berkeley Spice3f5 core. Reads the netlist, expands
   includes and subcircuits, runs every analysis and stores the results. */
#include "spice.h"
#include "ifsim.h"
#include "inpdefs.h"
#include "cpdefs.h"
#include "ftedefs.h"
#include "fteinp.h"
#include "iferrmsg.h"
#include "cktdefs.h"
#include "trandefs.h"
#include "misc.h"
#include "const.h"
#include "suffix.h"
/* setjmp.S has our own, whatever size the C library's jmp_buf is. The tests on
   a computer use the C library's. */
#ifndef JMP_SIZE
#define JMP_SIZE 9
#endif
typedef int jmp_buf[JMP_SIZE];
int setjmp(jmp_buf) __attribute__((returns_twice));
void longjmp(jmp_buf, int) __attribute__((noreturn));
#include <stdarg.h>
#include "pool.h"
#include "front.h"
#include "sync.h"

#define LOGSIZE 6000

IFsimulator *ft_sim;
struct circ *ft_curckt;
FILE *cp_err;
extern IFsimulator SIMinfo;
IFfrontEnd *SPfrontEnd;
char *errMsg, *errRtn;
double CONSTroot2, CONSTvt0, CONSTKoverQ, CONSTe;
extern struct line *inp_subcktexpand();

static struct circ circuit;
static jmp_buf escape;
static sp_callbacks cb;
static char logbuf[LOGSIZE];
static int loglen;
static sp_plot *plots;
static sp_signal sigs[SP_MAXSIG];
static int nsigs, poll_count;
static CKTcircuit *cur_ckt;
static const char *cur_what;
static char *four_lines[4];
static int nfour;

/* ---- messages ---- */

static void vsay(const char *fmt, va_list ap)
{
    int n, left = LOGSIZE - loglen;
    if(left < 2) return;
    n = vsnprintf(logbuf + loglen, left, fmt, ap);
    loglen += n < left ? n : left - 1;
}

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt); vsay(fmt, ap); va_end(ap);
}

int sp_fprintf(void *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt); vsay(fmt, ap); va_end(ap);
    return 0;
}

int sp_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt); vsay(fmt, ap); va_end(ap);
    return 0;
}

void sp_exit(int rc) { longjmp(escape, 1); }
FILE *sp_nofile(const char *name, const char *mode) { return NULL; }

/* ---- small replacements for the parts of Nutmeg the core calls ---- */

bool cp_getvar(name, type, ret) char *name; int type; char *ret;
{ return 0; }

void wl_free(wl) wordlist *wl;
{
    wordlist *n;
    for(; wl; wl = n) { n = wl->wl_next; sp_free(wl->wl_word); sp_free(wl); }
}

/* Called from inner loops so a long run can always be stopped. */
void sp_poll(void)
{
    double f = -1;
    if(++poll_count < 4 || !cb.progress) return;
    poll_count = 0;
    if(cur_ckt && (cur_ckt->CKTmode & MODETRAN) && cur_ckt->CKTfinalTime > 0)
        f = cur_ckt->CKTtime / cur_ckt->CKTfinalTime;
    if(cb.progress(f, cur_what)) longjmp(escape, 2);
}

/* ---- output from the simulator ---- */

static int is_wanted(const char *name)
{
    int i;
    if(!nsigs) return 1;
    for(i = 0; i < nsigs; i++)
        if(!strcmp(sigs[i].a, name) || !strcmp(sigs[i].b, name)) return 1;
    return 0;
}

static int plot_reserve(sp_plot *p, int cap)
{
    double *d, *r;
    d = sp_realloc(p->data, (size_t)cap * p->ncols * sizeof(double));
    if(!d) return 0;
    p->data = d;
    if(p->refname) {
        r = sp_realloc(p->ref, (size_t)cap * sizeof(double));
        if(!r) return 0;
        p->ref = r;
    }
    p->cap = cap;
    return 1;
}

static int begin_plot(GENERIC *ckt, GENERIC *an, IFuid name, IFuid ref,
    int reftype, int n, IFuid *names, int type, GENERIC **out)
{
    sp_plot *p = sp_calloc(1, sizeof *p), **l;
    int i, k = 0;
    if(!p) return E_NOMEM;
    p->type = copy(name ? (char *)name : "Results");
    p->refname = ref ? copy((char *)ref) : NULL;
    p->complex = (type & IF_VARTYPES) == IF_COMPLEX;
    p->names = sp_calloc(n + nsigs + 1, sizeof(char *));
    p->src = sp_calloc(n + nsigs + 1, sizeof(int));
    if(!p->names || !p->src) return E_NOMEM;
    /* Sweeps keep only the requested signals; single points keep all. */
    for(i = 0; i < n; i++) if(!p->refname || is_wanted((char *)names[i])) {
        p->names[k] = copy((char *)names[i]);
        p->src[k++] = i;
    }
    if(k == 0) for(i = 0; i < n; i++) {
        p->names[k] = copy((char *)names[i]);
        p->src[k++] = i;
    }
    if(!p->complex) for(i = 0; i < nsigs; i++) if(sigs[i].a[0] == '@') {
        p->names[k] = copy(sigs[i].a);
        p->src[k++] = -1;
    }
    p->nvars = k;
    p->ncols = k * (p->complex ? 2 : 1);
    p->stride = 1;
    if(k && !plot_reserve(p, p->refname ? 64 : 1)) return E_NOMEM;
    for(l = &plots; *l; l = &(*l)->next) ;
    *l = p;
    cur_what = p->type;
    *out = (GENERIC *)p;
    return OK;
}

/* Value of "@device[parameter]", like Nutmeg's special vectors. */
static double ask_param(const char *spec)
{
    char dev[40], *par, *e;
    int type = -1, i;
    GENERIC *inst = NULL;
    IFdevice *d;
    IFvalue v;
    IFuid uid;
    strncpy(dev, spec + 1, sizeof dev - 1);
    dev[sizeof dev - 1] = 0;
    par = strchr(dev, '[');
    if(!par) return 0;
    *par++ = 0;
    if((e = strchr(par, ']'))) *e = 0;
    uid = copy(dev);
    INPinsert((char **)&uid, circuit.ci_symtab);
    if((*ft_sim->findInstance)(circuit.ci_ckt, &type, &inst, uid, NULL, NULL))
        return 0;
    d = ft_sim->devices[type];
    for(i = 0; i < *d->numInstanceParms; i++) {
        IFparm *q = &d->instanceParms[i];
        if(!(q->dataType & IF_ASK) || strcmp(q->keyword, par)) continue;
        memset(&v, 0, sizeof v);
        if((*ft_sim->askInstanceQuest)(circuit.ci_ckt, inst, q->id, &v, NULL))
            return 0;
        switch(q->dataType & IF_VARTYPES) {
            case IF_REAL: return v.rValue;
            case IF_INTEGER: case IF_FLAG: return v.iValue;
        }
        return 0;
    }
    return 0;
}

/* Out of room: keep every second point and go on at half the density. */
static void plot_thin(sp_plot *p)
{
    int i, n = 0;
    for(i = 0; i < p->npts; i += 2, n++) {
        memmove(p->data + (size_t)n * p->ncols,
            p->data + (size_t)i * p->ncols, p->ncols * sizeof(double));
        if(p->ref) p->ref[n] = p->ref[i];
    }
    p->npts = n;
    p->stride *= 2;
}

int OUTpData(GENERIC *pp, IFvalue *ref, IFvalue *val)
{
    sp_plot *p = (sp_plot *)pp;
    double *row;
    int i;
    if(p->skip > 0) { p->skip--; sp_poll(); return OK; }
    if(!p->ncols) return OK;
    if(p->npts >= p->cap) {
        size_t bytes = (size_t)p->cap * 2 * (p->ncols + 1) * sizeof(double);
        size_t left = pool_total() - pool_used();
        if((p->cap >= 256 && bytes > left / 3)
                || !plot_reserve(p, p->cap * 2))
            plot_thin(p);
    }
    p->skip = p->stride - 1;
    row = p->data + (size_t)p->npts * p->ncols;
    for(i = 0; i < p->nvars; i++) {
        int k = p->src[i];
        if(k < 0) row[i] = ask_param(p->names[i]);
        else if(p->complex) {
            row[2 * i] = val->v.vec.cVec[k].real;
            row[2 * i + 1] = val->v.vec.cVec[k].imag;
        } else row[i] = val->v.vec.rVec[k];
    }
    if(p->ref) p->ref[p->npts] = ref->rValue;
    p->npts++;
    sp_poll();
    return OK;
}

static int attributes(GENERIC *p, IFuid *v, int param, IFvalue *val)
{
    if(!v && p) ((sp_plot *)p)->xlog = param == OUT_SCALE_LOG;
    return OK;
}

/* Windowed plots and domains, which Spice3f5's analyses don't use. The types
   matter: WebAssembly checks them on every call. */
static int no_window(GENERIC *c, GENERIC *a, IFuid n, IFuid r, int t, int k,
    IFuid *v, int d, GENERIC **o) { return E_UNSUPP; }
static int no_wref(GENERIC *p, IFvalue *v, GENERIC **r) { return E_UNSUPP; }
static int no_wdata(GENERIC *p, int i, IFvalue *v, GENERIC *r)
{ return E_UNSUPP; }
static int fine(GENERIC *p) { return OK; }
static int fine_domain(GENERIC *p, IFuid n, int t, IFvalue *v) { return OK; }
static int no_pause(void) { sp_poll(); return 0; }
static double no_clock(void) { return 0; }

static int sim_error(int flags, char *fmt, IFuid *names)
{
    char buf[300];
    int n = 0;
    for(; *fmt && n < (int)sizeof buf - 50; fmt++) {
        if(fmt[0] == '%' && fmt[1] == 's') {
            const char *s = names && *names ? (char *)*names++ : "?";
            int len = strlen(s);
            fmt++;
            if(len > 47) len = 47;
            memcpy(buf + n, s, len);
            n += len;
        } else buf[n++] = *fmt;
    }
    while(n && buf[n - 1] == '\n') n--;
    buf[n] = 0;
    if(flags != ERR_INFO)
        say("%s: %s\n", flags == ERR_WARNING ? "Warning" : "Error", buf);
    return OK;
}

static IFfrontEnd frontend = {
    IFnewUid, IFdelUid, no_pause, no_clock, sim_error, begin_plot, OUTpData,
    no_window, no_wref, no_wdata, fine, fine, fine_domain, fine, attributes
};

/* ---- reading the netlist ---- */

static struct line *new_line(const char *s, int len, int num)
{
    struct line *l = (struct line *)tmalloc(sizeof *l);
    int i;
    l->li_line = tmalloc(len + 1);
    for(i = 0; i < len; i++) {
        char c = s[i];
        l->li_line[i] = c == '\t' ? ' ' : tolower((unsigned char)c);
    }
    l->li_line[len] = 0;
    l->li_linenum = num;
    return l;
}

static int starts(const char *s, const char *word)
{
    int n = strlen(word);
    return !strncmp(s, word, n) && !isalnum((unsigned char)s[n]);
}

/* The file name on an .include card, in its original case. */
static void include_name(const char *s, int len, char *name, int size)
{
    int a = 0, n = 0;
    while(a < len && s[a] != ' ' && s[a] != '\t') a++;
    while(a < len && strchr(" \t\"'", s[a])) a++;
    while(a < len && s[a] != '"' && s[a] != '\'' && n < size - 1)
        name[n++] = s[a++];
    name[n] = 0;
}

/* Join '+' lines, drop comments, lowercase, and pull in .include files. */
static struct line **read_text(const char *s, struct line **tail, int depth)
{
    struct line *last = NULL, *l;
    int num = depth ? 0 : 1, control = 0;
    while(*s) {
        const char *e = strchr(s, '\n'), *next;
        int len, i;
        if(!e) e = s + strlen(s);
        next = *e ? e + 1 : e;
        num++;
        while(s < e && (*s == ' ' || *s == '\t')) s++;
        len = e - s;
        for(i = 0; i < len; i++)
            if(s[i] == ';' || (s[i] == '$' && i && s[i - 1] == ' ')) len = i;
        while(len && isspace((unsigned char)s[len - 1])) len--;
        if(!len || *s == '*') { s = next; continue; }
        l = new_line(s, len, num);
        if(control) {
            if(starts(l->li_line, ".endc")) control = 0;
        } else if(starts(l->li_line, ".control")) {
            say("Warning: .control block ignored\n");
            control = 1;
        } else if(*s == '+' && last) {
            char *j = tmalloc(strlen(last->li_line) + len + 2);
            sprintf(j, "%s %s", last->li_line, l->li_line + 1);
            sp_free(last->li_line);
            last->li_line = j;
        } else if(starts(l->li_line, ".include")
                || starts(l->li_line, ".inc")) {
            char name[64], *txt;
            include_name(s, len, name, sizeof name);
            txt = cb.read_file && depth < 5 ? cb.read_file(name) : NULL;
            if(!txt) {
                say("Error: can't include \"%s\"\n", name);
                sp_exit(1);
            }
            tail = read_text(txt, tail, depth + 1);
            sp_free(txt);
            last = NULL;
        } else if(starts(l->li_line, ".end")) {
            return tail;
        } else {
            *tail = last = l;
            tail = &l->li_next;
        }
        s = next;
    }
    return tail;
}

/* ---- signals ---- */

int sp_make_signal(const char *text, sp_signal *out)
{
    const char *p = strchr(text, '(');
    char f[8];
    int n = 0, k = 0;
    char *dst = out->a;
    memset(out, 0, sizeof *out);
    strncpy(out->label, text, sizeof out->label - 1);
    if(text[0] == '@' || !p) {
        strncpy(out->a, text, sizeof out->a - 1);
        return 0;
    }
    if(p - text > 4 || p == text) return -1;
    memcpy(f, text, p - text);
    f[p - text] = 0;
    if(f[0] != 'v' && f[0] != 'i') return -1;
    if(!strcmp(f + 1, "db")) out->func = 'd';
    else if(f[1] && strchr("mpri", f[1]) && !f[2]) out->func = f[1];
    else if(f[1]) return -1;
    for(p++; *p && *p != ')'; p++) {
        if(*p == ' ') continue;
        if(*p == ',') {
            if(k++) return -1;
            dst[n] = 0;
            dst = out->b;
            n = 0;
        } else if(n < 30) dst[n++] = *p;
    }
    dst[n] = 0;
    if(f[0] == 'i') {
        if(k) return -1;
        strcat(out->a, "#branch");
    }
    if(!out->a[0]) return -1;
    if(!strcmp(out->b, "0")) out->b[0] = 0;
    return 0;
}

static void add_signal(const char *text, const char *kind)
{
    sp_signal s;
    int i;
    if(sp_make_signal(text, &s)) {
        say("Warning: can't plot \"%s\"\n", text);
        return;
    }
    strncpy(s.kind, kind, sizeof s.kind - 1);
    for(i = 0; i < nsigs; i++)
        if(!strcmp(sigs[i].label, s.label) && !strcmp(sigs[i].kind, s.kind))
            return;
    if(nsigs < SP_MAXSIG) sigs[nsigs++] = s;
}

/* Copies the next word, treating v(a, b) as one word. */
static char *next_word(char *s, char *tok, int size)
{
    int n = 0, depth = 0;
    while(*s == ' ' || *s == ',') s++;
    while(*s && (depth > 0 || (*s != ' ' && *s != ','))) {
        char c = *s++;
        if(c == '(') depth++;
        if(c == ')') depth--;
        if(c != ' ' && n < size - 1) tok[n++] = c;
        if(c == ')' && depth <= 0) break;
        if(!depth && *s == ' ') {       /* "v (1)" */
            char *t = s;
            while(*t == ' ') t++;
            if(*t == '(' && n <= 3) s = t;
        }
    }
    tok[n] = 0;
    return s;
}

static void parse_plot_line(char *s)
{
    static const char *kinds[] = { "tran", "ac", "dc", "op", "noise",
        "disto", "tf", "pz", "sens", NULL };
    char kind[8] = "", tok[80];
    int first = 1, i;
    while(*s && *s != ' ') s++;
    while(1) {
        int is_kind = 0;
        s = next_word(s, tok, sizeof tok);
        if(!tok[0]) break;
        if(first) for(i = 0; kinds[i]; i++) if(!strcmp(kinds[i], tok)) {
            strcpy(kind, tok);
            is_kind = 1;
        }
        first = 0;
        /* "(0,5)" is a plot range, which the screen sets by itself */
        if(is_kind || tok[0] == '(' || !strcmp(tok, "all")) continue;
        add_signal(tok, kind);
    }
}

/* Listing options print to paper; they mean nothing here. */
static void blank_options(char *t)
{
    static const char *junk[] = { "acct", "list", "node", "opts", "nopage",
        "nomod", "noacct", NULL };
    int i, n;
    while(*t && *t != ' ') t++;
    while(*t) {
        char *w;
        while(*t == ' ') t++;
        w = t;
        while(*t && *t != ' ') t++;
        n = t - w;
        for(i = 0; junk[i]; i++)
            if((int)strlen(junk[i]) == n && !strncmp(junk[i], w, n))
                memset(w, ' ', n);
    }
}

static int is_options(const char *s)
{
    return starts(s, ".options") || starts(s, ".option") || starts(s, ".opt");
}

/* Handle the cards the core leaves to its front end. */
static void front_cards(struct line **l)
{
    while(*l) {
        char *s = (*l)->li_line;
        int drop = 0;
        if(starts(s, ".plot") || starts(s, ".print") || starts(s, ".save")
                || starts(s, ".probe")) {
            parse_plot_line(s);
            drop = 1;
        } else if(starts(s, ".four") || starts(s, ".fourier")) {
            if(nfour < 4) four_lines[nfour++] = copy(s);
            drop = 1;
        } else if(starts(s, ".width") || starts(s, ".title")) {
            drop = 1;
        } else if(starts(s, ".temp")) {
            char *t = tmalloc(60);
            sprintf(t, ".options temp=%g", strtod(s + 5, NULL));
            (*l)->li_line = t;
        } else if(is_options(s)) blank_options(s);
        if(drop) *l = (*l)->li_next;
        else l = &(*l)->li_next;
    }
}

static int has_analysis(struct line *l)
{
    static const char *a[] = { ".op", ".dc", ".ac", ".tran", ".noise", ".pz",
        ".tf", ".sens", ".disto", NULL };
    int i;
    for(; l; l = l->li_next)
        for(i = 0; a[i]; i++) if(starts(l->li_line, a[i])) return 1;
    return 0;
}

static int has_parts(struct line *l)
{
    for(; l; l = l->li_next)
        if(isalpha((unsigned char)l->li_line[0])) return 1;
    return 0;
}

static void check(int err, const char *what)
{
    char *m;
    if(err == OK) return;
    m = INPerror(err);
    say("Error (%s): %s", what, m ? m : "unknown\n");
    if(m && strstr(m, "shorted"))
        say("For .pz, the input source needs AC 1.\n");
    sp_exit(1);
}

/* Log card errors; returns the number that are not mere warnings. */
static int card_errors(struct line *l)
{
    int bad = 0;
    for(; l; l = l->li_next) if(l->li_error) {
        char *e = l->li_error;
        int n, warn = is_options(l->li_line)
            || strstr(e, "Warning") || strstr(e, "warning")
            || strstr(e, "ignored");
        while(isspace((unsigned char)*e)) e++;
        n = strlen(e);
        while(n && isspace((unsigned char)e[n - 1])) n--;
        e[n] = 0;               /* fxlibc doesn't know %.*s */
        say("%s, line %d: %s\n  %.60s\n", warn ? "Warning" : "Error",
            l->li_linenum, e, l->li_line);
        if(!warn) bad++;
    }
    return bad;
}

/* ---- Fourier analysis (.four FREQ v(out) ...) ---- */

static double sample(const sp_plot *p, const sp_signal *s, int a, int b,
    double t, int *hint)
{
    int i = *hint;
    double u;
    while(i + 2 < p->npts && p->ref[i + 1] < t) i++;
    *hint = i;
    if(p->ref[i + 1] == p->ref[i]) return sp_value(p, s, a, b, i);
    u = (t - p->ref[i]) / (p->ref[i + 1] - p->ref[i]);
    return (1 - u) * sp_value(p, s, a, b, i)
        + u * sp_value(p, s, a, b, i + 1);
}

#define FOUR_N 400
static void fourier_of(const sp_plot *p, const char *name, double f)
{
    sp_signal sg;
    int a, b, h, i, hint;
    double mag1 = 1, dist = 0, t0 = p->ref[p->npts - 1] - 1 / f;
    if(sp_make_signal(name, &sg) || sp_bind(p, &sg, &a, &b)) {
        say(".four: no signal %s\n", name);
        return;
    }
    if(t0 < p->ref[0]) t0 = p->ref[0];
    say("Fourier of %s at %g Hz\n", name, f);
    for(h = 0; h <= 9; h++) {
        double re = 0, im = 0, m;
        hint = 0;
        for(i = 0; i < FOUR_N; i++) {
            double t = t0 + i / (f * FOUR_N);
            double v = sample(p, &sg, a, b, t, &hint);
            double w = 2 * M_PI * fmod(h * f * t, 1.0);
            re += v * sin(w);
            im += v * cos(w);
        }
        re *= 2.0 / FOUR_N;
        im *= 2.0 / FOUR_N;
        if(h == 0) { say(" DC  %.5g\n", im / 2); continue; }
        m = sqrt(re * re + im * im);
        if(h == 1) mag1 = m > 0 ? m : 1;
        else dist += m * m;
        say(" H%d  %.5g  %.1f deg\n", h, m, atan2(im, re) * 180 / M_PI);
    }
    say(" THD %.4g %%\n", 100 * sqrt(dist) / mag1);
}

static void do_fourier(char *s)
{
    sp_plot *p;
    char tok[64];
    double f;
    int err;
    for(p = plots; p; p = p->next)
        if(p->refname && !strcmp(p->refname, "time")) break;
    while(*s && *s != ' ') s++;
    f = INPevaluate(&s, &err, 1);
    if(err || f <= 0) { say("Error: bad .four line\n"); return; }
    if(!p || p->npts < 3 || p->ref[p->npts - 1] - p->ref[0] < 0.999 / f) {
        say(".four needs a .tran of at least one period\n");
        return;
    }
    while(1) {
        s = next_word(s, tok, sizeof tok);
        if(!tok[0]) break;
        fourier_of(p, tok, f);
    }
}

/* ---- running ---- */

/* The core keeps static state. Its variables live in their own sections so
   they can be put back to their initial values before each run. */
extern char __start_core_data[], __stop_core_data[];
extern char __start_core_bss[], __stop_core_bss[];
static char *initial_data;

/* Taken once, before the first run. It must be a copy in RAM: on the
   calculator, the add-in's own .data image can't be read after startup. */
static size_t core_save(void *where)
{
    size_t n = (__stop_core_data - __start_core_data + 7) & ~7;
    if(!initial_data) {
        initial_data = where;
        memcpy(initial_data, __start_core_data,
            __stop_core_data - __start_core_data);
    }
    return n;
}

static void core_reset(void)
{
    memcpy(__start_core_data, initial_data,
        __stop_core_data - __start_core_data);
    memset(__start_core_bss, 0, __stop_core_bss - __start_core_bss);
}

int sp_init(void *pool, size_t size, const sp_callbacks *c)
{
    size_t n;
    if(size < 100000) return -1;
    n = core_save(pool);        /* the first few KB hold that copy */
    pool_set((char *)pool + n, size - n);
    cb = *c;
    CONSTroot2 = sqrt(2.);
    CONSTvt0 = CONSTboltz * (27 + CONSTCtoK) / CHARGE;
    CONSTKoverQ = CONSTboltz / CHARGE;
    CONSTe = exp(1.);
    return 0;
}

static void simulate(const char *netlist)
{
    struct line *deck = NULL, *l;
    GENERIC *ckt;
    IFuid uid;
    int err, i, opt = -1;
    const char *e = strchr(netlist, '\n');

    /* As always in SPICE, the first line is only a title. */
    read_text(e ? e + 1 : "", &deck, 0);
    front_cards(&deck);
    if(!has_parts(deck)) {
        say("Error: the circuit has no parts.\nLine 1 is always the title.\n");
        sp_exit(1);
    }
    if(!has_analysis(deck)) {
        l = new_line(".op", 3, 0);
        l->li_next = deck;
        deck = l;
    }
    deck = inp_subcktexpand(deck);
    if(!deck) sp_exit(1);

    for(i = 0, l = deck; l; l = l->li_next) i++;
    circuit.ci_symtab = INPtabInit(i);
    check((*ft_sim->newCircuit)(&ckt), "circuit");
    circuit.ci_ckt = ckt;
    IFnewUid(ckt, &uid, NULL, "default", UID_TASK, NULL);
    check((*ft_sim->newTask)(ckt, (GENERIC **)&circuit.ci_defTask, uid),
        "task");
    for(i = 0; i < ft_sim->numAnalyses; i++)
        if(!strcmp(ft_sim->analyses[i]->name, "options")) opt = i;
    IFnewUid(ckt, &uid, NULL, "options", UID_ANALYSIS, NULL);
    check((*ft_sim->newAnalysis)(ckt, opt, uid,
        (GENERIC **)&circuit.ci_defOpt, circuit.ci_defTask), "options");
    circuit.ci_curOpt = circuit.ci_defOpt;
    circuit.ci_curTask = circuit.ci_defTask;

    INPpas1(ckt, (card *)deck, circuit.ci_symtab);
    INPpas2(ckt, (card *)deck, circuit.ci_symtab, circuit.ci_defTask);
    INPkillMods();
    if(card_errors(deck)) sp_exit(1);

    cur_ckt = (CKTcircuit *)ckt;
    cur_what = "Solving";
    err = (*ft_sim->doAnalyses)(ckt, RESTART, circuit.ci_curTask);
    for(i = 0; i < nfour; i++) do_fourier(four_lines[i]);
    if(err != OK) {
        if(cur_ckt->CKTtroubleNode || cur_ckt->CKTtroubleElt) {
            char *m = (*ft_sim->nonconvErr)(ckt, NULL);
            if(m) say("%s", m);
        }
        check(err, "analysis");
    }
}

int sp_simulate(const char *netlist)
{
    int r;
    pool_reset();
    core_reset();
    sync_reset();
    plots = NULL;
    loglen = nsigs = nfour = poll_count = 0;
    logbuf[0] = 0;
    cur_ckt = NULL;
    cur_what = "Reading";
    memset(&circuit, 0, sizeof circuit);
    memset(sigs, 0, sizeof sigs);
    ft_curckt = &circuit;
    ft_sim = &SIMinfo;
    errMsg = errRtn = NULL;
    SPfrontEnd = &frontend;
    r = setjmp(escape);
    if(r == 0) simulate(netlist);
    else if(r == 2) say("Stopped. Results are partial.\n");
    cur_ckt = NULL;
    return r;
}

/* ---- access to results ---- */

const char *sp_log(void) { return logbuf; }
sp_plot *sp_plots(void) { return plots; }

static int column(const sp_plot *p, const char *name)
{
    int i;
    for(i = 0; i < p->nvars; i++) if(!strcmp(p->names[i], name)) return i;
    return -1;
}

/* Finds the columns of a signal. 0 if they all exist in this plot. */
int sp_bind(const sp_plot *p, const sp_signal *s, int *ca, int *cb_)
{
    *cb_ = -1;
    *ca = column(p, s->a);
    if(*ca < 0) return -1;
    if(s->b[0] && (*cb_ = column(p, s->b)) < 0) return -1;
    return 0;
}

/* "out" -> "v(out)", "v1#branch" -> "i(v1)", others unchanged. */
void sp_nice_name(const sp_plot *p, const char *n, char *out, int size)
{
    const char *h = strstr(n, "#branch");
    int volts = p->refname || !strncmp(p->type, "Operating", 9);
    if(h) {
        snprintf(out, size, "i(%s", n);
        if(h - n + 4 <= size) strcpy(out + 2 + (h - n), ")");
    }
    else if(!volts || n[0] == '@' || strstr(n, "noise"))
        snprintf(out, size, "%s", n);
    else snprintf(out, size, "v(%s)", n);
}

double sp_value(const sp_plot *p, const sp_signal *s, int a, int b, int pt)
{
    const double *row = p->data + (size_t)pt * p->ncols;
    double re, im = 0, m;
    if(p->complex) {
        re = row[2 * a] - (b >= 0 ? row[2 * b] : 0);
        im = row[2 * a + 1] - (b >= 0 ? row[2 * b + 1] : 0);
    } else re = row[a] - (b >= 0 ? row[b] : 0);
    if(!p->complex && s->func != 'd' && s->func != 'm') return re;
    switch(s->func) {
        case 'r': return re;
        case 'i': return im;
        case 'p': return re || im ? atan2(im, re) * 180 / M_PI : 0;
    }
    m = sqrt(re * re + im * im);
    if(s->func == 'd') return 20 * log10(m > 1e-30 ? m : 1e-30);
    return m;
}
