#ifndef MATRIX_H
#define MATRIX_H

/*
 * The feature matrix: every feature of SaferCode together with every other one.
 *
 *   features.inc   the features, and what each of them claims about itself
 *   workloads.c    a small piece of work for each feature
 *   matrix.c       puts the work of one feature inside or next to another one,
 *                  and writes the table of docs/wiki/Feature-Matrix.md
 *   pairs_*.c      tests for two features that are used through each other
 *
 * Every test runs again and again while one allocation after the other fails. It
 * must not leak, panic or lose data, whichever one that is.
 */
#include "sc_test.h"

/* Waiting for the disk takes up to 50 ms. One run per test does it in the part
 * "inside"; the thousands of others only need the rest of what a save does.
 * test_sc_file.c is about the disk itself. */
#ifdef _WIN32
#  include <io.h>
#  define _commit(fd) sync_file(fd)
#else
#  include <fcntl.h>
#  include <unistd.h>
#  undef F_FULLFSYNC
#  define fsync(fd) sync_file(fd)
#endif
int sync_file(int fd);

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

/* ---- features ---------------------------------------------------------- */
typedef enum {
#define FEATURE(name, title, page, memory, value, sharing) F_##name,
#include "features.inc"
#undef FEATURE
    FEATURES
} feature_id_t;

typedef enum { NONE, SCOPE, HEAP, BOTH }  memory_t;
typedef enum { NOTHING, MOVES, STAYS }    value_t;
typedef enum { PLAIN, SAFE, ONE }         sharing_t;

/* ---- a piece of work for each feature ------------------------------------ */
enum { ROUNDS = 12 };

SC_STRMAP_DEFINE(numbers, int);
SC_OPTIONAL_DEFINE(int);
SC_UNIT_DEFINE(meters, double);
SC_UNIT_DEFINE(kilometers, double);
SC_UNIT_CONVERT(kilometers, meters, 1000.0);
SC_SIGNAL_DEFINE(changed, int by);
SC_INTERFACE(shape, int (*area)(const void *self); int (*corners)(const void *self););

typedef struct { int value; char *text; } counted_t;
typedef struct { int number; char padding[20]; } item_t;

typedef struct { SC_EXTENDS(sc_obj); int width, height; }   widget;
typedef struct { SC_EXTENDS(widget); char *label; int presses; } button;
SC_CLASS_DECLARE(widget);
SC_CLASS_DECLARE(button);
button *button_new(const char *label);      /* NULL if memory runs out */

typedef struct { int by; } grow_t;
typedef struct { int by; char padding[96]; } grow_far_t;     /* does not fit into the queue */
SC_MSG_DEFINE(grow, grow_t);
SC_MSG_DEFINE(grow_far, grow_far_t);
SC_MSG_DEFINE(unknown);

typedef struct { int count; } badge;
SC_COMPONENT_DECLARE(badge);

/* Begin with zeros and a number in `id` that no other state has. */
typedef struct {
    int id, rounds;
    union {
        int                                                          number;
        struct { char *text; size_t size; }                          alloc;
        struct { sc_arena_t arena; int *piece[ROUNDS]; }             arena;
        struct { sc_pool_t pool; item_t *item[ROUNDS]; }             pool;
        struct { counted_t *object; sc_weak_t *weak; }               rc;
        struct { sc_reftracker_t tracker; const char *ref[ROUNDS]; } reftracker;
        struct { SC_String *text; char *cstr; }                      string;
        struct { sc_view_t rest; int sum; }                          view;
        sc_string_builder_t                                          builder;
        int                                                         *vec;
        numbers_t                                                    map;
        struct { SC_OPTIONAL(int) last; int sum; }                   optional;
        int                                                          ring[5];
        struct { sc_reader_t reader; int sum; }                      reader;
        sc_money_t                                                   money;
        meters                                                       way;
        struct { shape now; int sum; }                               iface;
        button                                                      *obj;
        struct { changed_t on_change; int sum; }                     signal;
        struct { sc_msg_queue_t queue; widget *receiver; }           msg;
        struct { widget *object; }                                   comp;
        struct { sc_mutex_t lock; int ready, sum; }                  thread;
        struct { sc_queue_t queue; sc_ringbuf_t ring; int sum; }     queue;
        struct { char path[48], lock_path[56]; sc_file_lock_t lock; } file;
        sc_memfile_t                                                 memfile;
        uint64_t                                                     log_start;
    } u;
} state_t;

typedef struct {
    int        (*begin)(state_t *s);                 /* 0, or -1 if memory ran out */
    int        (*work)(state_t *s, int round);       /* the same */
    const char *(*check)(state_t *s);                /* NULL, or what is wrong */
    void       (*end)(state_t *s);                   /* also after begin has failed */
} steps_t;
typedef struct {
    const char    *name, *title, *page;
    memory_t       memory;
    value_t        value;
    sharing_t      sharing;
    const steps_t *steps;
} feature_t;
extern const feature_t features[FEATURES];

/* ---- tests for two features ----------------------------------------------- */
typedef enum {
    APART,     /* they have nothing to do with each other */
    GOOD,      /* one can be used through the other */
    CARE       /* the same, if you follow a rule */
} rating_t;

enum {
    HEAP_ONLY = 1      /* shares memory between threads, or looks at where it comes from */
};

typedef struct {
    feature_id_t a, b;
    rating_t     rating;
    const char  *note;                 /* for the page; NULL keeps what matrix.c says */
    const char *(*test)(void);         /* NULL, or what is wrong */
    int          flags;
} pair_t;

extern const pair_t pairs_memory[], pairs_text[], pairs_data[], pairs_objects[], pairs_system[];

/* What a test returns if memory ran out. That is fine if it was made to. */
extern const char no_memory[];

/* A step that can only fail if memory runs out, and one that must not fail. Both go
 * to `out`, where the test releases everything and returns `why`. */
#define NEED(cond)  do { if (!(cond)) { why = sc_test_alloc_failed() ? no_memory \
                             : sc_test_failure(__FILE__, __LINE__, #cond); goto out; } } while (0)
#define CHECK(cond) do { if (!(cond)) { why = sc_test_failure(__FILE__, __LINE__, #cond); goto out; } } while (0)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* Something is wrong where there is no way to return it. The run then fails. */
void complain(const char *what);

/* 1 if fn(arg) panics with a message that contains `text`. */
int panics(void (*fn)(void *arg), void *arg, const char *text);

/* A file name that no other test uses at the same time. */
const char *test_path(char *out, size_t size, const char *name, int id);
const char *log_path(void);

/* 1 if the text is in the log, after its first `start` bytes. */
int in_log(uint64_t start, const char *text);

/* A number that no other state has. */
int new_id(void);

#endif /* MATRIX_H */
