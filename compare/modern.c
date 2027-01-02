/*
 * What does SaferCode add to modern C? One claim for each feature, and code that
 * shows that the claim is true, on both sides. Where the C side is undefined
 * behaviour, it is not run: nobody can promise what happens then.
 *
 * Prints the table for docs/wiki/Compared-With-Modern-C.md. If a claim is not true
 * with this compiler, the program fails and says which one.
 */
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sc_test.h"            /* counts allocations and can make them fail */

#include "sc_access.h"
#include "sc_arena.h"
#include "sc_comp.h"
#include "sc_file.h"
#include "sc_iface.h"
#include "sc_log.h"
#include "sc_map.h"
#include "sc_memfile.h"
#include "sc_memviz.h"
#include "sc_money.h"
#include "sc_msg.h"
#include "sc_obj.h"
#include "sc_optional.h"
#include "sc_pool.h"
#include "sc_raii.h"
#include "sc_rc.h"
#include "sc_reader.h"
#include "sc_reftracker.h"
#include "sc_ringbuf.h"
#include "sc_sentinel.h"
#include "sc_signal.h"
#include "sc_string.h"
#include "sc_string_builder.h"
#include "sc_thread.h"
#include "sc_units.h"
#include "sc_utf8.h"
#include "sc_vec.h"
#include "sc_view.h"

/* The C side uses malloc(), and the program counts that as well. */
#undef malloc
#undef realloc
#undef free
#define malloc(size)       sc_test_malloc(size)
#define realloc(ptr, size) sc_test_realloc((ptr), (size))
#define free(ptr)          sc_test_free(ptr)

/* A claim is two sentences and a function that returns 0, or the line that is wrong. */
#define CLAIM(name, modern, safer) \
    static const char modern_##name[] = modern, safer_##name[] = safer; \
    static int show_##name(void)
#define SHOW(cond) do { if (!(cond)) return __LINE__; } while (0)

/* The compiler must not calculate the result itself. */
static const char *hide(const char *text) { const char *volatile hidden = text; return hidden; }

static jmp_buf     stopped;
static const char *stop_text;
static int         stops_expected;
static void on_panic(const char *message) {
    if (stops_expected && strstr(message, stop_text)) longjmp(stopped, 1);
    fprintf(stderr, "panic: %s\n", message);
    exit(EXIT_FAILURE);
}
/* 1 if fn(arg) stops the program with a message that contains `text`. */
static int stops(void (*fn)(void *arg), void *arg, const char *text) {
    stop_text      = text;
    stops_expected = 1;
    int result = setjmp(stopped);
    if (!result) fn(arg);
    stops_expected = 0;
    return result;
}

/* ---- memory --------------------------------------------------------------------- */
static char *greet_c(const char *name) { char *s = malloc(strlen(name) + 8); if (s) sprintf(s, "Hello, %s", name); return s; }
static char *greet_s(const char *name) { char *s = ALLOC(strlen(name) + 8);  if (s) sprintf(s, "Hello, %s", name); return s; }
CLAIM(alloc, "`malloc` always means the heap. A function that should also work with an arena needs one more parameter, or a second version.",
             "The caller decides with a scope. The same function uses the heap, an arena, a pool or the stack.") {
    long before = sc_test_requests();
    for (int i = 0; i < 10; i++) free(greet_c("C"));
    SHOW(sc_test_requests() - before == 10);
    before = sc_test_requests();
    for (int i = 0; i < 10; i++) SC_WITH_STACK(256) { if (!greet_s("Ada")) before = -1; }
    SHOW(sc_test_requests() == before);
    FREE(greet_s("Ada"));
    SHOW(sc_test_requests() > before);
    return 0;
}

