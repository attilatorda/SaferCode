#include "sc_test.h"
#include "sc_access.h"
#include "sc_ringbuf.h"
#include "sc_thread.h"
#ifndef _WIN32
#  include <signal.h>
#endif

enum { THREADS = 4, ROUNDS = 20000 };

static int returns_its_argument(void *arg) { return *(int*)arg; }
TEST(thread_returns_a_value) {
    sc_thread_t t;
    int in = -42, out = 0;
    ASSERT_INT(0, sc_thread_start(&t, returns_its_argument, &in));
    ASSERT_INT(0, sc_thread_join(&t, &out));
    ASSERT_INT(-42, out);
    ASSERT_INT(-1, sc_thread_join(&t, &out));
    ASSERT_INT(-1, sc_thread_detach(&t));
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_thread_start(&t, returns_its_argument, &in));
    ASSERT_INT(-1, sc_thread_join(&t, NULL));
    ASSERT(sc_cpu_count() >= 1);
    PASS();
}

static sc_atomic_t detached_done;
static int mark_done(void *arg) { (void)arg; sc_atomic_set(&detached_done, 1); return 0; }
TEST(thread_detached_runs_on) {
    sc_thread_t t;
    sc_atomic_set(&detached_done, 0);
    ASSERT_INT(0, sc_thread_start(&t, mark_done, NULL));
    ASSERT_INT(0, sc_thread_detach(&t));
    ASSERT_INT(-1, sc_thread_join(&t, NULL));
    uint64_t start = sc_clock_ms();
    while (!sc_atomic_get(&detached_done) && sc_clock_ms() - start < 10000) sc_sleep_ms(1);
    ASSERT_INT(1, sc_atomic_get(&detached_done));
    PASS();
}

#ifdef _WIN32
TEST(thread_without_signals) {
    sc_thread_t t;
    int in = 7, out = 0;
    ASSERT_INT(0, sc_thread_start_no_signals(&t, returns_its_argument, &in));
    ASSERT_INT(0, sc_thread_join(&t, &out));
    ASSERT_INT(7, out);
    PASS();
}
#else
static int blocked(int sig) {
    sigset_t now;
    return pthread_sigmask(SIG_BLOCK, NULL, &now) == 0 && sigismember(&now, sig) == 1;
}
/* 1: Ctrl+C. 2, 4: signals of other programs. 8, 16, 32: what the thread causes itself. */
static int blocked_signals(void *arg) {
    (void)arg;
    return blocked(SIGINT) + 2 * blocked(SIGTERM) + 4 * blocked(SIGUSR1) +
           8 * blocked(SIGSEGV) + 16 * blocked(SIGFPE) + 32 * blocked(SIGABRT);
}
static void store_blocked_signals(void *arg) { *(int*)arg = blocked_signals(NULL); }
TEST(thread_without_signals) {
    sc_thread_t t;
    int normal = -1, quiet = -1, internal = -1;
    ASSERT_INT(0, sc_thread_start(&t, blocked_signals, NULL));
    ASSERT_INT(0, sc_thread_join(&t, &normal));
    ASSERT_INT(0, normal);
    ASSERT_INT(0, sc_thread_start_no_signals(&t, blocked_signals, NULL));
    ASSERT_INT(0, sc_thread_join(&t, &quiet));
    ASSERT_INT(7, quiet);
    _sc_os_thread_t os;                    /* how the log and the sentinel start theirs */
    ASSERT_INT(0, _sc_thread_start(&os, store_blocked_signals, &internal));
    _sc_thread_join(os);
    ASSERT_INT(7, internal);
    ASSERT_INT(0, blocked_signals(NULL));                  /* this thread is as before */

    /* What this thread blocks stays blocked, here and there. */
    sigset_t one, before;
    sigemptyset(&one);
    sigaddset(&one, SIGUSR1);
    ASSERT_INT(0, pthread_sigmask(SIG_BLOCK, &one, &before));
    int rc = sc_thread_start_no_signals(&t, blocked_signals, NULL), here = blocked_signals(NULL);
    (void)pthread_sigmask(SIG_SETMASK, &before, NULL);
    ASSERT_INT(0, rc);
    ASSERT_INT(0, sc_thread_join(&t, &quiet));
    ASSERT_INT(7, quiet);
    ASSERT_INT(4, here);
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_thread_start_no_signals(&t, blocked_signals, NULL));
    PASS();
}
#endif

