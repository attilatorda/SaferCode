#ifndef SC_SENTINEL_H
#define SC_SENTINEL_H

/*
 * sc_sentinel.h
 * Debug allocator that catches heap corruption and invalid frees.
 *
 * @sc_version 1.2.1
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
 *   - leaks: see sc_sentinel_report_leaks()
 * What it does not detect:
 *   - reads out of bounds, writes that jump over the guard bytes, and use of
 *     memory after it was freed. Use AddressSanitizer for those, or guard pages.
 *
 * Guard pages (define SC_SENTINEL_GUARD_PAGES)
 *   Every block gets its own memory pages and ends at a page that nobody may
 *   touch. A read or write behind the block, or anywhere in it after it was
 *   freed, crashes at the very line that does it, which a debugger shows. This
 *   takes at least two pages per block and is slow.
 *
 * Stack traces (define SC_SENTINEL_STACK_DEPTH, for example as 16)
 *   Reports then include the calls that led to the allocation. On Windows they
 *   are shown as program+offset, for addr2line or llvm-symbolizer. There are none
 *   on systems without backtrace(), such as Linux with musl.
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

/* Number of calls to remember for each block. 0 turns stack traces off. */
#ifndef SC_SENTINEL_STACK_DEPTH
#  define SC_SENTINEL_STACK_DEPTH 0
#endif

#ifdef SC_DEBUG_SENTINEL
#  include "sc_sync.h"
#  if defined(SC_SENTINEL_GUARD_PAGES) && !defined(_WIN32)
#    include <sys/mman.h>
#    include <unistd.h>
#  endif
#  if SC_SENTINEL_STACK_DEPTH > 0 && (defined(__GLIBC__) || defined(__APPLE__))
#    include <execinfo.h>
#    include <unistd.h>
#  endif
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
/* Blocks outside these sizes get no guards. Wrong frees and leaks are still
 * found. ALLOC adds 16 bytes to the size. */
#ifndef SC_SENTINEL_MIN_BYTES
#  define SC_SENTINEL_MIN_BYTES 0
#endif
#ifndef SC_SENTINEL_MAX_BYTES
#  define SC_SENTINEL_MAX_BYTES SIZE_MAX
#endif
/* With guard pages: how many freed blocks stay untouchable. */
#ifndef SC_SENTINEL_QUARANTINE
#  define SC_SENTINEL_QUARANTINE 256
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
    size_t      before, after;   /* guard bytes on each side */
    size_t      mapped;       /* with guard pages: the size of all its pages */
    size_t      hidden;       /* bytes at the start that belong to ALLOC */
    uint64_t    number;       /* counts allocations */
    const char *file;         /* where it was allocated; may be NULL */
    int         line;
    int         reported;     /* corruption already reported once */
#if SC_SENTINEL_STACK_DEPTH > 0
    int         calls;
    void       *stack[SC_SENTINEL_STACK_DEPTH];
#endif
} sc_sentinel_block;

typedef struct {
    _sc_mutex_t         lock;
    _sc_cond_t          wake;
    sc_sentinel_block **buckets;
    size_t              bucket_count;   /* zero or a power of two */
    size_t              live_blocks;
    size_t              live_bytes;
    size_t              error_count;
    uint64_t            allocations;    /* ever made */
    int                 report_at_exit;
#ifdef SC_SENTINEL_GUARD_PAGES
    struct { uint8_t *start; size_t size; } quarantine[SC_SENTINEL_QUARANTINE];
    size_t              quarantine_next;
#endif
    sc_sentinel_mode_t  mode;
    unsigned            starts;         /* of the background checker */
    unsigned            running;        /* the number of its start, or 0 */
    size_t              checker;        /* its _sc_thread_self() */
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
    _sc_sentinel.live_bytes += b->user_size - b->hidden;
    return 0;
}

/* Lock held. Removes the block from the table and returns it, or NULL. */
static inline sc_sentinel_block *_sc_sentinel_take(const void *ptr) {
    sc_sentinel_block **link = _sc_sentinel_find(ptr);
    if (!link) return NULL;
    sc_sentinel_block *b = *link;
    *link = b->next;
    _sc_sentinel.live_blocks--;
    _sc_sentinel.live_bytes -= b->user_size - b->hidden;
    return b;
}

/* ======================================================================
 * Memory for one block
 * ====================================================================== */
static inline int _sc_sentinel_wants_guards(size_t bytes) {
    const size_t smallest = SC_SENTINEL_MIN_BYTES, largest = SC_SENTINEL_MAX_BYTES;
    return bytes >= smallest && bytes <= largest;
}