typedef struct node { struct node *next; int value[4]; } node;
CLAIM(arena, "1,000 nodes of a list are 1,000 calls of `malloc`, and later a loop with 1,000 calls of `free`.",
             "Fewer than 20 calls of `malloc`. One call releases everything.") {
    node *list = NULL;
    long  before = sc_test_requests();
    for (int i = 0; i < 1000; i++) { node *n = malloc(sizeof *n); SHOW(n); n->next = list; list = n; }
    SHOW(sc_test_requests() - before == 1000);
    while (list) { node *next = list->next; free(list); list = next; }

    sc_arena_t arena;
    int        count = 0;
    before = sc_test_requests();
    SHOW(sc_arena_init(&arena, 1024) == 0);
    SC_WITH_ARENA(&arena) { while (count < 1000 && NEW(node)) count++; }
    SHOW(count == 1000 && sc_test_requests() - before < 20);
    sc_arena_destroy(&arena);
    return 0;
}

CLAIM(stack, "A local array has a fixed size, and `snprintf` cuts off what does not fit. Arrays of variable length are optional since C11, and cannot report that the stack is full.",
             "`SC_WITH_STACK` starts on the stack and goes on on the heap when the text is longer.") {
    char buffer[16];
    int  full = 0;
    (void)snprintf(buffer, sizeof buffer, "%s", hide("a text that is longer than 16"));
    SHOW(strlen(buffer) == 15);
    SC_WITH_STACK(64) {
        char *text = sc_cstr_concat("a text that is longer than 16", " bytes");
        for (int i = 0; i < 10 && text; i++) if (sc_cstr_append(&text, ", and it grows") != 0) break;
        full = text && strlen(text) == 35 + 140;
    }
    SHOW(full);
    return 0;
}

typedef struct { sc_pool_t *pool; void *object; } give_back_t;
static void give_back(void *arg) { sc_pool_free(((give_back_t*)arg)->pool, ((give_back_t*)arg)->object); }
CLAIM(pool, "Freeing an object twice is undefined behaviour.",
            "Objects of one type share large blocks. Freeing one twice stops the program with a message, also in release builds.") {
    sc_pool_t pool;
    SHOW(SC_POOL_INIT(&pool, node, 64) == 0);
    give_back_t g = { &pool, sc_pool_alloc(&pool) };
    SHOW(g.object);
    sc_pool_free(&pool, g.object);
    SHOW(stops(give_back, &g, "already freed"));
    sc_pool_destroy(&pool);
    return 0;
}

static char *forgotten;                                 /* only for this test, to free it after all */
static int read_c(int wrong) {
    char *a = malloc(10), *b = malloc(10);
    if (!a || !b) { free(a); free(b); return -1; }
    forgotten = a;
    if (wrong) { free(b); return -1; }                  /* forgot a */
    free(a);
    free(b);
    return 0;
}
static int read_s(int wrong) {
    char *volatile a = NULL, *volatile b = NULL;
    volatile int result = -1;
    SC_SCOPE {
        a = ALLOC(10);
        b = ALLOC(10);
        if (!a || !b || wrong) SC_LEAVE;
        result = 0;
    } SC_FINALLY {
        FREE(a);
        FREE(b);
    }
    return result;
}
CLAIM(cleanup, "C23 has no `defer`. Each early `return` has to free everything itself, and one that forgets something goes unnoticed.",
               "`SC_FINALLY` runs on every way out, with every compiler.") {
    long before = sc_test_live_allocs();
    SHOW(read_c(0) == 0 && sc_test_live_allocs() == before);
    SHOW(read_c(1) == -1 && sc_test_live_allocs() == before + 1);
    free(forgotten);
    SHOW(read_s(0) == 0 && read_s(1) == -1 && sc_test_live_allocs() == before);
    return 0;
}

CLAIM(rc, "`_Atomic` can count, but who owns an object is only written in comments. A pointer cannot tell that its object is gone.",
          "The last owner frees the object. A weak reference gives `NULL` when it is gone.") {
    int *number = SC_RC_NEW(int, NULL);
    SHOW(number);
    sc_weak_t *weak = sc_rc_weak(number);
    SHOW(weak);
    int *second = sc_weak_lock(weak);
    SHOW(second == number);
    sc_rc_release(number);
    *second = 5;                                        /* still there */
    sc_rc_release(second);
    SHOW(sc_weak_lock(weak) == NULL);
    sc_weak_release(weak);
    return 0;
}

