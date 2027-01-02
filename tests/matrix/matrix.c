/*
 * The feature matrix. See matrix.h for the idea.
 *
 *   sc_matrix_... inside [feature]   the work of every feature inside of every
 *                                    feature that can hold or surround it
 *   sc_matrix_... beside [feature]   two features take turns, for all pairs
 *   sc_matrix_... through [feature]  the tests of pairs_*.c
 *   sc_matrix_... page               print the table for docs/wiki/Feature-Matrix.md
 *
 * The program is built four times: plain, with the sentinel, with guard pages, and
 * with the memory recorder.
 */
#include "matrix.h"

#include <setjmp.h>

const char no_memory[] = "out of memory";

static const pair_t *const pair_files[] = { pairs_memory, pairs_text, pairs_data, pairs_objects, pairs_system };

/* ======================================================================
 * Problems
 * ====================================================================== */
static _SC_THREAD_LOCAL jmp_buf     *panic_target;      /* set while a panic is expected */
static _SC_THREAD_LOCAL const char  *panic_text;
static sc_atomic_t                   problems;

void complain(const char *what) {
    (void)sc_atomic_add(&problems, 1);
    printf("       %s\n", what);
    fflush(stdout);
}

static void on_panic(const char *message) {
    if (panic_target) {
        jmp_buf *target = panic_target;
        panic_target = NULL;
        if (!strstr(message, panic_text)) complain(message);
        longjmp(*target, 1);
    }
    complain(message);
}

int panics(void (*fn)(void *arg), void *arg, const char *text) {
    jmp_buf here;
    panic_text = text;
    if (setjmp(here) != 0) return 1;
    panic_target = &here;
    fn(arg);
    panic_target = NULL;
    return 0;
}

static sc_atomic_t last_id;
int new_id(void) { return sc_atomic_add(&last_id, 1); }

static const char *section = "page";
const char *test_path(char *out, size_t size, const char *name, int id) {
    (void)snprintf(out, size, "%s_%s_%d.tmp", section, name, id);
    return out;
}
const char *log_path(void) {
    static char path[48];
    if (!path[0]) (void)test_path(path, sizeof path, "log", 0);
    return path;
}

/* ======================================================================
 * Running: once as it is, then once for every allocation that can fail
 * ====================================================================== */
typedef const char *(*test_fn)(const feature_t *x);
static int tests, failures, refused;      /* refused: runs in which memory ran out */
static int disk;                          /* 1 while files are really synced */

/* The names in parentheses are the functions, not the macros of matrix.h. */
int sync_file(int fd) {
#ifdef _WIN32
    return disk ? (_commit)(fd) : 0;
#else
    return disk ? (fsync)(fd) : 0;
#endif
}

static const char *attempt(test_fn fn, const feature_t *x, const char *(*pair)(void), int fail_at, int *failed) {
    static char text[160];
    long before = sc_test_live_allocs();
    sc_atomic_set(&problems, 0);
    disk = fail_at < 0 && strcmp(section, "inside") == 0;
    sc_test_fail_alloc(fail_at);
    const char *why = pair ? pair() : fn(x);
    *failed = sc_test_alloc_failed();
    refused += *failed;
    sc_test_fail_alloc(-1);
    long leaked = sc_test_live_allocs() - before;
    if (why == no_memory && *failed) why = NULL;
    if (!why && sc_atomic_get(&problems) != 0) why = "see above";
    if (!why && leaked != 0) {
        (void)snprintf(text, sizeof text, "leaked %ld allocation(s)", leaked);
        why = text;
    }
    return why;
}

/* The log stays open for reading. Opening it again and again would take most of the
 * time, because virus scanners look at a file that has changed. */
static FILE      *log_file;
static sc_mutex_t log_lock = SC_MUTEX_INIT;
static void end_log(void) {
    sc_log_close();
    if (log_file) (void)fclose(log_file);
    log_file = NULL;
    (void)remove(log_path());
}
static int new_log(void) {
    end_log();
    if (sc_log_init(SC_LOG_FILE, SC_LOG_INFO, log_path()) != 0) return -1;
    log_file = fopen(log_path(), "rb");
    if (log_file) setvbuf(log_file, NULL, _IONBF, 0);
    return log_file ? 0 : -1;
}
int in_log(uint64_t start, const char *text) {
    static char buffer[400000];
    int found = 0;
    SC_WITH_LOCK(&log_lock) {
        if (fseek(log_file, (long)start, SEEK_SET) != 0) break;
        size_t n = fread(buffer, 1, sizeof buffer, log_file);
        found = sc_view_contains(sc_view_n(buffer, n), sc_view(text));
    }
    return found;
}

