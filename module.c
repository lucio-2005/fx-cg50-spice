/* The Python interface of the spice module. The simulator is in src. */

/* This has to come before any gint header */
#include "ports/sh/native_api.h"
#include <string.h>
#include "src/front.h"
#include "src/pool.h"
#include "src/sync.h"

void __printf_enable_fp(void);

static pe_native_api_t const *api;
/* Variables of the module, for spice.PAGES */
static mp_obj_t globals;
static int ready;

/* Number of the current run. Plots from earlier ones can't be used. */
static int run_number;
static mp_obj_t progress_fun, sync_fun;
static int last_percent;
static char const *last_what;

static mp_obj_t new_str(char const *s)
{
    return mp_obj_new_str(s, strlen(s));
}

/* m_malloc() returns NULL in native modules instead of doing this */
static void raise_MemoryError(void)
{
    mp_raise_msg((mp_obj_type_t *)mp_load_global(MP_QSTR_MemoryError), NULL);
}

/*** Callbacks of the simulator ***/

/* Read a file. The memory comes from alloc(), and *error is set to 1 if the
   file can't be read. Returns NULL on error or if there's no memory. */
static char *read_file(char const *name, void *(*alloc)(size_t), int *error)
{
    char *data = NULL;
    *error = 1;
    int fd = api->open(name, O_RDONLY, 0644);
    if(fd < 0)
        return NULL;
    int size = api->lseek(fd, 0, SEEK_END);
    if(size >= 0 && api->lseek(fd, 0, SEEK_SET) == 0) {
        *error = 0;
        data = alloc(size + 1);
        if(data && api->read(fd, data, size) != size) {
            *error = 1;
            data = NULL;
        }
        if(data)
            data[size] = 0;
    }
    api->close(fd);
    return data;
}

static char *include_file(char const *name)
{
    int error;
    return read_file(name, sp_malloc, &error);
}

/* This can raise an exception, from AC/ON or from the program's function. The
   simulator doesn't get to clean up then, but it doesn't have to: every run
   starts by resetting its memory and variables. */
static int progress(double fraction, char const *what)
{
    int percent = fraction < 0 ? -1 : (int)(fraction * 100);

    api->delay_ms(0);
    if(progress_fun != mp_const_none &&
       (percent != last_percent || what != last_what)) {
        last_percent = percent;
        last_what = what;
        mp_obj_t args[2] = { mp_obj_new_int(percent), new_str(what) };
        mp_call_function_n_kw(progress_fun, 2, 0, args);
    }
    return 0;
}

/* Changes the sources named in a dictionary, {name: volts} or
   {name: (volts, rise time)} */
static void drive_sources(mp_obj_t obj)
{
    if(mp_obj_get_type(obj) != mp_obj_get_type(globals))
        mp_raise_TypeError(MP_ERROR_TEXT("sync must return a dict first"));
    mp_map_t *map = &((mp_obj_dict_t *)MP_OBJ_TO_PTR(obj))->map;
    for(size_t i = 0; i < map->alloc; i++) {
        if(!mp_map_slot_is_filled(map, i))
            continue;
        mp_obj_t value = map->table[i].value;
        double rise = 0;
        if(mp_obj_get_type(value) == &mp_type_tuple) {
            size_t n;
            mp_obj_t *items;
            mp_obj_get_array(value, &n, &items);
            if(n != 2)
                mp_raise_ValueError(MP_ERROR_TEXT("use (volts, rise time)"));
            rise = mp_obj_get_float(items[1]);
            value = items[0];
        }
        char const *name = mp_obj_str_get_str(map->table[i].key);
        if(sync_drive(name, mp_obj_get_float(value), rise))
            mp_raise_type_arg(&mp_type_KeyError, map->table[i].key);
    }
}

/* Calls sync(time, values), which returns (sources, next time or None). Like
   progress(), it can raise an exception. */