CLAIM(reftracker, "`free(p)` cannot change `p` or its copies. Using one of them is undefined behaviour.",
                  "All pointers that you registered become `NULL`.") {
    sc_reftracker_t tracker;
    const char *enemy = "an enemy", *target = enemy, *last_seen = enemy;
    SHOW(sc_reftracker_init(&tracker) == 0);
    SHOW(sc_reftracker_add(&tracker, (void**)(void*)&target) == 0);
    SHOW(sc_reftracker_add(&tracker, (void**)(void*)&last_seen) == 0);
    sc_reftracker_clear(&tracker);
    SHOW(!target && !last_seen && enemy);
    sc_reftracker_free(&tracker);
    return 0;
}

/* ---- text -------------------------------------------------------------------------- */
CLAIM(string, "C23 added `strdup` and `strndup`, but a string still does not know its length or its room. `strlen` stops at the first zero byte.",
              "`SC_String` knows its length, holds any bytes, and grows when you append.") {
    static const char data[] = { 'a', '\0', 'b' };
    SHOW(strlen(hide(data)) == 1);
    SC_String *s = sc_string_new(data, sizeof data);
    SHOW(s && s->length == 3);
    for (int i = 0; i < 100; i++) SHOW(sc_string_append(&s, data, sizeof data) == 0);
    SHOW(s->length == 303 && s->data[302] == 'b');
    sc_string_free(s);
    return 0;
}

CLAIM(view, "`strtok` changes the text and skips empty fields: `a,,b` has two. `atoi` reads `12abc` as 12, and `strtol` needs four checks to refuse it.",
            "Views split without changing or copying anything: `a,,b` has three fields. `12abc` is not a number.") {
    char      line[] = "a,,b";
    int       fields = 0;
    int64_t   number = 0;
    sc_view_t rest = SC_VIEW("a,,b"), field;
    for (char *f = strtok(line, ","); f; f = strtok(NULL, ",")) fields++;
    SHOW(fields == 2 && strcmp(line, "a") == 0 && atoi(hide("12abc")) == 12);
    for (fields = 0; sc_view_split(&rest, SC_VIEW(","), &field); ) fields++;
    SHOW(fields == 3 && sc_view_to_i64(SC_VIEW("12abc"), &number) == -1 && sc_view_to_i64(SC_VIEW("12"), &number) == 0);
    return 0;
}

CLAIM(builder, "`n += snprintf(buffer + n, size - n, ...)` counts what would have been written. After the first text that does not fit, `n` is larger than the buffer.",
               "The builder grows. Check once at the end: you never get a text with a piece missing.") {
    char   buffer[8];
    size_t n = 0;
    n += (size_t)snprintf(buffer + n, sizeof buffer - n, "%s", hide("more than that"));
    SHOW(n > sizeof buffer);                            /* the next call would get size - n */
    sc_string_builder_t sb;
    sc_sb_init(&sb, 8);
    for (int i = 0; i < 100; i++) (void)sc_sb_append_printf(&sb, "%d,", i);
    SC_String *s = sc_sb_finish(&sb);
    SHOW(s && s->length == 290);
    sc_string_free(s);
    sc_sb_init(&sb, 8);
    sc_test_fail_alloc(0);
    for (int i = 0; i < 100; i++) (void)sc_sb_append_printf(&sb, "%d,", i);      /* nobody looks */
    SHOW(sc_sb_finish(&sb) == NULL);
    sc_test_fail_alloc(-1);
    sc_sb_free(&sb);
    return 0;
}

CLAIM(utf8, "`strlen` counts the 6 letters of `Z\xC3\xBCrich` as 7. C23 has `char8_t` and converts single characters, but cannot count, cut or check a text.",
            "Counts 6, cuts only between characters, and finds and repairs broken text.") {
    sc_view_t city = SC_VIEW("Z\xC3\xBCrich");
    SHOW(strlen(hide("Z\xC3\xBCrich")) == 7 && sc_utf8_count(city) == 6);
    SHOW(sc_utf8_cut(city, 2).length == 1 && !sc_utf8_valid(sc_view_slice(city, 0, 2)) && sc_utf8_valid(city));
    return 0;
}