static void run(const char *title, test_fn fn, const feature_t *x, const char *(*pair)(void), int sweep) {
    int      failed = 0;
    uint64_t log_size = 0;
    tests++;
    if (sc_file_size(log_path(), &log_size) != SC_FILE_OK || (log_size > 50000 && new_log() != 0)) complain("no log");
    const char *why = attempt(fn, x, pair, -1, &failed);
    for (int n = 0; !why && sweep; n++) {
        why = attempt(fn, x, pair, n, &failed);
        if (why) printf("       if allocation %d fails:\n", n);
        if (!failed) break;
    }
    if (!why) return;
    failures++;
    printf("[FAIL] %s\n       %s\n", title, why);
    fflush(stdout);
}

/* ======================================================================
 * Inside: every feature within one that can hold or surround others
 *
 * Each function gets a feature that has not begun and ends it again.
 * ====================================================================== */
static const char *memory_or(const char *what) { return sc_test_alloc_failed() ? no_memory : what; }

/* `count` more steps. */
static const char *work(const feature_t *x, state_t *s, int count) {
    while (count-- > 0) {
        if (x->steps->work(s, s->rounds) != 0) return memory_or("a step failed");
        s->rounds++;
    }
    return NULL;
}
static const char *start(const feature_t *x, state_t *s, int count) {
    memset(s, 0, sizeof *s);
    s->id = new_id();
    return x->steps->begin(s) != 0 ? memory_or("it did not begin") : work(x, s, count);
}
static const char *finish(const feature_t *x, state_t *s) {
    const char *why = work(x, s, ROUNDS - s->rounds);
    return why ? why : x->steps->check(s);
}
static const char *all_of(const feature_t *x) {
    state_t s;
    const char *why = start(x, &s, ROUNDS);
    if (!why) why = x->steps->check(&s);
    x->steps->end(&s);
    return why;
}
/* Only for what takes all of its memory from the scope. */
static const char *all_but_the_end(const feature_t *x) {
    state_t s;
    const char *why = start(x, &s, ROUNDS);
    return why ? why : x->steps->check(&s);
}
static int can_be_forgotten(const feature_t *x) { return x->memory == SCOPE && x != &features[F_queue]; }

static const char *in_alloc(const feature_t *x) {
    const char *why = NULL;
    SC_WITH_HEAP() { why = all_of(x); }
    return why;
}

static const char *in_arena(const feature_t *x) {
    const char *why = NULL;
    sc_arena_t  arena;
    if (sc_arena_init(&arena, 128) != 0) return no_memory;
    SC_WITH_ARENA(&arena) { why = all_of(x); }
    if (!why && can_be_forgotten(x)) {
        sc_arena_reset(&arena);
        SC_WITH_ARENA(&arena) { why = all_but_the_end(x); }
    }
    sc_arena_destroy(&arena);
    return why;
}

static const char *in_stack(const feature_t *x) {
    const char *why = NULL;
    SC_WITH_STACK(200) { why = all_of(x); }                     /* goes on on the heap */
    if (!why && can_be_forgotten(x)) SC_WITH_STACK(8192) { why = all_but_the_end(x); }
    return why;
}

static const char *in_pool(const feature_t *x) {
    const char *why = NULL;
    sc_pool_t   pool;
    if (sc_pool_init(&pool, 64, 8) != 0) return "the pool did not begin";
    SC_WITH_POOL(&pool) { why = all_of(x); }
    if (!why && sc_pool_live(&pool) != 0) why = "something is left in the pool";
    sc_pool_destroy(&pool);
    return why;
}

typedef struct { const feature_t *x; state_t s; } holder_t;
static void holder_end(void *h) { ((holder_t*)h)->x->steps->end(&((holder_t*)h)->s); }

