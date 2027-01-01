#ifndef SC_POOL_H
#define SC_POOL_H

/*
 * sc_pool.h
 * Many objects of one size: fast to allocate and to free, in any order.
 *
 * @sc_version 1.2.0
 *
 *   sc_pool_t pool;
 *   SC_POOL_INIT(&pool, particle_t, 1000);      // takes no memory yet
 *   particle_t *p = sc_pool_alloc(&pool);       // NULL if memory runs out
 *   sc_pool_free(&pool, p);
 *   sc_pool_destroy(&pool);                     // frees all that is left, too
 *
 * A pool gets memory for many objects at once and hands it out one by one. When
 * it is full it adds another slab, and objects never move. sc_pool_init_fixed()
 * uses your buffer instead and returns NULL when that is full.
 *
 * Freeing something that is not an object of this pool, or freeing it twice, is
 * a panic, also in release builds (see sc_panic.h).
 *
 * To let functions that use ALLOC take memory from a pool:
 *
 *   sc_pool_init(&pool, sizeof(node_t) + SC_ALLOC_OVERHEAD, 100);
 *   SC_WITH_POOL(&pool) { tree = parse(text); }
 *
 * Blocks that are too large for the pool come from the memory the pool itself
 * uses: the scope in which it was initialised, or the heap.
 *
 * A pool belongs to one thread at a time, unless you define SC_POOL_THREAD_SAFE
 * for the whole program. Then every pool has a lock.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_raii.h"

#ifdef SC_POOL_THREAD_SAFE
#  include "sc_sync.h"
#endif

SC_HEADER_BEGIN

/* What ALLOC adds to the size of a block. */
#define SC_ALLOC_OVERHEAD sizeof(_sc_block_t)

typedef struct _sc_pool_slab {
    struct _sc_pool_slab *next;
    unsigned char        *objects;
    size_t                count;     /* objects in this slab */
    size_t                fresh;     /* how many were ever handed out */
    uint32_t             *in_use;    /* one bit per object */
} _sc_pool_slab_t;

typedef struct {
    sc_allocator_t   allocator;      /* for ALLOC; must stay the first member */
    sc_allocator_t  *memory;         /* where slabs come from; NULL: the heap */
    _sc_pool_slab_t *slabs;          /* the newest first */
    void            *free_list;      /* freed objects; each points to the next */
    size_t           object_size;    /* what you asked for */
    size_t           stride;         /* the same, rounded up for alignment */
    size_t           per_slab;
    size_t           live, capacity;
    int              fixed;
#ifdef SC_POOL_THREAD_SAFE
    _sc_mutex_t      lock;
#endif
} sc_pool_t;

#ifdef SC_POOL_THREAD_SAFE
#  define _SC_POOL_LOCK(pool)   _sc_mutex_lock(&(pool)->lock)
#  define _SC_POOL_UNLOCK(pool) _sc_mutex_unlock(&(pool)->lock)
#else
#  define _SC_POOL_LOCK(pool)   ((void)0)
#  define _SC_POOL_UNLOCK(pool) ((void)0)
#endif

/* ======================================================================
 * Internal
 * ====================================================================== */
static inline void *_sc_pool_op_alloc(sc_allocator_t *self, size_t size, int zero, const char *file, int line);
static inline void *_sc_pool_op_resize(sc_allocator_t *self, void *block, size_t old_size, size_t new_size,
                                       const char *file, int line);
static inline void  _sc_pool_op_release(sc_allocator_t *self, void *block, size_t size, const char *file, int line);

static const sc_allocator_ops_t _sc_pool_ops = { _sc_pool_op_alloc, _sc_pool_op_resize, _sc_pool_op_release };

static inline size_t _sc_pool_bitmap_size(size_t count) { return (count + 31) / 32 * sizeof(uint32_t); }

/* 0, or -1 if the sizes make no sense. */
static inline int _sc_pool_setup(sc_pool_t *pool, size_t object_size, size_t per_slab) {
    size_t rounded;
    if (!pool) return -1;
    memset(pool, 0, sizeof *pool);
    pool->allocator.ops = &_sc_pool_ops;
#ifdef SC_POOL_THREAD_SAFE
    _sc_mutex_init(&pool->lock);
#endif
    if (object_size == 0 || per_slab == 0 || sc_size_add(object_size, 15, &rounded) != 0) return -1;
    pool->object_size = object_size;
    pool->stride      = rounded / 16 * 16;
    pool->per_slab    = per_slab;
    return 0;
}

static inline void _sc_pool_add_slab(sc_pool_t *pool, _sc_pool_slab_t *slab, unsigned char *memory, size_t count) {
    /* memory: [ bitmap, rounded up to 16 ][ objects ] */
    slab->in_use  = (uint32_t*)(void*)memory;
    slab->objects = memory + (_sc_pool_bitmap_size(count) + 15) / 16 * 16;
    slab->count   = count;
    slab->fresh   = 0;
    slab->next    = pool->slabs;
    memset(slab->in_use, 0, _sc_pool_bitmap_size(count));
    pool->slabs     = slab;
    pool->capacity += count;
}

