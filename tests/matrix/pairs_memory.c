/* Scopes, clean-up, shared objects and trackers, together with other features. */
#include "matrix.h"

/* ---- scopes ---------------------------------------------------------------- */
static const char *alloc_arena(void) {
    const char *why = NULL;
    char       *heap = NULL, *inside = NULL;
    sc_arena_t  arena;
    memset(&arena, 0, sizeof arena);
    SC_WITH_HEAP() { heap = sc_cstr_concat("on the ", NULL); }
    NEED(heap && sc_arena_init(&arena, 256) == 0);
    SC_WITH_ARENA(&arena) {
        inside = sc_cstr_concat(heap, "arena");
        if (sc_cstr_append(&heap, "heap") != 0) inside = NULL;       /* stays on the heap */
    }
    NEED(inside);
    CHECK(strcmp(inside, "on the arena") == 0);
    sc_arena_reset(&arena);
    CHECK(strcmp(heap, "on the heap") == 0);
out:
    FREE(heap);
    sc_arena_destroy(&arena);
    return why;
}

static const char *arena_arena(void) {
    const char *why = NULL;
    char       *result = NULL;
    sc_arena_t  outer, inner;
    memset(&inner, 0, sizeof inner);
    NEED(sc_arena_init(&outer, 64) == 0 && sc_arena_init(&inner, 64) == 0);
    SC_WITH_ARENA(&outer) {
        SC_WITH_ARENA(&inner) {
            char *draft = sc_cstr_concat("a ", "draft");
            result = draft ? ALLOC_OUTER(strlen(draft) + 1) : NULL;
            if (result) strcpy(result, draft);
        }
    }
    sc_arena_destroy(&inner);
    NEED(result);
    CHECK(strcmp(result, "a draft") == 0 && sc_arena_used(&outer) > 0);
out:
    sc_arena_destroy(&inner);
    sc_arena_destroy(&outer);
    return why;
}

static const char *arena_stack(void) {
    const char *why = NULL;
    SC_String  *result = NULL;
    sc_arena_t  arena;
    NEED(sc_arena_init(&arena, 256) == 0);
    long before = sc_test_requests();
    SC_WITH_ARENA(&arena) {
        SC_WITH_STACK(1024) {
            sc_string_builder_t sb;
            sc_sb_init(&sb, 0);
            for (int i = 0; i < 5; i++) (void)sc_sb_append_printf(&sb, "%d ", i);
            SC_String *draft = sc_sb_finish(&sb);
            result = draft ? sc_arena_string_dup(&arena, draft) : NULL;
        }
    }
    CHECK(sc_test_requests() == before);               /* neither of them asked the heap */
    CHECK(result && sc_view_equal(sc_view_of(result), SC_VIEW("0 1 2 3 4 ")));
out:
    sc_arena_destroy(&arena);
    return why;
}

static int depth(int levels) {
    int found = 0;
    SC_WITH_STACK(64) {                                /* too small: goes on on the heap */
        char *text = ALLOC(100);
        if (!text) break;
        text[99] = (char)levels;
        found = levels > 0 ? depth(levels - 1) + 1 : 1;
        if (text[99] != (char)levels) found = -1000;
    }
    return found;
}
static const char *stack_stack(void) {
    const char *why = NULL;
    NEED(depth(5) == 6);
out:
    return why;
}

static const char *arena_pool(void) {
    const char *why = NULL;
    item_t     *items[20];
    sc_arena_t  arena;
    sc_pool_t   pool;
    int         ok = 0;
    NEED(sc_arena_init(&arena, 4096) == 0);
    long before = sc_test_requests();
    SC_WITH_ARENA(&arena) { ok = SC_POOL_INIT(&pool, item_t, 10); }
    CHECK(ok == 0);
    for (int i = 0; i < 20; i++) { items[i] = sc_pool_calloc(&pool); CHECK(items[i]); }
    for (int i = 0; i < 20; i += 2) sc_pool_free(&pool, items[i]);
    CHECK(sc_pool_live(&pool) == 10 && sc_test_requests() == before);
out:
    sc_arena_destroy(&arena);                          /* the slabs go with it */
    return why;
}

