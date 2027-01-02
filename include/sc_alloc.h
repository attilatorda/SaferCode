#ifndef SC_ALLOC_H
#define SC_ALLOC_H

/*
 * sc_alloc.h
 * ALLOC: one allocation macro that uses whatever memory the caller chose.
 *
 * @sc_version 2.1.0
 *
 * Write a function once, with ALLOC instead of malloc:
 *
 *   char *greet(const char *name) {
 *       size_t n = strlen(name) + 8;
 *       char *s = ALLOC(n);
 *       if (s) snprintf(s, n, "Hello, %s", name);
 *       return s;
 *   }
 *
 * Where the memory comes from is up to the code that calls it:
 *
 *   char *a = greet("heap");              // no scope: malloc
 *   FREE(a);
 *
 *   SC_WITH_ARENA(&arena) {               // from sc_arena.h
 *       char *b = greet("arena");         // lives until the arena is reset
 *   }
 *
 *   SC_WITH_STACK(1024) {                 // from sc_arena.h
 *       char *c = greet("stack");         // no malloc at all; gone after the }
 *   }
 *
 * ALLOC, CALLOC, REALLOC and FREE mirror the C functions. Each block remembers
 * where it came from, so FREE is correct for any of them, in any scope:
 *   - heap memory is freed
 *   - arena and stack memory is reclaimed if it was the newest block, and
 *     otherwise left for the arena to clean up
 *   - a pointer that did not come from ALLOC is a panic (see sc_panic.h), also
 *     in release builds. So is a second FREE, unless the memory has been handed
 *     out again in the meantime.
 *
 * Rules
 *   - Memory from a scope must not be used after that scope has ended. To
 *     return something from inside a scope, allocate it with ALLOC_OUTER, which
 *     uses the scope around the current one. Use it only in the function that
 *     opened the scope.
 *   - Leave a scope with break or by reaching its end. With GCC and Clang you
 *     may also return or goto out of it. MSVC cannot restore the previous
 *     scope in that case.
 *   - Every thread starts without a scope.
 *   - Memory that a library keeps between calls must not depend on its caller's
 *     scope. Allocate it inside SC_WITH_HEAP() or from an arena of your own.
 *     The same goes for strings and string builders that are kept.
 *   - Pair ALLOC with FREE. SC_ALLOC and SC_FREE below are a separate, lower
 *     level: always the heap, and exactly malloc and free in release builds.
 *
 * Define SC_NO_SHORT_NAMES to leave out ALLOC, CALLOC, REALLOC, FREE and
 * ALLOC_OUTER and use the SC_CTX_ names instead.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_memviz.h"
#include "sc_panic.h"
#include "sc_sentinel.h"

/* ======================================================================
 * The heap, directly: malloc and free, guarded when SC_DEBUG_SENTINEL is set
 * ====================================================================== */
#define _SC_ALLOC_AT(sz, file, line)        sc_sentinel_alloc_at((sz), (file), (line))
#define _SC_ALLOC_ZERO_AT(sz, file, line)   sc_sentinel_alloc_zero_at((sz), (file), (line))
#define _SC_REALLOC_AT(p, sz, file, line)   sc_sentinel_realloc_at((p), (sz), (file), (line))
#define _SC_FREE_AT(p, file, line)          sc_sentinel_free_at((p), (file), (line))

#ifdef SC_MEMVIZ
static inline void *_sc_traced_alloc(size_t size, int zero, const char *file, int line) {
    void *p = zero ? _SC_ALLOC_ZERO_AT(size, file, line) : _SC_ALLOC_AT(size, file, line);
    _SC_RECORD_ALLOC(NULL, p, size, file, line);
    return p;
}
static inline void _sc_traced_free(void *ptr, const char *file, int line) {
    _SC_RECORD_FREE(NULL, ptr, 0, file, line);
    _SC_FREE_AT(ptr, file, line);
}
static inline void *_sc_traced_realloc(void *ptr, size_t size, const char *file, int line) {
    _SC_RECORD_FREE(NULL, ptr, 0, file, line);
    void *p = _SC_REALLOC_AT(ptr, size, file, line);
    if (p) _SC_RECORD_ALLOC(NULL, p, size, file, line);
    else if (ptr && size > 0) _sc_memviz_keep(NULL, (uintptr_t)ptr);
    return p;
}
#  define SC_ALLOC(sz)        _sc_traced_alloc((sz), 0, __FILE__, __LINE__)
#  define SC_ALLOC_ZERO(sz)   _sc_traced_alloc((sz), 1, __FILE__, __LINE__)
#  define SC_REALLOC(ptr, sz) _sc_traced_realloc((ptr), (sz), __FILE__, __LINE__)
#  define SC_FREE(ptr)        _sc_traced_free((ptr), __FILE__, __LINE__)
#else
#  define SC_ALLOC(sz)        _SC_ALLOC_AT((sz), __FILE__, __LINE__)
#  define SC_ALLOC_ZERO(sz)   _SC_ALLOC_ZERO_AT((sz), __FILE__, __LINE__)
#  define SC_REALLOC(ptr, sz) _SC_REALLOC_AT((ptr), (sz), __FILE__, __LINE__)
#  define SC_FREE(ptr)        _SC_FREE_AT((ptr), __FILE__, __LINE__)
#endif

