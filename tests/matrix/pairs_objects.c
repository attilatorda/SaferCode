/* Interfaces, classes, signals, messages and components, together. */
#include "matrix.h"

/* ---- interfaces ---------------------------------------------------------------- */
/* A shape that changes another one, whatever that is. */
typedef struct { shape inner; int factor; } scaled_t;
static int scaled_area(const void *self)    { const scaled_t *s = self; return SC_CALL(s->inner, area) * s->factor; }
static int scaled_corners(const void *self) { const scaled_t *s = self; return SC_CALL(s->inner, corners); }
SC_IMPLEMENT(shape, scaled_t, .area = scaled_area, .corners = scaled_corners);
static const char *iface_iface(void) {
    const char *why = NULL;
    button     *b = button_new("x");
    NEED(b);
    scaled_t twice = { SC_OBJ_AS(b, shape), 2 };
    scaled_t six   = { SC_AS(shape, scaled_t, &twice), 3 };
    shape    s     = SC_AS(shape, scaled_t, &six);
    CHECK(SC_CALL(s, area) == 36 && SC_CALL(s, corners) == 4);
out:
    sc_rc_release(b);
    return why;
}

/* A class takes over an interface from its parent, or replaces it. */
typedef struct { SC_EXTENDS(widget); int edge; } rounded;
static int rounded_area(const void *self)    { const rounded *r = self; return r->base.width * r->base.height - r->edge; }
static int rounded_corners(const void *self) { (void)self; return 0; }
SC_IMPLEMENT(shape, rounded, .area = rounded_area, .corners = rounded_corners);
SC_CLASS(rounded, widget, .interfaces = SC_INTERFACES(SC_IMPL(shape, rounded)));
static const char *iface_obj(void) {
    const char *why = NULL;
    button  *b = button_new("x");
    rounded *r = SC_OBJ_NEW(rounded);
    sc_obj  *plain = NULL;
    NEED(b && r);
    r->edge = 1;
    widget *all[2] = { &b->base, &r->base };
    shape   first = SC_OBJ_AS(all[0], shape), second = SC_OBJ_AS(all[1], shape);
    CHECK(SC_CALL(first, area) == 6 && SC_CALL(first, corners) == 4);
    CHECK(SC_CALL(second, area) == 5 && SC_CALL(second, corners) == 0);
out:
    sc_rc_release(b);
    sc_rc_release(r);
    sc_rc_release(plain);
    return why;
}

/* A component that holds an interface: behaviour that is chosen at run time. */
typedef struct { shape now; } behaviour;
static void behaviour_free(void *b) { FREE(b); }
SC_COMPONENT(behaviour, behaviour_free);
static const char *iface_comp(void) {
    const char *why = NULL;
    widget    *w = SC_OBJ_NEW(widget);
    behaviour *b = w ? NEW(behaviour) : NULL;
    NEED(b);
    b->now = SC_OBJ_AS(w, shape);
    scaled_t large = { b->now, 10 };
    if (SC_ADD_COMPONENT(w, behaviour, b) != 0) { FREE(b); NEED(0); }
    CHECK(SC_CALL(SC_GET_COMPONENT(w, behaviour)->now, area) == 6);
    SC_GET_COMPONENT(w, behaviour)->now = SC_AS(shape, scaled_t, &large);
    CHECK(SC_CALL(SC_GET_COMPONENT(w, behaviour)->now, area) == 60);
out:
    sc_rc_release(w);
    return why;
}