#ifdef SC_SENTINEL_GUARD_PAGES
static inline size_t _sc_sentinel_page_size(void) {
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwPageSize;
#else
    return (size_t)sysconf(_SC_PAGESIZE);
#endif
}
static inline void _sc_sentinel_forbid(uint8_t *start, size_t size) {
#ifdef _WIN32
    DWORD before;
    (void)VirtualProtect(start, size, PAGE_NOACCESS, &before);
#else
    (void)mprotect(start, size, PROT_NONE);
#endif
}
static inline void _sc_sentinel_unmap(uint8_t *start, size_t size) {
    if (!start) return;
#ifdef _WIN32
    (void)size;
    (void)VirtualFree(start, 0, MEM_RELEASE);
#else
    (void)munmap(start, size);
#endif
}
/* [ unused, then guard bytes ][ user data ][ 0 to 15 guard bytes ][ forbidden page ] */
static inline int _sc_sentinel_map(sc_sentinel_block *b) {
    size_t page = _sc_sentinel_page_size(), rounded, data, total;
    if (sc_size_add(b->user_size, 15, &rounded) != 0) return -1;
    rounded = rounded / 16 * 16;
    if (sc_size_add(rounded, SC_SENTINEL_SIZE + page - 1, &data) != 0) return -1;
    data = data / page * page;
    if (sc_size_add(data, page, &total) != 0) return -1;
#ifdef _WIN32
    uint8_t *start = (uint8_t*)VirtualAlloc(NULL, total, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!start) return -1;
#else
    void *mapped = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mapped == MAP_FAILED) return -1;
    uint8_t *start = (uint8_t*)mapped;
#endif
    _sc_sentinel_forbid(start + data, page);
    b->mapped   = total;
    b->base_ptr = start;
    b->user_ptr = start + data - rounded;
    b->before   = SC_SENTINEL_SIZE;
    b->after    = rounded - b->user_size;
    return 0;
}
#endif

/* Sets base_ptr, user_ptr, before and after. 0, or -1 if memory runs out. */
static inline int _sc_sentinel_obtain(sc_sentinel_block *b) {
    size_t total, guard = _sc_sentinel_wants_guards(b->user_size) ? SC_SENTINEL_SIZE : 0;
#ifdef SC_SENTINEL_GUARD_PAGES
    if (guard) return _sc_sentinel_map(b);
#endif
    if (sc_size_add(b->user_size, 2 * guard, &total) != 0) return -1;
    b->base_ptr = (uint8_t*)SC_RAW_MALLOC(total ? total : 1);
    if (!b->base_ptr) return -1;
    b->user_ptr = b->base_ptr + guard;
    b->before   = b->after = guard;
    return 0;
}

static inline void _sc_sentinel_give_back(const sc_sentinel_block *b) {
#ifdef SC_SENTINEL_GUARD_PAGES
    if (b->mapped) {
        /* Keep the pages for a while, so that late users of the block crash. */
        _sc_sentinel_forbid(b->base_ptr, b->mapped);
        _sc_mutex_lock(&_sc_sentinel.lock);
        size_t   at   = _sc_sentinel.quarantine_next++ % SC_SENTINEL_QUARANTINE;
        uint8_t *old  = _sc_sentinel.quarantine[at].start;
        size_t   size = _sc_sentinel.quarantine[at].size;
        _sc_sentinel.quarantine[at].start = b->base_ptr;
        _sc_sentinel.quarantine[at].size  = b->mapped;
        _sc_mutex_unlock(&_sc_sentinel.lock);
        _sc_sentinel_unmap(old, size);
        return;
    }
#endif
    SC_RAW_FREE(b->base_ptr);
}

/* ======================================================================
 * Stack traces
 * ====================================================================== */
#if SC_SENTINEL_STACK_DEPTH > 0
static inline int _sc_sentinel_capture(void **stack) {
#if defined(_WIN32)
    return (int)RtlCaptureStackBackTrace(1, SC_SENTINEL_STACK_DEPTH, stack, NULL);
#elif defined(__GLIBC__) || defined(__APPLE__)
    return backtrace(stack, SC_SENTINEL_STACK_DEPTH);
#else
    (void)stack;
    return 0;
#endif
}
static inline void _sc_sentinel_print_stack(const char *title, void *const *stack, int calls) {
    if (calls <= 0) return;
    fprintf(stderr, "[SC_SENTINEL] %s\n", title);
#if defined(_WIN32)
    for (int i = 0; i < calls; i++) {
        HMODULE module = NULL;
        char    path[MAX_PATH] = "";
        (void)GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 (const char*)stack[i], &module);
        if (module) (void)GetModuleFileNameA(module, path, sizeof path);
        const char *name = strrchr(path, '\\');
        fprintf(stderr, "    %s+0x%llx\n", name ? name + 1 : "?",
                (unsigned long long)((uintptr_t)stack[i] - (uintptr_t)module));
    }
