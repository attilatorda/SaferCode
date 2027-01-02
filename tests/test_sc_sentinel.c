#include "sc_test.h"
#include "sc_raii.h"
#include "sc_sentinel.h"
#include "sc_sync.h"

/* These run with and without SC_DEBUG_SENTINEL. */
TEST(sentinel_realloc_behaves_like_realloc) {
    char *p = (char*)sc_sentinel_realloc(NULL, 4);
    ASSERT(p != NULL);
    memcpy(p, "abc", 4);
    p = (char*)sc_sentinel_realloc(p, 4000);
    ASSERT(p != NULL);
    ASSERT_STR("abc", p);
    p = (char*)sc_sentinel_realloc(p, 2);
    ASSERT(p != NULL && p[0] == 'a' && p[1] == 'b');
    ASSERT(sc_sentinel_realloc(p, 0) == NULL);
    sc_sentinel_free(NULL);
    PASS();
}
TEST(sentinel_zero_allocation_is_zeroed) {
    unsigned char *p = (unsigned char*)SC_ALLOC_ZERO(300);
    ASSERT(p != NULL);
    int sum = 0;
    for (int i = 0; i < 300; i++) sum += p[i];
    SC_FREE(p);
    ASSERT_INT(0, sum);
    PASS();
}

#ifdef SC_DEBUG_SENTINEL

/* Writes the compiler cannot see through. */
static void poke(char *p, ptrdiff_t at) { char *volatile hidden = p; hidden[at] = 1; }

TEST(sentinel_needs_no_start_call) {
    size_t before = sc_sentinel_live_blocks();
    size_t bytes  = sc_sentinel_live_bytes();
    void *p = SC_ALLOC(10);
    ASSERT(p != NULL);
    ASSERT_INT(0, (uintptr_t)p % SC_TEST_ALIGNMENT);
    ASSERT_INT(before + 1, sc_sentinel_live_blocks());
    ASSERT_INT(bytes + 10, sc_sentinel_live_bytes());
    SC_FREE(p);
    ASSERT_INT(before, sc_sentinel_live_blocks());
    ASSERT_INT(bytes, sc_sentinel_live_bytes());
    PASS();
}
TEST(sentinel_free_in_another_file) {
    size_t before = sc_sentinel_live_blocks();
    void *mine = SC_ALLOC(8), *theirs = helper_alloc(8);
    ASSERT(mine && theirs);
    ASSERT_INT(before + 2, sc_sentinel_live_blocks());
    helper_free(mine);
    SC_FREE(theirs);
    ASSERT_INT(before, sc_sentinel_live_blocks());
    PASS();
}
TEST(sentinel_overflow_is_reported_with_its_origin) {
    sc_test_catch_panics();
    char *p = (char*)SC_ALLOC(8);
    poke(p, 8);
    SC_FREE(p);
    ASSERT_INT(1, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), "OVERFLOW at block size 8");
    ASSERT_CONTAINS(sc_test_last_panic(), "test_sc_sentinel.c:");
    PASS();
}
TEST(sentinel_underflow_is_reported) {
    sc_test_catch_panics();
    char *p = (char*)SC_ALLOC(8);
    poke(p, -1);
    SC_FREE(p);
    ASSERT_INT(1, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), " UNDERFLOW at block size 8");
    PASS();
}
TEST(sentinel_last_guard_byte_counts) {
    sc_test_catch_panics();
    char *p = (char*)SC_ALLOC(8);
    poke(p, 8 + SC_SENTINEL_SIZE - 1);
    poke(p, -SC_SENTINEL_SIZE);
    SC_FREE(p);
    ASSERT_CONTAINS(sc_test_last_panic(), "UNDERFLOW and OVERFLOW");
    PASS();
}
TEST(sentinel_check_all_reports_each_block_once) {
    sc_test_catch_panics();
    char *good = (char*)SC_ALLOC(8), *bad = (char*)SC_ALLOC(8);
    ASSERT_INT(0, sc_sentinel_check_all());
    poke(bad, 8);
    ASSERT_INT(1, sc_sentinel_check_all());
    ASSERT_INT(1, sc_sentinel_check_all());
    ASSERT_INT(1, sc_test_panics());
    SC_FREE(good);
    SC_FREE(bad);
    ASSERT_INT(1, sc_test_panics());
    PASS();
}
TEST(sentinel_more_damage_than_one_report_batch) {
    enum { N = 20 };
    sc_test_catch_panics();
    char *p[N];
    for (int i = 0; i < N; i++) { p[i] = (char*)SC_ALLOC(8); poke(p[i], 8); }
    ASSERT_INT(N, sc_sentinel_check_all());
    for (int i = 0; i < N; i++) SC_FREE(p[i]);
    ASSERT_INT(N, sc_test_panics());
    PASS();
}
TEST(sentinel_resize_reports_damage_to_the_old_block) {
    sc_test_catch_panics();
    char *p = (char*)SC_ALLOC(8);
    poke(p, 8);
    p = (char*)SC_REALLOC(p, 100);
    ASSERT(p != NULL);
    ASSERT_INT(1, sc_test_panics());
    SC_FREE(p);
    ASSERT_INT(1, sc_test_panics());
    PASS();
}
TEST(sentinel_invalid_pointers_are_refused) {
    int on_stack = 0;
    sc_test_catch_panics();
    SC_FREE(&on_stack);
    ASSERT_CONTAINS(sc_test_last_panic(), "INVALID FREE");
    ASSERT(SC_REALLOC(&on_stack, 10) == NULL);
    ASSERT_CONTAINS(sc_test_last_panic(), "INVALID REALLOC");
    ASSERT_INT(2, sc_test_panics());
    PASS();
}
TEST(sentinel_double_free_is_reported) {
    sc_test_catch_panics();
    void *p = SC_ALLOC(8);
    SC_FREE(p);
    SC_FREE(p);
    ASSERT_INT(1, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), "double free?");
    PASS();
}
TEST(sentinel_report_mode_does_not_panic) {
    sc_test_catch_panics();
    sc_sentinel_set_mode(SC_SENTINEL_REPORT);
    size_t errors = sc_sentinel_error_count();
    char *p = (char*)SC_ALLOC(8);
    poke(p, 8);
    SC_FREE(p);
    sc_sentinel_set_mode(SC_SENTINEL_PANIC);
    ASSERT_INT(0, sc_test_panics());
    ASSERT_INT(errors + 1, sc_sentinel_error_count());
    PASS();
}
TEST(sentinel_background_thread_finds_damage) {
    sc_test_catch_panics();
    sc_sentinel_start();
    sc_sentinel_start();   /* harmless */
    char *p = (char*)SC_ALLOC(8);
    _sc_mutex_lock(&_sc_sentinel.lock);   /* the checker may be reading it now */
    poke(p, 8);
    _sc_mutex_unlock(&_sc_sentinel.lock);
    for (int i = 0; i < 300 && sc_test_panics() == 0; i++) _sc_sleep_ms(10);
    int found = sc_test_panics();
    sc_sentinel_stop();
    sc_sentinel_stop();    /* harmless */
    SC_FREE(p);
    ASSERT_INT(1, found);
    void *q = SC_ALLOC(8);   /* still works afterwards */
    ASSERT(q != NULL);
    SC_FREE(q);
    PASS();
}
static volatile int32_t enough;
static void start_again_and_again(void *unused) {
    (void)unused;
    while (!_sc_atomic_load_i32(&enough)) sc_sentinel_start();
}
/* A checker that was stopped could miss it if another one was started at once. Then
 * sc_sentinel_stop() waited forever. */
