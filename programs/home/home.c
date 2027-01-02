#include "home.h"

#include "sc_comp.h"
#include "sc_iface.h"
#include "sc_msg.h"
#include "sc_obj.h"
#include "sc_raii.h"
#include "sc_signal.h"
#include "sc_units.h"
#include "sc_vec.h"

/* ======================================================================
 * Units: power and time give energy. Adding watts to hours does not compile.
 * ====================================================================== */
SC_UNIT_DEFINE(watts, double);
SC_UNIT_DEFINE(hours, double);
SC_UNIT_DEFINE(minutes, double);
SC_UNIT_DEFINE(watt_hours, double);
SC_UNIT_DEFINE(degrees, double);
SC_UNIT_CONVERT(hours, minutes, 60.0);
SC_UNIT_QUOTIENT(watt_hours, hours, watts);          /* watts_mul_hours() */

/* ======================================================================
 * What can be done with a device
 * ====================================================================== */

/* An interface: every device has these functions. */
SC_INTERFACE(appliance,
    watts (*power)(const void *self);                          /* at this moment */
    void  (*describe)(const void *self, sc_string_builder_t *out);
    void  (*minute)(void *self);                               /* optional: a minute has passed */
);

/* Messages: not every device understands them. */
SC_MSG_DEFINE(turn, int);                 /* 1: on, 0: off */
SC_MSG_DEFINE(dim, double);               /* to this many percent */
SC_MSG_DEFINE(warm, degrees);             /* to this temperature */

/* A signal: whoever wants to know when something is switched connects to it. */
SC_SIGNAL_DEFINE(switched, const char *name, int on);

/* ======================================================================
 * Devices
 * ====================================================================== */
typedef struct {
    SC_EXTENDS(sc_obj);
    char      *name;
    int        on;
    watts      full_power;
    watt_hours used;
    switched_t on_switch;
} device;

static int device_turn(void *self, const sc_msg_t *msg) {
    device *d  = self;
    int     on = *(const int*)msg->data;
    if (d->on == on) return 0;
    d->on = on;
    SC_SIGNAL_EMIT(&d->on_switch, d->name, on);
    return 0;
}
static void device_destruct(void *self) { FREE(((device*)self)->name); }

SC_CLASS(device, sc_obj, .destruct = device_destruct,
         .messages = SC_MESSAGES(SC_MSG_HANDLER(turn, device_turn)));

/* ---- a lamp can be dimmed ------------------------------------------------ */
typedef struct { SC_EXTENDS(device); double percent; } lamp;

static int lamp_construct(void *self) { ((lamp*)self)->percent = 100; return 0; }

static int lamp_dim(void *self, const sc_msg_t *msg) {
    ((lamp*)self)->percent = *(const double*)msg->data;
    return 0;
}
static watts lamp_power(const void *self) {
    const lamp *l = self;
    return watts_scale(l->base.full_power, l->base.on ? l->percent / 100.0 : 0.0);
}
static void lamp_describe(const void *self, sc_string_builder_t *out) {
    sc_sb_append_printf(out, "lamp, %.0f %%", ((const lamp*)self)->percent);
}
SC_IMPLEMENT(appliance, lamp, .power = lamp_power, .describe = lamp_describe);
SC_CLASS(lamp, device, .construct = lamp_construct,
         .interfaces = SC_INTERFACES(SC_IMPL(appliance, lamp)),
         .messages   = SC_MESSAGES(SC_MSG_HANDLER(dim, lamp_dim)));

/* ---- a heater stops when its room is warm enough ------------------------- */
typedef struct { SC_EXTENDS(device); degrees room, wanted; } heater;

static int heater_construct(void *self) {
    ((heater*)self)->room   = degrees_of(16);
    ((heater*)self)->wanted = degrees_of(20);
    return 0;
}
static int heater_warm(void *self, const sc_msg_t *msg) {
    ((heater*)self)->wanted = *(const degrees*)msg->data;
    return 0;
}
static int is_heating(const heater *h) { return h->base.on && degrees_cmp(h->room, h->wanted) < 0; }

