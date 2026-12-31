/* Tests of sync.c, with small digital circuits written by hand */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/front.h"
#include "../../src/sync.h"

static char pool[4 << 20] __attribute__((aligned(16)));
static double times[1000];
static int ntimes, bad_result;

#define CHECK(x) do { if(!(x)) { \
    printf("line %d: %s\n%s", __LINE__, #x, sp_log()); exit(1); } } while(0)

static int progress(double fraction, const char *what)
{
    return 0;
}

static double value_at(sp_plot *p, const char *name, double time)
{
    sp_signal s;
    int a, b, i;
    CHECK(!sp_make_signal(name, &s) && !sp_bind(p, &s, &a, &b));
    for(i = 1; i < p->npts - 1 && p->ref[i] < time; i++);
    double f = (time - p->ref[i - 1]) / (p->ref[i] - p->ref[i - 1]);
    return sp_value(p, &s, a, b, i - 1) * (1 - f) + sp_value(p, &s, a, b, i) * f;
}

/* RC oscillator: an inverter between 1 V and 2 V, with a 3 V output */
static double inverter(double time, const unsigned char *v, int count)
{
    if(ntimes < 1000) times[ntimes++] = time;
    bad_result |= sync_drive("VQ", v[0] == 1 ? 0 : 3, 1e-9);
    return -1;
}

static void oscillator(const char *options, double tolerance)
{
    char text[300];
    double period = 2 * 1e-3 * log(2), first = 1e-3 * log(3);
    ntimes = bad_result = 0;
    snprintf(text, sizeof text, "osc\nvq q 0 0\nr1 q a 10k\nc1 a 0 100n\n"
        ".tran %s\n", options);
    sync_set(inverter);
    CHECK(!sync_watch("V(A)", 1, 2));
    CHECK(sp_simulate(text) == 0);
    CHECK(!bad_result && ntimes > 12 && times[0] == 0);
    /* From 0 V to 2 V towards 3 V, then between 1 V and 2 V */
    CHECK(fabs(times[1] - first) < tolerance * period);
    for(int i = 1; i + 2 < ntimes; i++)
        CHECK(fabs(times[i + 2] - times[i] - period) < tolerance * period);
    printf("oscillator, .tran %s: period %.6g, formula %.6g, %d points\n",
        options, (times[ntimes - 1] - times[1]) / (ntimes - 2) * 2, period,
        sp_plots()->npts);
}

/* A clock that only comes from the returned times */
static double clock_source(double time, const unsigned char *v, int count)
{
    if(ntimes < 1000) times[ntimes++] = time;
    bad_result |= sync_drive("vq", ntimes & 1 ? 0 : 5, 1e-7);
    return time + 1e-5;
}

static void clock_test(void)
{
    ntimes = bad_result = 0;
    sync_set(clock_source);
    CHECK(sp_simulate("clock\nvq q 0 0\nr1 q a 1k\nc1 a 0 1n\n"
        ".tran 1u 200u 0 50n\n") == 0);
    CHECK(!bad_result && ntimes == 20);
    for(int i = 0; i < ntimes; i++)
        CHECK(fabs(times[i] - i * 1e-5) < 1e-12);
    sp_plot *p = sp_plots();
    CHECK(fabs(value_at(p, "v(q)", 1.005e-5) - 2.5) < 1e-6);
    CHECK(fabs(value_at(p, "v(q)", 1.5e-5) - 5) < 1e-9);
    /* 5 V since 10.05 us on average, with a time constant of 1 us */
    CHECK(fabs(value_at(p, "v(a)", 1.205e-5) - 5 * (1 - exp(-2))) < 0.02);
    printf("clock: ok, %d points\n", p->npts);
}

/* A comparator with hysteresis clocks a flip-flop that divides by two. Both
   outputs charge the capacitor. Each part has a delay of 10 ns. */
#define DELAY 10e-9
static double due[2];
static int latch, divider, target;

static double divide(double time, const unsigned char *v, int count)
{
    double next = -1;
    if(time == 0) {
        latch = divider = target = 0;
        due[0] = due[1] = -1;
        bad_result |= sync_drive("vp", 5, DELAY);
    }
    if(due[0] >= 0 && time >= due[0]) {
        latch = target;
        due[0] = -1;
        bad_result |= sync_drive("vp", latch ? 0 : 5, DELAY);
        if(ntimes < 1000) times[ntimes++] = time;
        if(latch) due[1] = time + DELAY;
    }
    if(due[1] >= 0 && time >= due[1]) {
        divider = !divider;
        due[1] = -1;
        bad_result |= sync_drive("vz", divider ? 5 : 0, DELAY);
    }
    int new = v[0] == 2 ? 0 : v[0];
    if(new != target) {
        target = new;
        due[0] = time + DELAY;
    }
    for(int i = 0; i < 2; i++)
        if(due[i] >= 0 && (next < 0 || due[i] < next)) next = due[i];
    return next;
}

static void loop_test(const char *options, double limit, int print)
{
    /* When the comparator switches, from loop.py */
    static const double expected[] = {
#include "loop.h"
    };
    int n = sizeof expected / sizeof *expected;
    char text[300];
    double worst = 0;
    ntimes = bad_result = 0;
    sync_set(divide);
    CHECK(!sync_watch("v(c)", 2, 3));
    snprintf(text, sizeof text, "loop\nvp p 0 0\nvz z 0 0\nr1 p c 10k\n"
        "r2 z c 47k\nc1 c 0 1n\n.tran %s\n", options);
    CHECK(sp_simulate(text) == 0);
    CHECK(!bad_result);
    if(print)
        for(int i = 0; i < ntimes; i++) printf("%.10g\n", times[i]);
    CHECK(ntimes == n);
    for(int i = 0; i < n; i++)
        worst = fmax(worst, fabs(times[i] - expected[i]));
    printf("loop, .tran %s: %d switches in 200 us, at most %.3g s from "
        "the formula, %d points\n", options, n, worst, sp_plots()->npts);
    CHECK(worst < limit);
}

static double stuck(double time, const unsigned char *v, int count)
{
    return time;
}

static double many(double time, const unsigned char *v, int count)
{
    return time + 1e-18;
}

static double wrong_source(double time, const unsigned char *v, int count)
{
    bad_result = sync_drive("vnone", 1, 0);
    return -1;
}

static double first_value(double time, const unsigned char *v, int count)
{
    if(time == 0) times[ntimes++] = v[0];
    sync_drive("v1", 4, 0);
    return -1;
}

static void others(void)
{
    const char *rc = "x\nv1 a 0 1.5\nr1 a b 1k\nc1 b 0 1n\n.tran 1u 50u\n";
    sync_set(stuck);
    CHECK(sp_simulate(rc) == 1 && strstr(sp_log(), "sync gave a time"));
    sync_set(many);
    CHECK(sp_simulate(rc) == 1 && strstr(sp_log(), "too many calls"));
    sync_set(wrong_source);
    CHECK(sp_simulate(rc) == 0 && bad_result == -1);
    sync_set(wrong_source);
    CHECK(!sync_watch("v(nope)", 1, 2));
    CHECK(sp_simulate(rc) == 1 && strstr(sp_log(), "no signal named nope"));
    CHECK(sync_watch("vdb(a)", 1, 2) && sync_watch("v(a)", 2, 1) &&
        sync_watch("a", NAN, 1));
    CHECK(sync_drive("v1", 1, 0) == -1);    /* outside the function */

    /* A signal between its thresholds, a branch current, and a source with
       its own function. Later analyses start from the netlist's values. */
    ntimes = 0;
    sync_set(first_value);
    CHECK(!sync_watch("v(a)", 1, 2) && !sync_watch("i(v1)", -1, 1));
    CHECK(sp_simulate("x\nv1 a 0 1.5\nr1 a 0 1k\n.tran 1u 50u\n"
        ".tran 1u 50u\n.op\n") == 0);
    CHECK(ntimes == 2 && times[0] == 2 && times[1] == 2);
    int count = 0;
    for(sp_plot *p = sp_plots(); p; p = p->next, count++) {
        if(!p->ref) {
            sp_signal s;
            int a, b;
            CHECK(!sp_make_signal("v(a)", &s) && !sp_bind(p, &s, &a, &b));
            CHECK(sp_value(p, &s, a, b, 0) == 1.5);
            continue;
        }
        CHECK(value_at(p, "v(a)", 0) == 1.5);
        CHECK(fabs(value_at(p, "v(a)", 40e-6) - 4) < 1e-9);
    }
    CHECK(count == 3);

    /* And without a function, nothing is left from before */
    sync_set(NULL);
    CHECK(sp_simulate("x\nv1 a 0 1.5\nr1 a 0 1k\n.tran 1u 50u\n") == 0);
    CHECK(value_at(sp_plots(), "v(a)", 40e-6) == 1.5);
    printf("errors and other analyses: ok\n");
}

int main(int argc, char **argv)
{
    sp_callbacks callbacks = { .progress = progress };
    CHECK(!sp_init(pool, sizeof pool, &callbacks));
    /* SPICE takes long steps, unless told otherwise */
    oscillator("10u 10m", 5e-3);
    oscillator("100u 10m", 5e-3);
    oscillator("1u 10m 0 1u", 2e-5);
    clock_test();
    others();
    loop_test("0.1u 200u", 1e-6, argc > 1);
    loop_test("0.1u 200u 0 0.1u", 10e-9, argc > 1);
    printf("all passed\n");
    return 0;
}
