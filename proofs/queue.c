/* sc_ringbuf.h: the queue for any number of threads, sc_queue_t. */
#include "contracts.h"
#include "sc_ringbuf.h"

/* All threads change the queue only while they have the lock. So it is enough to show: if the
 * rule holds when a thread gets the lock, it holds when the thread gives it back. While the
 * lock is free, the other threads can do anything that keeps the rule. */
static sc_queue_t q;
static _Bool      locked;
static int        waits, woke_reader, woke_writer;
static uint32_t   any_item;             /* the value of item number any_number, counted from the first */
static size_t     any_number;
static size_t     first_now, count_now;
static _Bool      closed_now;

static _Bool rule(void) { return q.first < q.capacity && q.count <= q.capacity; }
static size_t place(size_t number) {    /* where item `number` is */
    return number < q.capacity - q.first ? q.first + number : number - (q.capacity - q.first);
}
static void others_run(void) {
    q.first  = ANY(size_t);
    q.count  = ANY(size_t);
    q.closed = ANY(_Bool);
    ASSUME(rule());
    if (any_number < q.count) any_item = ((uint32_t*)(void*)q.items)[place(any_number)];
    first_now = q.first; count_now = q.count; closed_now = q.closed;
}
void model_lock(_sc_mutex_t *m)   { PROVE(m == &q.lock && !locked); locked = 1; others_run(); }
void model_unlock(_sc_mutex_t *m) { PROVE(m == &q.lock && locked && rule()); locked = 0; }
void model_signal(_sc_cond_t *c)  { PROVE(locked); if (c == &q.not_empty) woke_reader++; else woke_writer++; }
/* After a wait the queue is in any state again, just as it was when the thread got the lock. So
 * a second wait would show nothing new, and the proof stops waiting after the first one. */
void model_wait(_sc_cond_t *c, _sc_mutex_t *m) {
    PROVE(m == &q.lock && locked && !q.closed && waits == 0);
    PROVE(c == (q.count == 0 ? &q.not_empty : &q.not_full) && (q.count == 0 || q.count == q.capacity));
    _Bool writer = q.count > 0;
    others_run();
    waits++;
    ASSUME(q.closed || (writer ? q.count < q.capacity : q.count > 0));
}
int model_wait_ms(_sc_cond_t *c, _sc_mutex_t *m, unsigned ms) { (void)ms; model_wait(c, m); return ANY(int); }
uint64_t model_clock(void) { return ANY(uint64_t); }

/* A queue with any capacity that holds any number of items. */
static uint32_t *any_queue(void) {
    q.capacity  = ANY(size_t);
    q.item_size = sizeof(uint32_t);
    ASSUME(q.capacity >= 1 && q.capacity <= 1000);
    uint32_t *items = (uint32_t*)malloc(q.capacity * sizeof(uint32_t));
    ASSUME(items != NULL);
    q.items    = (unsigned char*)items;
    any_number = ANY(size_t);
    return items;
}

/* Adding puts the item behind the last one, changes no other item, and wakes a reader. It
 * waits only while the queue is full and open; a closed queue takes nothing more. "try" never
 * waits. Any capacity up to 1000, any state, whatever the other threads do.
 *
 * uses: other-threads
 * unwind: 3
 * solver: bitwuzla
 * bug: sc_ringbuf.h: q->capacity - q->first > q->count => q->capacity - q->first >= q->count
 * bug: sc_ringbuf.h: int ok = !q->closed && q->count < q->capacity; => int ok = q->count < q->capacity;
 * bug: sc_ringbuf.h: _sc_cond_signal(&q->not_empty); => _sc_cond_signal(&q->not_full);
 */
PROOF(queue_push) {
    uint32_t *items = any_queue(), item = ANY(uint32_t);
    int how = ANY(int), rc;
    unsigned ms = ANY(uint32_t);
    if (how == 0)      rc = sc_queue_try_push(&q, &item);
    else if (how == 1) rc = sc_queue_push_ms(&q, &item, ms);
    else               rc = sc_queue_push(&q, &item);
    PROVE(!locked && (how != 0 || waits == 0));
    PROVE((rc == 0) == (!closed_now && count_now < q.capacity));
    PROVE(q.count == count_now + (rc == 0) && q.first == first_now);
    PROVE(rc == -1 || items[place(count_now)] == item);
    PROVE(any_number >= count_now || items[place(any_number)] == any_item);
    PROVE(woke_reader == (rc == 0) && woke_writer == 0 && panics == 0);
    PROVE(how == 0 || how == 1 || rc == 0 || closed_now);
    free(items);
    END_OF_PROOF;
}

/* Taking gives the first item, the others keep their order, and a writer wakes up. It waits only
 * while the queue is empty and open; what is left in a closed queue can still be taken. Any
 * capacity up to 1000, any state, whatever the other threads do.
 *
 * uses: other-threads
 * unwind: 3
 * solver: bitwuzla
 * bug: sc_ringbuf.h: q->first = q->first + 1 == q->capacity ? 0 : q->first + 1; => q->first = q->first + 1;
 * bug: sc_ringbuf.h: int ok = q->count > 0; => int ok = q->count > 0 && !q->closed;
 * bug: sc_ringbuf.h: _sc_cond_signal(&q->not_full); =>
 */
PROOF(queue_pop) {
    uint32_t *items = any_queue(), item = 0;
    int how = ANY(int), rc;
    unsigned ms = ANY(uint32_t);
    if (how == 0)      rc = sc_queue_try_pop(&q, &item);
    else if (how == 1) rc = sc_queue_pop_ms(&q, &item, ms);
    else               rc = sc_queue_pop(&q, &item);
    PROVE(!locked && (how != 0 || waits == 0));
    PROVE((rc == 0) == (count_now > 0));
    PROVE(q.count == count_now - (rc == 0));
    if (rc == 0) {
        PROVE(any_number != 0 || item == any_item);                     /* the first one */
        PROVE(any_number == 0 || any_number >= count_now || items[place(any_number - 1)] == any_item);
    }
    PROVE(woke_writer == (rc == 0) && woke_reader == 0 && panics == 0);
    PROVE(how == 0 || how == 1 || rc == 0 || closed_now);
    free(items);
    END_OF_PROOF;
}