/* ---- scopes and clean-up ------------------------------------------------------ */
/* With MSVC, SC_LEAVE would go to SC_FINALLY at once, but the scope would stay open. */
#if !SC_COMPILER_MSVC
#  define LEAVES_ONLY(name, scope) \
    static int name(void) { \
        int after = 0; \
        SC_SCOPE { \
            scope { SC_LEAVE; } \
            after = 1; \
        } SC_FINALLY { } \
        return after; \
    }
#else
#  define LEAVES_ONLY(name, scope) static int name(void) { return 1; }
#endif
static sc_arena_t spare;
static sc_pool_t  spare_pool;
static sc_mutex_t spare_lock = SC_MUTEX_INIT;
LEAVES_ONLY(leave_arena, SC_WITH_ARENA(&spare))
LEAVES_ONLY(leave_stack, SC_WITH_STACK(64))
LEAVES_ONLY(leave_pool,  SC_WITH_POOL(&spare_pool))
LEAVES_ONLY(leave_lock,  SC_WITH_LOCK(&spare_lock))
static const char *scopes_cleanup(void) {
    const char *why = NULL;
    const sc_allocator_t *before = sc_ctx_current();
    CHECK(leave_arena() && leave_stack() && leave_pool());
    CHECK(leave_lock() && !sc_mutex_held(&spare_lock));
    CHECK(sc_ctx_current() == before);
    /* The other way round is fine: the whole SC_SCOPE inside of the scope. */
    int cleaned = 0;
    SC_WITH_STACK(64) {
        SC_SCOPE { SC_LEAVE; } SC_FINALLY { cleaned = 1; }
        cleaned += 1;
    }
    CHECK(cleaned == 2);
out:
    return why;
}
static const char *cleanup_cleanup(void) {
    const char *why = NULL;
    int steps = 0;
    SC_SCOPE {
        SC_SCOPE { SC_LEAVE; } SC_FINALLY { steps += 1; }
        steps += 10;
    } SC_FINALLY { steps += 100; }
    CHECK(steps == 111);
out:
    return why;
}

/* ---- destructors in scopes ------------------------------------------------------- */
static _SC_THREAD_LOCAL int destroyed;
static void count_destroyed(void *object) { (void)object; destroyed++; }
typedef struct { SC_EXTENDS(sc_obj); int x; } noisy;
SC_CLASS(noisy, sc_obj, .destruct = count_destroyed);

static const char *destructors_in(sc_allocator_t *allocator) {
    const char *why = NULL;
    int *shared = NULL;
    noisy *object = NULL;
    destroyed = 0;
    SC_WITH_ALLOCATOR(allocator) {
        shared = SC_RC_NEW(int, count_destroyed);
        object = SC_OBJ_NEW(noisy);
    }
    NEED(shared && object);
    sc_rc_release(object);
    CHECK(destroyed == 1);
out:
    return why;
}
static const char *scopes_rc(void) {
    const char *why = NULL;
    sc_arena_t  arena;
    sc_pool_t   pool;
    if (sc_arena_init(&arena, 512) != 0) return no_memory;
    (void)sc_pool_init(&pool, 128, 4);
    why = destructors_in(&arena.allocator);
    sc_arena_reset(&arena);
    if (!why && destroyed != 1) why = "a destructor ran by itself";        /* not for `shared` */
    if (!why) why = destructors_in(&pool.allocator);
    sc_pool_destroy(&pool);
    if (!why && destroyed != 1) why = "a destructor ran by itself";
    sc_arena_destroy(&arena);
    return why;
}