/* Write against an interface: a file in the program, memory in its tests. */
SC_INTERFACE(writer, int (*write)(void *self, sc_view_t text););
static int memory_write(void *self, sc_view_t text) {
    return sc_memfile_write(text.data, 1, text.length, (sc_memfile_t*)self) == text.length ? 0 : -1;
}
static int count_write(void *self, sc_view_t text) { *(size_t*)self += text.length; return 0; }
SC_IMPLEMENT(writer, sc_memfile_t, .write = memory_write);
SC_IMPLEMENT(writer, size_t, .write = count_write);
static int report(writer to) { return SC_CALL(to, write, SC_VIEW("all ")) != 0 ? -1 : SC_CALL(to, write, SC_VIEW("is well")); }
static const char *iface_memfile(void) {
    const char  *why = NULL;
    size_t       count = 0;
    sc_memfile_t f;
    sc_memfile_create(&f);
    NEED(report(SC_AS(writer, sc_memfile_t, &f)) == 0);
    CHECK(report(SC_AS(writer, size_t, &count)) == 0 && count == 11);
    CHECK(sc_memfile_size(&f) == 11 && memcmp(sc_memfile_data(&f), "all is well", 11) == 0);
out:
    sc_memfile_discard(&f);
    return why;
}

typedef struct { int x; } blob_t;
static int blob_area(const void *self) { return ((const blob_t*)self)->x; }
SC_IMPLEMENT(shape, blob_t, .area = blob_area);
static void call_corners(void *s) { (void)SC_CALL(*(shape*)s, corners); }
static const char *iface_panic(void) {
    const char *why = NULL;
    blob_t      blob  = { 3 };
    shape       s     = SC_AS(shape, blob_t, &blob), nothing = { NULL, NULL };
    CHECK(SC_CALL(s, area) == 3 && !SC_HAS(s, corners));
    CHECK(panics(call_corners, &s, "call of corners at"));
    CHECK(panics(call_corners, &nothing, "the object does not implement it"));
out:
    return why;
}

/* ---- classes ------------------------------------------------------------------------ */
static _SC_THREAD_LOCAL char history[16];
static _SC_THREAD_LOCAL int  fail_construct;
static void note_step(char what) { size_t n = strlen(history); if (n + 1 < sizeof history) { history[n] = what; history[n + 1] = '\0'; } }
static int  parent_construct(void *self) { (void)self; note_step('P'); return 0; }
static void parent_destruct(void *self)  { (void)self; note_step('p'); }
static int  child_construct(void *self)  { (void)self; note_step('C'); return fail_construct ? -1 : 0; }
static void child_destruct(void *self)   { (void)self; note_step('c'); }
typedef struct { SC_EXTENDS(sc_obj); int a; } parent_t;
typedef struct { SC_EXTENDS(parent_t); int b; } child_t;
SC_CLASS(parent_t, sc_obj, .construct = parent_construct, .destruct = parent_destruct);
SC_CLASS(child_t, parent_t, .construct = child_construct, .destruct = child_destruct);
static const char *obj_obj(void) {
    const char *why = NULL;
    button     *b = NULL;
    history[0] = '\0';
    child_t *c = SC_OBJ_NEW(child_t);
    NEED(c);
    CHECK(SC_ISA(c, parent_t) && SC_CAST(c, parent_t) == &c->base && SC_CAST(c, button) == NULL);
    sc_rc_release(c);
    c = NULL;
    CHECK(strcmp(history, "PCcp") == 0);
    fail_construct = 1;
    c = SC_OBJ_NEW(child_t);
    fail_construct = 0;
    CHECK(c == NULL);
    NEED((b = button_new("a")) != NULL);
out:
    sc_rc_release(c);
    sc_rc_release(b);
    return why;
}

/* A listener that is an object disconnects when it goes away. */
typedef struct { SC_EXTENDS(sc_obj); changed_t *source; int sum; } observer;
static void observer_add(void *self, int by) { ((observer*)self)->sum += by; }
static void observer_destruct(void *self) {
    observer *l = self;
    if (l->source) (void)changed_disconnect_user(l->source, self);
}
SC_CLASS(observer, sc_obj, .destruct = observer_destruct);
static const char *obj_signal(void) {
    const char *why = NULL;
    changed_t   on_change = { 0 };
    observer   *first = SC_OBJ_NEW(observer), *second = SC_OBJ_NEW(observer);
    NEED(first && second);
    first->source = second->source = &on_change;
    CHECK(changed_connect(&on_change, observer_add, first) > 0 && changed_connect(&on_change, observer_add, second) > 0);
    SC_SIGNAL_EMIT(&on_change, 2);
    sc_rc_release(first);
    first = NULL;
    SC_SIGNAL_EMIT(&on_change, 3);
    CHECK(second->sum == 5 && changed_count(&on_change) == 1);
out:
    sc_rc_release(first);
    sc_rc_release(second);
    return why;
}