static double call_sync(double time, unsigned char const *values, int count)
{
    mp_obj_t items[SYNC_MAXWATCH];
    for(int i = 0; i < count; i++)
        items[i] = values[i] == 2 ? mp_const_none : mp_obj_new_int(values[i]);
    mp_obj_t args[2] = { mp_obj_new_float(time),
        mp_obj_new_tuple(count, items) };
    mp_obj_t result = mp_call_function_n_kw(sync_fun, 2, 0, args);

    size_t n;
    mp_obj_t *results;
    mp_obj_get_array(result, &n, &results);
    if(n != 2)
        mp_raise_ValueError(
            MP_ERROR_TEXT("sync must return (sources, next time)"));
    mp_obj_t next = results[1];
    drive_sources(results[0]);
    return next == mp_const_none ? -1 : mp_obj_get_float(next);
}

/* Prepares sync for a run. watch is a list of (signal, low, high). */
static void set_sync(mp_obj_t watch)
{
    size_t n, count;
    mp_obj_t *items, *fields;

    sync_set(sync_fun == mp_const_none ? NULL : call_sync);
    if(watch == mp_const_none)
        return;
    mp_obj_get_array(watch, &count, &items);
    for(size_t i = 0; i < count; i++) {
        mp_obj_get_array(items[i], &n, &fields);
        if(n != 3 || sync_watch(mp_obj_str_get_str(fields[0]),
                mp_obj_get_float(fields[1]), mp_obj_get_float(fields[2])))
            mp_raise_ValueError(
                MP_ERROR_TEXT("watch must have (signal, low, high)"));
    }
}

/*** Plots ***/

typedef struct {
    mp_obj_base_t base;
    sp_plot *plot;
    int run_number;
    /* These don't depend on the simulator's memory */
    mp_obj_t type, sweep;
    int points, xlog;
} plot_obj_t;

static mp_obj_full_type_t plot_type;

static sp_plot *get_plot(plot_obj_t *self)
{
    if(self->run_number != run_number)
        mp_raise_msg(&mp_type_RuntimeError,
            MP_ERROR_TEXT("results were replaced by a newer run"));
    return self->plot;
}

/* A signal of a plot */
typedef struct {
    sp_plot *plot;
    sp_signal signal;
    int is_sweep, is_complex, a, b;
} curve_t;

static int find_exactly(sp_plot *p, char const *key, curve_t *c)
{
    memset(c, 0, sizeof *c);
    c->plot = p;
    c->b = -1;
    if(p->refname && !strcmp(key, p->refname)) {
        c->is_sweep = 1;
        return 1;
    }
    for(c->a = 0; c->a < p->nvars; c->a++)
        if(!strcmp(p->names[c->a], key))
            break;
    if(c->a == p->nvars && (sp_make_signal(key, &c->signal) ||
                            sp_bind(p, &c->signal, &c->a, &c->b)))
        return 0;
    c->is_complex = p->complex && !c->signal.func;
    return 1;
}

static void find(sp_plot *p, mp_obj_t key_obj, curve_t *c)
{
    char const *key = mp_obj_str_get_str(key_obj);
    char lower[100];
    size_t i;

    if(find_exactly(p, key, c))
        return;
    for(i = 0; key[i] && i < sizeof lower - 1; i++)
        lower[i] = key[i] >= 'A' && key[i] <= 'Z' ? key[i] + 32 : key[i];
    lower[i] = 0;
    if(!find_exactly(p, lower, c))
        mp_raise_type_arg(&mp_type_KeyError, key_obj);
}

/* part is 'r' or 'i' for complex signals, otherwise 0 */
static double get_value(curve_t *c, int part, int i)
{
    if(c->is_sweep)
        return c->plot->ref[i];
    if(c->is_complex)
        c->signal.func = part;
    return sp_value(c->plot, &c->signal, c->a, c->b, i);
}

static mp_obj_t get_value_obj(curve_t *c, int i)
{
    if(!c->is_complex)
        return mp_obj_new_float(get_value(c, 0, i));
    mp_obj_t args[2] = { mp_obj_new_float(get_value(c, 'r', i)),
        mp_obj_new_float(get_value(c, 'i', i)) };
    return mp_call_function_n_kw(mp_load_global(MP_QSTR_complex), 2, 0, args);
}