/* ======================================================================
 * Allocators
 *
 * To write your own, make sc_allocator_t the first member of a struct and
 * point it at your functions. Blocks must be aligned to 16 bytes. `file` and
 * `line` say where ALLOC was called and may be ignored.
 * ====================================================================== */
typedef struct sc_allocator sc_allocator_t;

typedef struct {
    /* NULL if out of memory. Clear the block if `zero` is set. */
    void *(*alloc)(sc_allocator_t *self, size_t size, int zero, const char *file, int line);
    /* Move or extend. NULL if out of memory; the old block then stays valid. */
    void *(*resize)(sc_allocator_t *self, void *block, size_t old_size, size_t new_size,
                    const char *file, int line);
    void  (*release)(sc_allocator_t *self, void *block, size_t size, const char *file, int line);
} sc_allocator_ops_t;

struct sc_allocator { const sc_allocator_ops_t *ops; };

/* What ALLOC puts in front of every block; see below. */
#define _SC_BLOCK_HEADER 16

static inline void *_sc_heap_alloc(sc_allocator_t *self, size_t size, int zero,
                                   const char *file, int line) {
    (void)self;
#ifdef SC_DEBUG_SENTINEL
    void *block = _sc_sentinel_alloc_hidden(size, _SC_BLOCK_HEADER, file, line);
    if (block && zero) memset(block, 0, size);
    return block;
#else
    return zero ? _SC_ALLOC_ZERO_AT(size, file, line) : _SC_ALLOC_AT(size, file, line);
#endif
}
static inline void *_sc_heap_resize(sc_allocator_t *self, void *block, size_t old_size,
                                    size_t new_size, const char *file, int line) {
    (void)self; (void)old_size;
    return _SC_REALLOC_AT(block, new_size, file, line);
}
static inline void _sc_heap_release(sc_allocator_t *self, void *block, size_t size,
                                    const char *file, int line) {
    (void)self; (void)size;
    _SC_FREE_AT(block, file, line);
}
static const sc_allocator_ops_t _sc_heap_ops = { _sc_heap_alloc, _sc_heap_resize, _sc_heap_release };

SC_SHARED sc_allocator_t _sc_heap = { &_sc_heap_ops };

static inline sc_allocator_t *sc_heap_allocator(void) { return &_sc_heap; }

/* ======================================================================
 * The current scope, one per thread
 * ====================================================================== */
typedef struct {
    sc_allocator_t *current;   /* NULL means the heap */
    sc_allocator_t *outer;     /* what was current before this scope */
} _sc_ctx_t;

SC_SHARED _SC_THREAD_LOCAL _sc_ctx_t _sc_ctx = { NULL, NULL };

/* The allocator ALLOC uses right now. Never NULL. */
static inline sc_allocator_t *sc_ctx_current(void) {
    return _sc_ctx.current ? _sc_ctx.current : &_sc_heap;
}
static inline sc_allocator_t *sc_ctx_outer(void) {
    return _sc_ctx.outer ? _sc_ctx.outer : &_sc_heap;
}

typedef struct {
    int       state;           /* 0 new, 1 active, 2 finished */
    _sc_ctx_t saved;
} sc_ctx_scope_t;

/* GCC sees the address of a local allocator go into _sc_ctx and warns that it
 * dangles. It does not: sc_ctx_leave() takes it out before the scope ends. */
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wdangling-pointer"
#endif
/* Returns 1 the first time and 0 after that: it is a loop condition. */
static inline int sc_ctx_enter(sc_ctx_scope_t *scope, sc_allocator_t *allocator) {
    if (scope->state != 0) return 0;
    scope->state    = 1;
    scope->saved    = _sc_ctx;
    _sc_ctx.outer   = _sc_ctx.current;
    _sc_ctx.current = allocator;
    return 1;
}
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#  pragma GCC diagnostic pop
#endif
static inline void sc_ctx_leave(sc_ctx_scope_t *scope) {
    if (scope->state != 1) return;
    scope->state = 2;
    _sc_ctx      = scope->saved;
}