static watts heater_power(const void *self) {
    const heater *h = self;
    return is_heating(h) ? h->base.full_power : watts_of(0);
}
static void heater_minute(void *self) {
    heater *h = self;
    if (is_heating(h))                                 h->room = degrees_add(h->room, degrees_of(0.25));
    else if (degrees_cmp(h->room, degrees_of(16)) > 0) h->room = degrees_sub(h->room, degrees_of(0.0625));
}
static void heater_describe(const void *self, sc_string_builder_t *out) {
    const heater *h = self;
    sc_sb_append_printf(out, "heater, room %.1f, wanted %.1f", h->room.value, h->wanted.value);
}
SC_IMPLEMENT(appliance, heater, .power = heater_power, .describe = heater_describe, .minute = heater_minute);
SC_CLASS(heater, device, .construct = heater_construct,
         .interfaces = SC_INTERFACES(SC_IMPL(appliance, heater)),
         .messages   = SC_MESSAGES(SC_MSG_HANDLER(warm, heater_warm)));

/* ---- a component: any single device can get a timer, whatever its class --- */
typedef struct { uint32_t left; } timer;
static void timer_free(void *component) { FREE(component); }
SC_COMPONENT(timer, timer_free);

/* ======================================================================
 * The home
 * ====================================================================== */
struct home {
    device             **devices;         /* a vector. Each one is a counted reference */
    sc_string_builder_t *out;             /* during home_do() */
};

home_t *home_new(void) {
    home_t *home = NULL;
    SC_WITH_HEAP() { home = NEW_ZERO(home_t); }
    return home;
}

void home_free(home_t *home) {
    if (!home) return;
    SC_VEC_FOREACH(device*, d, home->devices) sc_rc_release(*d);       /* destructs it */
    SC_VEC_FREE(home->devices);
    FREE(home);
}

/* This is connected to the signal of each device. */
static void report(void *user, const char *name, int on) {
    home_t *home = user;
    sc_sb_append_printf(home->out, "%s is %s\n", name, on ? "on" : "off");
}

static int wrong(home_t *home, const char *why) {
    sc_sb_append_cstr(home->out, why);
    sc_sb_append_char(home->out, '\n');
    return HOME_WRONG;
}

static size_t find(const home_t *home, sc_view_t name) {
    size_t i = 0;
    while (i < SC_VEC_LEN(home->devices) && !sc_view_equal(sc_view(home->devices[i]->name), name)) i++;
    return i;
}

static int add(home_t *home, device *d, sc_view_t name, double power) {
    if (!d) return HOME_NO_MEMORY;
    d->name       = sc_cstr_from_view(name);
    d->full_power = watts_of(power);
    if (d->name && switched_connect(&d->on_switch, report, home) >= 0 &&
        SC_VEC_PUSH(home->devices, d) == 0) return HOME_OK;
    sc_rc_release(d);
    return HOME_NO_MEMORY;
}

static int set_timer(device *d, uint32_t count) {
    timer *t = SC_GET_COMPONENT(d, timer);
    if (!t) {
        t = NEW_ZERO(timer);
        if (!t) return HOME_NO_MEMORY;
        if (SC_ADD_COMPONENT(d, timer, t) != 0) { FREE(t); return HOME_NO_MEMORY; }
    }
    t->left = count;
    return HOME_OK;
}

static void pass_minute(home_t *home) {
    SC_VEC_FOREACH(device*, d, home->devices) {
        appliance a = SC_OBJ_AS(*d, appliance);
        hours     h = minutes_to_hours(minutes_of(1));
        (*d)->used = watt_hours_add((*d)->used, watts_mul_hours(SC_CALL(a, power), h));
        if (SC_HAS(a, minute)) SC_CALL(a, minute);

        timer *t = SC_GET_COMPONENT(*d, timer);
        if (t && --t->left == 0) {
            int off = 0;
            timer_free(SC_REMOVE_COMPONENT(*d, timer));
            (void)SC_MSG_SEND(*d, turn, &off);
        }
    }
}