/* plot[key]: a list of complex numbers or an array of floats, or only one
   number if there's no sweep */
static mp_obj_t plot_subscr(mp_obj_t self_obj, mp_obj_t key, mp_obj_t value)
{
    plot_obj_t *self = MP_OBJ_TO_PTR(self_obj);
    curve_t c;

    if(value != MP_OBJ_SENTINEL)
        return MP_OBJ_NULL;
    find(get_plot(self), key, &c);
    if(!c.plot->refname)
        return get_value_obj(&c, 0);

    if(c.is_complex) {
        mp_obj_t list = mp_obj_new_list(0, NULL);
        for(int i = 0; i < self->points; i++)
            mp_obj_list_append(list, get_value_obj(&c, i));
        return list;
    }

    mp_buffer_info_t buf;
    mp_obj_t args[2];
    args[0] = mp_obj_new_int(self->points * sizeof(double));
    args[1] = mp_call_function_n_kw(mp_load_global(MP_QSTR_bytes), 1, 0, args);
    args[0] = new_str("d");
    mp_obj_t module = mp_import_name(MP_QSTR_array, mp_const_none,
        MP_OBJ_NEW_SMALL_INT(0));
    mp_obj_t array = mp_call_function_n_kw(
        mp_load_attr(module, MP_QSTR_array), 2, 0, args);
    mp_get_buffer_raise(array, &buf, MP_BUFFER_WRITE);
    for(int i = 0; i < self->points; i++)
        ((double *)buf.buf)[i] = get_value(&c, 0, i);
    return array;
}

/* plot.at(key, x): the value at x, between two points if needed */
static mp_obj_t plot_at(mp_obj_t self_obj, mp_obj_t key, mp_obj_t x_obj)
{
    plot_obj_t *self = MP_OBJ_TO_PTR(self_obj);
    double x = mp_obj_get_float(x_obj);
    curve_t c;
    int i = 0;

    find(get_plot(self), key, &c);
    if(!c.plot->refname || self->points < 2)
        return get_value_obj(&c, 0);

    double const *t = c.plot->ref;
    while(i + 2 < self->points && t[i + 1] < x)
        i++;
    double u = t[i + 1] != t[i] ? (x - t[i]) / (t[i + 1] - t[i]) : 0;
    u = u < 0 ? 0 : u > 1 ? 1 : u;

    double value[2] = { 0, 0 };
    for(int k = 0; k <= c.is_complex; k++) {
        double v = get_value(&c, k ? 'i' : 'r', i);
        value[k] = v + (get_value(&c, k ? 'i' : 'r', i + 1) - v) * u;
    }
    if(!c.is_complex)
        return mp_obj_new_float(value[0]);
    mp_obj_t args[2] = { mp_obj_new_float(value[0]),
        mp_obj_new_float(value[1]) };
    return mp_call_function_n_kw(mp_load_global(MP_QSTR_complex), 2, 0, args);
}
static MP_DEFINE_CONST_FUN_OBJ_3(plot_at_obj, plot_at);

/* plot.names() -> list of str */
static mp_obj_t plot_names(mp_obj_t self_obj)
{
    sp_plot *p = get_plot(MP_OBJ_TO_PTR(self_obj));
    mp_obj_t list = mp_obj_new_list(0, NULL);
    char name[200];

    if(p->refname)
        mp_obj_list_append(list, new_str(p->refname));
    for(int i = 0; i < p->nvars; i++) {
        sp_nice_name(p, p->names[i], name, sizeof name);
        mp_obj_list_append(list, new_str(name));
    }
    return list;
}
static MP_DEFINE_CONST_FUN_OBJ_1(plot_names_obj, plot_names);

