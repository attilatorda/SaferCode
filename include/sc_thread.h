#ifndef SC_THREAD_H
#define SC_THREAD_H

/*
 * sc_thread.h
 * Threads, locks and atomic counters for Windows, Linux and macOS.
 *
 * @sc_version 2.1.0
 *
 *   static sc_mutex_t lock = SC_MUTEX_INIT;
 *   static int        total;
 *
 *   static int work(void *arg) {
 *       SC_WITH_LOCK(&lock) { total += *(int*)arg; }
 *       return 0;
 *   }
 *
 *   sc_thread_t t;
 *   int five = 5;
 *   if (sc_thread_start(&t, work, &five) == 0) sc_thread_join(&t, NULL);
 *
 * This is C11's <threads.h> with fewer surprises, also where that header does
 * not exist (macOS, older MSVC, MinGW). The locks notice mistakes that would
 * otherwise hang or go unnoticed. These panic, also in release builds:
 *   - locking a mutex twice in the same thread
 *   - unlocking a mutex that this thread does not hold
 *   - waiting on a condition without holding its mutex
 *   - destroying a mutex that is locked
 *
 * SC_WITH_LOCK unlocks at the end of the block. With GCC and Clang this also
 * happens if you return from it. With MSVC, leave it with break.
 *
 * A new thread starts without an ALLOC scope, so it uses the heap. An arena
 * must not be used by two threads at the same time.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>

#include "sc_panic.h"
#include "sc_sync.h"

#ifdef _WIN32
#  include <process.h>
#else
#  include <sched.h>
#  include <unistd.h>
#  if defined(__linux__) && (defined(_DEFAULT_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE))
#    include <sys/syscall.h>
#    define _SC_LINUX_SYSCALL
#  endif
#endif

/* ======================================================================
 * Threads
 * ====================================================================== */
typedef int (*sc_thread_fn_t)(void *arg);

typedef struct {
    _sc_os_thread_t os;
    int             joinable;
} sc_thread_t;

typedef struct { sc_thread_fn_t fn; void *arg; } _sc_user_thread_t;

#ifdef _WIN32
static unsigned __stdcall _sc_user_thread_entry(void *p) {
    _sc_user_thread_t s = *(_sc_user_thread_t*)p;
    SC_RAW_FREE(p);
    return (unsigned)s.fn(s.arg);
}
#else
static void *_sc_user_thread_entry(void *p) {
    _sc_user_thread_t s = *(_sc_user_thread_t*)p;
    SC_RAW_FREE(p);
    return (void*)(intptr_t)s.fn(s.arg);
}
#endif

static inline int _sc_user_thread_start(sc_thread_t *t, sc_thread_fn_t fn, void *arg, int signals) {
    (void)signals;
    t->joinable = 0;
    _sc_user_thread_t *s = (_sc_user_thread_t*)SC_RAW_MALLOC(sizeof *s);
    if (!s) return -1;
    s->fn  = fn;
    s->arg = arg;
#ifdef _WIN32
    t->os = (HANDLE)_beginthreadex(NULL, 0, _sc_user_thread_entry, s, 0, NULL);
    t->joinable = t->os != NULL;
#else
    t->joinable = (signals ? pthread_create(&t->os, NULL, _sc_user_thread_entry, s)
                           : _sc_pthread_create_no_signals(&t->os, _sc_user_thread_entry, s)) == 0;
#endif
    if (t->joinable) return 0;
    SC_RAW_FREE(s);
    return -1;
}

/* Run fn(arg) in a new thread. 0 on success, -1 on failure. Call
 * sc_thread_join() or sc_thread_detach() later. */
static inline int sc_thread_start(sc_thread_t *t, sc_thread_fn_t fn, void *arg) {
    return _sc_user_thread_start(t, fn, arg, 1);
}

/* The same for a library that starts threads of its own: signals that are sent to
 * the program, such as Ctrl+C, never arrive in this thread. Otherwise the system
 * may choose it to run the program's signal handler. Signals that the thread causes
 * itself, such as SIGSEGV, still arrive. No difference on Windows. */