static void show(const home_t *home) {
    SC_VEC_FOREACH(device*, d, home->devices) {
        appliance a = SC_OBJ_AS(*d, appliance);
        timer    *t = SC_GET_COMPONENT(*d, timer);
        sc_sb_append_printf(home->out, "%-8s %-3s  %5.0f W  %6.0f Wh  ", (*d)->name, (*d)->on ? "on" : "off",
                            SC_CALL(a, power).value, (*d)->used.value);
        SC_CALL(a, describe, home->out);
        if (t) sc_sb_append_printf(home->out, ", off in %u minutes", (unsigned)t->left);
        sc_sb_append_char(home->out, '\n');
    }
}

static sc_view_t word(sc_view_t *line) {
    sc_view_t w = SC_VIEW("");
    *line = sc_view_trim_start(*line);
    (void)sc_view_split(line, SC_VIEW(" "), &w);
    return w;
}

static int run(home_t *home, sc_view_t line) {
    sc_view_t command = word(&line), name = word(&line), number = word(&line), more = word(&line);
    double    n = 0;
    int       on;
    if (sc_view_equal(command, SC_VIEW("wait"))) { number = name; name = SC_VIEW(""); }
    if (more.length > 0) return wrong(home, "this is too long");
    if (number.length > 0 && (sc_view_to_f64(number, &n) != 0 || !(n >= 0 && n <= 10000)))
        return wrong(home, "a number from 0 to 10000 is expected");

    if (sc_view_equal(command, SC_VIEW("show"))) { show(home); return HOME_OK; }
    if (number.length > 0 && sc_view_equal(command, SC_VIEW("wait"))) {
        for (uint32_t i = 0; i < (uint32_t)n; i++) pass_minute(home);
        return HOME_OK;
    }

    size_t at    = find(home, name);
    int    known = at < SC_VEC_LEN(home->devices);
    int    lamps = sc_view_equal(command, SC_VIEW("lamp"));
    if (number.length > 0 && name.length > 0 && (lamps || sc_view_equal(command, SC_VIEW("heater")))) {
        if (known) return wrong(home, "this name is already in use");
        lamp   *l = lamps ? SC_OBJ_NEW(lamp) : NULL;
        heater *h = lamps ? NULL : SC_OBJ_NEW(heater);
        return add(home, l ? &l->base : h ? &h->base : NULL, name, n);
    }

    if (!known) return wrong(home, "there is no such device or command");
    device *d  = SC_VEC_AT(home->devices, at);
    int     rc = -1;
    on = sc_view_equal(command, SC_VIEW("on"));
    if (on || sc_view_equal(command, SC_VIEW("off"))) return SC_MSG_SEND(d, turn, &on);
    if (sc_view_equal(command, SC_VIEW("remove"))) {
        sc_rc_release(d);
        SC_VEC_REMOVE(home->devices, at);
        return HOME_OK;
    }
    if (number.length == 0) return wrong(home, "a number is missing, or the command is unknown");
    if (sc_view_equal(command, SC_VIEW("timer"))) return n < 1 ? wrong(home, "at least 1 minute") : set_timer(d, (uint32_t)n);
    /* Nobody checks here which class it is. The device knows what it can do. */
    if (sc_view_equal(command, SC_VIEW("dim")))  rc = n <= 100 ? SC_MSG_SEND(d, dim, &n) : -1;
    if (sc_view_equal(command, SC_VIEW("warm"))) { degrees to = degrees_of(n); rc = SC_MSG_SEND(d, warm, &to); }
    return rc == 0 ? HOME_OK : wrong(home, "this device cannot do that");
}

int home_do(home_t *home, sc_view_t line, sc_string_builder_t *out) {
    int rc = HOME_OK;
    line = sc_view_trim(line);
    if (line.length == 0 || sc_view_starts_with(line, SC_VIEW("#"))) return HOME_OK;
    home->out = out;
    /* Devices live longer than the caller's scope. */
    SC_WITH_HEAP() { rc = run(home, line); }
    home->out = NULL;
    return sc_sb_ok(out) ? rc : HOME_NO_MEMORY;
}