/* ---- threads ------------------------------------------------------------------------ */
typedef struct { char *given, *made; const sc_allocator_t *scope; } trade_t;
static int trade(void *arg) {
    trade_t *t = arg;
    t->scope = sc_ctx_current();                       /* not the one of the other thread */
    FREE(t->given);
    t->made = sc_cstr_concat("made ", "there");
    return 0;
}
static const char *alloc_thread(void) {
    const char *why = NULL;
    trade_t     t = { NULL, NULL, NULL };
    sc_thread_t thread;
    sc_arena_t  arena;
    int         started = -1;
    NEED(sc_arena_init(&arena, 64) == 0 && (t.given = ALLOC(10)) != NULL);
    SC_WITH_ARENA(&arena) { started = sc_thread_start(&thread, trade, &t); }
    if (started != 0) FREE(t.given);
    NEED(started == 0);
    (void)sc_thread_join(&thread, NULL);
    CHECK(t.scope == sc_heap_allocator() && sc_arena_used(&arena) == 0);
    NEED(t.made);
    CHECK(strcmp(t.made, "made there") == 0);
out:
    FREE(t.made);
    sc_arena_destroy(&arena);
    return why;
}

static int read_stack(void *arg) { return *(const char*)arg == 'x'; }
static const char *stack_thread(void) {
    const char *why = NULL;
    int         result = -1;
    SC_WITH_STACK(128) {
        sc_thread_t t;
        char *text = sc_cstr_concat("x", NULL);
        if (!text || sc_thread_start(&t, read_stack, text) != 0) break;
        (void)sc_thread_join(&t, &result);             /* before the scope ends */
    }
    NEED(result != -1);
    CHECK(result == 1);
out:
    return why;
}

/* ---- what the sentinel sees ------------------------------------------------------------ */
static void free_it(void *p) { FREE(p); }
/* Damage between two blocks of an arena or pool: only FREE notices. */
static const char *overflow_in(sc_allocator_t *allocator) {
    const char *why = NULL;
    char *first = NULL, *second = NULL;
    SC_WITH_ALLOCATOR(allocator) { first = ALLOC(16); second = ALLOC(16); }
    NEED(first && second);
    CHECK(second > first && second - first < 100);
    unsigned char *victim = (unsigned char*)second - 1;     /* what ALLOC wrote in front of it */
    *victim ^= 1;
    size_t noticed = sc_sentinel_check_all();
    int    freed   = panics(free_it, second, "not memory from ALLOC");
    *victim ^= 1;
    CHECK(noticed == 0 && freed);
    FREE(second);
    FREE(first);
out:
    return why;
}
static const char *scopes_sentinel(void) {
    const char *why;
    sc_arena_t  arena;
    sc_pool_t   pool;
    _Alignas(16) unsigned char buffer[256];
    if (sc_arena_init(&arena, 256) != 0) return no_memory;
    why = overflow_in(&arena.allocator);
    sc_arena_destroy(&arena);
    sc_arena_init_fixed(&arena, buffer, sizeof buffer);             /* as in a stack scope */
    if (!why) why = overflow_in(&arena.allocator);
    if (why || sc_pool_init(&pool, 32, 4) != 0) return why;
    why = overflow_in(&pool.allocator);
    sc_pool_destroy(&pool);
    return why;
}

static const char *alloc_panic(void) {
    const char *why = NULL;
    _Alignas(16) char foreign[64] = { 0 };
    char *p = ALLOC(40);
    NEED(p);
    CHECK(panics(free_it, foreign + 32, "not memory from ALLOC"));
    CHECK(panics(free_it, p + 16, "not memory from ALLOC"));
out:
    FREE(p);
    return why;
}

typedef struct { sc_pool_t *pool; void *object; } return_t;
static void return_it(void *arg) { return_t *r = arg; sc_pool_free(r->pool, r->object); }
static const char *pool_panic(void) {
    const char *why = NULL;
    sc_pool_t   pool;
    int         foreign = 0;
    CHECK(SC_POOL_INIT(&pool, item_t, 4) == 0);
    return_t r = { &pool, sc_pool_alloc(&pool) };
    NEED(r.object);
    sc_pool_free(&pool, r.object);
    CHECK(panics(return_it, &r, "already freed"));
    r.object = &foreign;
    CHECK(panics(return_it, &r, "not an object of this pool"));
out:
    sc_pool_destroy(&pool);
    return why;
}