static inline int sc_thread_start_no_signals(sc_thread_t *t, sc_thread_fn_t fn, void *arg) {
    return _sc_user_thread_start(t, fn, arg, 0);
}

/* Wait for the thread to end. *result, if not NULL, gets what it returned. -1
 * if it was joined or detached before, or if it is the calling thread. */
static inline int sc_thread_join(sc_thread_t *t, int *result) {
    if (!t->joinable) return -1;
#ifdef _WIN32
    DWORD code = 0;
    if (GetThreadId(t->os) == GetCurrentThreadId()) return -1;
    if (WaitForSingleObject(t->os, INFINITE) != WAIT_OBJECT_0) return -1;
    (void)GetExitCodeThread(t->os, &code);
    (void)CloseHandle(t->os);
    if (result) *result = (int)code;
#else
    void *value = NULL;
    if (pthread_equal(t->os, pthread_self())) return -1;
    if (pthread_join(t->os, &value) != 0) return -1;
    if (result) *result = (int)(intptr_t)value;
#endif
    t->joinable = 0;
    return 0;
}

/* Let the thread run on its own. It can no longer be joined. */
static inline int sc_thread_detach(sc_thread_t *t) {
    if (!t->joinable) return -1;
    t->joinable = 0;
#ifdef _WIN32
    return CloseHandle(t->os) ? 0 : -1;
#else
    return pthread_detach(t->os) == 0 ? 0 : -1;
#endif
}

/* Different for all threads that are running. Never 0. */
static inline size_t sc_thread_id(void) { return _sc_thread_self(); }

static inline void sc_thread_yield(void) {
#ifdef _WIN32
    (void)SwitchToThread();
#else
    (void)sched_yield();
#endif
}

static inline void sc_sleep_ms(unsigned ms) { _sc_sleep_ms(ms); }

/* Milliseconds since some moment in the past, to measure how long something
 * takes. Not affected by changes of the system time. */
static inline uint64_t sc_clock_ms(void) { return _sc_clock_ms(); }

/* How many threads can run at the same time: the processor cores that this thread
 * may use. That can be fewer than the computer has, for example in a container or
 * with `taskset`. A limit on computing time is not included. At least 1. */
static inline unsigned sc_cpu_count(void) {
#ifdef _WIN32
    SYSTEM_INFO info;
    DWORD_PTR   mine = 0, all = 0;
    unsigned    count = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &mine, &all))
        for (; mine; mine &= mine - 1) count++;
    if (count) return count;
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors ? (unsigned)info.dwNumberOfProcessors : 1u;
#else
#  ifdef _SC_LINUX_SYSCALL
    /* sched_getaffinity() would need _GNU_SOURCE. */
    unsigned long mine[1024 / sizeof(unsigned long)] = { 0 };
    unsigned      count = 0;
    if (syscall(SYS_sched_getaffinity, 0, sizeof mine, mine) > 0)
        for (size_t i = 0; i < sizeof mine / sizeof *mine; i++)
            for (unsigned long m = mine[i]; m; m &= m - 1) count++;
    if (count) return count;
#  endif
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (unsigned)n : 1u;
#endif
}

/* ======================================================================
 * Atomic numbers
 * ====================================================================== */

/* A number that threads may change at the same time without a lock:
 * static sc_atomic_t count;   All operations also order memory. */
typedef struct { volatile int32_t value; } sc_atomic_t;

static inline int32_t sc_atomic_get(const sc_atomic_t *a)      { return _sc_atomic_load_i32(&a->value); }
static inline void    sc_atomic_set(sc_atomic_t *a, int32_t v) { _sc_atomic_store_i32(&a->value, v); }
/* Returns the new value. */
static inline int32_t sc_atomic_add(sc_atomic_t *a, int32_t v) { return _sc_atomic_add_i32(&a->value, v); }
/* Change `expected` to `desired`. 1 if that happened, 0 if the value was
 * something else. */
static inline int sc_atomic_swap_if(sc_atomic_t *a, int32_t expected, int32_t desired) {
    return _sc_atomic_cas_i32(&a->value, expected, desired);
}

/* ======================================================================
 * Mutex
 * ====================================================================== */