#if SC_RAII_SUPPORTED
static const char *returns_early(const feature_t *x) {
    AUTO_CLEANUP(holder_end) holder_t h;
    h.x = x;
    const char *why = start(x, &h.s, ROUNDS / 2);
    if (why) return why;
    if (h.s.rounds < ROUNDS) return x->steps->check(&h.s);
    return "never reached";
}
#endif
static const char *in_cleanup(const feature_t *x) {
    const char *volatile why = NULL;
    volatile int ended = 0;
    state_t s;
    SC_SCOPE {
        why = start(x, &s, ROUNDS / 2);
        if (why) SC_LEAVE;
        why = x->steps->check(&s);
        if (!why) SC_LEAVE;
        why = "never reached";
    } SC_FINALLY {
        x->steps->end(&s);
        ended = 1;
    }
    if (!ended) return "SC_FINALLY did not run";
#if SC_RAII_SUPPORTED
    if (!why) why = returns_early(x);
#endif
    return why;
}

static const char *in_rc(const feature_t *x) {
    holder_t *h = SC_RC_NEW(holder_t, holder_end), *second;
    if (!h) return no_memory;
    h->x = x;
    const char *why = start(x, &h->s, ROUNDS / 2);
    second = sc_rc_retain(h);
    sc_rc_release(h);
    if (!why) why = finish(x, &second->s);
    sc_rc_release(second);
    return why;
}

/* An object that begins something in its constructor and ends it in its destructor. */
typedef struct { SC_EXTENDS(widget); holder_t held; } owner;
static _SC_THREAD_LOCAL const feature_t *to_construct;
static int owner_construct(void *self) {
    holder_t *h = &((owner*)self)->held;
    h->x = to_construct;
    if (start(h->x, &h->s, ROUNDS / 2) == NULL) return 0;
    holder_end(h);                          /* a failed constructor cleans up itself */
    return -1;
}
static void owner_destruct(void *self) { holder_end(&((owner*)self)->held); }
SC_CLASS(owner, widget, .construct = owner_construct, .destruct = owner_destruct);
static const char *in_obj(const feature_t *x) {
    to_construct = x;
    owner *o = SC_OBJ_NEW(owner);
    if (!o) return memory_or("the constructor failed");
    const char *why = finish(x, &o->held.s);
    sc_rc_release(o);
    return why;
}

static void held_free(void *h) { holder_end(h); FREE(h); }
SC_COMPONENT(holder_t, held_free);
static const char *in_comp(const feature_t *x) {
    widget   *w = SC_OBJ_NEW(widget);
    holder_t *h = w ? NEW_ZERO(holder_t) : NULL;
    const char *why = no_memory;
    if (h) {
        h->x = x;
        why = start(x, &h->s, ROUNDS / 2);
        if (SC_ADD_COMPONENT(w, holder_t, h) != 0) { held_free(h); why = no_memory; }
    }
    if (!why) why = finish(x, &SC_GET_COMPONENT(w, holder_t)->s);
    sc_rc_release(w);
    return why;
}

/* A vector of what MOVES, or of pointers to what is STAYS. Growing and removing
 * move the elements, while each of them is in the middle of its work. */
static const char *in_vec_moving(const feature_t *x) {
    state_t    *list = NULL;
    const char *why  = NULL;
    for (int i = 0; i < 3 && !why; i++) {
        state_t s;
        why = start(x, &s, 2 + i);
        if (SC_VEC_RESERVE(list, 8 * (i + 1)) != 0 || SC_VEC_PUSH(list, s) != 0) { x->steps->end(&s); why = no_memory; }
    }
    if (!why) {
        why = finish(x, &list[0]);
        x->steps->end(&list[0]);
        SC_VEC_REMOVE(list, 0);
    }
    SC_VEC_FOREACH(state_t, s, list) {
        if (!why) why = finish(x, s);
        x->steps->end(s);
    }
    SC_VEC_FREE(list);
    return why;
}
static const char *in_vec_fixed(const feature_t *x) {
    state_t   **list = NULL;
    const char *why  = NULL;
    for (int i = 0; i < 3 && !why; i++) {
        state_t *s = NEW(state_t);
        if (!s) { why = no_memory; break; }
        why = start(x, s, 2 + i);
        if (SC_VEC_RESERVE(list, 8 * (i + 1)) != 0 || SC_VEC_PUSH(list, s) != 0) { x->steps->end(s); FREE(s); why = no_memory; }
    }
    for (size_t i = 0; i < SC_VEC_LEN(list); i++) {
        if (!why) why = finish(x, list[i]);
        x->steps->end(list[i]);
        FREE(list[i]);
    }
    SC_VEC_FREE(list);
    return why;
}
static const char *in_vec(const feature_t *x) { return x->value == STAYS ? in_vec_fixed(x) : in_vec_moving(x); }