#elif defined(__GLIBC__) || defined(__APPLE__)
    fflush(stderr);
    backtrace_symbols_fd((void *const*)stack, calls, 2);
#else
    (void)stack;
#endif
}
#  define _SC_SENTINEL_PRINT_STACK(b) \
    _sc_sentinel_print_stack("the block was allocated by", (b)->stack, (b)->calls)
#else
#  define _SC_SENTINEL_PRINT_STACK(b) ((void)0)
#endif

/* ======================================================================
 * Checking and reporting
 * ====================================================================== */
static inline int _sc_sentinel_inspect(const sc_sentinel_block *b) {
    int damage = 0;
    const uint8_t *after = b->user_ptr + b->user_size;
    for (size_t i = 1; i <= b->before; i++)
        if (*(b->user_ptr - i) != (uint8_t)SC_SENTINEL_PATTERN) damage |= _SC_SENTINEL_UNDERFLOW;
    for (size_t i = 0; i < b->after; i++)
        if (after[i] != (uint8_t)SC_SENTINEL_PATTERN) damage |= _SC_SENTINEL_OVERFLOW;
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
                   "[SC_SENTINEL] %s at block size %llu, address %p, allocated at %s:%d",
                   kind, (unsigned long long)(b->user_size - b->hidden), (void*)(b->user_ptr + b->hidden),
                   b->file ? b->file : "unknown", b->line);
    _SC_SENTINEL_PRINT_STACK(b);
    _sc_sentinel_raise(msg);
}

static inline void _sc_sentinel_report_unknown(const char *operation, const void *ptr,
                                               const char *file, int line) {
    char msg[512];
    (void)snprintf(msg, sizeof msg,
                   "[SC_SENTINEL] INVALID %s of %p at %s:%d: "
                   "not a live SaferCode block (double free?)",
                   operation, (void*)(uintptr_t)ptr, file ? file : "unknown", line);
#if SC_SENTINEL_STACK_DEPTH > 0
    void *stack[SC_SENTINEL_STACK_DEPTH];
    _sc_sentinel_print_stack("the wrong pointer came from", stack, _sc_sentinel_capture(stack));
#endif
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
 * Leaks
 * ====================================================================== */
static inline int _sc_sentinel_by_number(const void *a, const void *b) {
    uint64_t x = ((const sc_sentinel_block*)a)->number, y = ((const sc_sentinel_block*)b)->number;
    return (x > y) - (x < y);
}

/* Print every block that is still allocated, at most 32 of them in detail.
 * Returns how many there are. */
static inline size_t sc_sentinel_report_leaks(void) {
    enum { MAX_REPORTS = 32 };
    size_t found = 0, blocks, bytes = 0;
    sc_sentinel_block *list = (sc_sentinel_block*)SC_RAW_MALLOC(MAX_REPORTS * sizeof *list);
    _sc_mutex_lock(&_sc_sentinel.lock);
    blocks = _sc_sentinel.live_blocks;
    for (size_t i = 0; i < _sc_sentinel.bucket_count; i++)
        for (const sc_sentinel_block *b = _sc_sentinel.buckets[i]; b; b = b->next) {
            bytes += b->user_size - b->hidden;
            if (list && found < MAX_REPORTS) list[found++] = *b;
        }
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (found > 1) qsort(list, found, sizeof *list, _sc_sentinel_by_number);
    for (size_t i = 0; i < found; i++) {
        fprintf(stderr, "[SC_SENTINEL] LEAK of %llu bytes, allocated at %s:%d\n",
                (unsigned long long)(list[i].user_size - list[i].hidden),
                list[i].file ? list[i].file : "unknown", list[i].line);
        _SC_SENTINEL_PRINT_STACK(&list[i]);
    }
    if (blocks > 0) fprintf(stderr, "[SC_SENTINEL] %llu blocks with %llu bytes were not freed\n",
                            (unsigned long long)blocks, (unsigned long long)bytes);
    SC_RAW_FREE(list);
    return blocks;
}

static inline void _sc_sentinel_at_exit(void) { (void)sc_sentinel_report_leaks(); }

/* Do that when the program ends normally. Call it at the start of main(). */
static inline void sc_sentinel_report_leaks_at_exit(void) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    int already = _sc_sentinel.report_at_exit;
    _sc_sentinel.report_at_exit = 1;
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (!already) (void)atexit(_sc_sentinel_at_exit);
}

/* ======================================================================
 * Background checker
 * ====================================================================== */
