# Threads

`sc_thread.h` and `sc_ringbuf.h` work the same on Windows, Linux and macOS, also
with compilers that do not have C11's `<threads.h>`.

## Starting a thread

```c
#include "sc_thread.h"

static int square(void *arg) { int n = *(int*)arg; return n * n; }

int main(void) {
    sc_thread_t t;
    int         n = 7, result;
    if (sc_thread_start(&t, square, &n) != 0) return 1;
    if (sc_thread_join(&t, &result) == 0) printf("%d\n", result);
    return 0;
}
```

`n` has to exist for as long as the thread uses it. Here it does, because `main`
waits with `sc_thread_join`.

A new thread has no [allocation scope](Context-Aware-Allocation), so `ALLOC` uses
the heap. Give each thread an arena of its own.

## Protecting shared data

```c
#include "sc_thread.h"

static sc_mutex_t lock = SC_MUTEX_INIT;
static long       balance;

void deposit(long amount) {
    SC_WITH_LOCK(&lock) { balance += amount; }
}
```

The lock is released at the end of the block. With GCC and Clang that is also true
if you `return` from it. With MSVC, leave the block with `break`.

These mistakes stop the program with a message, also in release builds:

- locking a mutex twice in the same thread, which would wait forever
- unlocking a mutex that another thread holds, or nobody
- waiting for a condition without holding its mutex
- destroying a mutex that is locked

Write `SC_ASSERT(sc_mutex_held(&lock), "needs the lock")` in functions that rely on
their caller to have it, or `SC_CHECK` if release builds should check it too.

| | |
|---|---|
| One number | `sc_atomic_t` with `sc_atomic_get`, `_set`, `_add` and `_swap_if`: no lock needed |
| Wait for a change | `sc_cond_t` with `sc_cond_wait`, `_wait_ms`, `_signal` and `_broadcast`, always in a `while` loop |
| Set up something once | `sc_once_t once = SC_ONCE_INIT;` and `sc_once(&once, function)` |
| How many threads make sense | `sc_cpu_count()`: the cores that the program may use, also in a container |
| Other | `sc_thread_detach`, `sc_thread_yield`, `sc_sleep_ms`, `sc_clock_ms` |

### Threads of a library

On Linux and macOS, a signal such as Ctrl+C can arrive in any thread. If a library starts
threads, the program's signal handler may run in one of them, and a `read` in the main thread is
not interrupted as the program expects. `sc_thread_start_no_signals` starts a thread that never
gets signals that are meant for the program. Everything else is the same as with
`sc_thread_start`. The threads of `sc_log.h` and of the sentinel are started like this too.

### Waiting strategies

A thread that finds a mutex locked goes to sleep. If the lock is only ever held for
a moment, trying again for a while can be faster:

```c
#include "sc_thread.h"

void set_up(sc_mutex_t *m) {
    sc_mutex_config_t config = { SC_BACKOFF_EXPONENTIAL, 20 };   /* 20 tries, then sleep */
    sc_mutex_init(m, &config);
}
```

There are also `SC_BACKOFF_SPIN` and `SC_BACKOFF_YIELD`. Measure before you use
them: the default is right most of the time.

## Handing over work

A queue is usually simpler than shared data with a lock. Any number of threads can
add and take items:

```c
#include "sc_ringbuf.h"
#include "sc_thread.h"

typedef struct { int first, last; } job_t;
static sc_queue_t jobs;

static int work(void *unused) {
    job_t job;
    (void)unused;
    while (sc_queue_pop(&jobs, &job) == 0)           /* waits for the next job */
        printf("%d to %d\n", job.first, job.last);
    return 0;                                        /* closed and empty */
}

int main(void) {
    sc_thread_t t;
    if (SC_QUEUE_INIT(&jobs, job_t, 16) != 0) return 1;
    if (sc_thread_start(&t, work, NULL) != 0) return 1;
    for (int i = 0; i < 100; i += 10) {
        job_t job = { i, i + 9 };
        sc_queue_push(&jobs, &job);                  /* waits while 16 are open */
    }
    sc_queue_close(&jobs);
    sc_thread_join(&t, NULL);
    sc_queue_destroy(&jobs);
    return 0;
}
```

`sc_queue_try_push` and `sc_queue_try_pop` never wait. `sc_queue_push_ms` and
`sc_queue_pop_ms` wait for a limited time.

### Without any lock

`sc_ringbuf_t` is for exactly one thread that adds and one that takes. Neither ever
waits for the other, which is what an audio callback needs:

```c
#include "sc_ringbuf.h"

static sc_ringbuf_t samples;      /* SC_RINGBUF_INIT(&samples, float, 4096) */

void audio_callback(float *out, int count) {
    for (int i = 0; i < count; i++)
        if (sc_ringbuf_pop(&samples, &out[i]) != 0) out[i] = 0;    /* empty: silence */
}
```

Two threads that add, or two that take, would damage it. Use `sc_queue_t` for that.
