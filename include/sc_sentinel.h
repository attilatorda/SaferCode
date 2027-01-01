#ifndef SC_SENTINEL_H
#define SC_SENTINEL_H

/*
 * sc_sentinel.h
 * Debug allocator that catches heap corruption and invalid frees.
 *
 * @sc_version 0.13.0
 *
 * Define SC_DEBUG_SENTINEL for the whole program (every .c file) to enable it.
 * Without it these functions are plain malloc/realloc/free.
 *
 * Each block gets guard bytes on both sides:
 *   [ SC_SENTINEL_SIZE bytes ][ user data ][ SC_SENTINEL_SIZE bytes ]
 *
 * Guards are checked when a block is freed or resized, when you call
 * sc_sentinel_check_all(), and periodically by an optional background thread
 * (sc_sentinel_start / sc_sentinel_stop). No set-up call is needed to allocate.
 *
 * What it detects:
 *   - writes just before or just after a block
 *   - freeing or resizing a pointer that SaferCode did not allocate, or that
 *     was already freed
 * What it does not detect:
 *   - reads out of bounds, writes that jump over the guard bytes, and use of
 *     memory after it was freed. Use AddressSanitizer for those.
 *
 * A problem is a panic by default (see sc_panic.h). Call
 * sc_sentinel_set_mode(SC_SENTINEL_REPORT) to print it and carry on.
 *
 * All functions are thread-safe and share one registry across all .c files.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sc_panic.h"

#ifdef SC_DEBUG_SENTINEL
#  include "sc_sync.h"
#endif

/* ======================================================================
 * Configuration (define before including, identically in every file)
 * ====================================================================== */
#ifndef SC_SENTINEL_SIZE
#  define SC_SENTINEL_SIZE 16               /* guard bytes on each side */
#endif
#ifndef SC_SENTINEL_PATTERN
#  define SC_SENTINEL_PATTERN 0xAB
#endif
#ifndef SC_SENTINEL_CHECK_INTERVAL_MS
#  define SC_SENTINEL_CHECK_INTERVAL_MS 500
#endif

/* Anything else would hand out misaligned memory. */
#if SC_SENTINEL_SIZE < 16 || SC_SENTINEL_SIZE % 16 != 0
#  error "SC_SENTINEL_SIZE must be a multiple of 16"
#endif

typedef enum {
    SC_SENTINEL_PANIC  = 0,   /* report through SC_PANIC (default) */
    SC_SENTINEL_REPORT = 1    /* print to stderr and continue */
} sc_sentinel_mode_t;

#ifndef SC_SENTINEL_DEFAULT_MODE
#  define SC_SENTINEL_DEFAULT_MODE SC_SENTINEL_PANIC
#endif

#ifdef SC_DEBUG_SENTINEL

/* ======================================================================
 * Registry of live blocks: a hash table keyed by user pointer
 * ====================================================================== */
typedef struct sc_sentinel_block {
    struct sc_sentinel_block *next;
    uint8_t    *user_ptr;     /* what the caller sees */
    uint8_t    *base_ptr;     /* what malloc returned */
    size_t      user_size;
    const char *file;         /* where it was allocated; may be NULL */
    int         line;
    int         reported;     /* corruption already reported once */
} sc_sentinel_block;

typedef struct {
    _sc_mutex_t         lock;
    _sc_cond_t          wake;
    sc_sentinel_block **buckets;
    size_t              bucket_count;   /* zero or a power of two */
    size_t              live_blocks;
    size_t              live_bytes;
    size_t              error_count;
    sc_sentinel_mode_t  mode;
    int                 running;
    _sc_os_thread_t     thread;
} _sc_sentinel_state_t;

SC_SHARED _sc_sentinel_state_t _sc_sentinel = {
    .lock = _SC_MUTEX_INIT,
    .wake = _SC_COND_INIT,
    .mode = SC_SENTINEL_DEFAULT_MODE
};

#define _SC_SENTINEL_UNDERFLOW 1
#define _SC_SENTINEL_OVERFLOW  2

static inline size_t _sc_sentinel_slot(const void *ptr, size_t bucket_count) {
    uint64_t h = (uint64_t)((uintptr_t)ptr >> 4) * UINT64_C(0x9E3779B97F4A7C15);
    return (size_t)(h >> 32) & (bucket_count - 1);
}

/* Lock held. Returns the link that points at the block, or NULL. */
static inline sc_sentinel_block **_sc_sentinel_find(const void *ptr) {
    if (_sc_sentinel.bucket_count == 0) return NULL;
    sc_sentinel_block **link =
        &_sc_sentinel.buckets[_sc_sentinel_slot(ptr, _sc_sentinel.bucket_count)];
    while (*link && (*link)->user_ptr != (const uint8_t*)ptr) link = &(*link)->next;
    return *link ? link : NULL;
}