SC_STRMAP_DEFINE(states, state_t);
SC_STRMAP_DEFINE(state_pointers, state_t*);
static const char *in_map_moving(const feature_t *x) {
    states_t    all = { 0 };
    const char *why = NULL;
    char        name[16];
    states_init(&all);
    for (int i = 0; i < 9 && !why; i++) {              /* the ninth makes it grow */
        (void)snprintf(name, sizeof name, "%d", i);
        state_t *s = states_add(&all, sc_view(name));
        if (!s) why = no_memory;
        else    why = start(x, s, 1);
    }
    if (!why) {
        state_t *s = states_get(&all, SC_VIEW("0"));
        why = finish(x, s);
        x->steps->end(s);
        (void)states_remove(&all, SC_VIEW("0"));        /* the last one takes its place */
    }
    for (uint32_t i = 0; i < all.count; i++) {
        if (!why) why = finish(x, &all.entries[i].value);
        x->steps->end(&all.entries[i].value);
    }
    states_free(&all);
    return why;
}
static const char *in_map_fixed(const feature_t *x) {
    state_pointers_t all = { 0 };
    const char      *why = NULL;
    char             name[16];
    state_pointers_init(&all);
    for (int i = 0; i < 9 && !why; i++) {
        (void)snprintf(name, sizeof name, "%d", i);
        state_t *s = NEW(state_t);
        if (!s) { why = no_memory; break; }
        why = start(x, s, 1);
        if (state_pointers_put(&all, sc_view(name), s) != 0) { x->steps->end(s); FREE(s); why = no_memory; }
    }
    for (uint32_t i = 0; i < all.count; i++) {
        if (!why) why = finish(x, all.entries[i].value);
        x->steps->end(all.entries[i].value);
        FREE(all.entries[i].value);
    }
    state_pointers_free(&all);
    return why;
}
static const char *in_map(const feature_t *x) { return x->value == STAYS ? in_map_fixed(x) : in_map_moving(x); }

enum { THREADS = 3 };
typedef struct {
    const feature_t *x;
    const char      *why;
    state_t         *shared;
    sc_mutex_t      *lock;
    int             *stopped;
    int              number;
} job_t;
static int own_work(void *arg) {
    job_t *job = arg;
    job->why = job->number == 0 ? all_of(job->x) : job->number == 1 ? in_arena(job->x) : in_stack(job->x);
    return 0;
}
static int shared_work(void *arg) {
    job_t *job = arg;
    for (int i = 0; i < ROUNDS / THREADS; i++) {
        SC_WITH_LOCK(job->lock) {
            if (*job->stopped) break;                       /* a step that failed is half done */
            job->why      = work(job->x, job->shared, 1);
            *job->stopped = job->why != NULL;
        }
    }
    return 0;
}
static const char *on_threads(job_t jobs[THREADS], sc_thread_fn_t fn) {
    sc_thread_t threads[THREADS];
    const char *why = NULL;
    for (int i = 0; i < THREADS; i++) if (sc_thread_start(&threads[i], fn, &jobs[i]) != 0) why = no_memory;
    for (int i = 0; i < THREADS; i++) (void)sc_thread_join(&threads[i], NULL);
    for (int i = 0; i < THREADS; i++) if (jobs[i].why && (!why || why == no_memory)) why = jobs[i].why;
    return why;
}
static const char *in_thread(const feature_t *x) {
    sc_mutex_t lock = SC_MUTEX_INIT;
    state_t    s;
    job_t      jobs[THREADS];
    int        stopped = 0;
    for (int i = 0; i < THREADS; i++) jobs[i] = (job_t){ x, NULL, &s, &lock, &stopped, i };
    const char *why = on_threads(jobs, own_work);          /* each thread its own */
    if (why) return why;
    why = start(x, &s, 0);                                 /* all of them one, with a lock */
    if (!why) why = on_threads(jobs, shared_work);
    if (!why) why = finish(x, &s);
    x->steps->end(&s);
    return why;
}