static void hurt_and_check(void *p) {
    ((unsigned char*)p)[24] ^= 1;
    (void)sc_sentinel_check_all();
    SC_PANIC("not noticed");
}
static const char *sentinel_panic(void) {
    const char *why = NULL;
    unsigned char *p = SC_ALLOC(48);
    NEED(p);
    memset(p, 0, 48);
    /* With guard pages, writing there would end the program at once. */
#if defined(SC_DEBUG_SENTINEL) && !defined(SC_SENTINEL_GUARD_PAGES)
    CHECK(panics(hurt_and_check, p + 24, "OVERFLOW at block size 48"));
    p[48] ^= 1;
#else
    CHECK(panics(hurt_and_check, p, "not noticed"));
#endif
out:
    SC_FREE(p);
    return why;
}

/* ---- shared objects ------------------------------------------------------------------------ */
typedef struct node { struct node *other; sc_weak_t *parent; } node;
static void node_free(void *n) { sc_rc_release(((node*)n)->other); sc_weak_release(((node*)n)->parent); destroyed++; }
static const char *rc_rc(void) {
    const char *why = NULL;
    node *child = NULL, *parent = SC_RC_NEW(node, node_free);
    destroyed = 0;
    NEED(parent && (child = SC_RC_NEW(node, node_free)) != NULL);
    parent->other = child;                              /* the reference moves into the parent */
    child->parent = sc_rc_weak(parent);                 /* an owner here would be a circle */
    node *up = sc_weak_lock(child->parent);
    CHECK(up == parent);
    sc_rc_release(up);
    sc_rc_release(parent);
    parent = NULL;
    CHECK(destroyed == 2);
out:
    sc_rc_release(parent);
    return why;
}

SC_STRMAP_DEFINE(objects, button*);
static const char *rc_containers(void) {
    const char *why = NULL;
    button    **list = NULL, *b = button_new("one");
    objects_t   by_name = { 0 };
    NEED(b);
    NEED(SC_VEC_PUSH(list, b) == 0);
    (void)sc_rc_retain(b);                              /* now the vector owns one, too */
    NEED(objects_put(&by_name, SC_VIEW("one"), b) == 0);
    (void)sc_rc_retain(b);
    CHECK(sc_rc_count(b) == 3);
out:
    for (uint32_t i = 0; i < by_name.count; i++) sc_rc_release(by_name.entries[i].value);
    objects_free(&by_name);
    SC_VEC_FOREACH(button*, each, list) sc_rc_release(*each);
    SC_VEC_FREE(list);
    if (!why && sc_rc_count(b) != 1) why = "the references were not counted";
    sc_rc_release(b);
    return why;
}

static const char *rc_iface(void) {
    const char *why = NULL;
    button *b = button_new("shape");
    NEED(b);
    shape s = SC_OBJ_AS(b, shape);
    CHECK(sc_rc_count(b) == 1);                         /* the interface is not an owner */
    button *kept = sc_rc_retain(s.self);
    sc_rc_release(b);
    b = kept;
    CHECK(SC_CALL(s, area) == 6);
out:
    sc_rc_release(b);
    return why;
}

/* So whoever gets the interface through a queue needs the object as well. */
typedef struct { shape what; void *owner; } delivery_t;
static const char *iface_queue(void) {
    const char *why = NULL;
    sc_queue_t  queue;
    delivery_t  d;
    memset(&queue, 0, sizeof queue);
    button *b = button_new("shape");
    NEED(b && SC_QUEUE_INIT(&queue, delivery_t, 1) == 0);
    d.what  = SC_OBJ_AS(b, shape);
    d.owner = b;                                        /* our reference goes with it */
    CHECK(sc_queue_push(&queue, &d) == 0);
    b = NULL;
    memset(&d, 0, sizeof d);
    CHECK(sc_queue_pop(&queue, &d) == 0);
    b = d.owner;
    CHECK(SC_CALL(d.what, area) == 6);
out:
    sc_queue_destroy(&queue);
    sc_rc_release(b);
    return why;
}

static const char *rc_view(void) {
    const char *why = NULL;
    button *b = button_new("a label");
    NEED(b);
    sc_view_t word  = sc_view_from(sc_view(b->label), 2);
    button   *owner = sc_rc_retain(b);                  /* for as long as `word` is used */
    sc_rc_release(b);
    b = owner;
    CHECK(sc_view_equal(word, SC_VIEW("label")));
out:
    sc_rc_release(b);
    return why;
}