static const char *obj_msg(void) {
    const char *why = NULL;
    grow_t      by = { 4 };
    button     *b = button_new("x");
    sc_obj     *plain = SC_OBJ_NEW(sc_obj);
    NEED(b && plain);
    CHECK(SC_MSG_SEND(b, grow, &by) == 0 && b->base.width == 6);        /* its parent knows how */
    CHECK(SC_MSG_SEND(b, unknown) == -1 && SC_MSG_SEND(plain, grow, &by) == -1);
out:
    sc_rc_release(b);
    sc_rc_release(plain);
    return why;
}

/* ---- signals --------------------------------------------------------------------------- */
SC_SIGNAL_DEFINE(any_change);
static void pass_on(void *to, int by)     { (void)by; SC_SIGNAL_EMIT((any_change_t*)to); }
static void count_it(void *count)         { ++*(int*)count; }
static void again(void *signal, int by)   { if (by > 0) SC_SIGNAL_EMIT((changed_t*)signal, by - 1); }
static const char *signal_signal(void) {
    const char  *why = NULL;
    int          count = 0;
    changed_t    width = { 0 }, height = { 0 };
    any_change_t any = { 0 };
    (void)changed_connect(&width, pass_on, &any);
    (void)changed_connect(&height, pass_on, &any);
    (void)any_change_connect(&any, count_it, &count);
    SC_SIGNAL_EMIT(&width, 1);
    SC_SIGNAL_EMIT(&height, 1);
    CHECK(count == 2);
    (void)changed_connect(&width, again, &width);       /* emits itself */
    SC_SIGNAL_EMIT(&width, 3);
    CHECK(count == 6);
out:
    return why;
}

/* A signal belongs to one thread. Its listener can post what happened to another. */
typedef struct { sc_msg_queue_t *queue; widget *receiver; int lost; } post_t;
static void post_it(void *to, int by) {
    post_t *p = to;
    grow_t  g = { by };
    if (SC_MSG_POST(p->queue, p->receiver, grow, &g) != 0) p->lost++;
}
static int deliver_all(void *queue) { sc_msg_run((sc_msg_queue_t*)queue); return 0; }
static const char *signal_msg(void) {
    const char    *why = NULL;
    changed_t      on_change = { 0 };
    sc_msg_queue_t queue;
    sc_thread_t    t;
    memset(&queue, 0, sizeof queue);
    widget *w = SC_OBJ_NEW(widget);
    NEED(w && sc_msg_queue_init(&queue, 8) == 0);
    NEED(sc_thread_start(&t, deliver_all, &queue) == 0);
    post_t to = { &queue, w, 0 };
    (void)changed_connect(&on_change, post_it, &to);
    for (int i = 0; i < 8; i++) SC_SIGNAL_EMIT(&on_change, 1);
    sc_msg_queue_close(&queue);
    (void)sc_thread_join(&t, NULL);
    CHECK(to.lost == 0 && w->width == 10);
out:
    sc_msg_queue_destroy(&queue);
    sc_rc_release(w);
    return why;
}