/* What a thread does when the lock is taken. */
typedef enum {
    SC_BACKOFF_BLOCK,         /* sleep until it is free. The default */
    SC_BACKOFF_SPIN,          /* first try again at once, for very short work */
    SC_BACKOFF_YIELD,         /* first let other threads run, then try again */
    SC_BACKOFF_EXPONENTIAL    /* first try again after longer and longer pauses */
} sc_backoff_t;

typedef struct {
    sc_backoff_t backoff;
    unsigned     tries;       /* before it sleeps after all; 0 means 64 */
} sc_mutex_config_t;

typedef struct {
    _sc_mutex_t       os;
    volatile size_t   owner;  /* the thread that holds it, or 0 */
    sc_mutex_config_t config;
} sc_mutex_t;

#define SC_MUTEX_INIT { _SC_MUTEX_INIT, 0, { SC_BACKOFF_BLOCK, 0 } }

/* For a mutex that is not static. config may be NULL. */
static inline void sc_mutex_init(sc_mutex_t *m, const sc_mutex_config_t *config) {
    _sc_mutex_init(&m->os);
    m->owner          = 0;
    m->config.backoff = config ? config->backoff : SC_BACKOFF_BLOCK;
    m->config.tries   = config ? config->tries : 0;
}

static inline void sc_mutex_destroy(sc_mutex_t *m) {
    if (_sc_atomic_load_size(&m->owner) != 0) {
        SC_PANIC("sc_mutex_destroy: the mutex is locked");
        return;
    }
    _sc_mutex_destroy(&m->os);
}

static inline void _sc_cpu_relax(void) {
#if defined(_WIN32)
    YieldProcessor();
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__) || defined(__arm__)
    __asm__ __volatile__("yield");
#endif
}

/* 1 if one of the attempts got the lock. */
_SC_COLD_FUNCTION int _sc_mutex_back_off(sc_mutex_t *m) {
    unsigned tries = m->config.tries ? m->config.tries : 64u, pause = 1;
    for (unsigned i = 0; i < tries; i++) {
        switch (m->config.backoff) {
        case SC_BACKOFF_YIELD: sc_thread_yield(); break;
        case SC_BACKOFF_EXPONENTIAL:
            for (unsigned k = 0; k < pause; k++) _sc_cpu_relax();
            if (pause < 1024) pause *= 2;
            break;
        case SC_BACKOFF_SPIN:
        case SC_BACKOFF_BLOCK: _sc_cpu_relax(); break;
        }
        if (_sc_atomic_load_size(&m->owner) == 0 && _sc_mutex_trylock(&m->os) == 0) return 1;
    }
    return 0;
}

/* Wait until the lock is free and take it. */
static inline void sc_mutex_lock(sc_mutex_t *m) {
    size_t self = _sc_thread_self();
    if (_sc_atomic_load_size(&m->owner) == self) {
        SC_PANIC("sc_mutex_lock: this thread already holds the mutex");
        return;
    }
    if (m->config.backoff == SC_BACKOFF_BLOCK ||
        (_sc_mutex_trylock(&m->os) != 0 && !_sc_mutex_back_off(m))) _sc_mutex_lock(&m->os);
    _sc_atomic_store_size(&m->owner, self);
}

/* 0 if it got the lock, -1 if some thread holds it. */
static inline int sc_mutex_trylock(sc_mutex_t *m) {
    size_t self = _sc_thread_self();
    if (_sc_atomic_load_size(&m->owner) == self || _sc_mutex_trylock(&m->os) != 0) return -1;
    _sc_atomic_store_size(&m->owner, self);
    return 0;
}

static inline void sc_mutex_unlock(sc_mutex_t *m) {
    if (_sc_atomic_load_size(&m->owner) != _sc_thread_self()) {
        SC_PANIC("sc_mutex_unlock: this thread does not hold the mutex");
        return;
    }
    _sc_atomic_store_size(&m->owner, 0);
    _sc_mutex_unlock(&m->os);
}

/* 1 if the calling thread holds the lock. For SC_CHECK in functions that need
 * their caller to have it. */
static inline int sc_mutex_held(const sc_mutex_t *m) {
    return _sc_atomic_load_size(&m->owner) == _sc_thread_self();
}