/* Begun here, handed over while in use, finished there. */
typedef struct { const feature_t *x; state_t s, *pointer; } parcel_t;
typedef struct { sc_queue_t queue; const char *why; } belt_t;
static int receive(void *arg) {
    belt_t  *belt = arg;
    parcel_t p;
    while (sc_queue_pop(&belt->queue, &p) == 0) {
        state_t    *s   = p.pointer ? p.pointer : &p.s;
        const char *why = finish(p.x, s);
        if (why) belt->why = why;
        p.x->steps->end(s);
        FREE(p.pointer);
    }
    return 0;
}
static const char *in_queue(const feature_t *x) {
    belt_t      belt;
    sc_thread_t t;
    const char *why = NULL;
    memset(&belt, 0, sizeof belt);
    if (SC_QUEUE_INIT(&belt.queue, parcel_t, 2) != 0) return no_memory;
    if (sc_thread_start(&t, receive, &belt) != 0) { sc_queue_destroy(&belt.queue); return no_memory; }
    for (int i = 0; i < 3 && !why; i++) {
        parcel_t p;
        memset(&p, 0, sizeof p);
        p.x = x;
        if (x->value == STAYS && !(p.pointer = NEW(state_t))) { why = no_memory; break; }
        state_t *s = p.pointer ? p.pointer : &p.s;
        why = start(x, s, 3 * i);
        if (!why && sc_queue_push(&belt.queue, &p) == 0) continue;
        x->steps->end(s);
        FREE(p.pointer);
    }
    sc_queue_close(&belt.queue);
    (void)sc_thread_join(&t, NULL);
    sc_queue_destroy(&belt.queue);
    return why ? why : belt.why;
}

/* Threads and the log call malloc() directly, for memory that is gone in a moment. */
static int uses_blocks(const feature_t *x) { return x->memory != NONE && x != &features[F_thread] && x != &features[F_log]; }

/* Damage one block of the feature and see whether the sentinel finds it. */
#ifdef SC_DEBUG_SENTINEL
static void check_everything(void *unused) { (void)unused; (void)sc_sentinel_check_all(); }
static unsigned char *behind_a_new_block(uint64_t older) {
    unsigned char *found = NULL;
    _sc_mutex_lock(&_sc_sentinel.lock);
    for (size_t i = 0; i < _sc_sentinel.bucket_count; i++)
        for (sc_sentinel_block *b = _sc_sentinel.buckets[i]; b; b = b->next)
            if (b->number > older && b->after > 0) found = b->user_ptr + b->user_size;
    _sc_mutex_unlock(&_sc_sentinel.lock);
    return found;
}
#endif
static const char *in_sentinel(const feature_t *x) {
    state_t s;
#ifdef SC_DEBUG_SENTINEL
    const uint64_t before = _sc_sentinel.allocations;
    const size_t   live   = sc_sentinel_live_blocks();
#endif
    const char *why = start(x, &s, ROUNDS);
#ifdef SC_DEBUG_SENTINEL
    if (!why && (_sc_sentinel.allocations != before) != uses_blocks(x)) why = "the sentinel sees something else";
#endif
    if (!why) why = x->steps->check(&s);
#ifdef SC_DEBUG_SENTINEL
    unsigned char *behind = why ? NULL : behind_a_new_block(before);
    if (behind) {
        *behind ^= 1;
        if (!panics(check_everything, NULL, "OVERFLOW")) why = "the sentinel missed the damage";
        *behind ^= 1;
        if (sc_sentinel_check_all() != 0) why = "the block is still damaged";
    }
#endif
    x->steps->end(&s);
#ifdef SC_DEBUG_SENTINEL
    if (sc_sentinel_live_blocks() != live) complain("blocks are left");
#endif
    return why;
}

static const char *in_memviz(const feature_t *x) {
    state_t s;
#ifdef SC_MEMVIZ
    size_t before = sc_memviz_count() + sc_memviz_lost();
#endif
    const char *why = start(x, &s, ROUNDS);
#ifdef SC_MEMVIZ
    int recorded = sc_memviz_count() + sc_memviz_lost() != before;
    /* what a stack scope hands out is recorded, although the heap is not used */
    if (!why && recorded != (uses_blocks(x) || x == &features[F_stack])) why = "the recorder saw something else";
#endif
    if (!why) why = x->steps->check(&s);
    x->steps->end(&s);
    return why;
}

/* ======================================================================
 * Ratings: what the page says about two features, unless pairs_*.c knows better
 *
 * The features that can hold or surround others, the most important one first.
 * ====================================================================== */
typedef struct { rating_t rating; const char *note; } verdict_t;