_SC_COLD_FUNCTION int _sc_pool_grow(sc_pool_t *pool) {
    size_t bytes, head = (sizeof(_sc_pool_slab_t) + 15) / 16 * 16,
           bitmap = (_sc_pool_bitmap_size(pool->per_slab) + 15) / 16 * 16;
    if (pool->fixed || pool->per_slab == 0) return -1;
    if (sc_size_mul(pool->per_slab, pool->stride, &bytes) != 0 ||
        sc_size_add(bytes, head + bitmap, &bytes) != 0) return -1;
    unsigned char *memory = (unsigned char*)SC_ALLOC_FROM(pool->memory, bytes);
    if (!memory) return -1;
    _sc_pool_add_slab(pool, (_sc_pool_slab_t*)(void*)memory, memory + head, pool->per_slab);
    return 0;
}

/* The slab and the number of an object, or NULL if it is not one. Slabs are
 * large, so there are few of them. */
static inline _sc_pool_slab_t *_sc_pool_find(const sc_pool_t *pool, const void *object, size_t *number) {
    for (_sc_pool_slab_t *slab = pool->slabs; slab; slab = slab->next) {
        uintptr_t at = (uintptr_t)object, start = (uintptr_t)slab->objects;
        if (at < start || at - start >= slab->count * pool->stride) continue;
        *number = (size_t)(at - start) / pool->stride;
        return (at - start) % pool->stride == 0 ? slab : NULL;
    }
    return NULL;
}

/* ======================================================================
 * Lifecycle
 * ====================================================================== */

/* A pool that grows by `per_slab` objects at a time. Its memory comes from the
 * current scope. Returns 0, or -1 if one of the sizes is 0. */
static inline int sc_pool_init(sc_pool_t *pool, size_t object_size, size_t per_slab) {
    int rc = _sc_pool_setup(pool, object_size, per_slab);
    if (pool) pool->memory = _sc_ctx.current;
    return rc;
}
#define SC_POOL_INIT(pool, type, per_slab) sc_pool_init((pool), sizeof(type), (per_slab))

/* A pool in your own buffer, which must outlive it. A part of the buffer is
 * needed for bookkeeping; sc_pool_capacity() tells how many objects fit.
 * Returns 0, or -1 if not even one does. */
static inline int sc_pool_init_fixed(sc_pool_t *pool, void *buffer, size_t size, size_t object_size) {
    if (_sc_pool_setup(pool, object_size, 1) != 0) return -1;
    pool->fixed = 1;
    if (!buffer) return -1;
    size_t skip = (size_t)((16 - (uintptr_t)buffer % 16) % 16), head = (sizeof(_sc_pool_slab_t) + 15) / 16 * 16;
    if (size < skip || size - skip < head) return -1;
    size -= skip + head;
    unsigned char *memory = (unsigned char*)buffer + skip;
    size_t count = size / pool->stride;
    while (count > 0 && (_sc_pool_bitmap_size(count) + 15) / 16 * 16 + count * pool->stride > size) count--;
    if (count == 0) return -1;
    _sc_pool_add_slab(pool, (_sc_pool_slab_t*)(void*)memory, memory + head, count);
    return 0;
}

/* Give all memory back. Objects that were not freed are gone, too. */
static inline void sc_pool_destroy(sc_pool_t *pool) {
    if (!pool) return;
    _SC_RECORD_RESET(pool);
    for (_sc_pool_slab_t *slab = pool->fixed ? NULL : pool->slabs, *next; slab; slab = next) {
        next = slab->next;
        SC_CTX_FREE(slab);
    }
#ifdef SC_POOL_THREAD_SAFE
    _sc_mutex_destroy(&pool->lock);
#endif
    (void)_sc_pool_setup(pool, 0, 0);
}

/* ======================================================================
 * Objects
 * ====================================================================== */

static inline void *_sc_pool_take(sc_pool_t *pool) {
    void  *object = NULL;
    size_t number = 0;
    if (!pool) return NULL;
    _SC_POOL_LOCK(pool);
    _sc_pool_slab_t *slab = pool->slabs;
    if (pool->free_list) {
        object = pool->free_list;
        slab   = _sc_pool_find(pool, object, &number);
        if (slab && (slab->in_use[number / 32] >> (number % 32) & 1)) slab = NULL;
        if (slab) memcpy(&pool->free_list, object, sizeof(void*));
    } else if ((slab && slab->fresh < slab->count) || _sc_pool_grow(pool) == 0) {
        slab   = pool->slabs;
        number = slab->fresh++;
        object = slab->objects + number * pool->stride;
    } else {
        slab = NULL;
    }
    if (slab) {
        slab->in_use[number / 32] |= UINT32_C(1) << (number % 32);
        pool->live++;
    }
    _SC_POOL_UNLOCK(pool);
    if (object && !slab) {
        SC_PANIC("sc_pool_alloc: the list of free objects is damaged (written to after sc_pool_free?)");
        return NULL;
    }
    return object;
}