/* plot.type, plot.sweep and plot.xlog */
static void plot_attr(mp_obj_t self_obj, qstr attr, mp_obj_t *dest)
{
    plot_obj_t *self = MP_OBJ_TO_PTR(self_obj);

    if(dest[0] != MP_OBJ_NULL)
        return;
    if(attr == MP_QSTR_type)
        dest[0] = self->type;
    else if(attr == MP_QSTR_sweep)
        dest[0] = self->sweep;
    else if(attr == MP_QSTR_xlog)
        dest[0] = mp_obj_new_bool(self->xlog);
    else
        dest[1] = MP_OBJ_SENTINEL; /* Look for a method */
}

static mp_obj_t plot_unary_op(mp_unary_op_t op, mp_obj_t self_obj)
{
    plot_obj_t *self = MP_OBJ_TO_PTR(self_obj);
    if(op == MP_UNARY_OP_LEN)
        return mp_obj_new_int(self->points);
    return MP_OBJ_NULL;
}

static void plot_print(mp_print_t const *print, mp_obj_t self_obj,
    mp_print_kind_t kind)
{
    plot_obj_t *self = MP_OBJ_TO_PTR(self_obj);
    (void)kind;
    mp_printf(print, "<%s: %d points>", mp_obj_str_get_str(self->type),
        self->points);
}

/*** Functions of the module ***/

/* Take the simulator's memory from the Python heap the first time */
static void init(void)
{
    static sp_callbacks callbacks;
    mp_buffer_info_t buf;

    if(ready)
        return;
    int pages = mp_obj_get_int(mp_obj_subscr(globals,
        MP_OBJ_NEW_QSTR(MP_QSTR_PAGES), MP_OBJ_SENTINEL));
    if(pages < 1 || pages > 1000)
        mp_raise_ValueError(MP_ERROR_TEXT("spice.PAGES is out of range"));
    mp_obj_t size = mp_obj_new_int(pages * 65536);
    mp_obj_t memory = mp_call_function_n_kw(
        mp_load_global(MP_QSTR_bytearray), 1, 0, &size);
    mp_get_buffer_raise(memory, &buf, MP_BUFFER_WRITE);

    callbacks.read_file = include_file;
    callbacks.progress = progress;
    __printf_enable_fp(); /* FxLibc leaves %g out by default */
    if(sp_init(buf.buf, buf.len, &callbacks))
        mp_raise_ValueError(MP_ERROR_TEXT("spice.PAGES is too small"));
    /* Keep it from being garbage collected */
    mp_obj_dict_store(globals, MP_OBJ_NEW_QSTR(MP_QSTR__memory), memory);
    ready = 1;
}

/* options: progress, sync, watch */
static mp_obj_t simulate(char const *netlist, mp_arg_val_t const *options)
{
    init();
    run_number++;
    progress_fun = options[0].u_obj;
    sync_fun = options[1].u_obj;
    set_sync(options[2].u_obj);
    last_percent = -2;
    last_what = NULL;
    if(sp_simulate(netlist))
        mp_raise_type_arg(&mp_type_RuntimeError, new_str(sp_log()));

    mp_obj_t list = mp_obj_new_list(0, NULL);
    for(sp_plot *p = sp_plots(); p; p = p->next) {
        plot_obj_t *plot = m_malloc(sizeof *plot);
        if(!plot)
            raise_MemoryError();
        plot->base.type = (mp_obj_type_t *)&plot_type;
        plot->plot = p;
        plot->run_number = run_number;
        plot->points = p->npts;
        plot->xlog = p->xlog;
        plot->type = plot->sweep = mp_const_none;
        plot->type = new_str(p->type);
        plot->sweep = new_str(p->refname ? p->refname : "");
        mp_obj_list_append(list, MP_OBJ_FROM_PTR(plot));
    }
    return list;
}

/* The arguments of run() and load(): (str, progress=None, sync=None,
   watch=None) */