#define ALWAYS_HEAP  "It always takes its memory from the heap. The scope does not release it, so end it yourself."
#define NOT_FREED    "A container does not know how to release its elements. Do that before you free it."
#define NOT_MOVED    "It has to stay where it is, and elements move when the container grows. Store pointers to it."
#define ONE_THREAD   "It belongs to one thread at a time. Share it with `SC_WITH_LOCK`, or give each thread its own."

static verdict_t verdict(rating_t rating, const char *note) { verdict_t v = { rating, note }; return v; }

static verdict_t rate_scope(const feature_t *x) {
    return x->memory == NONE  ? verdict(APART, NULL)
         : x->memory == SCOPE ? verdict(GOOD, NULL) : verdict(CARE, ALWAYS_HEAP);
}
static verdict_t rate_heap(const feature_t *x)  { return verdict(x->memory == NONE ? APART : GOOD, NULL); }
static verdict_t rate_blocks(const feature_t *x) {
    return verdict(uses_blocks(x) ? GOOD : APART, NULL);
}
static verdict_t rate_thread(const feature_t *x) {
    return x->sharing == PLAIN ? verdict(APART, NULL)
         : x->sharing == SAFE  ? verdict(GOOD, NULL) : verdict(CARE, ONE_THREAD);
}
static verdict_t rate_container(const feature_t *x) {
    return x->value == NOTHING ? verdict(APART, NULL)
         : x->value == STAYS   ? verdict(CARE, NOT_MOVED)
         : x->memory == NONE   ? verdict(GOOD, NULL) : verdict(CARE, NOT_FREED);
}
static verdict_t rate_queue(const feature_t *x) {
    return x->value == NOTHING ? verdict(APART, NULL)
         : x->value == STAYS   ? verdict(CARE, NOT_MOVED) : verdict(GOOD, NULL);
}
static verdict_t rate_owner(const feature_t *x) { return verdict(x->memory == NONE ? APART : GOOD, NULL); }

static const struct { feature_id_t id; test_fn test; verdict_t (*rate)(const feature_t *x); } surroundings[] = {
    { F_alloc, in_alloc, rate_heap },          { F_arena, in_arena, rate_scope },
    { F_stack, in_stack, rate_scope },         { F_pool, in_pool, rate_scope },
    { F_sentinel, in_sentinel, rate_blocks },  { F_memviz, in_memviz, rate_blocks },
    { F_thread, in_thread, rate_thread },      { F_queue, in_queue, rate_queue },
    { F_cleanup, in_cleanup, rate_owner },     { F_obj, in_obj, rate_owner },
    { F_rc, in_rc, rate_owner },               { F_comp, in_comp, rate_owner },
    { F_vec, in_vec, rate_container },         { F_map, in_map, rate_container },
};

static const pair_t *find_pair(feature_id_t a, feature_id_t b) {
    for (size_t f = 0; f < COUNT(pair_files); f++)
        for (const pair_t *p = pair_files[f]; p->test; p++)
            if ((p->a == a && p->b == b) || (p->a == b && p->b == a)) return p;
    return NULL;
}
static verdict_t rate(feature_id_t a, feature_id_t b) {
    const pair_t *p = find_pair(a, b);
    if (p && p->note) return verdict(p->rating, p->note);
    for (size_t i = 0; i < COUNT(surroundings); i++) {
        if (surroundings[i].id != a && surroundings[i].id != b) continue;
        verdict_t v = surroundings[i].rate(&features[surroundings[i].id == a ? b : a]);
        if (v.rating != APART) return v;
    }
    return verdict(APART, NULL);
}

/* ======================================================================
 * The three parts
 * ====================================================================== */
static int chosen(const char *only, feature_id_t a, feature_id_t b) {
    return !only || strcmp(only, features[a].name) == 0 || strcmp(only, features[b].name) == 0;
}

/* Where the memory comes from, compared with features.inc. */
static const char *memory_as_claimed(const feature_t *x) {
    const char *why;
    sc_arena_t  arena;
    long        heap = sc_test_requests(), inside;
    why  = in_alloc(x);
    heap = sc_test_requests() - heap;
    if (sc_arena_init(&arena, 100000) != 0) return no_memory;
    inside = sc_test_requests();
    SC_WITH_ARENA(&arena) { if (!why) why = all_of(x); }
    inside = sc_test_requests() - inside;
    sc_arena_destroy(&arena);
    memory_t seen = heap == 0 ? NONE : inside == 0 ? SCOPE : inside < heap ? BOTH : HEAP;
    return why ? why : seen == x->memory ? NULL : "the memory comes from somewhere else than features.inc says";
}