/* ---- data ------------------------------------------------------------------------------ */
CLAIM(vec, "There is no growing array. `p = realloc(p, size)` loses the old block if it fails, and length and capacity are two more variables.",
           "`SC_VEC_PUSH` keeps everything together. If memory runs out, the vector is as it was before.") {
    int *p = malloc(sizeof *p), *kept = p, *v = NULL;
    SHOW(p);
    sc_test_fail_alloc(0);
    p = realloc(p, 100 * sizeof *p);
    SHOW(p == NULL);                                    /* only `kept` still knows it */
    sc_test_fail_alloc(-1);
    free(kept);
    for (int i = 0; i < 8; i++) SHOW(SC_VEC_PUSH(v, i) == 0);
    SHOW(SC_VEC_RESERVE(v, 8) == 0);
    while (SC_VEC_LEN(v) < SC_VEC_CAPACITY(v)) SHOW(SC_VEC_PUSH(v, 0) == 0);
    size_t length = SC_VEC_LEN(v);
    sc_test_fail_alloc(0);
    SHOW(SC_VEC_PUSH(v, 1) == -1 && SC_VEC_LEN(v) == length && v[7] == 7);
    sc_test_fail_alloc(-1);
    SC_VEC_FREE(v);
    return 0;
}

static int compare_text(const void *a, const void *b) { return strcmp(*(char *const*)a, *(char *const*)b); }
SC_STRMAP_DEFINE(counts, int);
CLAIM(map, "Only `qsort` and `bsearch`. `bsearch` does not find what was added at the end until everything is sorted again.",
           "Hash maps with keys and values of any type. The compiler checks the types.") {
    const char *list[4] = { "pear", "apple", "fig", "banana" }, *key = "banana";
    qsort((void*)list, 3, sizeof *list, compare_text);  /* then the fourth one comes */
    SHOW(bsearch(&key, list, 4, sizeof *list, compare_text) == NULL);
    counts_t m = { 0 };
    char     name[16];
    for (int i = 0; i < 1000; i++) {
        (void)snprintf(name, sizeof name, "%d", i % 100);
        int *count = counts_add(&m, sc_view(name));
        SHOW(count);
        ++*count;
    }
    SHOW(m.count == 100 && *counts_get(&m, SC_VIEW("42")) == 10);
    counts_free(&m);
    return 0;
}

SC_OPTIONAL_DEFINE(int);
static SC_OPTIONAL(int) to_int(const char *text) {
    int64_t n;
    return sc_view_to_i64(sc_view(text), &n) == 0 ? SC_SOME(int, (int)n) : SC_NONE(int);
}
static void unwrap(void *text) { (void)SC_UNWRAP(int, to_int((const char*)text)); }
CLAIM(optional, "A missing value is a magic number: `atoi(\"none\")` and `atoi(\"0\")` are both 0.",
                "The type says that there may be no value. Using it without a check stops the program.") {
    char none[] = "none";
    SHOW(atoi(hide("none")) == atoi(hide("0")));
    SHOW(!to_int("none").has_value && to_int("0").has_value && SC_VALUE_OR(int, to_int("none"), 7) == 7);
    SHOW(stops(unwrap, none, "has no value"));
    return 0;
}

static void fifth_of_4(void *list) { volatile int i = 4; (void)GETS((int*)list, i, 4); }
CLAIM(access, "An index past the end is undefined behaviour, and the compiler only sees it if the index is a constant. Clang 18 and GCC 15 have `counted_by`, for arrays at the end of a struct, and it is checked only with a sanitizer.",
              "`SC_AT` and `GETS` stop with file and line, also in release builds. `GETM` counts from the end.") {
    int list[4] = { 1, 2, 3, 4 };
    SHOW(stops(fifth_of_4, list, "index 4 is out of bounds (length 4)") && GETM(list, -1, 4) == 4);
    return 0;
}

