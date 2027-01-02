#include "sc_test.h"
#include "sc_reftracker.h"
#include "sc_sync.h"

typedef struct { int value; } object_t;

TEST(reftracker_clear_nulls_registered_pointers) {
    object_t object = { 42 };
    object_t *a = &object, *b = &object, *untracked = &object;
    sc_reftracker_t rt;
    ASSERT_INT(0, sc_reftracker_init(&rt));
    ASSERT_INT(0, sc_reftracker_add(&rt, (void**)&a));
    ASSERT_INT(0, sc_reftracker_add(&rt, (void**)&b));
    ASSERT_INT(42, a->value);
    sc_reftracker_clear(&rt);
    ASSERT(a == NULL);
    ASSERT(b == NULL);
    ASSERT(untracked == &object);
    ASSERT_INT(0, rt.count);
    sc_reftracker_free(&rt);
    PASS();
}
TEST(reftracker_remove_keeps_the_pointer) {
    object_t object = { 1 };
    object_t *a = &object, *b = &object, *c = &object;
    sc_reftracker_t rt;
    ASSERT_INT(0, sc_reftracker_init(&rt));
    sc_reftracker_add(&rt, (void**)&a);
    sc_reftracker_add(&rt, (void**)&b);
    sc_reftracker_remove(&rt, (void**)&a);
    sc_reftracker_remove(&rt, (void**)&c);   /* never added */
    ASSERT_INT(1, rt.count);
    sc_reftracker_clear(&rt);
    ASSERT(a == &object && b == NULL && c == &object);
    sc_reftracker_free(&rt);
    PASS();
}
TEST(reftracker_duplicates_count_once) {
    int x = 0, *p = &x;
    sc_reftracker_t rt;
    ASSERT_INT(0, sc_reftracker_init(&rt));
    for (int i = 0; i < 20; i++) ASSERT_INT(0, sc_reftracker_add(&rt, (void**)&p));
    ASSERT_INT(1, rt.count);
    sc_reftracker_remove(&rt, (void**)&p);
    sc_reftracker_clear(&rt);
    ASSERT(p == &x);
    sc_reftracker_free(&rt);
    PASS();
}
TEST(reftracker_grows) {
    enum { N = 500 };
    int x = 0;
    static int *p[N];
    sc_reftracker_t rt;
    ASSERT_INT(0, sc_reftracker_init(&rt));
    for (int i = 0; i < N; i++) { p[i] = &x; ASSERT_INT(0, sc_reftracker_add(&rt, (void**)&p[i])); }
    ASSERT_INT(N, rt.count);
    sc_reftracker_clear(&rt);
    for (int i = 0; i < N; i++) ASSERT(p[i] == NULL);
    sc_reftracker_free(&rt);
    PASS();
}
TEST(reftracker_out_of_memory) {
    int x = 0, *p[SC_REF_INITIAL_CAPACITY + 1];
    sc_reftracker_t rt;
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_reftracker_init(&rt));
    ASSERT_INT(0, rt.capacity);
    sc_reftracker_free(&rt);
    ASSERT_INT(0, sc_reftracker_init(&rt));
    for (int i = 0; i <= SC_REF_INITIAL_CAPACITY; i++) {
        p[i] = &x;
        if (i == SC_REF_INITIAL_CAPACITY) sc_test_fail_alloc(0);
        ASSERT_INT(i == SC_REF_INITIAL_CAPACITY ? -1 : 0, sc_reftracker_add(&rt, (void**)&p[i]));
    }
    sc_reftracker_clear(&rt);
    ASSERT(p[0] == NULL && p[SC_REF_INITIAL_CAPACITY] == &x);
    sc_reftracker_free(&rt);
    PASS();
}
TEST(reftracker_null_arguments) {
    sc_reftracker_t rt;
    ASSERT_INT(-1, sc_reftracker_init(NULL));
    ASSERT_INT(0, sc_reftracker_init(&rt));
    ASSERT_INT(-1, sc_reftracker_add(&rt, NULL));
    ASSERT_INT(-1, sc_reftracker_add(NULL, NULL));
    sc_reftracker_remove(NULL, NULL);
    sc_reftracker_clear(NULL);
    sc_reftracker_dump(NULL);
    sc_reftracker_dump(&rt);
    sc_reftracker_free(NULL);
    sc_reftracker_free(&rt);
    PASS();
}
#ifdef SC_REF_THREAD_SAFE
static sc_reftracker_t shared;
static void add_and_remove(void *unused) {
    int x = 0, *p[10];
    (void)unused;
    for (int round = 0; round < 500; round++) {
        for (int i = 0; i < 10; i++) { p[i] = &x; (void)sc_reftracker_add(&shared, (void**)&p[i]); }
        for (int i = 0; i < 10; i++) sc_reftracker_remove(&shared, (void**)&p[i]);
    }
}
TEST(reftracker_threads) {
    _sc_os_thread_t t[6];
    ASSERT_INT(0, sc_reftracker_init(&shared));
    for (int i = 0; i < 6; i++) ASSERT_INT(0, _sc_thread_start(&t[i], add_and_remove, NULL));
    for (int i = 0; i < 3; i++) sc_reftracker_dump(&shared);
    for (int i = 0; i < 6; i++) _sc_thread_join(t[i]);
    ASSERT_INT(0, shared.count);
    sc_reftracker_free(&shared);
    PASS();
}
#endif
void reftracker_suite(void) {
    RUN_TEST(reftracker_clear_nulls_registered_pointers);
    RUN_TEST(reftracker_remove_keeps_the_pointer);
    RUN_TEST(reftracker_duplicates_count_once);
    RUN_TEST(reftracker_grows);
    RUN_TEST(reftracker_out_of_memory);
    RUN_TEST(reftracker_null_arguments);
#ifdef SC_REF_THREAD_SAFE
    RUN_TEST(reftracker_threads);
#endif
}