static void run_inside(const char *only) {
    char title[80];
    for (int i = 0; i < FEATURES; i++) {
        if (!chosen(only, (feature_id_t)i, (feature_id_t)i)) continue;
        (void)snprintf(title, sizeof title, "memory of %s", features[i].name);
        run(title, memory_as_claimed, &features[i], NULL, 0);
    }
    for (size_t c = 0; c < COUNT(surroundings); c++) {
        const int container = surroundings[c].id == F_vec || surroundings[c].id == F_map;
        for (int i = 0; i < FEATURES; i++) {
            if (!chosen(only, surroundings[c].id, (feature_id_t)i)) continue;
            if (container && features[i].value == NOTHING) continue;
            (void)snprintf(title, sizeof title, "%s inside %s", features[i].name, features[surroundings[c].id].name);
            run(title, surroundings[c].test, &features[i], NULL, 1);
        }
    }
}

static const feature_t *left, *right;
static const char *take_turns(const feature_t *last) {
    state_t a, b;
    const char *why = start(left, &a, 0);
    memset(&b, 0, sizeof b);
    if (!why) why = start(right, &b, 0);
    for (int i = 0; i < ROUNDS && !why; i++) {
        why = work(left, &a, 1);
        if (!why) why = work(right, &b, 1);
    }
    if (!why) why = left->steps->check(&a);
    if (!why) why = right->steps->check(&b);
    if (last == left) { right->steps->end(&b); left->steps->end(&a); }
    else              { left->steps->end(&a); right->steps->end(&b); }
    return why;
}
static const char *beside(const feature_t *unused) {
    const char *why = take_turns(left);
    sc_arena_t  arena;
    sc_pool_t   pool;
    (void)unused;
    if (why) return why;
    if (sc_arena_init(&arena, 256) != 0) return no_memory;
    SC_WITH_ARENA(&arena) { why = take_turns(right); }
    sc_arena_destroy(&arena);
    if (!why) SC_WITH_STACK(512) { why = take_turns(left); }
    if (why || sc_pool_init(&pool, 48, 16) != 0) return why;
    SC_WITH_POOL(&pool) { why = take_turns(right); }
    sc_pool_destroy(&pool);
    return why;
}
static void run_beside(const char *only) {
    char title[80];
    for (int a = 0; a < FEATURES; a++)
        for (int b = a; b < FEATURES; b++) {
            if (!chosen(only, (feature_id_t)a, (feature_id_t)b)) continue;
            left  = &features[a];
            right = &features[b];
            (void)snprintf(title, sizeof title, "%s beside %s", left->name, right->name);
            run(title, beside, NULL, NULL, 1);
        }
}

static const pair_t *current_pair;
static const char *in_every_scope(void) {
    const char *why = current_pair->test();
    sc_arena_t  arena;
    sc_pool_t   pool;
    if (why || (current_pair->flags & HEAP_ONLY)) return why;
    if (sc_arena_init(&arena, 256) != 0) return no_memory;
    SC_WITH_ARENA(&arena) { why = current_pair->test(); }
    sc_arena_destroy(&arena);
    if (!why) SC_WITH_STACK(512) { why = current_pair->test(); }
    if (why || sc_pool_init(&pool, 64, 16) != 0) return why;
    SC_WITH_POOL(&pool) { why = current_pair->test(); }
    sc_pool_destroy(&pool);
    return why;
}
static void run_through(const char *only) {
    char title[80];
    for (size_t f = 0; f < COUNT(pair_files); f++)
        for (const pair_t *p = pair_files[f]; p->test; p++) {
            if (!chosen(only, p->a, p->b)) continue;
            current_pair = p;
            (void)snprintf(title, sizeof title, "%s through %s", features[p->a].name, features[p->b].name);
            if (find_pair(p->a, p->b) != p) { failures++; printf("[FAIL] %s is there twice\n", title); }
            run(title, NULL, NULL, in_every_scope, 1);
        }
}

/* ======================================================================
 * The page
 * ====================================================================== */
static const char *const symbols[] = { "\xC2\xB7", "\xE2\x97\x8F", "\xE2\x97\x90" };      /* dot, full and half circle */