TEST(sentinel_start_while_it_stops) {
    _sc_os_thread_t t;
    enough = 0;
    ASSERT_INT(0, _sc_thread_start(&t, start_again_and_again, NULL));
    for (int i = 0; i < 300; i++) { sc_sentinel_start(); sc_sentinel_stop(); }
    _sc_atomic_store_i32(&enough, 1);
    _sc_thread_join(t);
    sc_sentinel_stop();
    ASSERT_INT(0, _sc_sentinel.running);
    PASS();
}
static volatile int32_t stopped_itself;
static void stop_handler(const char *msg) {
    (void)msg;
    sc_sentinel_stop();
    _sc_atomic_store_i32(&stopped_itself, 1);
}
TEST(sentinel_panic_handler_stops_the_checker) {
    sc_panic_handler_t before = sc_get_panic_handler();
    sc_set_panic_handler(stop_handler);
    stopped_itself = 0;
    char *p = (char*)SC_ALLOC(8);
    poke(p, 8);
    sc_sentinel_start();
    for (int i = 0; i < 300 && !_sc_atomic_load_i32(&stopped_itself); i++) _sc_sleep_ms(10);
    int done = _sc_atomic_load_i32(&stopped_itself);
    sc_set_panic_handler(before);
    ASSERT_INT(1, done);                         /* it did not wait for itself */
    SC_FREE(p);
    sc_sentinel_start();                         /* still works afterwards */
    sc_sentinel_stop();
    PASS();
}
TEST(sentinel_many_live_blocks) {
    enum { N = 5000 };
    static void *p[N];
    size_t before = sc_sentinel_live_blocks();
    for (size_t i = 0; i < N; i++) { p[i] = SC_ALLOC(i % 50); ASSERT(p[i] != NULL); }
    ASSERT_INT(before + N, sc_sentinel_live_blocks());
    ASSERT_INT(0, sc_sentinel_check_all());
    for (size_t i = 0; i < N; i += 2) SC_FREE(p[i]);
    for (size_t i = 1; i < N; i += 2) SC_FREE(p[i]);
    ASSERT_INT(before, sc_sentinel_live_blocks());
    PASS();
}
TEST(sentinel_allocation_failures_are_clean) {
    for (int i = 0; i < 2; i++) {
        sc_test_fail_alloc(i);
        ASSERT(SC_ALLOC(8) == NULL);
        ASSERT(sc_test_alloc_failed());
    }
    sc_test_fail_alloc(-1);
    char *p = (char*)SC_ALLOC(4);
    ASSERT(p != NULL);
    memcpy(p, "abc", 4);
    sc_test_fail_alloc(0);
    ASSERT(SC_REALLOC(p, 100) == NULL);
    ASSERT_STR("abc", p);   /* the old block must survive */
    SC_FREE(p);
    ASSERT(SC_ALLOC(SIZE_MAX - 8) == NULL);
    PASS();
}