/* Lock held. Returns 0, or -1 if no table could be allocated at all. */
static inline int _sc_sentinel_insert(sc_sentinel_block *b) {
    if (_sc_sentinel.live_blocks >= _sc_sentinel.bucket_count) {
        size_t new_count = _sc_sentinel.bucket_count ? _sc_sentinel.bucket_count * 2 : 256;
        sc_sentinel_block **table =
            (sc_sentinel_block**)SC_RAW_CALLOC(new_count, sizeof *table);
        if (table) {
            for (size_t i = 0; i < _sc_sentinel.bucket_count; i++) {
                sc_sentinel_block *cur = _sc_sentinel.buckets[i];
                while (cur) {
                    sc_sentinel_block *next = cur->next;
                    size_t slot = _sc_sentinel_slot(cur->user_ptr, new_count);
                    cur->next = table[slot];
                    table[slot] = cur;
                    cur = next;
                }
            }
            SC_RAW_FREE(_sc_sentinel.buckets);
            _sc_sentinel.buckets      = table;
            _sc_sentinel.bucket_count = new_count;
        } else if (_sc_sentinel.bucket_count == 0) {
            return -1;
        }
    }
    size_t slot = _sc_sentinel_slot(b->user_ptr, _sc_sentinel.bucket_count);
    b->next = _sc_sentinel.buckets[slot];
    _sc_sentinel.buckets[slot] = b;
    _sc_sentinel.live_blocks++;
    _sc_sentinel.live_bytes += b->user_size;
    return 0;
}

/* Lock held. Removes the block from the table and returns it, or NULL. */
static inline sc_sentinel_block *_sc_sentinel_take(const void *ptr) {
    sc_sentinel_block **link = _sc_sentinel_find(ptr);
    if (!link) return NULL;
    sc_sentinel_block *b = *link;
    *link = b->next;
    _sc_sentinel.live_blocks--;
    _sc_sentinel.live_bytes -= b->user_size;
    return b;
}

/* ======================================================================
 * Checking and reporting
 * ====================================================================== */
static inline int _sc_sentinel_inspect(const sc_sentinel_block *b) {
    int damage = 0;
    const uint8_t *after = b->user_ptr + b->user_size;
    for (size_t i = 0; i < SC_SENTINEL_SIZE; i++) {
        if (b->base_ptr[i] != (uint8_t)SC_SENTINEL_PATTERN) damage |= _SC_SENTINEL_UNDERFLOW;
        if (after[i]       != (uint8_t)SC_SENTINEL_PATTERN) damage |= _SC_SENTINEL_OVERFLOW;
    }
    return damage;
}

/* Lock must not be held: the panic handler may allocate. */
static inline void _sc_sentinel_raise(const char *msg) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    _sc_sentinel.error_count++;
    sc_sentinel_mode_t mode = _sc_sentinel.mode;
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (mode == SC_SENTINEL_REPORT) fprintf(stderr, "%s\n", msg);
    else                            SC_PANIC(msg);
}

static inline void _sc_sentinel_report_damage(const sc_sentinel_block *b, int damage) {
    char msg[512];
    const char *kind = damage == _SC_SENTINEL_UNDERFLOW ? "UNDERFLOW"
                     : damage == _SC_SENTINEL_OVERFLOW  ? "OVERFLOW"
                                                        : "UNDERFLOW and OVERFLOW";
    (void)snprintf(msg, sizeof msg,
                   "[SC_SENTINEL] %s at block size %zu, address %p, allocated at %s:%d",
                   kind, b->user_size, (void*)b->user_ptr,
                   b->file ? b->file : "unknown", b->line);
    _sc_sentinel_raise(msg);
}

static inline void _sc_sentinel_report_unknown(const char *operation, const void *ptr,
                                               const char *file, int line) {
    char msg[512];
    (void)snprintf(msg, sizeof msg,
                   "[SC_SENTINEL] INVALID %s of %p at %s:%d: "
                   "not a live SaferCode block (double free?)",
                   operation, (void*)(uintptr_t)ptr, file ? file : "unknown", line);
    _sc_sentinel_raise(msg);
}

/* Check every live block. Returns how many are corrupted right now.
 * Each damaged block is reported once. */