CLAIM(reader, "`memcpy(&length, p, 4)` believes the input, and the result depends on the byte order of the computer.",
              "Reading past the end gives 0 and is remembered. One check at the end is enough.") {
    static const unsigned char packet[] = { 200, 0, 0, 0, 'h', 'i' };
    uint32_t length = 0;
    memcpy(&length, packet, 4);
    SHOW(length > sizeof packet);                       /* whatever the byte order is */
    sc_reader_t r = sc_reader_make(packet, sizeof packet);
    SHOW(sc_reader_u32(&r) == 200 && sc_reader_take(&r, 200) == NULL && sc_reader_u8(&r) == 0 && !sc_reader_ok(&r));
    return 0;
}

CLAIM(money, "Ten times 0.1 is not 1.0. Integer cents are exact, but 1.00 in three parts is 0.99. C23's decimal types are optional and know no currencies.",
             "Whole cents. Parts always add up, and adding euros to dollars is an error.") {
    volatile double sum = 0;
    for (int i = 0; i < 10; i++) sum += 0.1;
    SHOW(sum < 1.0 || sum > 1.0);
    volatile int cents = 100;
    SHOW(cents / 3 * 3 == 99);
    sc_money_t part[3], all = sc_money_minor(0, SC_EUR);
    SHOW(sc_money_split(sc_money_minor(100, SC_EUR), part, 3) == 0);
    for (int i = 0; i < 3; i++) all = sc_money_add(all, part[i]);
    SHOW(sc_money_to_minor(all) == 100 && !sc_money_ok(sc_money_add(all, sc_money_minor(1, SC_USD))));
    return 0;
}

typedef double meters_c;
typedef double seconds_c;
SC_UNIT_DEFINE(meters, double);
SC_UNIT_DEFINE(seconds, double);
SC_UNIT_DEFINE(meters_per_second, double);
SC_UNIT_QUOTIENT(meters, seconds, meters_per_second);
#define KIND(x) _Generic((x), double: 1, meters: 2, seconds: 3, default: 0)
CLAIM(units, "`typedef double meters;` is only another name for `double`. Adding meters to seconds compiles.",
             "Each unit is a type of its own. Adding meters to seconds does not compile, and it costs nothing at run time.") {
    meters_c  way  = 100;
    seconds_c time = 10;
    _Static_assert(KIND(way) == 1 && KIND(time) == 1, "only other names");
    _Static_assert(KIND(meters_of(100)) == 2 && KIND(seconds_of(10)) == 3, "types of their own");
    _Static_assert(sizeof(meters) == sizeof(double), "nothing is added");
    SHOW(way + time == 110);
    SHOW(meters_div_seconds(meters_of(100), seconds_of(10)).value == 10);
    return 0;                                           /* tests/misuse.c tries to mix them */
}

/* ---- objects ------------------------------------------------------------------------------ */
typedef struct { double (*area)(const void *self); void (*scale)(void *self, double by); } shape_c;
SC_INTERFACE(shape, double (*area)(const void *self); void (*scale)(void *self, double by););
typedef struct { double side; } square;
static double square_area(const void *self) { return ((const square*)self)->side * ((const square*)self)->side; }
SC_IMPLEMENT(shape, square, .area = square_area);
static void scale_it(void *s) { SC_CALL(*(shape*)s, scale, 2.0); }
CLAIM(iface, "A struct of function pointers works. If one is missing, it is `NULL`, and calling it is undefined behaviour.",
             "The same idea with the object included. Calling a missing function stops with its name and the line.") {
    static const shape_c by_hand = { .area = square_area };
    square two = { 2 };
    SHOW(by_hand.area(&two) == 4 && by_hand.scale == NULL);
    shape s = SC_AS(shape, square, &two);
    SHOW(SC_CALL(s, area) == 4 && !SC_HAS(s, scale) && stops(scale_it, &s, "call of scale"));
    return 0;
}

