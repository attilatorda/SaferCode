#ifndef SC_SYNC_H
#define SC_SYNC_H

/*
 * sc_sync.h
 * Mutex, condition variable and thread start/join over Win32 and pthreads.
 *
 * @sc_version 2.1.0
 *
 * Internal building block of the other headers. Use sc_thread.h in programs.
 * Mutexes and condition variables can be initialised statically, so they are
 * usable before main() runs any set-up code.
 *
 * On Windows this includes <windows.h> with WIN32_LEAN_AND_MEAN, which keeps
 * the old winsock.h out of the way of sc_log.h. If you include <windows.h>
 * yourself before SaferCode, define WIN32_LEAN_AND_MEAN first.
 */

#include "sc_platform.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#  include <signal.h>
#  include <time.h>
#  include <errno.h>
#endif

#ifdef _WIN32

typedef SRWLOCK            _sc_mutex_t;
typedef CONDITION_VARIABLE _sc_cond_t;
typedef HANDLE             _sc_os_thread_t;
#  define _SC_MUTEX_INIT SRWLOCK_INIT
#  define _SC_COND_INIT  CONDITION_VARIABLE_INIT

static inline void _sc_mutex_init(_sc_mutex_t *m)    { InitializeSRWLock(m); }
static inline void _sc_mutex_destroy(_sc_mutex_t *m) { (void)m; }
static inline void _sc_mutex_lock(_sc_mutex_t *m)    { AcquireSRWLockExclusive(m); }
static inline void _sc_mutex_unlock(_sc_mutex_t *m)  { ReleaseSRWLockExclusive(m); }
static inline int  _sc_mutex_trylock(_sc_mutex_t *m) { return TryAcquireSRWLockExclusive(m) ? 0 : -1; }

static inline void _sc_cond_init(_sc_cond_t *c)      { InitializeConditionVariable(c); }
static inline void _sc_cond_destroy(_sc_cond_t *c)   { (void)c; }
static inline void _sc_cond_signal(_sc_cond_t *c)    { WakeConditionVariable(c); }
static inline void _sc_cond_broadcast(_sc_cond_t *c) { WakeAllConditionVariable(c); }
static inline void _sc_cond_wait(_sc_cond_t *c, _sc_mutex_t *m) {
    (void)SleepConditionVariableSRW(c, m, INFINITE, 0);
}
/* 0 if woken (possibly spuriously), 1 on timeout. */
static inline int _sc_cond_wait_ms(_sc_cond_t *c, _sc_mutex_t *m, unsigned ms) {
    return SleepConditionVariableSRW(c, m, (DWORD)ms, 0) ? 0 : 1;
}

#else /* POSIX */

typedef pthread_mutex_t _sc_mutex_t;
typedef pthread_cond_t  _sc_cond_t;
typedef pthread_t       _sc_os_thread_t;
#  define _SC_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
#  define _SC_COND_INIT  PTHREAD_COND_INITIALIZER

static inline void _sc_mutex_init(_sc_mutex_t *m)    { (void)pthread_mutex_init(m, NULL); }
static inline void _sc_mutex_destroy(_sc_mutex_t *m) { (void)pthread_mutex_destroy(m); }
static inline void _sc_mutex_lock(_sc_mutex_t *m)    { (void)pthread_mutex_lock(m); }
static inline void _sc_mutex_unlock(_sc_mutex_t *m)  { (void)pthread_mutex_unlock(m); }
static inline int  _sc_mutex_trylock(_sc_mutex_t *m) { return pthread_mutex_trylock(m) == 0 ? 0 : -1; }

static inline void _sc_cond_init(_sc_cond_t *c)      { (void)pthread_cond_init(c, NULL); }
static inline void _sc_cond_destroy(_sc_cond_t *c)   { (void)pthread_cond_destroy(c); }
static inline void _sc_cond_signal(_sc_cond_t *c)    { (void)pthread_cond_signal(c); }
static inline void _sc_cond_broadcast(_sc_cond_t *c) { (void)pthread_cond_broadcast(c); }
static inline void _sc_cond_wait(_sc_cond_t *c, _sc_mutex_t *m) { (void)pthread_cond_wait(c, m); }
static inline int _sc_cond_wait_ms(_sc_cond_t *c, _sc_mutex_t *m, unsigned ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec  += (time_t)(ms / 1000u);
    ts.tv_nsec += (long)(ms % 1000u) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(c, m, &ts) == ETIMEDOUT ? 1 : 0;
}