/* SC_WITH_ALLOCATOR(sc_allocator_t *) { ... } */
#define SC_WITH_ALLOCATOR(allocator) \
    _SC_WITH_ALLOCATOR(allocator, _SC_JOIN(_sc_scope_, __LINE__), _SC_JOIN(_sc_run_, __LINE__))
#define _SC_WITH_ALLOCATOR(allocator, scope, run) \
    for (_SC_ON_EXIT(sc_ctx_leave) sc_ctx_scope_t scope = { 0, { NULL, NULL } }; \
         sc_ctx_enter(&scope, (allocator)); sc_ctx_leave(&scope)) \
        _SC_BODY_ONCE(run)

/* Use the heap inside an arena or stack scope, for something that must
 * outlive it: SC_WITH_HEAP() { cache->name = copy(name); } */
#define SC_WITH_HEAP() SC_WITH_ALLOCATOR(sc_heap_allocator())

/* ======================================================================
 * Blocks: 16 bytes in front of the memory say who owns it
 * ====================================================================== */
typedef union {
    struct {
        sc_allocator_t *owner;
        uint64_t        size_and_check;   /* low 48 bits: size, high 16: check */
    } f;
    unsigned char pad[16];
} _sc_block_t;

_SC_STATIC_ASSERT(sizeof(_sc_block_t) == _SC_BLOCK_HEADER, "block header must keep 16-byte alignment");

#define _SC_BLOCK_MAX_SIZE ((UINT64_C(1) << 48) - 1)

/* Depends on the address, owner and size, so stray data rarely passes. */
static inline uint64_t _sc_block_check(const _sc_block_t *b, const sc_allocator_t *owner,
                                       uint64_t size) {
    uint64_t h = (uint64_t)(uintptr_t)b ^ ((uint64_t)(uintptr_t)owner << 7) ^ (size << 21)
               ^ UINT64_C(0x5AFEC0DE5AFEC0DE);
    h *= UINT64_C(0x9E3779B97F4A7C15);
    return h & ~_SC_BLOCK_MAX_SIZE;
}

static inline void *_sc_block_seal(_sc_block_t *b, sc_allocator_t *owner, size_t size) {
    b->f.owner          = owner;
    b->f.size_and_check = (uint64_t)size | _sc_block_check(b, owner, size);
    return b + 1;
}

/* The block in front of ptr, or NULL (after a panic) if it is not one. */
static inline _sc_block_t *_sc_block_open(void *ptr, size_t *size, const char *what,
                                          const char *file, int line) {
    if ((uintptr_t)ptr % 8 == 0) {
        _sc_block_t *b = (_sc_block_t*)ptr - 1;
        uint64_t n = b->f.size_and_check & _SC_BLOCK_MAX_SIZE;
        if (b->f.size_and_check == (n | _sc_block_check(b, b->f.owner, n))) {
            *size = (size_t)n;
            return b;
        }
    }
    sc_panicf("%s of %p at %s:%d: not memory from ALLOC, already freed, or overwritten",
              what, ptr, file ? file : "unknown", line);
    return NULL;
}

/* ======================================================================
 * Allocation
 * ====================================================================== */

/* How the recorder knows an allocator. */
#define _SC_RECORD_OWNER(owner) ((owner) == &_sc_heap ? NULL : (const void*)(owner))

/* Allocate from a specific allocator, whatever the current scope is. NULL
 * selects the heap. Free with FREE. */
static inline void *_sc_alloc_from_at(sc_allocator_t *owner, size_t size, int zero,
                                      const char *file, int line) {
    size_t total;
    if (sc_size_add(size, sizeof(_sc_block_t), &total) != 0 || (uint64_t)size > _SC_BLOCK_MAX_SIZE)
        return NULL;
    _sc_block_t *b;
    if (!owner || owner == &_sc_heap) {   /* the common case needs no indirect call */
        owner = &_sc_heap;
        b = (_sc_block_t*)_sc_heap_alloc(owner, total, zero, file, line);
    } else {
        b = (_sc_block_t*)owner->ops->alloc(owner, total, zero, file, line);
    }
    if (!b) return NULL;
    _SC_RECORD_ALLOC(_SC_RECORD_OWNER(owner), b + 1, size, file, line);
    return _sc_block_seal(b, owner, size);
}

static inline void *_sc_calloc_from_at(sc_allocator_t *owner, size_t count, size_t size,
                                       const char *file, int line) {
    size_t total;
    if (sc_size_mul(count, size, &total) != 0) return NULL;
    return _sc_alloc_from_at(owner, total, 1, file, line);
}