/* With one core taken from the thread or the process, the number has to follow. */
#if defined(_WIN32)
TEST(thread_cpu_count_is_what_may_be_used) {
    DWORD_PTR mine = 0, all = 0;
    ASSERT(GetProcessAffinityMask(GetCurrentProcess(), &mine, &all) && mine != 0);
    unsigned before = sc_cpu_count(), one = 0;
    if (SetProcessAffinityMask(GetCurrentProcess(), mine & (~mine + 1))) {
        one = sc_cpu_count();
        ASSERT(SetProcessAffinityMask(GetCurrentProcess(), mine));
        ASSERT_INT(1, one);
    }
    ASSERT_INT(before, sc_cpu_count());
    PASS();
}
#elif defined(_SC_LINUX_SYSCALL)
static int count_with_one_cpu(void *arg) {
    unsigned long mask[1024 / sizeof(unsigned long)] = { 0 };
    (void)arg;
    if (syscall(SYS_sched_getaffinity, 0, sizeof mask, mask) <= 0) return -1;
    for (size_t i = 0, found = 0; i < SC_COUNT(mask); i++) {
        mask[i] = found ? 0 : mask[i] & (~mask[i] + 1);
        found |= mask[i] != 0;
    }
    return syscall(SYS_sched_setaffinity, 0, sizeof mask, mask) == 0 ? (int)sc_cpu_count() : -1;
}
TEST(thread_cpu_count_is_what_may_be_used) {
    sc_thread_t t;
    int one = 0;
    unsigned before = sc_cpu_count();
    ASSERT_INT(0, sc_thread_start(&t, count_with_one_cpu, NULL));
    ASSERT_INT(0, sc_thread_join(&t, &one));
    ASSERT_INT(1, one);
    ASSERT_INT(before, sc_cpu_count());                    /* only that thread was limited */
    PASS();
}
#endif

static size_t ids[2];
static sc_thread_t self_joiner;
static sc_atomic_t self_ready;
static int store_id(void *arg) { *(size_t*)arg = sc_thread_id(); return 0; }
static int join_myself(void *arg) {
    (void)arg;
    while (!sc_atomic_get(&self_ready)) sc_thread_yield();
    return sc_thread_join(&self_joiner, NULL);
}
TEST(thread_ids_and_joining_oneself) {
    sc_thread_t t;
    int rc = 0;
    ids[0] = sc_thread_id();
    ASSERT_INT(0, sc_thread_start(&t, store_id, &ids[1]));
    ASSERT_INT(0, sc_thread_join(&t, NULL));
    ASSERT(ids[0] != 0 && ids[1] != 0 && ids[0] != ids[1]);
    ASSERT(ids[0] == sc_thread_id());
    sc_atomic_set(&self_ready, 0);
    ASSERT_INT(0, sc_thread_start(&self_joiner, join_myself, NULL));
    sc_atomic_set(&self_ready, 1);
    ASSERT_INT(0, sc_thread_join(&self_joiner, &rc));
    ASSERT_INT(-1, rc);
    PASS();
}

static sc_mutex_t  counter_lock;
static long        counter;
static sc_atomic_t atomic_counter;
static int count_up(void *arg) {
    (void)arg;
    for (int i = 0; i < ROUNDS; i++) {
        SC_WITH_LOCK(&counter_lock) { counter++; }
        (void)sc_atomic_add(&atomic_counter, 1);
    }
    return 0;
}
static const char *count_with(const sc_mutex_config_t *config) {
    sc_thread_t t[THREADS];
    counter = 0;
    sc_atomic_set(&atomic_counter, 0);
    sc_mutex_init(&counter_lock, config);
    for (int i = 0; i < THREADS; i++) ASSERT_INT(0, sc_thread_start(&t[i], count_up, NULL));
    for (int i = 0; i < THREADS; i++) ASSERT_INT(0, sc_thread_join(&t[i], NULL));
    sc_mutex_destroy(&counter_lock);
    ASSERT_INT(THREADS * ROUNDS, counter);
    ASSERT_INT(THREADS * ROUNDS, sc_atomic_get(&atomic_counter));
    PASS();
}
TEST(thread_mutex_with_every_backoff) {
    const sc_mutex_config_t configs[] = {
        { SC_BACKOFF_BLOCK, 0 }, { SC_BACKOFF_SPIN, 0 }, { SC_BACKOFF_YIELD, 5 }, { SC_BACKOFF_EXPONENTIAL, 20 }
    };
    const char *failed = count_with(NULL);
    for (size_t i = 0; i < 4 && !failed; i++) failed = count_with(&configs[i]);
    return failed;
}