typedef struct { sc_mutex_t *held; int entered; } _sc_lock_scope_t;

static inline int _sc_lock_enter(_sc_lock_scope_t *scope, sc_mutex_t *m) {
    if (scope->entered) return 0;
    scope->entered = 1;
    sc_mutex_lock(m);
    scope->held = m;
    return 1;
}
static inline void _sc_lock_leave(_sc_lock_scope_t *scope) {
    sc_mutex_t *m = scope->held;
    scope->held = NULL;
    if (m) sc_mutex_unlock(m);
}

/* SC_WITH_LOCK(&mutex) { ... } */
#define SC_WITH_LOCK(mutex) \
    _SC_WITH_LOCK(mutex, _SC_JOIN(_sc_lock_, __LINE__), _SC_JOIN(_sc_run_, __LINE__))
#define _SC_WITH_LOCK(mutex, scope, run) \
    for (_SC_ON_EXIT(_sc_lock_leave) _sc_lock_scope_t scope = { NULL, 0 }; \
         _sc_lock_enter(&scope, (mutex)); _sc_lock_leave(&scope)) \
        _SC_BODY_ONCE(run)

/* ======================================================================
 * Condition: wait until another thread has changed something
 *
 *   SC_WITH_LOCK(&lock) {
 *       while (!ready) sc_cond_wait(&changed, &lock);
 *   }
 * Always wait in such a loop: a thread can wake up for no reason.
 * ====================================================================== */
typedef struct { _sc_cond_t os; } sc_cond_t;
#define SC_COND_INIT { _SC_COND_INIT }

static inline void sc_cond_init(sc_cond_t *c)    { _sc_cond_init(&c->os); }
static inline void sc_cond_destroy(sc_cond_t *c) { _sc_cond_destroy(&c->os); }
/* Wake one waiting thread, or all of them. */
static inline void sc_cond_signal(sc_cond_t *c)    { _sc_cond_signal(&c->os); }
static inline void sc_cond_broadcast(sc_cond_t *c) { _sc_cond_broadcast(&c->os); }

static inline int _sc_cond_wait_checked(sc_cond_t *c, sc_mutex_t *m, int limited, unsigned ms) {
    int rc = 0;
    if (!sc_mutex_held(m)) {
        SC_PANIC("sc_cond_wait: this thread does not hold the mutex");
        return -1;
    }
    _sc_atomic_store_size(&m->owner, 0);
    if (limited) rc = _sc_cond_wait_ms(&c->os, &m->os, ms) == 0 ? 0 : -1;
    else         _sc_cond_wait(&c->os, &m->os);
    _sc_atomic_store_size(&m->owner, _sc_thread_self());
    return rc;
}

/* Unlock the mutex, wait for a signal, and lock it again. */
static inline void sc_cond_wait(sc_cond_t *c, sc_mutex_t *m) {
    (void)_sc_cond_wait_checked(c, m, 0, 0);
}
/* The same for at most `ms` milliseconds: -1 if they have passed. */
static inline int sc_cond_wait_ms(sc_cond_t *c, sc_mutex_t *m, unsigned ms) {
    return _sc_cond_wait_checked(c, m, 1, ms);
}

/* ======================================================================
 * Once
 * ====================================================================== */
typedef struct { volatile int32_t done; _sc_mutex_t lock; } sc_once_t;
#define SC_ONCE_INIT { 0, _SC_MUTEX_INIT }

/* Call fn the first time only. When sc_once() returns, fn has finished, no
 * matter which thread called it:
 * static sc_once_t once = SC_ONCE_INIT;  sc_once(&once, load_tables); */
static inline void sc_once(sc_once_t *once, void (*fn)(void)) {
    if (_sc_atomic_load_i32(&once->done)) return;
    _sc_mutex_lock(&once->lock);
    if (!_sc_atomic_load_i32(&once->done)) {
        fn();
        _sc_atomic_store_i32(&once->done, 1);
    }
    _sc_mutex_unlock(&once->lock);
}

#define SC_THREAD_VERSION_MAJOR 2
#define SC_THREAD_VERSION_MINOR 1
#define SC_THREAD_VERSION_PATCH 0

#endif /* SC_THREAD_H */