static inline void _sc_free_at(void *ptr, const char *file, int line) {
    size_t size;
    if (!ptr) return;
    _sc_block_t *b = _sc_block_open(ptr, &size, "FREE", file, line);
    if (!b) return;
    sc_allocator_t *owner = b->f.owner;
    b->f.size_and_check ^= ~_SC_BLOCK_MAX_SIZE;    /* now the check is wrong: a second FREE is found */
    _SC_RECORD_FREE(_SC_RECORD_OWNER(owner), ptr, size, file, line);
    owner->ops->release(owner, b, size + sizeof *b, file, line);
}

/* Where a valid block came from. */
static inline sc_allocator_t *_sc_block_owner(const void *ptr) {
    return ((const _sc_block_t*)ptr - 1)->f.owner;
}

/* A new block comes from `fresh`; an existing one stays with its owner. */
static inline void *_sc_realloc_at(sc_allocator_t *fresh, void *ptr, size_t size,
                                   const char *file, int line) {
    size_t old_size, total;
    if (!ptr) return _sc_alloc_from_at(fresh, size, 0, file, line);
    if (size == 0) {
        _sc_free_at(ptr, file, line);
        return NULL;
    }
    if (sc_size_add(size, sizeof(_sc_block_t), &total) != 0 || (uint64_t)size > _SC_BLOCK_MAX_SIZE)
        return NULL;
    _sc_block_t *b = _sc_block_open(ptr, &old_size, "REALLOC", file, line);
    if (!b) return NULL;
    sc_allocator_t *owner = b->f.owner;
    _SC_RECORD_FREE(_SC_RECORD_OWNER(owner), ptr, old_size, file, line);
    _sc_block_t *moved = (_sc_block_t*)owner->ops->resize(owner, b, old_size + sizeof *b, total,
                                                          file, line);
    if (!moved) {
        _SC_RECORD_ALLOC(_SC_RECORD_OWNER(owner), ptr, old_size, file, line);   /* still there */
        return NULL;
    }
    _SC_RECORD_ALLOC(_SC_RECORD_OWNER(owner), moved + 1, size, file, line);
    return _sc_block_seal(moved, owner, size);
}

/* Uninitialised memory from the current scope. NULL if there is none left. */
#define SC_CTX_ALLOC(size) \
    _sc_alloc_from_at(_sc_ctx.current, (size), 0, __FILE__, __LINE__)
/* count * size bytes, all zero. NULL if the product overflows. */
#define SC_CTX_CALLOC(count, size) \
    _sc_calloc_from_at(_sc_ctx.current, (count), (size), __FILE__, __LINE__)
/* The block stays where it was allocated, even if the scope has changed since.
 * NULL allocates from the current scope. Size 0 frees and returns NULL. On
 * failure the old block is still valid. */
#define SC_CTX_REALLOC(ptr, size) \
    _sc_realloc_at(_sc_ctx.current, (ptr), (size), __FILE__, __LINE__)
/* NULL is ignored. */
#define SC_CTX_FREE(ptr) \
    _sc_free_at((ptr), __FILE__, __LINE__)
/* From the scope around the current one: for results that leave the scope. */
#define SC_CTX_ALLOC_OUTER(size) \
    _sc_alloc_from_at(_sc_ctx.outer, (size), 0, __FILE__, __LINE__)
/* From a given allocator, e.g. &arena.allocator. */
#define SC_ALLOC_FROM(allocator, size) \
    _sc_alloc_from_at((allocator), (size), 0, __FILE__, __LINE__)

#ifndef SC_NO_SHORT_NAMES
#  define ALLOC(size)          SC_CTX_ALLOC(size)
#  define CALLOC(count, size)  SC_CTX_CALLOC((count), (size))
#  define REALLOC(ptr, size)   SC_CTX_REALLOC((ptr), (size))
#  define FREE(ptr)            SC_CTX_FREE(ptr)
#  define ALLOC_OUTER(size)    SC_CTX_ALLOC_OUTER(size)
#endif

/* The size that was asked for. Panics and returns 0 for a foreign pointer. */
static inline size_t sc_alloc_size(void *ptr) {
    size_t size = 0;
    if (ptr && !_sc_block_open(ptr, &size, "sc_alloc_size", NULL, 0)) return 0;
    return size;
}

#define SC_ALLOC_VERSION_MAJOR 2
#define SC_ALLOC_VERSION_MINOR 1
#define SC_ALLOC_VERSION_PATCH 0

#endif /* SC_ALLOC_H */