static inline size_t sc_sentinel_check_all(void) {
    enum { MAX_REPORTS = 8 };
    sc_sentinel_block found[MAX_REPORTS];
    int    damage[MAX_REPORTS];
    size_t corrupted = 0, pending = 0;

    _sc_mutex_lock(&_sc_sentinel.lock);
    for (size_t i = 0; i < _sc_sentinel.bucket_count; i++) {
        for (sc_sentinel_block *b = _sc_sentinel.buckets[i]; b; b = b->next) {
            int d = _sc_sentinel_inspect(b);
            if (!d) continue;
            corrupted++;
            if (!b->reported && pending < MAX_REPORTS) {
                b->reported     = 1;
                found[pending]  = *b;
                damage[pending] = d;
                pending++;
            }
        }
    }
    _sc_mutex_unlock(&_sc_sentinel.lock);

    for (size_t i = 0; i < pending; i++) _sc_sentinel_report_damage(&found[i], damage[i]);
    return corrupted;
}

/* ======================================================================
 * Background checker
 * ====================================================================== */
static inline void _sc_sentinel_loop(void *unused) {
    (void)unused;
    _sc_mutex_lock(&_sc_sentinel.lock);
    while (_sc_sentinel.running) {
        _sc_mutex_unlock(&_sc_sentinel.lock);
        (void)sc_sentinel_check_all();
        _sc_mutex_lock(&_sc_sentinel.lock);
        if (_sc_sentinel.running)
            (void)_sc_cond_wait_ms(&_sc_sentinel.wake, &_sc_sentinel.lock,
                                   SC_SENTINEL_CHECK_INTERVAL_MS);
    }
    _sc_mutex_unlock(&_sc_sentinel.lock);
}

/* Start the background checker. Does nothing if it is already running. */
static inline void sc_sentinel_start(void) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    if (!_sc_sentinel.running) {
        _sc_sentinel.running = 1;
        if (_sc_thread_start(&_sc_sentinel.thread, _sc_sentinel_loop, NULL) != 0) {
            _sc_sentinel.running = 0;
            fprintf(stderr, "[SC_SENTINEL] could not start the background checker\n");
        }
    }
    _sc_mutex_unlock(&_sc_sentinel.lock);
}

/* Stop the background checker and wait for it. Blocks stay registered. */
static inline void sc_sentinel_stop(void) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    int was_running = _sc_sentinel.running;
    _sc_os_thread_t thread = _sc_sentinel.thread;
    _sc_sentinel.running = 0;
    _sc_cond_broadcast(&_sc_sentinel.wake);
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (was_running) _sc_thread_join(thread);
}

/* ======================================================================
 * Settings and statistics
 * ====================================================================== */
static inline void sc_sentinel_set_mode(sc_sentinel_mode_t mode) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    _sc_sentinel.mode = mode;
    _sc_mutex_unlock(&_sc_sentinel.lock);
}

static inline size_t _sc_sentinel_read(const size_t *field) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    size_t v = *field;
    _sc_mutex_unlock(&_sc_sentinel.lock);
    return v;
}
static inline size_t sc_sentinel_live_blocks(void) { return _sc_sentinel_read(&_sc_sentinel.live_blocks); }
static inline size_t sc_sentinel_live_bytes(void)  { return _sc_sentinel_read(&_sc_sentinel.live_bytes); }
static inline size_t sc_sentinel_error_count(void) { return _sc_sentinel_read(&_sc_sentinel.error_count); }

/* ======================================================================
 * Allocation
 * ====================================================================== */
static inline void *sc_sentinel_alloc_at(size_t user_bytes, const char *file, int line) {
    size_t total;
    if (sc_size_add(user_bytes, 2 * (size_t)SC_SENTINEL_SIZE, &total) != 0) return NULL;

    uint8_t *raw = (uint8_t*)SC_RAW_MALLOC(total);
    sc_sentinel_block *b = (sc_sentinel_block*)SC_RAW_MALLOC(sizeof *b);
    if (!raw || !b) {
        SC_RAW_FREE(raw);
        SC_RAW_FREE(b);
        return NULL;
    }
    memset(raw, SC_SENTINEL_PATTERN, SC_SENTINEL_SIZE);
    memset(raw + SC_SENTINEL_SIZE + user_bytes, SC_SENTINEL_PATTERN, SC_SENTINEL_SIZE);

    b->next      = NULL;
    b->user_ptr  = raw + SC_SENTINEL_SIZE;
    b->base_ptr  = raw;
    b->user_size = user_bytes;
    b->file      = file;
    b->line      = line;
    b->reported  = 0;

    _sc_mutex_lock(&_sc_sentinel.lock);
    int rc = _sc_sentinel_insert(b);
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (rc != 0) {
        SC_RAW_FREE(raw);
        SC_RAW_FREE(b);
        return NULL;
    }
    return raw + SC_SENTINEL_SIZE;
}

