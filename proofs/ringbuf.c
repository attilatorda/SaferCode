/* sc_ringbuf.h: queues between threads. */
#include "contracts.h"
#include "sc_sync.h"

/* The proof of the queue without a lock. CBMC looks at one thread, and the other one is
 * replaced by everything that it could do in between:
 *
 *   - Only the writer changes `written`, and only the reader changes `read`. Both only grow.
 *   - At every moment 0 <= written - read <= capacity. This is what has to be kept.
 *   - So a thread that looks at the counter of the other one can find any value that is not
 *     older than the one it saw before, and that keeps this rule.
 *
 * The items from `read` to `written` belong to the reader, all others to the writer. The proof
 * shows that each thread only touches its own ones. Giving an item to the other thread is a
 * release, and seeing it is an acquire, so the item itself needs no atomics. */
static volatile size_t *counter_of_other;
static size_t newest;                    /* how far the other thread can be at this moment */
static size_t seen;
static size_t other_thread_load(const volatile size_t *p) {
    PROVE(p == counter_of_other);
    size_t value = ANY(size_t);
    ASSUME(value - seen <= newest - seen);        /* between what was seen and the newest */
    return seen = value;
}
static volatile size_t *own_counter;
static int    stores;
static size_t stored;
static _Bool  item_done;
static void check_item(void);
static void own_store(volatile size_t *p, size_t value) {
    PROVE(p == own_counter);
    check_item();                                 /* the item is ready before it is given away */
    stores++;
    stored = value;
    *p = value;
}
#define _sc_atomic_load_size  other_thread_load
#define _sc_atomic_store_size own_store
#include "sc_ringbuf.h"
#undef _sc_atomic_load_size
#undef _sc_atomic_store_size

static sc_ringbuf_t rb;
static uint32_t     item;
static size_t       own_index;
static _Bool        writing;
static void check_item(void) {
    PROVE(((uint32_t*)(void*)rb.items)[own_index] == item);
    item_done = 1;
}

/* A queue of any size in any state that keeps the rule. */
static uint32_t *any_ring(void) {
    unsigned bits = ANY(uint32_t);
    ASSUME(bits <= 20);
    memset(&rb, 0, sizeof rb);
    rb.capacity  = (size_t)1 << bits;
    rb.item_size = sizeof(uint32_t);
    uint32_t *items = (uint32_t*)malloc(rb.capacity * sizeof(uint32_t));
    ASSUME(items != NULL);
    rb.items   = (unsigned char*)items;
    rb.read    = ANY(size_t);
    rb.written = ANY(size_t);                     /* they may also have wrapped around */
    ASSUME(rb.written - rb.read <= rb.capacity);
    return items;
}

/* Writing to the queue without a lock. The writer never touches an item that the reader could
 * be reading, the item is complete before the reader can see it, the rule is kept, and the
 * queue only says "full" if it was full. Any capacity up to 2^20, any state, whatever the
 * reader does at the same time.
 *
 * solver: bitwuzla
 * bug: sc_ringbuf.h: if (written - rb->read_seen == rb->capacity) return -1; =>
 * bug: sc_ringbuf.h: if (written - rb->read_seen == rb->capacity) { => if (written - rb->read_seen == rb->capacity + 1) {
 * bug: sc_ringbuf.h: _sc_atomic_store_size(&rb->written, written + 1); return 0; => _sc_atomic_store_size(&rb->written, written + 2); return 0;
 */
PROOF(ring_push) {
    uint32_t *items = any_ring(), before = 0;
    size_t k = ANY(size_t), written = rb.written, read_at_start = rb.read;
    rb.read_seen = ANY(size_t);                   /* an old value of read */
    ASSUME(written - rb.read_seen <= rb.capacity && read_at_start - rb.read_seen <= written - rb.read_seen);
    counter_of_other = &rb.read;
    own_counter      = &rb.written;
    seen             = rb.read_seen;
    newest           = ANY(size_t);               /* the reader goes on meanwhile */
    ASSUME(newest - read_at_start <= written - read_at_start);
    item      = ANY(uint32_t);
    own_index = written & (rb.capacity - 1);
    _Bool readers = k - newest < written - newest;       /* item number k belongs to the reader */
    if (readers) before = items[k & (rb.capacity - 1)];
    int rc = sc_ringbuf_push(&rb, &item);
    PROVE(rc == 0 || rc == -1);
    PROVE(stores == (rc == 0) && (rc == -1 || stored == written + 1));
    PROVE(!readers || items[k & (rb.capacity - 1)] == before);
    PROVE(rb.written - newest <= rb.capacity);
    PROVE(rc == 0 || written - seen == rb.capacity);     /* it was full when it looked */
    PROVE(rb.written - rb.read_seen <= rb.capacity);
    free(items);
    END_OF_PROOF;
}

/* Reading from the queue without a lock. The reader only reads items that are complete, gets
 * them in the order in which they were written, each one once, and only says "empty" if the
 * queue was empty. Any capacity up to 2^20, any state, whatever the writer does meanwhile.
 *
 * solver: bitwuzla
 * bug: sc_ringbuf.h: if (read == rb->written_seen) return -1; =>
 * bug: sc_ringbuf.h: memcpy(item, rb->items + (read & (rb->capacity - 1)) * size, size); => memcpy(item, rb->items + ((read + 1) & (rb->capacity - 1)) * size, size);
 * bug: sc_ringbuf.h: _sc_atomic_store_size(&rb->read, read + 1); => _sc_atomic_store_size(&rb->read, read);
 */
PROOF(ring_pop) {
    uint32_t *items = any_ring(), got = 0;
    size_t read = rb.read, written_at_start = rb.written;
    rb.written_seen = ANY(size_t);                /* an old value of written */
    ASSUME(rb.written_seen - read <= written_at_start - read);
    counter_of_other = &rb.written;
    own_counter      = &rb.read;
    seen             = rb.written_seen;
    newest           = ANY(size_t);               /* the writer goes on meanwhile */
    ASSUME(newest - read <= rb.capacity && written_at_start - read <= newest - read);
    own_index = read & (rb.capacity - 1);
    item      = items[own_index];
    int rc = sc_ringbuf_pop(&rb, &got);
    PROVE(rc == 0 || rc == -1);
    PROVE(stores == (rc == 0) && (rc == -1 || stored == read + 1));
    PROVE(rc == -1 || (seen != read && got == item));    /* it is one that was given to the reader */
    PROVE(newest - rb.read <= rb.capacity);
    PROVE(rc == 0 || seen == read);                      /* it was empty when it looked */
    free(items);
    END_OF_PROOF;
}
