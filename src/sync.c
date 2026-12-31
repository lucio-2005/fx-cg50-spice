/* See sync.h. DCtran() calls sync_cut() before it accepts a point, and
   sync_accept() after. */
#include "spice.h"
#include "cktdefs.h"
#include "vsrc/vsrcdefs.h"
#include "sperror.h"
#include "suffix.h"
#include "front.h"
#include "sync.h"

typedef struct {
    sp_signal signal;
    double low, high;
    int a, b;           /* numbers of its nodes */
    double last;        /* its value at the last accepted point */
} watch;

/* A source that was changed. It becomes a PWL source with two points. */
typedef struct {
    VSRCinstance *source;
    double points[4];   /* time and value, twice */
    int type, order;    /* what the netlist gave it */
    double *coeffs;
} drive;

extern int CKTtypelook();
extern int CKTsetBreak();

static sync_function function;
static watch watches[SYNC_MAXWATCH];
static unsigned char values[SYNC_MAXWATCH];
static drive drives[SYNC_MAXDRIVE];
static int nwatches, ndrives;
static CKTcircuit *circuit;
static int calling;            /* the function is running */
static double next_time, last_time;

void sync_set(sync_function f)
{
    function = f;
    nwatches = 0;
    sync_reset();
}

/* Before each run: the last one may have stopped anywhere */
void sync_reset(void)
{
    ndrives = calling = 0;
    circuit = NULL;
}

int sync_watch(const char *signal, double low, double high)
{
    watch *w = &watches[nwatches];
    char name[80];
    int i;
    if(nwatches == SYNC_MAXWATCH || strlen(signal) >= sizeof name)
        return -1;
    for(i = 0; signal[i]; i++) name[i] = tolower((unsigned char)signal[i]);
    name[i] = 0;
    if(name[0] == '@' || sp_make_signal(name, &w->signal) || w->signal.func ||
       !(low <= high))
        return -1;
    w->low = low;
    w->high = high;
    nwatches++;
    return 0;
}

static void fail(const char *message, const char *name)
{
    printf(message, name);
    exit(1);
}

static int find_node(CKTcircuit *ckt, const char *name)
{
    CKTnode *n;
    if(!name[0] || !strcmp(name, "0") || !strcmp(name, "gnd")) return 0;
    for(n = ckt->CKTnodes; n; n = n->next)
        if(n->name && !strcmp((char *)n->name, name)) return n->number;
    fail("Error: no signal named %s to watch\n", name);
    return 0;
}

static double now(CKTcircuit *ckt, const watch *w)
{
    return (w->a ? ckt->CKTrhsOld[w->a] : 0) -
        (w->b ? ckt->CKTrhsOld[w->b] : 0);
}

/* Called at the end of each analysis, as others can follow */
static void restore_sources(void)
{
    while(ndrives) {
        drive *d = &drives[--ndrives];
        d->source->VSRCfunctionType = d->type;
        d->source->VSRCfunctionOrder = d->order;
        d->source->VSRCcoeffs = d->coeffs;
    }
    circuit = NULL;
}

int sync_drive(const char *source, double volts, double rise)
{
    CKTcircuit *ckt = circuit;
    VSRCmodel *model;
    VSRCinstance *v = NULL;
    drive *d;
    double t, before;
    int i, type = CKTtypelook("Vsource");

    if(!ckt || !calling || type < 0) return -1;
    for(model = (VSRCmodel *)ckt->CKThead[type]; model && !v;
        model = model->VSRCnextModel)
        for(v = model->VSRCinstances; v; v = v->VSRCnextInstance)
            if(!strcasecmp((char *)v->VSRCname, source)) break;
    if(!v) return -1;

    for(i = 0; i < ndrives && drives[i].source != v; i++);
    d = &drives[i];
    if(i == ndrives) {
        if(ndrives == SYNC_MAXDRIVE) return -1;
        ndrives++;
        d->source = v;
        d->type = v->VSRCfunctionType;
        d->order = v->VSRCfunctionOrder;
        d->coeffs = v->VSRCcoeffs;
    }
    else if(d->points[3] == volts) return 0;

    t = ckt->CKTtime;
    before = ckt->CKTrhsOld[v->VSRCposNode] - ckt->CKTrhsOld[v->VSRCnegNode];
    if(!(rise > 0)) rise = ckt->CKTstep;
    if(rise < 4 * ckt->CKTminBreak) rise = 4 * ckt->CKTminBreak;
    d->points[0] = t;
    d->points[1] = before;
    d->points[2] = t + rise;
    d->points[3] = volts;
    v->VSRCfunctionType = PWL;
    v->VSRCfunctionOrder = 4;
    v->VSRCcoeffs = d->points;
    if(before == volts) return 0;
    /* The slope changes at both ends */
    if(CKTsetBreak(ckt, t) || CKTsetBreak(ckt, t + rise)) exit(1);
    return 0;
}

