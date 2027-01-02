#include "sc_test.h"
#include "sc_arena.h"
#include "sc_string_builder.h"
#include "sc_sync.h"

/* The function from the header's introduction: it does not know or care where
 * its memory comes from. */
static char *greet(const char *name) {
    size_t n = strlen(name) + 8;
    char *s = (char*)ALLOC(n);
    if (s) (void)snprintf(s, n, "Hello, %s", name);
    return s;
}

static int inside(const void *p, const sc_arena_t *a) {
    uintptr_t at = (uintptr_t)p, start = (uintptr_t)a->buffer;
    return at >= start && at < start + a->capacity;
}

TEST(alloc_uses_the_heap_by_default) {
    long before = sc_test_live_allocs();
    ASSERT(sc_ctx_current() == sc_heap_allocator());
    char *s = greet("heap");
    ASSERT_STR("Hello, heap", s);
    ASSERT(sc_test_live_allocs() > before);
    ASSERT_INT(12, sc_alloc_size(s));
    FREE(s);
    FREE(NULL);
    ASSERT_INT(0, sc_alloc_size(NULL));
    ASSERT_INT(before, sc_test_live_allocs());
    PASS();
}
TEST(alloc_uses_the_arena_of_the_scope) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 1024));
    long before = sc_test_live_allocs();
    char *s = NULL, *other = NULL;
    SC_WITH_ARENA(&a) {
        ASSERT(sc_ctx_current() == &a.allocator);
        s = greet("arena");
        other = (char*)helper_ctx_alloc(20);   /* compiled in another file */
    }
    ASSERT(sc_ctx_current() == sc_heap_allocator());
    ASSERT_STR("Hello, arena", s);
    ASSERT(inside(s, &a) && inside(other, &a));
    ASSERT_INT(before, sc_test_live_allocs());
    sc_arena_destroy(&a);
    PASS();
}
TEST(alloc_uses_the_stack_of_the_scope) {
    long before = sc_test_live_allocs();
    int ran = 0;
    SC_WITH_STACK(1024) {
        char here;
        char *s = greet("stack");
        ASSERT_STR("Hello, stack", s);
        uintptr_t x = (uintptr_t)s, y = (uintptr_t)&here;
        ASSERT((x > y ? x - y : y - x) < 65536);
        ASSERT_INT(before, sc_test_live_allocs());
        ran++;
    }
    ASSERT_INT(1, ran);
    PASS();
}
TEST(alloc_full_stack_scope_continues_on_the_heap) {
    long before = sc_test_live_allocs();
    SC_WITH_STACK(256) {
        char *first = (char*)ALLOC(100);
        char *big   = (char*)ALLOC(5000);
        ASSERT(first && big);
        memset(first, 'a', 100);
        memset(big, 'b', 5000);
        ASSERT(first[99] == 'a' && big[4999] == 'b');
        ASSERT(sc_test_live_allocs() > before);
    }
    ASSERT_INT(before, sc_test_live_allocs());
    PASS();
}
TEST(alloc_free_follows_the_block_not_the_scope) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 1024));
    long before = sc_test_live_allocs();
    char *on_heap = (char*)ALLOC(10), *in_arena = NULL;
    SC_WITH_ARENA(&a) {
        in_arena = (char*)ALLOC(10);
        helper_ctx_free(on_heap);
        ASSERT_INT(before, sc_test_live_allocs());
    }
    FREE(in_arena);
    ASSERT_INT(0, sc_arena_used(&a));      /* it was the newest block */
    sc_arena_destroy(&a);
    PASS();
}
TEST(alloc_scopes_nest) {
    sc_arena_t a, b;
    ASSERT_INT(0, sc_arena_init(&a, 256));
    ASSERT_INT(0, sc_arena_init(&b, 256));
    SC_WITH_ARENA(&a) {
        SC_WITH_ARENA(&b) {
            void *in_b = ALLOC(8), *in_a = ALLOC_OUTER(8);
            ASSERT(inside(in_b, &b) && inside(in_a, &a));
            SC_WITH_HEAP() {
                void *h = ALLOC(8);
                ASSERT(h && !inside(h, &a) && !inside(h, &b));
                ASSERT(inside(ALLOC_OUTER(8), &b));
                FREE(h);
            }
            ASSERT(inside(ALLOC_OUTER(8), &a));
        }
        ASSERT(inside(ALLOC(8), &a));
        void *h = ALLOC_OUTER(8);          /* nothing outside: the heap */
        ASSERT(h && !inside(h, &a));
        FREE(h);
    }
    sc_arena_destroy(&a);
    sc_arena_destroy(&b);
    PASS();
}
static char *joined(const char *x, const char *y) {
    char *result = NULL;
    SC_WITH_STACK(512) {
        char *g = greet(x), *h = greet(y);
        if (!g || !h) break;
        size_t n = strlen(g) + strlen(h) + 1;
        result = (char*)ALLOC_OUTER(n);
        if (result) (void)snprintf(result, n, "%s%s", g, h);
    }
    return result;
}
TEST(alloc_outer_returns_a_result_from_a_scope) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 256));
    char *s = joined("a", "b");
    ASSERT_STR("Hello, aHello, b", s);
    FREE(s);
    SC_WITH_ARENA(&a) {
        s = joined("c", "d");
        ASSERT(inside(s, &a));
    }
    ASSERT_STR("Hello, cHello, d", s);
    sc_arena_destroy(&a);
    PASS();
}
TEST(alloc_break_and_continue_end_the_scope) {
    long before = sc_test_live_allocs();
    int after = 0;
    for (int i = 0; i < 3; i++) {
        SC_WITH_STACK(64) {
            ASSERT(ALLOC(1000) != NULL);
            if (i == 0) break;
            if (i == 1) continue;
        }
        ASSERT(sc_ctx_current() == sc_heap_allocator());
        ASSERT_INT(before, sc_test_live_allocs());
        after++;
    }
    ASSERT_INT(3, after);
    PASS();
}
#if SC_RAII_SUPPORTED
static int leave_early(int how) {
    SC_WITH_STACK(64) {
        if (!ALLOC(1000)) return -1;
        if (how == 1) return 1;
        if (how == 2) goto out;
    }
    return 0;
out:
    return 2;
}
TEST(alloc_return_and_goto_end_the_scope) {
    long before = sc_test_live_allocs();
    for (int how = 0; how < 3; how++) {
        ASSERT_INT(how, leave_early(how));
        ASSERT(sc_ctx_current() == sc_heap_allocator());
        ASSERT_INT(before, sc_test_live_allocs());
    }
    PASS();
}
#endif
TEST(alloc_calloc_is_zeroed_and_checked) {
    unsigned char dirty[512];
    sc_arena_t a;
    memset(dirty, 0xAA, sizeof dirty);
    sc_arena_init_fixed(&a, dirty, sizeof dirty);
    volatile size_t huge = SIZE_MAX / 2 + 2;
    for (int round = 0; round < 2; round++) {
        SC_WITH_ALLOCATOR(round ? &a.allocator : sc_heap_allocator()) {
            unsigned char *p = (unsigned char*)CALLOC(10, 20);
            ASSERT(p != NULL);
            for (int i = 0; i < 200; i++) ASSERT_INT(0, p[i]);
            FREE(p);
            ASSERT(CALLOC(huge, 2) == NULL);
            ASSERT(CALLOC(2, huge) == NULL);
            ASSERT(ALLOC(SIZE_MAX) == NULL);
            ASSERT(ALLOC(SIZE_MAX - 8) == NULL);
        }
    }
    PASS();
}
TEST(alloc_realloc_stays_with_its_owner) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 128));
    char *h = (char*)REALLOC(NULL, 6), *p = NULL;
    ASSERT(h != NULL);
    memcpy(h, "hello", 6);
    SC_WITH_ARENA(&a) {
        h = (char*)REALLOC(h, 5000);       /* a heap block stays on the heap */
        ASSERT(h && !inside(h, &a));
        p = (char*)REALLOC(NULL, 6);
        ASSERT(inside(p, &a));
        memcpy(p, "world", 6);
    }
    ASSERT_STR("hello", h);
    ASSERT_INT(5000, sc_alloc_size(h));
    ASSERT(REALLOC(h, 0) == NULL);

    ASSERT(REALLOC(p, 50) == p);           /* the newest block grows in place */
    ASSERT(REALLOC(p, 10) == p);
    ASSERT_INT(26, sc_arena_used(&a));
    char *q = (char*)SC_ALLOC_FROM(&a.allocator, 8);
    char *moved = (char*)REALLOC(p, 40);
    ASSERT(q && moved && moved != p);
    ASSERT_STR("world", moved);
    ASSERT(REALLOC(moved, 3000) != NULL);  /* does not fit: a new arena block */
    sc_arena_destroy(&a);
    PASS();
}
TEST(alloc_failed_realloc_keeps_the_block) {
    unsigned char buffer[96];
    sc_arena_t a;
    sc_arena_init_fixed(&a, buffer, sizeof buffer);
    char *p = (char*)SC_ALLOC_FROM(&a.allocator, 4), *h = (char*)ALLOC(4);
    ASSERT(p && h);
    memcpy(p, "abc", 4);
    memcpy(h, "def", 4);
    ASSERT(REALLOC(p, 5000) == NULL);
    ASSERT(REALLOC(h, SIZE_MAX) == NULL);
    sc_test_fail_alloc(0);
    void *none = REALLOC(h, 100000);
    sc_test_fail_alloc(-1);
    ASSERT(none == NULL);
    ASSERT_STR("abc", p);
    ASSERT_STR("def", h);
    FREE(h);
    FREE(p);
    PASS();
}
TEST(alloc_out_of_memory) {
    sc_test_fail_alloc(0);
    void *p = ALLOC(10);
    sc_test_fail_alloc(-1);
    ASSERT(p == NULL);
    SC_WITH_STACK(64) {
        sc_test_fail_alloc(0);
        p = ALLOC(1000);
        sc_test_fail_alloc(-1);
        ASSERT(p == NULL);
        ASSERT(ALLOC(8) != NULL);          /* the small buffer still works */
    }
    PASS();
}
TEST(alloc_memory_is_aligned) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 64));
    for (int round = 0; round < 2; round++) {
        for (size_t n = 1; n < 70; n += 3) {
            void *p = round ? SC_ALLOC_FROM(&a.allocator, n) : ALLOC(n);
            ASSERT(p != NULL);
            ASSERT_INT(0, (uintptr_t)p % (round ? 16 : 2 * sizeof(void*)));
            FREE(p);
        }
    }
    sc_arena_destroy(&a);
    PASS();
}
TEST(alloc_wrong_free_panics) {
    unsigned char buffer[256];
    _Alignas(16) char not_ours[64] = { 0 };
    sc_arena_t a;
    sc_arena_init_fixed(&a, buffer, sizeof buffer);
    char *p = (char*)SC_ALLOC_FROM(&a.allocator, 8);
    char *q = (char*)SC_ALLOC_FROM(&a.allocator, 8);
    ASSERT(p && q);

    sc_test_catch_panics();
    FREE(not_ours + 32);
    ASSERT_INT(1, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), "test_sc_alloc.c");
    FREE(p);
    ASSERT_INT(1, sc_test_panics());
    FREE(p);
    ASSERT_INT(2, sc_test_panics());
    FREE(q + 1);                           /* not the start of a block */
    ASSERT_INT(3, sc_test_panics());
    ASSERT(REALLOC(q + 8, 20) == NULL);
    ASSERT_INT(4, sc_test_panics());
    PASS();
}
/* It used to be missed at one of 65536 addresses. */
TEST(alloc_finds_a_double_free_at_every_address) {
    enum { BLOCKS = 200000 };
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, BLOCKS * 32));
    sc_test_catch_panics();
    for (int i = 0; i < BLOCKS; i++) {
        void *p = SC_ALLOC_FROM(&a.allocator, 0);
        ASSERT(p != NULL && SC_ALLOC_FROM(&a.allocator, 0) != NULL);
        FREE(p);
        FREE(p);
        ASSERT_INT(i + 1, sc_test_panics());
    }
    sc_arena_destroy(&a);
    PASS();
}
TEST(alloc_heap_double_free_ends_the_program) {
    char out[2048];
    ASSERT(sc_test_run_child("context_double_free", out, sizeof out) != 0);
    ASSERT(strstr(out, "survived") == NULL);
    PASS();
}
typedef struct { int uses_heap; int uses_stack; } seen_t;
static void other_thread(void *arg) {
    seen_t *seen = (seen_t*)arg;
    seen->uses_heap = sc_ctx_current() == sc_heap_allocator();
    SC_WITH_STACK(128) { seen->uses_stack = sc_ctx_current() != sc_heap_allocator(); }
}
TEST(alloc_scopes_belong_to_one_thread) {
    seen_t seen = { 0, 0 };
    SC_WITH_STACK(128) {
        sc_allocator_t *mine = sc_ctx_current();
        _sc_os_thread_t t;
        ASSERT_INT(0, _sc_thread_start(&t, other_thread, &seen));
        _sc_thread_join(t);
        ASSERT(sc_ctx_current() == mine);
    }
    ASSERT(seen.uses_heap && seen.uses_stack);
    PASS();
}
TEST(alloc_strings_follow_the_scope) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 1024));
    long before = sc_test_live_allocs();
    SC_WITH_ARENA(&a) {
        SC_String *s = sc_string_from_cstr("text");
        ASSERT(s && inside(s, &a));
        sc_string_builder_t sb;
        sc_sb_init(&sb, 8);
        SC_WITH_HEAP() {                   /* a builder keeps its allocator */
            for (int i = 0; i < 20; i++) sc_sb_append_cstr(&sb, "0123456789");
        }
        SC_String *built = sc_sb_finish(&sb);
        ASSERT(built != NULL);
        ASSERT_INT(200, built->length);
        ASSERT_INT(before, sc_test_live_allocs());
        sc_string_free(built);
        sc_string_free(s);
        int *numbers = NEW_ZERO_ARRAY(int, 10);
        ASSERT(inside(numbers, &a));
    }
    sc_arena_destroy(&a);
    PASS();
}
/* A custom allocator: counts and passes everything on to the heap. */
typedef struct { sc_allocator_t base; int allocs, frees; size_t bytes; } counter_t;
static void *count_alloc(sc_allocator_t *self, size_t size, int zero, const char *file, int line) {
    counter_t *c = (counter_t*)(void*)self;
    c->allocs++; c->bytes += size;
    return sc_heap_allocator()->ops->alloc(sc_heap_allocator(), size, zero, file, line);
}
static void *count_resize(sc_allocator_t *self, void *block, size_t old_size, size_t new_size,
                          const char *file, int line) {
    counter_t *c = (counter_t*)(void*)self;
    c->bytes += new_size - old_size;
    return sc_heap_allocator()->ops->resize(sc_heap_allocator(), block, old_size, new_size, file, line);
}
static void count_release(sc_allocator_t *self, void *block, size_t size, const char *file, int line) {
    counter_t *c = (counter_t*)(void*)self;
    c->frees++; c->bytes -= size;
    sc_heap_allocator()->ops->release(sc_heap_allocator(), block, size, file, line);
}
TEST(alloc_custom_allocator) {
    static const sc_allocator_ops_t ops = { count_alloc, count_resize, count_release };
    counter_t c = { { &ops }, 0, 0, 0 };
    char *s = NULL;
    SC_WITH_ALLOCATOR(&c.base) { s = greet("counter"); }
    ASSERT_STR("Hello, counter", s);
    s = (char*)REALLOC(s, 100);
    ASSERT(s != NULL);
    ASSERT_INT(116, c.bytes);
    FREE(s);
    ASSERT_INT(1, c.allocs);
    ASSERT_INT(1, c.frees);
    ASSERT_INT(0, c.bytes);
    PASS();
}
TEST(alloc_hybrid_arena_resets_to_its_buffer) {
    _Alignas(16) unsigned char buffer[128];
    sc_arena_t a;
    sc_arena_init_hybrid(&a, buffer, sizeof buffer);
    void *first = sc_arena_alloc(&a, 64);
    ASSERT(first == (void*)buffer);
    for (int i = 0; i < 50; i++) ASSERT(sc_arena_alloc(&a, 64) != NULL);
    size_t capacity = sc_arena_capacity(&a), used = sc_arena_used(&a);
    long allocations = sc_test_live_allocs();
    sc_arena_reset(&a);
    ASSERT_INT(0, sc_arena_used(&a));
    ASSERT(sc_arena_alloc(&a, 64) == first);
    for (int i = 0; i < 50; i++) ASSERT(sc_arena_alloc(&a, 64) != NULL);
    ASSERT_INT(used, sc_arena_used(&a));
    ASSERT_INT(capacity, sc_arena_capacity(&a));
    ASSERT_INT(allocations, sc_test_live_allocs());
    sc_arena_destroy(&a);
    PASS();
}
/* As if a larger buffer could not be allocated. */
TEST(alloc_hybrid_arena_without_a_buffer) {
    sc_arena_t a;
    sc_arena_init_hybrid(&a, NULL, 4096);
    ASSERT_INT(0, sc_arena_capacity(&a));
    void *first = sc_arena_alloc(&a, 100);
    ASSERT(first != NULL);
    for (int i = 0; i < 50; i++) ASSERT(sc_arena_alloc(&a, 64) != NULL);
    sc_arena_reset(&a);
    ASSERT_INT(0, sc_arena_used(&a));
    ASSERT(sc_arena_alloc(&a, 100) == first);
    sc_arena_destroy(&a);
    ASSERT(sc_arena_alloc(&a, 8) == NULL);                 /* and not a leak */
    PASS();
}
void alloc_suite(void) {
    RUN_TEST(alloc_uses_the_heap_by_default);
    RUN_TEST(alloc_uses_the_arena_of_the_scope);
    RUN_TEST(alloc_uses_the_stack_of_the_scope);
    RUN_TEST(alloc_full_stack_scope_continues_on_the_heap);
    RUN_TEST(alloc_free_follows_the_block_not_the_scope);
    RUN_TEST(alloc_scopes_nest);
    RUN_TEST(alloc_outer_returns_a_result_from_a_scope);
    RUN_TEST(alloc_break_and_continue_end_the_scope);
#if SC_RAII_SUPPORTED
    RUN_TEST(alloc_return_and_goto_end_the_scope);
#endif
    RUN_TEST(alloc_calloc_is_zeroed_and_checked);
    RUN_TEST(alloc_realloc_stays_with_its_owner);
    RUN_TEST(alloc_failed_realloc_keeps_the_block);
    RUN_TEST(alloc_out_of_memory);
    RUN_TEST(alloc_memory_is_aligned);
    RUN_TEST(alloc_wrong_free_panics);
    RUN_TEST(alloc_finds_a_double_free_at_every_address);
    RUN_TEST(alloc_heap_double_free_ends_the_program);
    RUN_TEST(alloc_scopes_belong_to_one_thread);
    RUN_TEST(alloc_strings_follow_the_scope);
    RUN_TEST(alloc_custom_allocator);
    RUN_TEST(alloc_hybrid_arena_resets_to_its_buffer);
    RUN_TEST(alloc_hybrid_arena_without_a_buffer);
}
