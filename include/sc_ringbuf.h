#ifndef SC_RINGBUF_H
#define SC_RINGBUF_H

/*
 * sc_ringbuf.h
 * Queues with a fixed size that hand items from one thread to another.
 *
 * @sc_version 1.2.0
 *
 * sc_queue_t is for any number of threads. It waits when it has to:
 *
 *   sc_queue_t jobs;
 *   SC_QUEUE_INIT(&jobs, job_t, 64);
 *   sc_queue_push(&jobs, &job);                         // waits while full
 *   while (sc_queue_pop(&jobs, &job) == 0) run(&job);   // waits while empty
 *   sc_queue_close(&jobs);                              // ends the loop above
 *
 * sc_ringbuf_t is for exactly one thread that writes and one that reads, such
 * as an audio callback and its main program. It has no lock and never waits:
 *
 *   sc_ringbuf_t samples;
 *   SC_RINGBUF_INIT(&samples, float, 4096);
 *   if (sc_ringbuf_push(&samples, &value) != 0) dropped++;   // full
 *   while (sc_ringbuf_pop(&samples, &value) == 0) play(value);
 *
 * Items are copied in and out. Pass a pointer to an item of the type that the
 * queue was made for; another size is a panic.
 *
 * The memory comes from the current scope (see sc_alloc.h) when the queue is
 * initialised. Nothing is allocated after that.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_panic.h"
#include "sc_sync.h"

/* ======================================================================
 * One writer, one reader, no lock
 * ====================================================================== */
typedef struct {
    unsigned char  *items;
    size_t          item_size;
    size_t          capacity;     /* a power of two */
    char            _gap1[64];    /* the two threads must not share a cache line */
    volatile size_t written;      /* items ever written; only the writer changes it */
    size_t          read_seen;
    char            _gap2[64];
    volatile size_t read;         /* items ever read; only the reader changes it */
    size_t          written_seen;
    char            _gap3[64];
} sc_ringbuf_t;

/* Room for at least min_capacity items. 0 on success, -1 if out of memory. */
static inline int sc_ringbuf_init(sc_ringbuf_t *rb, size_t item_size, size_t min_capacity) {
    size_t capacity = 1, bytes;
    memset(rb, 0, sizeof *rb);
    if (item_size == 0 || min_capacity == 0 || min_capacity > SIZE_MAX / 4) return -1;
    while (capacity < min_capacity) capacity *= 2;
    if (sc_size_mul(capacity, item_size, &bytes) != 0) return -1;
    rb->items = (unsigned char*)SC_CTX_ALLOC(bytes);
    if (!rb->items) return -1;
    rb->item_size = item_size;
    rb->capacity  = capacity;
    return 0;
}
#define SC_RINGBUF_INIT(rb, type, min_capacity) sc_ringbuf_init((rb), sizeof(type), (min_capacity))

/* Neither thread may use it any more. */
static inline void sc_ringbuf_destroy(sc_ringbuf_t *rb) {
    SC_CTX_FREE(rb->items);
    memset(rb, 0, sizeof *rb);
}

static inline int _sc_ring_size_ok(size_t expected, size_t size) {
    if (size == expected) return 1;
    if (expected == 0) SC_PANIC("queue used before it was initialised, or after it was destroyed");
    else sc_panicf("queue of %zu-byte items used with an item of %zu bytes", expected, size);
    return 0;
}

static inline int _sc_ringbuf_push(sc_ringbuf_t *rb, const void *item, size_t size) {
    if (!_sc_ring_size_ok(rb->item_size, size)) return -1;
    size_t written = rb->written;
    if (written - rb->read_seen == rb->capacity) {
        rb->read_seen = _sc_atomic_load_size(&rb->read);
        if (written - rb->read_seen == rb->capacity) return -1;
    }
    memcpy(rb->items + (written & (rb->capacity - 1)) * size, item, size);
    _sc_atomic_store_size(&rb->written, written + 1);
    return 0;
}

static inline int _sc_ringbuf_pop(sc_ringbuf_t *rb, void *item, size_t size) {
    if (!_sc_ring_size_ok(rb->item_size, size)) return -1;
    size_t read = rb->read;
    if (read == rb->written_seen) {
        rb->written_seen = _sc_atomic_load_size(&rb->written);
        if (read == rb->written_seen) return -1;
    }
    memcpy(item, rb->items + (read & (rb->capacity - 1)) * size, size);
    _sc_atomic_store_size(&rb->read, read + 1);
    return 0;
}

/* Writer only. 0 on success, -1 if the buffer is full. */
#define sc_ringbuf_push(rb, item) _sc_ringbuf_push((rb), (item), sizeof *(item))
/* Reader only. 0 on success, -1 if the buffer is empty. */
#define sc_ringbuf_pop(rb, item)  _sc_ringbuf_pop((rb), (item), sizeof *(item))

/* Any thread, but the answer can be outdated at once. */
static inline size_t sc_ringbuf_count(const sc_ringbuf_t *rb) {
    size_t read = _sc_atomic_load_size(&rb->read);
    size_t n    = _sc_atomic_load_size(&rb->written) - read;
    return n < rb->capacity ? n : rb->capacity;
}
static inline size_t sc_ringbuf_capacity(const sc_ringbuf_t *rb) { return rb->capacity; }

/* ======================================================================
 * Any number of writers and readers
 * ====================================================================== */
typedef struct {
    _sc_mutex_t    lock;
    _sc_cond_t     not_empty, not_full;
    unsigned char *items;
    size_t         item_size, capacity;
    size_t         first, count;
    int            closed;
} sc_queue_t;

