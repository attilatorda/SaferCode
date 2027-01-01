#include "sc_test.h"
#include "sc_arena.h"
#include "sc_pool.h"

typedef struct node { struct node *next; double value; char tag; } node_t;

TEST(pool_alloc_and_free) {
    sc_pool_t pool;
    node_t *n[10];
    ASSERT_INT(0, SC_POOL_INIT(&pool, node_t, 4));
    ASSERT_INT(0, sc_pool_capacity(&pool));
    for (int i = 0; i < 10; i++) {
        n[i] = (node_t*)sc_pool_alloc(&pool);
        ASSERT(n[i]); ASSERT_INT(0, (uintptr_t)n[i] % sizeof(double));
        n[i]->value = i; n[i]->tag = 'x';
    }
    ASSERT_INT(10, sc_pool_live(&pool)); ASSERT_INT(12, sc_pool_capacity(&pool));
    for (int i = 0; i < 10; i++) ASSERT_INT(i, (int)n[i]->value);
    sc_pool_free(&pool, n[3]); sc_pool_free(&pool, n[7]); sc_pool_free(&pool, NULL);
    ASSERT_INT(8, sc_pool_live(&pool));
    ASSERT(sc_pool_alloc(&pool) == n[7]);                  /* the last one freed is used first */
    node_t *zero = (node_t*)sc_pool_calloc(&pool);
    ASSERT(zero == n[3]); ASSERT(zero->next == NULL && zero->tag == 0);
    ASSERT_INT(12, sc_pool_capacity(&pool));
    sc_pool_destroy(&pool);                                /* frees the rest, too */
    ASSERT(sc_pool_alloc(&pool) == NULL); sc_pool_destroy(&pool);
    PASS();
}
TEST(pool_finds_wrong_frees) {
    sc_pool_t pool, other;
    int local = 0;
    void *volatile wrong = &local;       /* the compiler would see the mistake */
    ASSERT_INT(0, SC_POOL_INIT(&pool, node_t, 8)); ASSERT_INT(0, SC_POOL_INIT(&other, node_t, 8));
    node_t *a = (node_t*)sc_pool_alloc(&pool), *b = (node_t*)sc_pool_alloc(&other);
    sc_test_catch_panics();
    sc_pool_free(&pool, a); sc_pool_free(&pool, a);
    ASSERT_INT(1, sc_test_panics()); ASSERT_CONTAINS(sc_test_last_panic(), "already freed");
    ASSERT_CONTAINS(sc_test_last_panic(), "test_sc_pool.c:");
    sc_pool_free(&pool, b); ASSERT_INT(2, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), "not an object of this pool");
    sc_pool_free(&pool, wrong);           ASSERT_INT(3, sc_test_panics());
    sc_pool_free(&other, (char*)b + 8);   ASSERT_INT(4, sc_test_panics());
    sc_pool_free(&other, b + 1);          ASSERT_INT(5, sc_test_panics());   /* never handed out */
    ASSERT_INT(0, sc_pool_live(&pool)); ASSERT_INT(1, sc_pool_live(&other));
    sc_pool_destroy(&pool); sc_pool_destroy(&other);
    PASS();
}
TEST(pool_finds_a_damaged_free_list) {
    sc_pool_t pool;
    ASSERT_INT(0, SC_POOL_INIT(&pool, node_t, 8));
    node_t *a = (node_t*)sc_pool_alloc(&pool);
    sc_pool_free(&pool, a);
    a->next = (node_t*)(uintptr_t)0x1234;                  /* use after free */
    ASSERT(sc_pool_alloc(&pool) == a);
    sc_test_catch_panics();
    ASSERT(sc_pool_alloc(&pool) == NULL);
    ASSERT_INT(1, sc_test_panics()); ASSERT_CONTAINS(sc_test_last_panic(), "free objects is damaged");
    sc_pool_destroy(&pool);
    PASS();
}
TEST(pool_fixed_buffer) {
    static unsigned char buffer[1000];
    sc_pool_t pool;
    long live = sc_test_live_allocs();
    ASSERT_INT(0, sc_pool_init_fixed(&pool, buffer + 1, sizeof buffer - 1, 24));
    size_t room = sc_pool_capacity(&pool), got = 0;
    ASSERT(room > 20 && room < 32);
    for (unsigned char *p; (p = (unsigned char*)sc_pool_alloc(&pool)) != NULL; got++) {
        ASSERT(p > buffer && p + 24 <= buffer + sizeof buffer);
        memset(p, (int)got, 24);
    }
    ASSERT_INT(room, got); ASSERT_INT(live, sc_test_live_allocs());
    sc_pool_destroy(&pool);
    ASSERT_INT(-1, sc_pool_init_fixed(&pool, buffer, 60, 24)); ASSERT(sc_pool_alloc(&pool) == NULL);
    ASSERT_INT(-1, sc_pool_init_fixed(&pool, NULL, 1000, 24)); ASSERT(sc_pool_alloc(&pool) == NULL);
    ASSERT_INT(-1, sc_pool_init_fixed(&pool, buffer, 70, 2000));
    PASS();
}
TEST(pool_wrong_sizes) {
    sc_pool_t pool;
    volatile size_t huge = SIZE_MAX;
    ASSERT_INT(-1, sc_pool_init(&pool, 0, 5)); ASSERT(sc_pool_alloc(&pool) == NULL);
    ASSERT_INT(-1, sc_pool_init(&pool, 5, 0)); ASSERT(sc_pool_alloc(&pool) == NULL);
    ASSERT_INT(-1, sc_pool_init(&pool, huge, 1)); ASSERT_INT(-1, sc_pool_init(NULL, 1, 1));
    ASSERT_INT(0, sc_pool_init(&pool, 64, huge / 8)); ASSERT(sc_pool_alloc(&pool) == NULL);
    ASSERT(sc_pool_alloc(NULL) == NULL); sc_pool_free(NULL, &pool); sc_pool_destroy(NULL);
    ASSERT_INT(0, sc_pool_live(NULL)); ASSERT_INT(0, sc_pool_capacity(NULL));
    PASS();
}
TEST(pool_out_of_memory) {
    sc_pool_t pool;
    ASSERT_INT(0, SC_POOL_INIT(&pool, node_t, 2));
    sc_test_fail_alloc(0); ASSERT(sc_pool_alloc(&pool) == NULL);
    sc_test_fail_alloc(-1);
    ASSERT(sc_pool_alloc(&pool) != NULL);
    sc_pool_destroy(&pool);
    PASS();
}
TEST(pool_as_a_scope) {
    sc_pool_t pool;
    char *small[20], *large = NULL;
    ASSERT_INT(0, sc_pool_init(&pool, 32 + SC_ALLOC_OVERHEAD, 8));
    SC_WITH_POOL(&pool) {
        for (int i = 0; i < 20; i++) { small[i] = (char*)ALLOC(32); ASSERT(small[i]); memset(small[i], i, 32); }
        large = (char*)CALLOC(1, 500); ASSERT(large); ASSERT_INT(0, large[499]);
    }
    ASSERT_INT(20, sc_pool_live(&pool));
    small[0] = (char*)REALLOC(small[0], 10);  ASSERT_INT(20, sc_pool_live(&pool));       /* stays */
    small[1] = (char*)REALLOC(small[1], 400); ASSERT(small[1]); ASSERT_INT(1, small[1][31]);
    ASSERT_INT(19, sc_pool_live(&pool));                                               /* moved out */
    small[1] = (char*)REALLOC(small[1], 20);  ASSERT(small[1]); ASSERT_INT(1, small[1][19]); ASSERT_INT(20, sc_pool_live(&pool));
    large    = (char*)REALLOC(large, 900);    ASSERT(large); ASSERT_INT(0, large[400]);
    for (int i = 0; i < 20; i++) FREE(small[i]);
    FREE(large);
    ASSERT_INT(0, sc_pool_live(&pool));
    sc_pool_destroy(&pool);
    PASS();
}
TEST(pool_in_an_arena) {
    sc_arena_t arena;
    sc_pool_t pool;
    ASSERT_INT(0, sc_arena_init(&arena, 1 << 14));
    long live = sc_test_live_allocs();
    SC_WITH_ARENA(&arena) { ASSERT_INT(0, SC_POOL_INIT(&pool, node_t, 16)); }
    for (int i = 0; i < 64; i++) ASSERT(sc_pool_alloc(&pool));
    ASSERT_INT(live, sc_test_live_allocs());
    sc_pool_destroy(&pool); sc_arena_destroy(&arena);
    PASS();
}
#if SC_RAII_SUPPORTED
static int auto_pool(void) { AUTO_POOL sc_pool_t pool; SC_POOL_INIT(&pool, node_t, 4); return sc_pool_alloc(&pool) != NULL; }
TEST(pool_auto_destroy) { ASSERT_INT(1, auto_pool()); PASS(); }
#endif
void pool_suite(void) {
    RUN_TEST(pool_alloc_and_free);
    RUN_TEST(pool_finds_wrong_frees);
    RUN_TEST(pool_finds_a_damaged_free_list);
    RUN_TEST(pool_fixed_buffer);
    RUN_TEST(pool_wrong_sizes);
    RUN_TEST(pool_out_of_memory);
    RUN_TEST(pool_as_a_scope);
    RUN_TEST(pool_in_an_arena);
#if SC_RAII_SUPPORTED
    RUN_TEST(pool_auto_destroy);
#endif
}