typedef struct { changed_t on_change; } emitter_t;
static void let_go(void *emitter, int by) { (void)by; sc_rc_release(emitter); }
static const char *rc_signal(void) {
    const char *why = NULL;
    emitter_t  *e = SC_RC_NEW(emitter_t, count_destroyed);
    destroyed = 0;
    NEED(e);
    (void)changed_connect(&e->on_change, let_go, e);    /* gives up the only reference */
    (void)sc_rc_retain(e);
    SC_SIGNAL_EMIT(&e->on_change, 1);
    CHECK(destroyed == 0 && sc_rc_count(e) == 1);
out:
    sc_rc_release(e);
    if (!why && destroyed != 1) why = "the emitter was not destroyed";
    return why;
}

static const char *rc_msg(void) {
    const char *why = NULL;
    sc_msg_queue_t queue;
    grow_t      by = { 1 };
    memset(&queue, 0, sizeof queue);
    noisy *n = SC_OBJ_NEW(noisy);
    destroyed = 0;
    NEED(n && sc_msg_queue_init(&queue, 2) == 0);
    CHECK(SC_MSG_POST(&queue, n, grow, &by) == 0);
    sc_rc_release(n);
    n = NULL;
    CHECK(destroyed == 0);                              /* the queue still needs it */
    CHECK(sc_msg_dispatch(&queue) == 1 && destroyed == 1);
out:
    sc_rc_release(n);
    sc_msg_queue_destroy(&queue);
    return why;
}

typedef struct { int pixels; } texture;
SC_COMPONENT(texture, sc_rc_release);                   /* a reference is the component */
static const char *rc_comp(void) {
    const char *why = NULL;
    widget  *a = SC_OBJ_NEW(widget), *b = SC_OBJ_NEW(widget);
    texture *t = SC_RC_NEW(texture, count_destroyed);
    destroyed = 0;
    NEED(a && b && t);
    NEED(SC_ADD_COMPONENT(a, texture, t) == 0);
    (void)sc_rc_retain(t);
    NEED(SC_ADD_COMPONENT(b, texture, t) == 0);
    (void)sc_rc_retain(t);
    CHECK(SC_GET_COMPONENT(a, texture) == SC_GET_COMPONENT(b, texture) && sc_rc_count(t) == 3);
out:
    sc_rc_release(a);
    sc_rc_release(b);
    sc_rc_release(t);
    if (!why && destroyed != 1) why = "the component was not released";
    return why;
}

static int use_and_release(void *object) {
    for (int i = 0; i < 200; i++) sc_rc_release(sc_rc_retain(object));
    sc_rc_release(object);
    return 0;
}
static const char *rc_thread(void) {
    const char *why = NULL;
    sc_thread_t threads[3];
    counted_t  *shared = SC_RC_NEW(counted_t, NULL);
    NEED(shared);
    for (int i = 0; i < 3; i++) {
        (void)sc_rc_retain(shared);                     /* for the thread */
        if (sc_thread_start(&threads[i], use_and_release, shared) != 0) sc_rc_release(shared);
    }
    for (int i = 0; i < 3; i++) (void)sc_thread_join(&threads[i], NULL);
    CHECK(sc_rc_count(shared) == 1);
out:
    sc_rc_release(shared);
    return why;
}

static void release_it(void *p) { sc_rc_release(p); }
static const char *rc_panic(void) {
    const char *why = NULL;
    _Alignas(16) char foreign[64] = { 0 };
    sc_weak_t *w = NULL;
    int       *p = SC_RC_NEW(int, NULL);
    NEED(p);
    CHECK(panics(release_it, foreign + 32, "not an object from SC_RC_NEW"));
    w = sc_rc_weak(p);
    sc_rc_release(p);
    CHECK(panics(release_it, p, "released more often than retained"));
    p = NULL;
out:
    sc_rc_release(p);
    sc_weak_release(w);
    return why;
}