typedef struct { SC_EXTENDS(sc_obj); int x; }         widget;
typedef struct { SC_EXTENDS(widget); char *label; }   button;
typedef struct { SC_EXTENDS(widget); double value; }  slider;
typedef struct { int by; } move_t;
SC_MSG_DEFINE(move, move_t);
SC_MSG_DEFINE(save);
static int  widget_move(void *self, const sc_msg_t *msg) { ((widget*)self)->x += ((const move_t*)msg->data)->by; return 0; }
static void button_destruct(void *self) { FREE(((button*)self)->label); }
SC_CLASS(widget, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(move, widget_move)));
SC_CLASS(button, widget, .destruct = button_destruct);
SC_CLASS(slider, widget);
CLAIM(obj, "Structs in structs give inheritance, but the cast `(button *)widget` always succeeds, also if it is a slider.",
           "`SC_CAST` gives `NULL` if it is something else. Destructors of all parents run by themselves.") {
    slider *s = SC_OBJ_NEW(slider);
    button *b = SC_OBJ_NEW(button);
    SHOW(s && b && (b->label = sc_cstr_concat("OK", NULL)) != NULL);
    widget *w = &s->base;
    SHOW((button*)(void*)w != NULL && SC_CAST(w, button) == NULL && SC_CAST(&b->base, button) == b);
    sc_rc_release(s);
    sc_rc_release(b);                                   /* and its label: see the count at the end */
    return 0;
}

SC_SIGNAL_DEFINE(clicked, int times);
static void add_clicks(void *sum, int times) { *(int*)sum += times; }
typedef struct { void (*on_click)(void *user, int times); void *user; } button_c;
CLAIM(signal, "One function pointer and one `void *`: the second listener replaces the first.",
              "Any number of listeners, up to a limit that you choose. They may disconnect at any time, also while they are called.") {
    int first = 0, second = 0;
    button_c c = { add_clicks, &first };
    c.on_click = add_clicks;
    c.user     = &second;
    c.on_click(c.user, 1);
    SHOW(first == 0 && second == 1);
    clicked_t on_click = { 0 };
    (void)clicked_connect(&on_click, add_clicks, &first);
    (void)clicked_connect(&on_click, add_clicks, &second);
    SC_SIGNAL_EMIT(&on_click, 1);
    SHOW(first == 1 && second == 2);
    return 0;
}

CLAIM(msg, "An `enum`, a `void *` and a large `switch`. Nobody checks whether the data belongs to the message.",
           "Each message has its type of data, which the compiler checks. An object that does not know it answers -1. Messages can wait in a queue for another thread.") {
    widget *w = SC_OBJ_NEW(widget);
    move_t  by = { 5 };
    sc_msg_queue_t queue;
    SHOW(w && sc_msg_queue_init(&queue, 4) == 0);
    SHOW(SC_MSG_SEND(w, move, &by) == 0 && w->x == 5 && SC_MSG_SEND(w, save) == -1);
    SHOW(SC_MSG_POST(&queue, w, move, &by) == 0 && w->x == 5 && sc_msg_dispatch(&queue) == 1 && w->x == 10);
    sc_msg_queue_destroy(&queue);
    sc_rc_release(w);
    return 0;
}

typedef struct { char *text; } tooltip;
static int tooltips_freed;
static void tooltip_free(void *t) { FREE(((tooltip*)t)->text); FREE(t); tooltips_freed++; }
SC_COMPONENT(tooltip, tooltip_free);
CLAIM(comp, "A new member makes every object larger, also those that do not use it. A table next to the objects has to be cleaned up by hand.",
            "Give a single object something extra. It is destroyed together with the object.") {
    widget  *with = SC_OBJ_NEW(widget), *without = SC_OBJ_NEW(widget);
    tooltip *t = NEW_ZERO(tooltip);
    SHOW(with && without && t && (t->text = sc_cstr_concat("Save", " the file")) != NULL);
    SHOW(SC_ADD_COMPONENT(with, tooltip, t) == 0);
    SHOW(SC_GET_COMPONENT(with, tooltip) == t && SC_GET_COMPONENT(without, tooltip) == NULL);
    sc_rc_release(with);
    sc_rc_release(without);
    SHOW(tooltips_freed == 1);
    return 0;
}