/* Ends as soon as it is not the newest one any more. Otherwise it could miss that it was
 * stopped, if another thread starts a new one at once. */
static inline void _sc_sentinel_loop(void *number) {
    const unsigned mine = (unsigned)(uintptr_t)number;
    _sc_mutex_lock(&_sc_sentinel.lock);
    if (_sc_sentinel.running == mine) _sc_sentinel.checker = _sc_thread_self();
    while (_sc_sentinel.running == mine) {
        _sc_mutex_unlock(&_sc_sentinel.lock);
        (void)sc_sentinel_check_all();
        _sc_mutex_lock(&_sc_sentinel.lock);
        if (_sc_sentinel.running == mine)
            (void)_sc_cond_wait_ms(&_sc_sentinel.wake, &_sc_sentinel.lock,
                                   SC_SENTINEL_CHECK_INTERVAL_MS);
    }
    _sc_mutex_unlock(&_sc_sentinel.lock);
}

/* Start the background checker. Does nothing if it is already running. */
static inline void sc_sentinel_start(void) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    if (!_sc_sentinel.running) {
        if (++_sc_sentinel.starts == 0) _sc_sentinel.starts = 1;
        _sc_sentinel.running = _sc_sentinel.starts;
        _sc_sentinel.checker = 0;
        if (_sc_thread_start(&_sc_sentinel.thread, _sc_sentinel_loop,
                             (void*)(uintptr_t)_sc_sentinel.running) != 0) {
            _sc_sentinel.running = 0;
            fprintf(stderr, "[SC_SENTINEL] could not start the background checker\n");
        }
    }
    _sc_mutex_unlock(&_sc_sentinel.lock);
}

/* Stop the background checker and wait for it. Blocks stay registered. A panic handler
 * may call this, too: then it can be the checker itself, which does not wait. */
static inline void sc_sentinel_stop(void) {
    _sc_mutex_lock(&_sc_sentinel.lock);
    int was_running = _sc_sentinel.running != 0;
    int is_myself   = _sc_sentinel.checker == _sc_thread_self();
    _sc_os_thread_t thread = _sc_sentinel.thread;
    _sc_sentinel.running = 0;
    _sc_cond_broadcast(&_sc_sentinel.wake);
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (was_running && is_myself) _sc_thread_detach(thread);
    else if (was_running)         _sc_thread_join(thread);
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
/* The first `hidden` bytes belong to ALLOC; reports leave them out. */
static inline void *_sc_sentinel_alloc_hidden(size_t user_bytes, size_t hidden, const char *file, int line) {
    sc_sentinel_block *b = (sc_sentinel_block*)SC_RAW_MALLOC(sizeof *b);
    if (!b) return NULL;
    memset(b, 0, sizeof *b);
    b->user_size = user_bytes;
    b->hidden    = hidden;
    b->file      = file;
    b->line      = line;
    if (_sc_sentinel_obtain(b) != 0) {
        SC_RAW_FREE(b);
        return NULL;
    }
    uint8_t *user = b->user_ptr;
    memset(user - b->before, SC_SENTINEL_PATTERN, b->before);
    memset(user + user_bytes, SC_SENTINEL_PATTERN, b->after);
#if SC_SENTINEL_STACK_DEPTH > 0
    b->calls = _sc_sentinel_capture(b->stack);
#endif

    _sc_mutex_lock(&_sc_sentinel.lock);
    b->number = ++_sc_sentinel.allocations;
    int rc = _sc_sentinel_insert(b);
    _sc_mutex_unlock(&_sc_sentinel.lock);
    if (rc != 0) {
        _sc_sentinel_give_back(b);
        SC_RAW_FREE(b);
        return NULL;
    }
    return user;
}
static inline void *sc_sentinel_alloc_at(size_t user_bytes, const char *file, int line) {
    return _sc_sentinel_alloc_hidden(user_bytes, 0, file, line);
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
    _sc_sentinel_give_back(b);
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

    void *fresh = _sc_sentinel_alloc_hidden(new_bytes, old.hidden, file, line);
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
static inline size_t sc_sentinel_report_leaks(void) { return 0; }
static inline void   sc_sentinel_report_leaks_at_exit(void) { }

static inline void *_sc_sentinel_alloc_hidden(size_t user_bytes, size_t hidden, const char *file, int line) {
    (void)hidden; (void)file; (void)line;
    return SC_RAW_MALLOC(user_bytes);
}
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

#define SC_SENTINEL_VERSION_MAJOR 1
#define SC_SENTINEL_VERSION_MINOR 2
#define SC_SENTINEL_VERSION_PATCH 1

#endif /* SC_SENTINEL_H */