/* Closing a file can fail, for example because there is no such folder. */
typedef struct { sc_memfile_t file; } document_t;
static void document_free(void *d) { sc_memfile_discard(&((document_t*)d)->file); }
static const char *owners_memfile(void) {
    const char *why = NULL;
    document_t *d = SC_RC_NEW(document_t, document_free);
    NEED(d);
    NEED(sc_memfile_open(&d->file, "no such folder/x.tmp", NULL, SC_MEMFILE_MEMORY_WRITEBACK) == SC_MEMFILE_OPEN_OK);
    NEED(sc_memfile_write("text", 1, 4, &d->file) == 4);
    CHECK(sc_memfile_close(&d->file) == -1);            /* ask here, while you can still react */
    CHECK(sc_memfile_is_open(&d->file) && sc_memfile_size(&d->file) == 4);
out:
    sc_rc_release(d);
    return why;
}

/* ---- pointers that become NULL ----------------------------------------------------------------
 * The destructor of the object clears the tracker, so nothing has to be removed. */
typedef struct { SC_EXTENDS(sc_obj); sc_reftracker_t observers; int health; } enemy;
static int  enemy_construct(void *self) { return sc_reftracker_init(&((enemy*)self)->observers); }
static void enemy_destruct(void *self) {
    sc_reftracker_clear(&((enemy*)self)->observers);
    sc_reftracker_free(&((enemy*)self)->observers);
}
SC_CLASS(enemy, sc_obj, .construct = enemy_construct, .destruct = enemy_destruct);

static const char *reftracker_obj(void) {
    const char *why = NULL;
    enemy *first = NULL, *second = NULL, *e = SC_OBJ_NEW(enemy);
    NEED(e);
    NEED(sc_reftracker_add(&e->observers, (void**)(void*)&first) == 0);   /* sc_check: ignore reftracker-balance */
    first = e;
    NEED(sc_reftracker_add(&e->observers, (void**)(void*)&second) == 0);   /* sc_check: ignore reftracker-balance */
    second = sc_rc_retain(e);
    sc_rc_release(e);
    CHECK(first == e && second == e);                   /* there is still an owner */
    sc_rc_release(second);
    e = NULL;
    CHECK(first == NULL && second == NULL);
out:
    sc_rc_release(e);
    return why;
}

static void hit(void *target, int by) { enemy *e = *(enemy**)target; if (e) e->health -= by; }
static const char *reftracker_signal(void) {
    const char *why = NULL;
    changed_t   on_hit = { 0 };
    enemy      *target = NULL, *e = SC_OBJ_NEW(enemy);
    NEED(e);
    NEED(sc_reftracker_add(&e->observers, (void**)(void*)&target) == 0);   /* sc_check: ignore reftracker-balance */
    target = e;
    (void)changed_connect(&on_hit, hit, &target);       /* the variable, not the object */
    SC_SIGNAL_EMIT(&on_hit, 5);
    CHECK(e->health == -5);
    sc_rc_release(e);
    e = NULL;
    SC_SIGNAL_EMIT(&on_hit, 5);                         /* nobody is there any more */
    CHECK(target == NULL);
out:
    sc_rc_release(e);
    return why;
}

static void tracker_free(void *t) { sc_reftracker_clear(t); sc_reftracker_free(t); FREE(t); }
SC_COMPONENT(sc_reftracker_t, tracker_free);
static const char *reftracker_comp(void) {
    const char *why = NULL;
    widget *seen = NULL, *w = SC_OBJ_NEW(widget);       /* a class that knows nothing of it */
    sc_reftracker_t *t = w ? NEW(sc_reftracker_t) : NULL;
    NEED(t);
    NEED(sc_reftracker_init(t) == 0);
    NEED(SC_ADD_COMPONENT(w, sc_reftracker_t, t) == 0);
    t = NULL;
    NEED(sc_reftracker_add(SC_GET_COMPONENT(w, sc_reftracker_t), (void**)(void*)&seen) == 0);   /* sc_check: ignore reftracker-balance */
    seen = w;
    sc_rc_release(w);
    w = NULL;
    CHECK(seen == NULL);
out:
    if (t) { sc_reftracker_free(t); FREE(t); }
    sc_rc_release(w);
    return why;
}