/* The same with plain values. */
static void push_it(void *queue, int by) { if (sc_queue_try_push((sc_queue_t*)queue, &by) != 0) complain("no room"); }
static const char *signal_queue(void) {
    const char *why = NULL;
    changed_t   on_change = { 0 };
    sc_queue_t  queue;
    int         by = 0;
    memset(&queue, 0, sizeof queue);
    NEED(SC_QUEUE_INIT(&queue, int, 4) == 0);
    (void)changed_connect(&on_change, push_it, &queue);
    SC_SIGNAL_EMIT(&on_change, 7);
    CHECK(sc_queue_try_pop(&queue, &by) == 0 && by == 7);
out:
    sc_queue_destroy(&queue);
    return why;
}

/* A component that listens, with the function that destroys it. */
typedef struct { changed_t *source; int sum; } watcher;
static void watcher_add(void *self, int by) { ((watcher*)self)->sum += by; }
static void watcher_free(void *self) { (void)changed_disconnect_user(((watcher*)self)->source, self); FREE(self); }
SC_COMPONENT(watcher, watcher_free);
static const char *signal_comp(void) {
    const char *why = NULL;
    changed_t   on_change = { 0 };
    widget     *w = SC_OBJ_NEW(widget);
    watcher    *c = w ? NEW_ZERO(watcher) : NULL;
    NEED(c);
    c->source = &on_change;
    (void)changed_connect(&on_change, watcher_add, c);
    if (SC_ADD_COMPONENT(w, watcher, c) != 0) { watcher_free(c); NEED(0); }
    SC_SIGNAL_EMIT(&on_change, 5);
    CHECK(SC_GET_COMPONENT(w, watcher)->sum == 5);
    sc_rc_release(w);
    w = NULL;
    SC_SIGNAL_EMIT(&on_change, 5);
    CHECK(changed_count(&on_change) == 0);
out:
    sc_rc_release(w);
    return why;
}

/* ---- messages --------------------------------------------------------------------------- */
typedef struct { int steps; sc_msg_queue_t *queue; } count_down_t;
SC_MSG_DEFINE(count_down, count_down_t);
typedef struct { SC_EXTENDS(sc_obj); int done, lost; } counter;
static int counter_step(void *self, const sc_msg_t *msg) {
    count_down_t next = *(const count_down_t*)msg->data;
    ((counter*)self)->done++;
    if (--next.steps > 0 && SC_MSG_POST(next.queue, self, count_down, &next) != 0) ((counter*)self)->lost++;
    return 0;
}
SC_CLASS(counter, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(count_down, counter_step)));
static const char *msg_msg(void) {
    const char    *why = NULL;
    sc_msg_queue_t queue;
    counter       *c = SC_OBJ_NEW(counter);
    memset(&queue, 0, sizeof queue);
    NEED(c && sc_msg_queue_init(&queue, 1) == 0);
    count_down_t first = { 5, &queue };
    CHECK(SC_MSG_POST(&queue, c, count_down, &first) == 0);
    for (int i = 0; i < 5; i++) CHECK(sc_msg_dispatch(&queue) == 1);        /* one step each time */
    CHECK(c->done == 5 && c->lost == 0 && sc_msg_dispatch(&queue) == 0);
out:
    sc_msg_queue_destroy(&queue);
    sc_rc_release(c);
    return why;
}

typedef struct { sc_msg_queue_t *queue; widget *receiver; int lost; } sender_t;
static int send_many(void *arg) {
    sender_t *s = arg;
    grow_t    by = { 1 };
    for (int i = 0; i < 20; i++) s->lost += SC_MSG_POST(s->queue, s->receiver, grow, &by) != 0;
    return 0;
}
static const char *msg_thread(void) {
    const char    *why = NULL;
    sc_msg_queue_t queue;
    sc_thread_t    threads[3];
    sender_t       senders[3];
    int            started = 0, lost = 0;
    memset(&queue, 0, sizeof queue);
    widget *w = SC_OBJ_NEW(widget);
    NEED(w && sc_msg_queue_init(&queue, 64) == 0);
    for (int i = 0; i < 3; i++) {
        senders[i] = (sender_t){ &queue, w, 0 };
        started   += sc_thread_start(&threads[i], send_many, &senders[i]) == 0;
    }
    for (int i = 0; i < 3; i++) { (void)sc_thread_join(&threads[i], NULL); lost += senders[i].lost; }
    size_t delivered = sc_msg_dispatch(&queue);         /* no lock: only this thread touches w */
    CHECK(lost == 0 && delivered == (size_t)(20 * started) && w->width == 2 + 20 * started);
out:
    sc_msg_queue_destroy(&queue);
    sc_rc_release(w);
    return why;
}