/* All pairs with the same note. */
static void print_rule(const char *note, feature_id_t a, feature_id_t b) {
    int names = 0;
    printf("| ");
    for (int x = (int)a; x < FEATURES; x++)
        for (int y = x; y < FEATURES; y++) {
            verdict_t v = rate((feature_id_t)x, (feature_id_t)y);
            if (!v.note || strcmp(v.note, note) != 0 || (x == (int)a && y < (int)b)) continue;
            printf("%s%s\xC2\xA0\xC3\x97\xC2\xA0%s", names++ ? "<br>" : "", features[x].title, features[y].title);
        }
    printf(" | %s |\n", note);
}
static int first_with_note(const char *note, feature_id_t a, feature_id_t b) {
    for (int x = 0; x <= (int)a; x++)
        for (int y = x; y < (x == (int)a ? (int)b : (int)FEATURES); y++) {
            verdict_t v = rate((feature_id_t)x, (feature_id_t)y);
            if (v.note && strcmp(v.note, note) == 0) return 0;
        }
    return 1;
}
static void print_notes(rating_t rating) {
    for (int a = 0; a < FEATURES; a++)
        for (int b = a; b < FEATURES; b++) {
            verdict_t v = rate((feature_id_t)a, (feature_id_t)b);
            if (v.rating == rating && v.note && first_with_note(v.note, (feature_id_t)a, (feature_id_t)b))
                print_rule(v.note, (feature_id_t)a, (feature_id_t)b);
        }
}

static void print_page(void) {
    int totals[3] = { 0 };
    for (int a = 0; a < FEATURES; a++)
        for (int b = a; b < FEATURES; b++) totals[rate((feature_id_t)a, (feature_id_t)b).rating]++;
    printf("%s **%d** pairs can be used through each other, %s **%d** can if you follow a rule, and\n"
           "%s **%d** have nothing to do with each other.\n\n",
           symbols[GOOD], totals[GOOD], symbols[CARE], totals[CARE], symbols[APART], totals[APART]);

    printf("| |");
    for (int a = 0; a < FEATURES; a++) printf(" %d |", a + 1);
    printf("\n|---|");
    for (int a = 0; a < FEATURES; a++) printf(":-:|");
    printf("\n");
    for (int a = 0; a < FEATURES; a++) {
        printf("| %d\xC2\xA0[%s](%s) |", a + 1, features[a].title, features[a].page);
        for (int b = 0; b < FEATURES; b++) printf(" %s |", symbols[rate((feature_id_t)a, (feature_id_t)b).rating]);
        printf("\n");
    }
    printf("\n## Rules to follow %s\n\n| Together | Rule |\n|---|---|\n", symbols[CARE]);
    print_notes(CARE);
    printf("\n## What you can build %s\n\n| Together | |\n|---|---|\n", symbols[GOOD]);
    print_notes(GOOD);
}

int main(int argc, char **argv) {
    const char *only = argc > 2 ? argv[2] : NULL;
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);      /* no dialogs */
#  ifdef _MSC_VER
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#  endif
#endif
    if (argc < 2) { fprintf(stderr, "which part? inside, beside, through or page\n"); return 2; }
    section = argv[1];
    if (strcmp(section, "page") == 0) { print_page(); return 0; }

    SC_FREE(SC_ALLOC(1));           /* the sentinel keeps its table once created */
    sc_set_panic_handler(on_panic);
    if (new_log() != 0) { printf("there is no log\n"); return 1; }
#ifdef SC_MEMVIZ
    if (sc_memviz_start(20000) != 0) { printf("nothing can be recorded\n"); return 1; }
#endif
    uint64_t started = sc_clock_ms();
    if      (strcmp(section, "inside") == 0)  run_inside(only);
    else if (strcmp(section, "beside") == 0)  run_beside(only);
    else if (strcmp(section, "through") == 0) run_through(only);
    else return 2;
#ifdef SC_MEMVIZ
    char page[48];
    if (sc_memviz_write_html(test_path(page, sizeof page, "map", 0)) != 0) { failures++; printf("[FAIL] the memory map\n"); }
    (void)remove(page);
    sc_memviz_close();
#endif
    end_log();
    printf("%d test(s), %d failed, and out of memory in %d more runs, %.1f s\n", tests, failures, refused,
           (double)(sc_clock_ms() - started) / 1000);
    return failures || !tests ? EXIT_FAILURE : EXIT_SUCCESS;
}