static const char *reftracker_iface(void) {
    const char *why = NULL;
    sc_reftracker_t tracker;
    memset(&tracker, 0, sizeof tracker);
    button *b = button_new("x");
    NEED(b && sc_reftracker_init(&tracker) == 0);
    shape s = SC_OBJ_AS(b, shape);
    NEED(sc_reftracker_add(&tracker, &s.self) == 0);
    CHECK(s.self && SC_CALL(s, corners) == 4);
    sc_reftracker_clear(&tracker);
    CHECK(s.self == NULL && SC_HAS(s, corners));        /* so ask for s.self first */
out:
    sc_reftracker_free(&tracker);
    sc_rc_release(b);
    return why;
}

static const char *reftracker_containers(void) {
    const char *why = NULL;
    const char **list = NULL;
    sc_reftracker_t tracker;
    memset(&tracker, 0, sizeof tracker);
    NEED(sc_reftracker_init(&tracker) == 0);
    NEED(SC_VEC_RESIZE(list, 4) == 0);                  /* its final length: it will not move */
    for (int i = 0; i < 4; i++) {
        list[i] = "target";
        NEED(sc_reftracker_add(&tracker, (void**)(void*)&list[i]) == 0);
    }
    sc_reftracker_clear(&tracker);
    for (int i = 0; i < 4; i++) CHECK(list[i] == NULL);
out:
    sc_reftracker_free(&tracker);
    SC_VEC_FREE(list);
    return why;
}

#define LEAVES       "Inside of `SC_WITH_...`, `SC_LEAVE` and `break` leave only that block. Put the whole `SC_SCOPE` inside of it, or test a variable after it."
#define DESTRUCTORS  "The memory goes with the scope, but destructors do not run by themselves. Release the objects first."
#define ONE_BLOCK    "The guards are around the whole arena or pool and not around each piece. Damage in between is noticed by `FREE`, not by `sc_sentinel_check_all()`. Use the heap to hunt such a bug."
#define RETAIN       "A container does not count references. Retain what you put in, and release it when you take it out or free the container."
#define NO_OWNER     "An interface value is not an owner. Keep a reference to the object for as long as you use it."
#define SAVE_FIRST   "Closing a file can fail, and clean-up cannot tell you. Call `sc_memfile_close()` yourself and check it; let the clean-up only discard."
#define DO_NOT_TRACK "Elements move when the container grows, and the tracker would write to their old place. Register elements only if the container has its final size."