enum { THREADS = 8, SLOTS = 64 };
static void *volatile slots[SLOTS];
static _sc_mutex_t    slots_lock = _SC_MUTEX_INIT;
static void churn(void *seed) {
    unsigned x = (unsigned)(uintptr_t)seed * 2654435761u + 1u;
    for (int i = 0; i < 4000; i++) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        void *fresh = SC_ALLOC(x % 200);
        if (fresh) memset(fresh, 0x5A, x % 200);
        _sc_mutex_lock(&slots_lock);
        void *old = slots[x % SLOTS];
        slots[x % SLOTS] = fresh;
        _sc_mutex_unlock(&slots_lock);
        SC_FREE(old);   /* usually allocated by another thread */
    }
}
TEST(sentinel_threads_share_blocks) {
    _sc_os_thread_t t[THREADS];
    sc_test_catch_panics();
    sc_sentinel_start();
    for (int i = 0; i < THREADS; i++)
        ASSERT_INT(0, _sc_thread_start(&t[i], churn, (void*)(uintptr_t)(i + 1)));
    for (int i = 0; i < THREADS; i++) _sc_thread_join(t[i]);
    sc_sentinel_stop();
    for (int i = 0; i < SLOTS; i++) { SC_FREE(slots[i]); slots[i] = NULL; }
    ASSERT_INT(0, sc_test_panics());
    PASS();
}
static char out[2048];
TEST(sentinel_default_is_to_abort) {
    ASSERT(sc_test_run_child("overflow", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "OVERFLOW");
    ASSERT(strstr(out, "survived") == NULL);
    ASSERT(sc_test_run_child("double_free", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "INVALID FREE");
    ASSERT(strstr(out, "survived") == NULL);
    PASS();
}

#else

TEST(sentinel_disabled_is_plain_malloc) {
    sc_sentinel_start();
    void *p = SC_ALLOC(8);
    ASSERT(p != NULL);
    ASSERT_INT(0, sc_sentinel_live_blocks());
    ASSERT_INT(0, sc_sentinel_live_bytes());
    ASSERT_INT(0, sc_sentinel_error_count());
    ASSERT_INT(0, sc_sentinel_check_all());
    sc_sentinel_set_mode(SC_SENTINEL_REPORT);
    sc_sentinel_stop();
    helper_free(p);
    PASS();
}

#endif
TEST(sentinel_reports_leaks_at_exit) {
    char text[2048];
    ASSERT_INT(0, sc_test_run_child("leak", text, sizeof text));
#ifdef SC_DEBUG_SENTINEL
    const char *first = strstr(text, "LEAK of 100 bytes, allocated at "), *second = strstr(text, "LEAK of 23 bytes, allocated at ");
    ASSERT(first && second && first < second);
    ASSERT_CONTAINS(first, "test_children.c:");
    ASSERT_CONTAINS(text, "2 blocks with 123 bytes were not freed");
    ASSERT(!strstr(second + 10, "LEAK"));         /* registered twice, reported once */
#else
    ASSERT_STR("", text);
#endif
    PASS();
}
void sentinel_suite(void) {
    RUN_TEST(sentinel_reports_leaks_at_exit);
    RUN_TEST(sentinel_realloc_behaves_like_realloc);
    RUN_TEST(sentinel_zero_allocation_is_zeroed);
#ifdef SC_DEBUG_SENTINEL
    RUN_TEST(sentinel_needs_no_start_call);
    RUN_TEST(sentinel_free_in_another_file);
    RUN_TEST(sentinel_overflow_is_reported_with_its_origin);
    RUN_TEST(sentinel_underflow_is_reported);
    RUN_TEST(sentinel_last_guard_byte_counts);
    RUN_TEST(sentinel_check_all_reports_each_block_once);
    RUN_TEST(sentinel_more_damage_than_one_report_batch);
    RUN_TEST(sentinel_resize_reports_damage_to_the_old_block);
    RUN_TEST(sentinel_invalid_pointers_are_refused);
    RUN_TEST(sentinel_double_free_is_reported);
    RUN_TEST(sentinel_report_mode_does_not_panic);
    RUN_TEST(sentinel_background_thread_finds_damage);
    RUN_TEST(sentinel_start_while_it_stops);
    RUN_TEST(sentinel_panic_handler_stops_the_checker);
    RUN_TEST(sentinel_many_live_blocks);
    RUN_TEST(sentinel_allocation_failures_are_clean);
    RUN_TEST(sentinel_threads_share_blocks);
    RUN_TEST(sentinel_default_is_to_abort);
#else
    RUN_TEST(sentinel_disabled_is_plain_malloc);
#endif
}