/* Uninitialised memory for one object, aligned for every type. */
static inline void *sc_pool_alloc(sc_pool_t *pool) {
    void *object = _sc_pool_take(pool);
    _SC_RECORD_ALLOC(pool, object, pool->object_size, "sc_pool_alloc()", 0);
    return object;
}

/* The same, filled with zeros. */
static inline void *sc_pool_calloc(sc_pool_t *pool) {
    void *object = sc_pool_alloc(pool);
    if (object) memset(object, 0, pool->object_size);
    return object;
}

static inline void _sc_pool_put_at(sc_pool_t *pool, void *object, const char *file, int line) {
    size_t number = 0;
    int    ok = 0;
    if (!pool || !object) return;
    _SC_POOL_LOCK(pool);
    _sc_pool_slab_t *slab = _sc_pool_find(pool, object, &number);
    if (slab && (slab->in_use[number / 32] >> (number % 32) & 1)) {
        slab->in_use[number / 32] &= ~(UINT32_C(1) << (number % 32));
        memcpy(object, &pool->free_list, sizeof(void*));
        pool->free_list = object;
        pool->live--;
        ok = 1;
    }
    _SC_POOL_UNLOCK(pool);
    if (!ok)
        sc_panicf("sc_pool_free of %p at %s:%d: %s", object, file ? file : "unknown", line,
                  slab ? "already freed" : "not an object of this pool");
}
/* NULL is ignored. */
static inline void _sc_pool_free_at(sc_pool_t *pool, void *object, const char *file, int line) {
    _SC_RECORD_FREE(pool, object, pool ? pool->object_size : 0, file, line);
    _sc_pool_put_at(pool, object, file, line);
}
#define sc_pool_free(pool, object) _sc_pool_free_at((pool), (object), __FILE__, __LINE__)

/* Objects that are allocated now, and objects there is room for. */
static inline size_t sc_pool_live(const sc_pool_t *pool)     { return pool ? pool->live : 0; }
static inline size_t sc_pool_capacity(const sc_pool_t *pool) { return pool ? pool->capacity : 0; }

/* ======================================================================
 * ALLOC from a pool
 * ====================================================================== */
static inline void *_sc_pool_op_alloc(sc_allocator_t *self, size_t size, int zero, const char *file, int line) {
    sc_pool_t *pool = (sc_pool_t*)(void*)self;
    if (size <= pool->object_size) {
        void *object = _sc_pool_take(pool);
        if (object && zero) memset(object, 0, size);
        return object;
    }
    sc_allocator_t *memory = pool->memory ? pool->memory : &_sc_heap;
    return memory->ops->alloc(memory, size, zero, file, line);
}
/* The size tells on which side a block is. */
static inline void _sc_pool_op_release(sc_allocator_t *self, void *block, size_t size, const char *file, int line) {
    sc_pool_t *pool = (sc_pool_t*)(void*)self;
    if (size <= pool->object_size) { _sc_pool_put_at(pool, block, file, line); return; }
    sc_allocator_t *memory = pool->memory ? pool->memory : &_sc_heap;
    memory->ops->release(memory, block, size, file, line);
}
static inline void *_sc_pool_op_resize(sc_allocator_t *self, void *block, size_t old_size, size_t new_size,
                                       const char *file, int line) {
    sc_pool_t *pool = (sc_pool_t*)(void*)self;
    int was_small = old_size <= pool->object_size, is_small = new_size <= pool->object_size;
    if (was_small && is_small) return block;
    if (!was_small && !is_small) {
        sc_allocator_t *memory = pool->memory ? pool->memory : &_sc_heap;
        return memory->ops->resize(memory, block, old_size, new_size, file, line);
    }
    void *moved = _sc_pool_op_alloc(self, new_size, 0, file, line);
    if (!moved) return NULL;
    memcpy(moved, block, old_size < new_size ? old_size : new_size);
    _sc_pool_op_release(self, block, old_size, file, line);
    return moved;
}

/* ALLOC uses this pool until the end of the block. */
#define SC_WITH_POOL(pool) SC_WITH_ALLOCATOR(&(pool)->allocator)

static inline void _sc_auto_pool(sc_pool_t *pool) { sc_pool_destroy(pool); }
/* AUTO_POOL sc_pool_t pool; is destroyed at the end of the scope. GCC, Clang. */
#define AUTO_POOL AUTO_CLEANUP(_sc_auto_pool)

SC_HEADER_END

#define SC_POOL_VERSION_MAJOR 1
#define SC_POOL_VERSION_MINOR 2
#define SC_POOL_VERSION_PATCH 0

#endif /* SC_POOL_H */