/* ---- threads --------------------------------------------------------------------------------- */
static void lock_it(void *mutex) { sc_mutex_lock((sc_mutex_t*)mutex); }
static int add_1000(void *arg) {
    static sc_mutex_t lock = SC_MUTEX_INIT;
    for (int i = 0; i < 1000; i++) SC_WITH_LOCK(&lock) { ++*(int*)arg; }
    return 0;
}
CLAIM(thread, "`<threads.h>` is optional, and not every system has it. Locking an ordinary `mtx_t` twice is undefined behaviour. Often the program hangs.",
              "The same on all systems. Locking twice stops with a message, and the lock is released at the end of its block.") {
    sc_mutex_t  lock;
    sc_thread_t t;
    int         sum = 0, twice = 0;
    sc_mutex_init(&lock, NULL);
    SC_WITH_LOCK(&lock) { twice = stops(lock_it, &lock, "lock"); }
    SHOW(twice && !sc_mutex_held(&lock));
    SHOW(sc_thread_start(&t, add_1000, &sum) == 0);
    (void)add_1000(&sum);
    (void)sc_thread_join(&t, NULL);
    SHOW(sum == 2000);
    sc_mutex_destroy(&lock);
    return 0;
}

static int add_all(void *queue) { int n, sum = 0; while (sc_queue_pop((sc_queue_t*)queue, &n) == 0) sum += n; return sum; }
CLAIM(queue, "None. There are atomics, mutexes and conditions to build one from.",
             "A queue that waits while it is full or empty and ends its readers when it is closed, and one without locks for two threads.") {
    sc_queue_t  queue;
    sc_thread_t t;
    int         sum = 0;
    SHOW(SC_QUEUE_INIT(&queue, int, 4) == 0 && sc_thread_start(&t, add_all, &queue) == 0);
    for (int i = 1; i <= 100; i++) SHOW(sc_queue_push(&queue, &i) == 0);
    sc_queue_close(&queue);
    (void)sc_thread_join(&t, &sum);
    SHOW(sum == 5050);
    sc_queue_destroy(&queue);
    return 0;
}

/* ---- files -------------------------------------------------------------------------------------- */
CLAIM(file, "`fopen(path, \"w\")` empties the file before the new content is written. After a crash in between, the old content is lost. `rename` need not replace a file that exists, and nothing waits for the disk.",
            "`sc_file_save` writes next to the old file and then replaces it in one step. If that fails, the old one is still there.") {
    static const char path[] = "compare_modern.tmp";
    uint64_t size = 1;
    SHOW(sc_file_save(path, "old", 3) == SC_FILE_OK);
    sc_test_fail_alloc(0);
    SHOW(sc_file_save(path, "newer", 5) != SC_FILE_OK);
    sc_test_fail_alloc(-1);
    SHOW(sc_file_size(path, &size) == SC_FILE_OK && size == 3);
    FILE *f = fopen(path, "w");
    SHOW(f);
    SHOW(sc_file_size(path, &size) == SC_FILE_OK && size == 0);     /* nothing was written yet */
    (void)fclose(f);
    (void)remove(path);
    return 0;
}

CLAIM(memfile, "A `FILE` is a file on the disk. `fmemopen` is POSIX and does not exist on Windows, and there is no standard way to map a file.",
               "The same functions for a file on the disk, in memory or mapped. Tests need no disk.") {
    sc_memfile_t f;
    char         line[16];
    sc_memfile_create(&f);
    SHOW(sc_memfile_printf(&f, "%d\n%d\n", 1, 2) == 4 && sc_memfile_seek(&f, 2, SEEK_SET) == 0);
    SHOW(sc_memfile_gets(line, sizeof line, &f) && strcmp(line, "2\n") == 0);
    sc_memfile_discard(&f);
    return 0;
}

