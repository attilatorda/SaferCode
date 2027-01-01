#include "sc_test.h"
#include "sc_platform.h"
#include "sc_sync.h"

TEST(size_add_detects_overflow) {
    size_t r = 7;
    ASSERT_INT(0, sc_size_add(2, 3, &r));
    ASSERT_INT(5, r);
    ASSERT_INT(0, sc_size_add(SIZE_MAX - 1, 1, &r));
    ASSERT(r == SIZE_MAX);
    r = 7;
    ASSERT_INT(-1, sc_size_add(SIZE_MAX, 1, &r));
    ASSERT_INT(7, r);
    PASS();
}
TEST(size_mul_detects_overflow) {
    size_t r = 7;
    ASSERT_INT(0, sc_size_mul(6, 7, &r));
    ASSERT_INT(42, r);
    ASSERT_INT(0, sc_size_mul(SIZE_MAX, 0, &r));
    ASSERT_INT(0, r);
    ASSERT_INT(0, sc_size_mul(0, SIZE_MAX, &r));
    ASSERT_INT(0, r);
    r = 7;
    ASSERT_INT(-1, sc_size_mul(SIZE_MAX / 2 + 1, 2, &r));
    ASSERT_INT(7, r);
    PASS();
}
TEST(capacity_growth) {
    ASSERT_INT(64, _sc_grow_capacity(0, 1, 64));
    ASSERT_INT(128, _sc_grow_capacity(64, 65, 64));
    ASSERT_INT(64, _sc_grow_capacity(64, 10, 64));
    ASSERT(_sc_grow_capacity(64, SIZE_MAX, 64) == SIZE_MAX);
    PASS();
}

enum { THREADS = 8, ROUNDS = 20000 };
static volatile int32_t atomic_counter;
static int              locked_counter;
static _sc_mutex_t      counter_lock = _SC_MUTEX_INIT;

static void count_up(void *unused) {
    (void)unused;
    for (int i = 0; i < ROUNDS; i++) {
        (void)_sc_atomic_add_i32(&atomic_counter, 1);
        _sc_mutex_lock(&counter_lock);
        locked_counter++;
        _sc_mutex_unlock(&counter_lock);
    }
}
TEST(atomics_and_mutex_under_contention) {
    _sc_os_thread_t t[THREADS];
    atomic_counter = 0;
    locked_counter = 0;
    for (int i = 0; i < THREADS; i++) ASSERT_INT(0, _sc_thread_start(&t[i], count_up, NULL));
    for (int i = 0; i < THREADS; i++) _sc_thread_join(t[i]);
    ASSERT_INT(THREADS * ROUNDS, _sc_atomic_load_i32(&atomic_counter));
    ASSERT_INT(THREADS * ROUNDS, locked_counter);
    PASS();
}
TEST(atomic_compare_and_swap) {
    volatile int32_t v = 5;
    ASSERT(!_sc_atomic_cas_i32(&v, 4, 9));
    ASSERT_INT(5, _sc_atomic_load_i32(&v));
    ASSERT(_sc_atomic_cas_i32(&v, 5, 9));
    ASSERT_INT(9, _sc_atomic_load_i32(&v));
    _sc_atomic_store_i32(&v, -3);
    ASSERT_INT(-4, _sc_atomic_add_i32(&v, -1));
    volatile size_t s = 1;
    _sc_atomic_store_size(&s, SIZE_MAX);
    ASSERT(_sc_atomic_load_size(&s) == SIZE_MAX);
    PASS();
}
TEST(condition_wait_times_out) {
    _sc_mutex_t m; _sc_cond_t c;
    _sc_mutex_init(&m);
    _sc_cond_init(&c);
    _sc_mutex_lock(&m);
    ASSERT(_sc_mutex_trylock(&m) != 0);
    ASSERT_INT(1, _sc_cond_wait_ms(&c, &m, 20));
    _sc_mutex_unlock(&m);
    ASSERT_INT(0, _sc_mutex_trylock(&m));
    _sc_mutex_unlock(&m);
    _sc_cond_destroy(&c);
    _sc_mutex_destroy(&m);
    PASS();
}
TEST(thread_start_reports_out_of_memory) {
    _sc_os_thread_t t;
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, _sc_thread_start(&t, count_up, NULL));
    PASS();
}
void platform_suite(void) {
    RUN_TEST(size_add_detects_overflow);
    RUN_TEST(size_mul_detects_overflow);
    RUN_TEST(capacity_growth);
    RUN_TEST(atomics_and_mutex_under_contention);
    RUN_TEST(atomic_compare_and_swap);
    RUN_TEST(condition_wait_times_out);
    RUN_TEST(thread_start_reports_out_of_memory);
}