#endif

/* ======================================================================
 * Threads
 * ====================================================================== */
typedef void (*_sc_thread_fn)(void *arg);

typedef struct { _sc_thread_fn fn; void *arg; } _sc_thread_start_t;

#ifdef _WIN32
static DWORD WINAPI _sc_thread_entry(LPVOID p) {
    _sc_thread_start_t s = *(_sc_thread_start_t*)p;
    SC_RAW_FREE(p);
    s.fn(s.arg);
    return 0;
}
#else
static void *_sc_thread_entry(void *p) {
    _sc_thread_start_t s = *(_sc_thread_start_t*)p;
    SC_RAW_FREE(p);
    s.fn(s.arg);
    return NULL;
}
#endif

#ifndef _WIN32
/* Start a thread that leaves signals such as Ctrl+C to the other threads. It gets
 * the signal mask of this one, so there is no moment without it. Not blocked are
 * signals that a thread causes itself, and the one that profilers use. */
static inline int _sc_pthread_create_no_signals(pthread_t *t, void *(*fn)(void*), void *arg) {
    static const int own[] = {
        SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGABRT, SIGSYS,
#ifdef SIGPROF
        SIGPROF,
#endif
    };
    sigset_t others, before;
    (void)sigfillset(&others);
    for (size_t i = 0; i < sizeof own / sizeof *own; i++) (void)sigdelset(&others, own[i]);
    int rc = pthread_sigmask(SIG_BLOCK, &others, &before);
    if (rc != 0) return rc;
    rc = pthread_create(t, NULL, fn, arg);
    (void)pthread_sigmask(SIG_SETMASK, &before, NULL);
    return rc;
}
#endif

/* For the threads of this library. 0 on success, -1 on failure. */
static inline int _sc_thread_start(_sc_os_thread_t *t, _sc_thread_fn fn, void *arg) {
    _sc_thread_start_t *s = (_sc_thread_start_t*)SC_RAW_MALLOC(sizeof *s);
    if (!s) return -1;
    s->fn  = fn;
    s->arg = arg;
#ifdef _WIN32
    *t = CreateThread(NULL, 0, _sc_thread_entry, s, 0, NULL);
    if (*t) return 0;
#else
    if (_sc_pthread_create_no_signals(t, _sc_thread_entry, s) == 0) return 0;
#endif
    SC_RAW_FREE(s);
    return -1;
}

static inline void _sc_thread_join(_sc_os_thread_t t) {
#ifdef _WIN32
    (void)WaitForSingleObject(t, INFINITE);
    (void)CloseHandle(t);
#else
    (void)pthread_join(t, NULL);
#endif
}

/* Nobody will wait for the thread. */
static inline void _sc_thread_detach(_sc_os_thread_t t) {
#ifdef _WIN32
    (void)CloseHandle(t);
#else
    (void)pthread_detach(t);
#endif
}

static inline void _sc_sleep_ms(unsigned ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) { }
#endif
}

/* Milliseconds since some moment in the past. Never goes back. */
static inline uint64_t _sc_clock_ms(void) {
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}

/* Identifies the calling thread as long as it runs. Never 0. */
static inline size_t _sc_thread_self(void) {
#ifdef _WIN32
    return (size_t)GetCurrentThreadId();
#else
    pthread_t self = pthread_self();
    size_t    id   = 0;
    memcpy(&id, &self, sizeof self < sizeof id ? sizeof self : sizeof id);
    return id;
#endif
}

#define SC_SYNC_VERSION_MAJOR 2
#define SC_SYNC_VERSION_MINOR 1
#define SC_SYNC_VERSION_PATCH 0

#endif /* SC_SYNC_H */
