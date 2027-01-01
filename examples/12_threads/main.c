/*
 * Threads that share work through a queue, and a log that does not slow them down.
 */
#include <stdio.h>

#include "sc_log.h"
#include "sc_ringbuf.h"
#include "sc_thread.h"

enum { WORKERS = 4, LIMIT = 20000, PART = 1000 };

typedef struct { int first, last; } job_t;

static sc_queue_t jobs;
static sc_mutex_t lock = SC_MUTEX_INIT;
static int        primes;                 /* protected by lock */

static int is_prime(int n) {
    for (int d = 2; d * d <= n; d++)
        if (n % d == 0) return 0;
    return n > 1;
}

static int work(void *number) {
    job_t job;
    while (sc_queue_pop(&jobs, &job) == 0) {          /* ends when the queue is closed */
        int found = 0;
        for (int n = job.first; n <= job.last; n++) found += is_prime(n);
        SC_WITH_LOCK(&lock) { primes += found; }
        sc_log_message(SC_LOG_DEBUG, "worker %d: %d primes up to %d", *(int*)number, found, job.last);
    }
    return 0;
}

int main(void) {
    sc_thread_t threads[WORKERS];
    int         numbers[WORKERS], started = 0;

    if (sc_log_init(SC_LOG_FILE, SC_LOG_DEBUG, "threads.log") != 0) return 1;
    sc_log_set_rotation(100 * 1024, 2);               /* never more than about 300 KB */
    if (sc_log_start_async(1000, SC_LOG_WAIT) != 0) return 1;
    if (SC_QUEUE_INIT(&jobs, job_t, 8) != 0) return 1;

    for (int i = 0; i < WORKERS; i++) {
        numbers[i] = i + 1;
        if (sc_thread_start(&threads[i], work, &numbers[i]) != 0) break;
        started++;
    }
    for (int first = 1; started > 0 && first <= LIMIT; first += PART) {
        job_t job = { first, first + PART - 1 };
        if (sc_queue_push(&jobs, &job) != 0) break;   /* waits while 8 jobs are open */
    }
    sc_queue_close(&jobs);
    for (int i = 0; i < started; i++) sc_thread_join(&threads[i], NULL);

    printf("There are %d primes up to %d.\n", primes, LIMIT);
    sc_queue_destroy(&jobs);
    sc_log_close();
    return primes == 2262 ? 0 : 1;
}