static sc_mutex_t shared = SC_MUTEX_INIT;
static int try_shared(void *arg) { (void)arg; return sc_mutex_trylock(&shared); }
TEST(thread_mutex_finds_mistakes) {
    sc_thread_t t;
    int rc = 0;
    sc_test_catch_panics();
    sc_mutex_lock(&shared);
    ASSERT(sc_mutex_held(&shared));
    ASSERT_INT(-1, sc_mutex_trylock(&shared));
    ASSERT_INT(0, sc_thread_start(&t, try_shared, NULL));
    ASSERT_INT(0, sc_thread_join(&t, &rc));
    ASSERT_INT(-1, rc);
    ASSERT_INT(0, sc_test_panics());
    sc_mutex_lock(&shared);
    ASSERT_INT(1, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), "already holds");
    sc_mutex_destroy(&shared);
    ASSERT_INT(2, sc_test_panics());
    sc_mutex_unlock(&shared);
    ASSERT_INT(2, sc_test_panics());
    sc_mutex_unlock(&shared);
    ASSERT_INT(3, sc_test_panics());
    ASSERT_CONTAINS(sc_test_last_panic(), "does not hold");
    sc_cond_t c = SC_COND_INIT;
    sc_cond_wait(&c, &shared);
    ASSERT_INT(4, sc_test_panics());
    ASSERT(!sc_mutex_held(&shared));
    PASS();
}

static int leave_early(int how) {
    for (int i = 0; i < 2; i++) {
        SC_WITH_LOCK(&shared) {
            if (how == 1) break;
#if !SC_COMPILER_MSVC
            if (how == 2) return 2;
#endif
            how = 3;
        }
    }
    return how;
}
TEST(thread_lock_scope_always_unlocks) {
    for (int how = 0; how < 3; how++) {
        (void)leave_early(how);
        ASSERT(!sc_mutex_held(&shared));
        ASSERT_INT(0, sc_mutex_trylock(&shared));
        sc_mutex_unlock(&shared);
    }
    PASS();
}

static sc_cond_t changed = SC_COND_INIT;
static int stage;
static int answer(void *arg) {
    (void)arg;
    SC_WITH_LOCK(&shared) {
        while (stage != 1) sc_cond_wait(&changed, &shared);
        stage = 2;
        sc_cond_broadcast(&changed);
    }
    return 0;
}
TEST(thread_condition) {
    sc_thread_t t;
    int seen = 0, timed_out = 0;
    stage = 0;
    ASSERT_INT(0, sc_thread_start(&t, answer, NULL));
    SC_WITH_LOCK(&shared) {
        stage = 1;
        sc_cond_signal(&changed);
        while (stage != 2) sc_cond_wait(&changed, &shared);
        seen = stage;
        /* nobody signals; waking up without a reason is allowed */
        for (int i = 0; i < 100 && !timed_out; i++) timed_out = sc_cond_wait_ms(&changed, &shared, 5) == -1;
        seen += sc_mutex_held(&shared);
    }
    ASSERT_INT(0, sc_thread_join(&t, NULL));
    ASSERT_INT(3, seen);
    ASSERT_INT(1, timed_out);
    sc_cond_t dynamic;
    sc_cond_init(&dynamic);
    sc_cond_destroy(&dynamic);
    PASS();
}

static sc_atomic_t runs;
static sc_once_t   once = SC_ONCE_INIT;
static void slow_setup(void) { sc_sleep_ms(20); (void)sc_atomic_add(&runs, 1); }
static int use_once(void *arg) { (void)arg; sc_once(&once, slow_setup); return sc_atomic_get(&runs); }
TEST(thread_once) {
    sc_thread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) ASSERT_INT(0, sc_thread_start(&t[i], use_once, NULL));
    for (int i = 0; i < THREADS; i++) {
        int seen = 0;
        ASSERT_INT(0, sc_thread_join(&t[i], &seen));
        ASSERT_INT(1, seen);
    }
    PASS();
}
TEST(thread_atomic_swap) {
    sc_atomic_t a = { 5 };
    ASSERT_INT(0, sc_atomic_swap_if(&a, 4, 9));
    ASSERT_INT(5, sc_atomic_get(&a));
    ASSERT_INT(1, sc_atomic_swap_if(&a, 5, 9));
    ASSERT_INT(7, sc_atomic_add(&a, -2));
    PASS();
}

void thread_suite(void);
void thread_suite(void) {
    RUN_TEST(thread_returns_a_value);
    RUN_TEST(thread_detached_runs_on);
    RUN_TEST(thread_without_signals);
#if defined(_WIN32) || defined(_SC_LINUX_SYSCALL)
    RUN_TEST(thread_cpu_count_is_what_may_be_used);
#endif
    RUN_TEST(thread_ids_and_joining_oneself);
    RUN_TEST(thread_mutex_with_every_backoff);
    RUN_TEST(thread_mutex_finds_mistakes);
    RUN_TEST(thread_lock_scope_always_unlocks);
    RUN_TEST(thread_condition);
    RUN_TEST(thread_once);
    RUN_TEST(thread_atomic_swap);
}