/* ---- components ---------------------------------------------------------------------------- */
static const char *comp_comp(void) {
    const char *why = NULL;
    widget  *w = SC_OBJ_NEW(widget);
    badge   *b = w ? NEW_ZERO(badge) : NULL;
    watcher *c = NULL;
    NEED(b);
    b->count = 3;
    if (SC_ADD_COMPONENT(w, badge, b) != 0) { FREE(b); NEED(0); }
    changed_t source = { 0 };
    NEED((c = NEW_ZERO(watcher)) != NULL);
    c->source = &source;
    if (SC_ADD_COMPONENT(w, watcher, c) != 0) { FREE(c); NEED(0); }
    CHECK(SC_GET_COMPONENT(w, badge)->count == 3 && SC_GET_COMPONENT(w, watcher) == c);
    b = SC_REMOVE_COMPONENT(w, badge);                  /* ours again */
    CHECK(b && b->count == 3 && !SC_GET_COMPONENT(w, badge) && SC_GET_COMPONENT(w, watcher) == c);
    FREE(b);
    sc_rc_release(w);
    w = NULL;
out:
    sc_rc_release(w);
    return why;
}

#define DISCONNECT "Disconnect a listener before its data goes away: `name_disconnect_user(&signal, self)` in the destructor."

const pair_t pairs_objects[] = {
    { F_iface, F_iface, GOOD, "An object can wrap another one of the same interface and change what it does.", iface_iface, 0 },
    { F_iface, F_obj, GOOD, "A class takes over the interfaces of its parent, and can replace them.", iface_obj, 0 },
    { F_iface, F_comp, GOOD, "A component that holds an interface value is behaviour that you can change while the program runs.", iface_comp, 0 },
    { F_iface, F_memfile, GOOD, "Write against an interface: a real file in the program, memory in its tests.", iface_memfile, 0 },
    { F_iface, F_panic, GOOD, "Calling a function that is missing is a panic with its name, not a jump to `NULL`.", iface_panic, 0 },
    { F_obj, F_obj, GOOD, "Constructors run from parent to child, destructors the other way round. If one fails, the rest is undone.", obj_obj, 0 },
    { F_obj, F_signal, CARE, DISCONNECT, obj_signal, 0 },
    { F_obj, F_msg, GOOD, "A class understands the messages of its parents. To others it answers -1.", obj_msg, 0 },
    { F_signal, F_signal, GOOD, "A listener may emit another signal, and also the same one again.", signal_signal, 0 },
    { F_signal, F_msg, GOOD, "A signal belongs to one thread. To tell another one, let a listener post a message.", signal_msg, HEAP_ONLY },
    { F_signal, F_queue, GOOD, "A signal belongs to one thread. To tell another one, let a listener push into a queue.", signal_queue, 0 },
    { F_signal, F_comp, CARE, DISCONNECT, signal_comp, 0 },
    { F_msg, F_msg, GOOD, "A handler may post more messages, also into the same queue. They wait for the next `sc_msg_dispatch()`.", msg_msg, 0 },
    { F_msg, F_thread, GOOD, "Any thread can post. Only the one that dispatches touches the objects, so they need no locks.", msg_thread, HEAP_ONLY },
    { F_comp, F_comp, GOOD, "An object can have one component of each type. They know nothing of each other.", comp_comp, 0 },
    { F_alloc, F_alloc, APART, NULL, NULL, 0 }
};