static inline void *sc_sentinel_alloc_zero_at(size_t user_bytes, const char *file, int line) {
    void *p = sc_sentinel_alloc_at(user_bytes, file, line);
    if (p) memset(p, 0, user_bytes);
    return p;
}

static inline void sc_sentinel_free_at(void *ptr, const char *file, int line) {
    if (!ptr) return;
    _sc_mutex_lock(&_sc_sentinel.lock);
    sc_sentinel_block *b = _sc_sentinel_take(ptr);
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (!b) {
        _sc_sentinel_report_unknown("FREE", ptr, file, line);
        return;   /* freeing it for real could corrupt the heap */
    }
    int damage = _sc_sentinel_inspect(b);
    if (damage && !b->reported) _sc_sentinel_report_damage(b, damage);
    SC_RAW_FREE(b->base_ptr);
    SC_RAW_FREE(b);
}

/* Like realloc, except that new_bytes == 0 always frees and returns NULL.
 * If it fails, it returns NULL and the old block stays valid. */
static inline void *sc_sentinel_realloc_at(void *ptr, size_t new_bytes,
                                           const char *file, int line) {
    if (!ptr) return sc_sentinel_alloc_at(new_bytes, file, line);
    if (new_bytes == 0) {
        sc_sentinel_free_at(ptr, file, line);
        return NULL;
    }

    sc_sentinel_block old;
    int damage = 0;
    memset(&old, 0, sizeof old);
    _sc_mutex_lock(&_sc_sentinel.lock);
    sc_sentinel_block **link = _sc_sentinel_find(ptr);
    if (link) {
        old    = **link;
        damage = _sc_sentinel_inspect(*link);
        if (damage) (*link)->reported = 1;
    }
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (!link) {
        _sc_sentinel_report_unknown("REALLOC", ptr, file, line);
        return NULL;
    }
    if (damage && !old.reported) _sc_sentinel_report_damage(&old, damage);

    void *fresh = sc_sentinel_alloc_at(new_bytes, file, line);
    if (!fresh) return NULL;
    memcpy(fresh, ptr, old.user_size < new_bytes ? old.user_size : new_bytes);
    sc_sentinel_free_at(ptr, file, line);
    return fresh;
}

#else /* !SC_DEBUG_SENTINEL: no guards, no registry, no cost */

static inline size_t sc_sentinel_check_all(void)   { return 0; }
static inline void   sc_sentinel_start(void)       { }
static inline void   sc_sentinel_stop(void)        { }
static inline void   sc_sentinel_set_mode(sc_sentinel_mode_t mode) { (void)mode; }
static inline size_t sc_sentinel_live_blocks(void) { return 0; }
static inline size_t sc_sentinel_live_bytes(void)  { return 0; }
static inline size_t sc_sentinel_error_count(void) { return 0; }

static inline void *sc_sentinel_alloc_at(size_t user_bytes, const char *file, int line) {
    (void)file; (void)line;
    return SC_RAW_MALLOC(user_bytes);
}
static inline void *sc_sentinel_alloc_zero_at(size_t user_bytes, const char *file, int line) {
    (void)file; (void)line;
    return SC_RAW_CALLOC(1, user_bytes);
}
static inline void sc_sentinel_free_at(void *ptr, const char *file, int line) {
    (void)file; (void)line;
    SC_RAW_FREE(ptr);
}
static inline void *sc_sentinel_realloc_at(void *ptr, size_t new_bytes,
                                           const char *file, int line) {
    (void)file; (void)line;
    if (new_bytes == 0 && ptr) {
        SC_RAW_FREE(ptr);
        return NULL;
    }
    return SC_RAW_REALLOC(ptr, new_bytes);
}

#endif /* SC_DEBUG_SENTINEL */

/* Versions without a source location. SC_ALLOC and friends record it. */
static inline void *sc_sentinel_alloc(size_t user_bytes) {
    return sc_sentinel_alloc_at(user_bytes, NULL, 0);
}
static inline void *sc_sentinel_realloc(void *ptr, size_t new_bytes) {
    return sc_sentinel_realloc_at(ptr, new_bytes, NULL, 0);
}
static inline void sc_sentinel_free(void *ptr) {
    sc_sentinel_free_at(ptr, NULL, 0);
}

#define SC_SENTINEL_VERSION_MAJOR 0
#define SC_SENTINEL_VERSION_MINOR 13
#define SC_SENTINEL_VERSION_PATCH 0

#endif /* SC_SENTINEL_H */