static double call(double time)
{
    double next;
    if(time < last_time) time = last_time;
    last_time = time;
    calling = 1;
    next = function(time, values, nwatches);
    calling = 0;
    if(next >= 0 && next <= time)
        fail("Error: sync gave a time that isn't after the current one%s\n",
            "");
    return next;
}

/* After an accepted point */
int sync_accept(CKTcircuit *ckt)
{
    int i, call_now = 0, count = 0;
    double t = ckt->CKTtime, close = ckt->CKTminBreak;

    if(!function) return OK;
    if(t == 0) {
        restore_sources();
        circuit = ckt;
        next_time = -1;
        last_time = 0;
        call_now = 1;
        for(i = 0; i < nwatches; i++) {
            watch *w = &watches[i];
            w->a = find_node(ckt, w->signal.a);
            w->b = find_node(ckt, w->signal.b);
            values[i] = 2;
        }
    }
    if(circuit != ckt) return OK;
    for(i = 0; i < nwatches; i++) {
        watch *w = &watches[i];
        double v = now(ckt, w);
        int value = v >= w->high ? 1 : v <= w->low ? 0 : values[i];
        w->last = v;
        if(value != values[i]) {
            values[i] = value;
            call_now = 1;
        }
    }
    if(ckt->CKTfinalTime - t < close) {
        restore_sources();
        return OK;
    }
    if(next_time >= 0 && next_time <= t + close) t = next_time;
    else if(!call_now) return OK;
    next_time = call(t);
    /* Times too close for the simulator to tell apart */
    while(next_time >= 0 && next_time <= ckt->CKTtime + close) {
        if(++count == 10000)
            fail("Error: too many calls to sync at the same time%s\n", "");
        next_time = call(next_time);
    }
    if(next_time >= 0 && next_time < ckt->CKTfinalTime)
        return CKTsetBreak(ckt, next_time);
    return OK;
}

/* Before accepting a point: 1 if it's well past a crossing. *delta is then a
   shorter step, to end just after it. */
int sync_cut(CKTcircuit *ckt, double *delta)
{
    double step = ckt->CKTdelta, shortest = step;
    double close = 1e-3 * (ckt->CKTstep < ckt->CKTmaxStep ? ckt->CKTstep :
        ckt->CKTmaxStep);
    int i;

    if(!function || circuit != ckt) return 0;
    if(close < 4 * ckt->CKTminBreak) close = 4 * ckt->CKTminBreak;
    for(i = 0; i < nwatches; i++) {
        watch *w = &watches[i];
        double v = now(ckt, w), limit, crossing;
        if(values[i] != 1 && v >= w->high) limit = w->high;
        else if(values[i] != 0 && v <= w->low) limit = w->low;
        else continue;
        if(v == w->last) continue;
        crossing = step * (limit - w->last) / (v - w->last);
        if(crossing < 0) crossing = 0;
        if(step - crossing > close && crossing + close / 2 < shortest)
            shortest = crossing + close / 2;
    }
    if(shortest >= step) return 0;
    if(shortest < *delta) *delta = shortest;
    return 1;
}