CLAIM(log, "`fprintf(stderr, ...)`. Levels, time, rotation and network are up to you, and a quotation mark in the text breaks a JSON line.",
           "Levels, files that rotate, JSON, syslog, HTTP and a background thread. The text is escaped.") {
    static const char path[] = "compare_modern.log";
    char text[512] = "", by_hand[64];
    (void)snprintf(by_hand, sizeof by_hand, "{\"message\":\"%s\"}", hide("say \"hi\""));
    SHOW(strstr(by_hand, "\"say \"hi\"\""));            /* is not JSON */
    (void)remove(path);
    sc_log_set_format(SC_LOG_JSON);
    SHOW(sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path) == 0);
    sc_log_message(SC_LOG_DEBUG, "nobody wants to know");
    sc_log_message(SC_LOG_INFO, "say \"hi\"");
    sc_log_close();
    FILE  *f = fopen(path, "rb");
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) (void)fclose(f);
    (void)remove(path);
    text[n] = '\0';
    SHOW(strstr(text, "say \\\"hi\\\"") && !strstr(text, "nobody"));
    return 0;
}

/* ---- finding mistakes ------------------------------------------------------------------------------ */
#undef NDEBUG
#define NDEBUG                                          /* as in most release builds */
#include <assert.h>
static void check_it(void *ok) { SC_CHECK(*(int*)ok, "the input was checked"); }
CLAIM(panic, "`assert` disappears with `NDEBUG`, which most release builds set.",
             "`SC_CHECK` stays, `SC_ASSERT` disappears: you choose. Your own handler decides what happens, for example to write a log first.") {
    int ok = 0;
    assert(ok);                                         /* does nothing */
    SHOW(stops(check_it, &ok, "the input was checked"));
    return 0;
}

static void look_around(void *unused) { (void)unused; (void)sc_sentinel_check_all(); }
CLAIM(sentinel, "The sanitizers find more, and you should use them. But they need a build of their own, and do not exist for every compiler and system.",
                "Two macros instead of `malloc` and `free`. Works with every compiler, names the line of the allocation, and can look at all blocks at any time.") {
    char *p = SC_ALLOC(10);
    SHOW(p);
    char *volatile hidden = p;
    hidden[10] = 1;                                     /* one byte too far, into a guard */
    SHOW(stops(look_around, NULL, "modern.c"));
    hidden[10] = (char)0;
    return 0;
}

CLAIM(memviz, "Nothing. A profiler shows calls of `malloc`, but knows nothing of arenas.",
              "A page with every block, arena and pool over time, and the line each of them came from.") {
    static const char path[] = "compare_modern.html";
    sc_memfile_t page;
    SHOW(sc_memviz_start(100) == 0);
    FREE(ALLOC(1000));
    SHOW(sc_memviz_count() == 2 && sc_memviz_write_html(path) == 0);
    sc_memviz_close();
    SHOW(sc_memfile_load(&page, path) == SC_MEMFILE_OPEN_OK);
    SHOW(sc_view_contains(sc_view_n((const char*)sc_memfile_data(&page), sc_memfile_size(&page)), SC_VIEW("modern.c")));
    sc_memfile_discard(&page);
    (void)remove(path);
    return 0;
}

/* ---- the table ---------------------------------------------------------------------------------------- */
/* The same list as in the feature matrix. A feature without a claim does not compile. */
static const struct { const char *title, *page, *modern, *safer; int (*show)(void); } claims[] = {
#define FEATURE(name, title, page, memory, value, sharing) { title, page, modern_##name, safer_##name, show_##name },
#include "../tests/matrix/features.inc"
#undef FEATURE
};
enum { CLAIMS = sizeof claims / sizeof claims[0] };

int main(void) {
    int wrong = 0;
    sc_set_panic_handler(on_panic);
    for (int i = 0; i < CLAIMS; i++) {
        int line = claims[i].show();
        if (!line) continue;
        fprintf(stderr, "compare/modern.c:%d: not true here: %s\n", line, claims[i].title);
        wrong++;
    }
    if (wrong) return EXIT_FAILURE;
    printf("| Feature | Modern C | SaferCode |\n|---|---|---|\n");
    for (int i = 0; i < CLAIMS; i++)
        printf("| [%s](%s) | %s | %s |\n", claims[i].title, claims[i].page, claims[i].modern, claims[i].safer);
    return EXIT_SUCCESS;
}