/* Room for `capacity` items. 0 on success, -1 if out of memory. */
static inline int sc_queue_init(sc_queue_t *q, size_t item_size, size_t capacity) {
    size_t bytes;
    memset(q, 0, sizeof *q);
    if (item_size == 0 || capacity == 0 || sc_size_mul(capacity, item_size, &bytes) != 0) return -1;
    q->items = (unsigned char*)SC_CTX_ALLOC(bytes);
    if (!q->items) return -1;
    q->item_size = item_size;
    q->capacity  = capacity;
    _sc_mutex_init(&q->lock);
    _sc_cond_init(&q->not_empty);
    _sc_cond_init(&q->not_full);
    return 0;
}
#define SC_QUEUE_INIT(q, type, capacity) sc_queue_init((q), sizeof(type), (capacity))

/* No thread may use it any more. */
static inline void sc_queue_destroy(sc_queue_t *q) {
    if (!q->items) return;
    SC_CTX_FREE(q->items);
    _sc_cond_destroy(&q->not_full);
    _sc_cond_destroy(&q->not_empty);
    _sc_mutex_destroy(&q->lock);
    memset(q, 0, sizeof *q);
}

/* How long to wait: not at all, at most some milliseconds, or any time. */
#define _SC_QUEUE_TRY     INT64_C(0)
#define _SC_QUEUE_FOREVER INT64_C(-1)

/* Lock held. Wait once. 0 to look again, -1 if the time is up. */
static inline int _sc_queue_wait(sc_queue_t *q, _sc_cond_t *c, int64_t ms, uint64_t started) {
    if (ms == _SC_QUEUE_TRY) return -1;
    if (ms == _SC_QUEUE_FOREVER) {
        _sc_cond_wait(c, &q->lock);
        return 0;
    }
    uint64_t passed = _sc_clock_ms() - started;
    if (passed >= (uint64_t)ms) return -1;
    (void)_sc_cond_wait_ms(c, &q->lock, (unsigned)((uint64_t)ms - passed));
    return 0;
}

static inline int _sc_queue_push(sc_queue_t *q, const void *item, size_t size, int64_t ms) {
    if (!_sc_ring_size_ok(q->item_size, size)) return -1;
    uint64_t started = ms > 0 ? _sc_clock_ms() : 0;
    _sc_mutex_lock(&q->lock);
    while (!q->closed && q->count == q->capacity)
        if (_sc_queue_wait(q, &q->not_full, ms, started) != 0) break;
    int ok = !q->closed && q->count < q->capacity;
    if (ok) {
        size_t at = q->capacity - q->first > q->count ? q->first + q->count
                                                      : q->count - (q->capacity - q->first);
        memcpy(q->items + at * size, item, size);
        q->count++;
        _sc_cond_signal(&q->not_empty);
    }
    _sc_mutex_unlock(&q->lock);
    return ok ? 0 : -1;
}

static inline int _sc_queue_pop(sc_queue_t *q, void *item, size_t size, int64_t ms) {
    if (!_sc_ring_size_ok(q->item_size, size)) return -1;
    uint64_t started = ms > 0 ? _sc_clock_ms() : 0;
    _sc_mutex_lock(&q->lock);
    while (!q->closed && q->count == 0)
        if (_sc_queue_wait(q, &q->not_empty, ms, started) != 0) break;
    int ok = q->count > 0;
    if (ok) {
        memcpy(item, q->items + q->first * size, size);
        q->first = q->first + 1 == q->capacity ? 0 : q->first + 1;
        q->count--;
        _sc_cond_signal(&q->not_full);
    }
    _sc_mutex_unlock(&q->lock);
    return ok ? 0 : -1;
}

/* Add a copy of *item at the end. Waits while the queue is full. -1 if it has
 * been closed. */
#define sc_queue_push(q, item)         _sc_queue_push((q), (item), sizeof *(item), _SC_QUEUE_FOREVER)
/* Never waits: -1 if it is full or closed. */
#define sc_queue_try_push(q, item)     _sc_queue_push((q), (item), sizeof *(item), _SC_QUEUE_TRY)
/* Waits at most `ms` milliseconds. */
#define sc_queue_push_ms(q, item, ms)  _sc_queue_push((q), (item), sizeof *(item), (int64_t)(unsigned)(ms))

/* Move the first item to *item. Waits while the queue is empty. -1 once it is
 * closed and everything has been taken out. */
#define sc_queue_pop(q, item)          _sc_queue_pop((q), (item), sizeof *(item), _SC_QUEUE_FOREVER)
/* Never waits: -1 if it is empty. */
#define sc_queue_try_pop(q, item)      _sc_queue_pop((q), (item), sizeof *(item), _SC_QUEUE_TRY)
/* Waits at most `ms` milliseconds. */
#define sc_queue_pop_ms(q, item, ms)   _sc_queue_pop((q), (item), sizeof *(item), (int64_t)(unsigned)(ms))

/* Nothing can be added any more. Threads that wait wake up; what is in the
 * queue can still be taken out. */
static inline void sc_queue_close(sc_queue_t *q) {
    _sc_mutex_lock(&q->lock);
    q->closed = 1;
    _sc_cond_broadcast(&q->not_empty);
    _sc_cond_broadcast(&q->not_full);
    _sc_mutex_unlock(&q->lock);
}

/* The answer can be outdated at once. */
static inline size_t sc_queue_count(sc_queue_t *q) {
    _sc_mutex_lock(&q->lock);
    size_t n = q->count;
    _sc_mutex_unlock(&q->lock);
    return n;
}

#define SC_RINGBUF_VERSION_MAJOR 1
#define SC_RINGBUF_VERSION_MINOR 2
#define SC_RINGBUF_VERSION_PATCH 0

#endif /* SC_RINGBUF_H */