const pair_t pairs_memory[] = {
    { F_alloc, F_arena, GOOD, "`FREE` and `REALLOC` know where a block came from, whichever scope is open.", alloc_arena, 0 },
    { F_arena, F_arena, GOOD, "Scopes nest. `ALLOC_OUTER` puts a result into the scope around the current one.", arena_arena, 0 },
    { F_arena, F_stack, GOOD, "Draft in a stack scope, keep the result in the arena. Neither of them calls `malloc`.", arena_stack, 0 },
    { F_stack, F_stack, GOOD, "Scopes nest, also in functions that call each other. What does not fit goes to the heap.", stack_stack, 0 },
    { F_arena, F_pool, GOOD, "A pool that is initialised in an arena scope takes its memory from there. Destroying the arena is enough.", arena_pool, 0 },
    { F_arena, F_cleanup, CARE, LEAVES, scopes_cleanup, 0 },
    { F_stack, F_cleanup, CARE, LEAVES, scopes_cleanup, 0 },
    { F_pool, F_cleanup, CARE, LEAVES, scopes_cleanup, 0 },
    { F_cleanup, F_thread, CARE, LEAVES, scopes_cleanup, 0 },
    { F_cleanup, F_cleanup, GOOD, "`SC_SCOPE` blocks nest, and `SC_LEAVE` leaves the inner one.", cleanup_cleanup, 0 },
    { F_arena, F_rc, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_stack, F_rc, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_pool, F_rc, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_arena, F_obj, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_stack, F_obj, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_pool, F_obj, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_arena, F_comp, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_stack, F_comp, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_pool, F_comp, CARE, DESTRUCTORS, scopes_rc, 0 },
    { F_alloc, F_thread, GOOD, "One thread can free what another one has allocated. A new thread starts without a scope.", alloc_thread, HEAP_ONLY },
    { F_arena, F_thread, CARE, "An arena belongs to one thread at a time. A new thread starts without a scope, so give each one an arena of its own.", alloc_thread, HEAP_ONLY },
    { F_stack, F_thread, GOOD, "Another thread may use memory from your stack scope if you join it before the scope ends.", stack_thread, 0 },
    { F_arena, F_sentinel, CARE, ONE_BLOCK, scopes_sentinel, 0 },
    { F_stack, F_sentinel, CARE, ONE_BLOCK, scopes_sentinel, 0 },
    { F_pool, F_sentinel, CARE, ONE_BLOCK, scopes_sentinel, 0 },
    { F_alloc, F_panic, GOOD, "`FREE` of a wrong pointer is a panic, also in release builds.", alloc_panic, 0 },
    { F_pool, F_panic, GOOD, "Freeing twice, or something that is not from the pool, is a panic, also in release builds.", pool_panic, 0 },
    { F_panic, F_sentinel, GOOD, "Damage is a panic that names the line of the allocation. Your panic handler gets it, too.", sentinel_panic, 0 },
    { F_rc, F_rc, CARE, "Two objects that own each other are never freed. Let one of them hold a weak reference.", rc_rc, 0 },
    { F_rc, F_vec, CARE, RETAIN, rc_containers, 0 },
    { F_rc, F_map, CARE, RETAIN, rc_containers, 0 },
    { F_vec, F_obj, CARE, RETAIN, rc_containers, 0 },
    { F_map, F_obj, CARE, RETAIN, rc_containers, 0 },
    { F_rc, F_iface, CARE, NO_OWNER, rc_iface, 0 },
    { F_iface, F_queue, CARE, NO_OWNER, iface_queue, 0 },
    { F_rc, F_view, CARE, "A view does not keep its text. Keep a reference to the object that owns the text.", rc_view, 0 },
    { F_rc, F_signal, CARE, "A listener may release the object that the signal belongs to. Hold a reference while you emit.", rc_signal, 0 },
    { F_rc, F_msg, GOOD, "A message that waits in a queue keeps its receiver alive.", rc_msg, 0 },
    { F_rc, F_comp, GOOD, "Several objects can share one component: `SC_COMPONENT(texture, sc_rc_release)`.", rc_comp, 0 },
    { F_rc, F_thread, GOOD, "Threads may share an object without a lock if each has its own reference. Its content needs one.", rc_thread, HEAP_ONLY },
    { F_rc, F_panic, GOOD, "Releasing too often, or something that is no object, is a panic.", rc_panic, 0 },
    { F_rc, F_memfile, CARE, SAVE_FIRST, owners_memfile, 0 },
    { F_obj, F_memfile, CARE, SAVE_FIRST, owners_memfile, 0 },
    { F_comp, F_memfile, CARE, SAVE_FIRST, owners_memfile, 0 },
    { F_cleanup, F_memfile, CARE, SAVE_FIRST, owners_memfile, 0 },
    { F_reftracker, F_rc, GOOD, "Clear the tracker in the destructor: pointers that are no owners become `NULL` with the last reference.", reftracker_obj, 0 },
    { F_reftracker, F_obj, GOOD, "Clear the tracker in the destructor: pointers that are no owners become `NULL` with the last reference.", reftracker_obj, 0 },
    { F_reftracker, F_signal, GOOD, "Give a listener the address of a tracked pointer. It can then see that its target is gone.", reftracker_signal, 0 },
    { F_reftracker, F_comp, GOOD, "A tracker as a component gives this ability to objects whose class does not know it.", reftracker_comp, 0 },
    { F_reftracker, F_iface, CARE, "`value.self` can be tracked. The functions stay, so test `value.self` before you call one.", reftracker_iface, 0 },
    { F_reftracker, F_vec, CARE, DO_NOT_TRACK, reftracker_containers, 0 },
    { F_reftracker, F_map, CARE, DO_NOT_TRACK, reftracker_containers, 0 },
    { F_alloc, F_alloc, APART, NULL, NULL, 0 }
};