static void parse_args(size_t n_args, mp_obj_t const *args, mp_map_t *kw_args,
    mp_arg_val_t *values)
{
    mp_arg_t const allowed[4] = {
        { MP_QSTR_text, MP_ARG_REQUIRED | MP_ARG_OBJ, { 0 } },
        { MP_QSTR_progress, MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { MP_QSTR_sync, MP_ARG_OBJ, { .u_obj = mp_const_none } },
        { MP_QSTR_watch, MP_ARG_OBJ, { .u_obj = mp_const_none } },
    };
    mp_arg_parse_all(n_args, args, kw_args, 4, allowed, values);
}

/* run(netlist, progress=None, sync=None, watch=None) -> list of plots */
static mp_obj_t run(size_t n_args, mp_obj_t const *args, mp_map_t *kw_args)
{
    mp_arg_val_t values[4];
    parse_args(n_args, args, kw_args, values);
    return simulate(mp_obj_str_get_str(values[0].u_obj), values + 1);
}
static MP_DEFINE_CONST_FUN_OBJ_KW(run_obj, 1, run);

static void *python_malloc(size_t size)
{
    return m_malloc(size);
}

/* load(file, progress=None, sync=None, watch=None) -> list of plots */
static mp_obj_t load(size_t n_args, mp_obj_t const *args, mp_map_t *kw_args)
{
    mp_arg_val_t values[4];
    int error;
    parse_args(n_args, args, kw_args, values);
    char *text = read_file(mp_obj_str_get_str(values[0].u_obj), python_malloc,
        &error);
    if(error)
        mp_raise_OSError(2); /* ENOENT */
    if(!text)
        raise_MemoryError();
    return simulate(text, values + 1);
}
static MP_DEFINE_CONST_FUN_OBJ_KW(load_obj, 1, load);

/* log() -> str: messages of the last run */
static mp_obj_t log_(void)
{
    return new_str(ready ? sp_log() : "");
}
static MP_DEFINE_CONST_FUN_OBJ_0(log_obj, log_);

/* Called by "import": adds the functions to the module */
static mp_map_elem_t plot_locals_table[2];
static MP_DEFINE_CONST_DICT(plot_locals, plot_locals_table);

mp_obj_t mpy_init(mp_obj_fun_bc_t *self, size_t n_args, size_t n_kw,
    mp_obj_t *args)
{
    MP_DYNRUNTIME_INIT_ENTRY
    api = pe_native_api_get();
    globals = MP_OBJ_FROM_PTR(self->context->module.globals);

    plot_type.base.type = (void *)&mp_type_type;
    plot_type.name = MP_QSTR_Plot;
    plot_locals_table[0] = (mp_map_elem_t){ MP_OBJ_NEW_QSTR(MP_QSTR_at),
        MP_OBJ_FROM_PTR(&plot_at_obj) };
    plot_locals_table[1] = (mp_map_elem_t){ MP_OBJ_NEW_QSTR(MP_QSTR_names),
        MP_OBJ_FROM_PTR(&plot_names_obj) };
    MP_OBJ_TYPE_SET_SLOT(&plot_type, print, plot_print, 0);
    MP_OBJ_TYPE_SET_SLOT(&plot_type, unary_op, plot_unary_op, 1);
    MP_OBJ_TYPE_SET_SLOT(&plot_type, subscr, plot_subscr, 2);
    MP_OBJ_TYPE_SET_SLOT(&plot_type, attr, plot_attr, 3);
    MP_OBJ_TYPE_SET_SLOT(&plot_type, locals_dict, (void *)&plot_locals, 4);

    /* Memory for the simulator, in units of 64 kB */
    mp_store_global(MP_QSTR_PAGES, MP_OBJ_NEW_SMALL_INT(16));
    mp_store_global(MP_QSTR_run, MP_OBJ_FROM_PTR(&run_obj));
    mp_store_global(MP_QSTR_load, MP_OBJ_FROM_PTR(&load_obj));
    mp_store_global(MP_QSTR_log, MP_OBJ_FROM_PTR(&log_obj));
    MP_DYNRUNTIME_INIT_EXIT
}
