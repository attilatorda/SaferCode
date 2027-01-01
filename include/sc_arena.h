#ifndef SC_ARENA_H
#define SC_ARENA_H

/*
 * sc_arena.h
 * Arena allocator: many cheap allocations, freed all at once.
 *
 * @sc_version 0.10.0
 *
 *   sc_arena_t arena;
 *   if (sc_arena_init(&arena, 4096) != 0) return -1;
 *   char *name = sc_arena_strdup(&arena, "hello");
 *   sc_arena_reset(&arena);      // everything is gone, the memory is reused
 *   sc_arena_destroy(&arena);    // memory goes back to the heap
 *
 * A dynamic arena adds another block when it is full. Existing blocks never
 * move, so pointers stay valid until you reset or destroy the arena.
 *
 * A fixed arena works inside a buffer you supply and never uses the heap:
 *   uint8_t buffer[2048];
 *   sc_arena_init_fixed(&arena, buffer, sizeof buffer);
 *
 * Allocation returns NULL when memory runs out. An arena is not thread-safe.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_raii.h"
#include "sc_panic.h"
#include "sc_string.h"

/* Must be a power of two. 16 suits every standard type and SSE. */
#ifndef SC_ARENA_DEFAULT_ALIGNMENT
#  define SC_ARENA_DEFAULT_ALIGNMENT 16
#endif
#if (SC_ARENA_DEFAULT_ALIGNMENT & (SC_ARENA_DEFAULT_ALIGNMENT - 1)) != 0
#  error "SC_ARENA_DEFAULT_ALIGNMENT must be a power of two"
#endif

/* Set to 1 to make running out of the initial capacity a panic, for programs
 * that must not allocate after start-up. */
#ifndef SC_ARENA_NO_GROW
#  define SC_ARENA_NO_GROW 0
#endif

SC_HEADER_BEGIN

typedef enum {
    SC_ARENA_DYNAMIC,
    SC_ARENA_FIXED
} sc_arena_type_t;

typedef struct sc_arena_block {
    struct sc_arena_block *next;
    uint8_t               *data;       /* aligned start of the usable bytes */
    size_t                 capacity;
} sc_arena_block_t;

typedef struct sc_arena {
    uint8_t          *buffer;          /* block being filled */
    size_t            capacity;        /* its size */
    size_t            offset;          /* bytes used in it */
    size_t            used_before;     /* bytes used in earlier blocks */
    size_t            total_capacity;  /* all blocks together */
    sc_arena_block_t *first;           /* NULL for a fixed arena */
    sc_arena_block_t *current;
    sc_arena_type_t   type;
} sc_arena_t;

/* ======================================================================
 * Internal
 * ====================================================================== */
static inline sc_arena_block_t *_sc_arena_new_block(size_t capacity) {
    size_t total;
    const size_t extra = sizeof(sc_arena_block_t) + SC_ARENA_DEFAULT_ALIGNMENT - 1;
    if (sc_size_add(capacity, extra, &total) != 0) return NULL;
    sc_arena_block_t *b = (sc_arena_block_t*)SC_ALLOC(total);
    if (!b) return NULL;
    uintptr_t start   = (uintptr_t)(b + 1);
    uintptr_t aligned = (start + SC_ARENA_DEFAULT_ALIGNMENT - 1)
                      & ~(uintptr_t)(SC_ARENA_DEFAULT_ALIGNMENT - 1);
    b->next     = NULL;
    b->data     = (uint8_t*)(b + 1) + (aligned - start);
    b->capacity = capacity;
    return b;
}

static inline void _sc_arena_use_block(sc_arena_t *arena, sc_arena_block_t *b) {
    arena->current  = b;
    arena->buffer   = b->data;
    arena->capacity = b->capacity;
    arena->offset   = 0;
}

/* Bump-allocate from the current block, or NULL if it does not fit. */
static inline void *_sc_arena_bump(sc_arena_t *arena, size_t size, size_t align) {
    if (!arena->buffer) return NULL;
    size_t pad  = (size_t)(0u - ((uintptr_t)arena->buffer + arena->offset)) & (align - 1);
    size_t left = arena->capacity - arena->offset;
    if (pad > left || size > left - pad) return NULL;
    void *p = arena->buffer + arena->offset + pad;
    arena->offset += pad + size;
    return p;
}

/* ======================================================================
 * Lifecycle
 * ====================================================================== */

/* 0 on success, -1 if out of memory. A capacity of 0 selects a small default.
 * After a failure the arena is empty and safe to destroy. */
static inline int sc_arena_init(sc_arena_t *arena, size_t initial_capacity) {
    if (!arena) return -1;
    memset(arena, 0, sizeof *arena);
    arena->type = SC_ARENA_DYNAMIC;
    if (initial_capacity == 0) initial_capacity = 64;
    if (initial_capacity > SIZE_MAX - SC_ARENA_DEFAULT_ALIGNMENT) return -1;
    initial_capacity = (initial_capacity + SC_ARENA_DEFAULT_ALIGNMENT - 1)
                     & ~(size_t)(SC_ARENA_DEFAULT_ALIGNMENT - 1);
    arena->first = _sc_arena_new_block(initial_capacity);
    if (!arena->first) return -1;
    arena->total_capacity = initial_capacity;
    _sc_arena_use_block(arena, arena->first);
    return 0;
}

/* Use the caller's buffer, which must outlive the arena. It can have any
 * alignment; a few bytes at the start may be skipped. */
static inline void sc_arena_init_fixed(sc_arena_t *arena, void *buffer, size_t size) {
    if (!arena) return;
    memset(arena, 0, sizeof *arena);
    arena->type = SC_ARENA_FIXED;
    if (!buffer) return;
    arena->buffer         = (uint8_t*)buffer;
    arena->capacity       = size;
    arena->total_capacity = size;
}

/* Free everything. Calling it twice is harmless. */
static inline void sc_arena_destroy(sc_arena_t *arena) {
    if (!arena) return;
    sc_arena_block_t *b = arena->first;
    while (b) {
        sc_arena_block_t *next = b->next;
        SC_FREE(b);
        b = next;
    }
    sc_arena_type_t type = arena->type;
    memset(arena, 0, sizeof *arena);
    arena->type = type;
}

/* Forget all allocations but keep the memory for reuse. */
static inline void sc_arena_reset(sc_arena_t *arena) {
    if (!arena) return;
    arena->used_before = 0;
    arena->offset      = 0;
    if (arena->first) _sc_arena_use_block(arena, arena->first);
}

/* ======================================================================
 * Allocation
 * ====================================================================== */

/* Uninitialised memory at the given power-of-two alignment. NULL if size is 0,
 * the alignment is invalid, or memory runs out. */
static inline void *sc_arena_alloc_aligned(sc_arena_t *arena, size_t size, size_t align) {
    if (!arena || size == 0 || align == 0 || (align & (align - 1)) != 0) return NULL;

    void *p = _sc_arena_bump(arena, size, align);
    if (p || arena->type != SC_ARENA_DYNAMIC || !arena->current) return p;

    /* After a reset there may be later blocks waiting to be reused. */
    while (arena->current->next) {
        arena->used_before += arena->offset;
        _sc_arena_use_block(arena, arena->current->next);
        p = _sc_arena_bump(arena, size, align);
        if (p) return p;
    }

#if SC_ARENA_NO_GROW
    SC_PANIC("arena is full and growth is disabled (SC_ARENA_NO_GROW=1)");
    return NULL;
#else
    size_t needed;
    if (sc_size_add(size, align - 1, &needed) != 0) return NULL;
    size_t next_capacity = arena->capacity > SIZE_MAX / 2 ? arena->capacity
                                                          : arena->capacity * 2;
    if (next_capacity < needed) next_capacity = needed;
    sc_arena_block_t *b = _sc_arena_new_block(next_capacity);
    if (!b) return NULL;
    arena->current->next   = b;
    arena->used_before    += arena->offset;
    arena->total_capacity += next_capacity;
    _sc_arena_use_block(arena, b);
    return _sc_arena_bump(arena, size, align);
#endif
}

/* Uninitialised memory at SC_ARENA_DEFAULT_ALIGNMENT. */
static inline void *sc_arena_alloc(sc_arena_t *arena, size_t size) {
    return sc_arena_alloc_aligned(arena, size, SC_ARENA_DEFAULT_ALIGNMENT);
}

static inline void *sc_arena_calloc(sc_arena_t *arena, size_t size) {
    void *p = sc_arena_alloc(arena, size);
    if (p) memset(p, 0, size);
    return p;
}

/* count * size bytes; NULL if the product overflows. */
static inline void *sc_arena_alloc_array(sc_arena_t *arena, size_t count, size_t size) {
    size_t total;
    if (sc_size_mul(count, size, &total) != 0) return NULL;
    return sc_arena_alloc(arena, total);
}

#define SC_ARENA_NEW(arena, type) \
    ((type*)sc_arena_alloc((arena), sizeof(type)))
#define SC_ARENA_NEW_ARRAY(arena, type, count) \
    ((type*)sc_arena_alloc_array((arena), (count), sizeof(type)))

static inline char *sc_arena_strdup(sc_arena_t *arena, const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *p = (char*)sc_arena_alloc(arena, len);
    if (p) memcpy(p, s, len);
    return p;
}

static inline SC_String *sc_arena_string_dup(sc_arena_t *arena, const SC_String *src) {
    if (!src) return NULL;
    size_t total;
    if (sc_size_add(sizeof(SC_String), src->length, &total) != 0) return NULL;
    SC_String *dst = (SC_String*)sc_arena_alloc(arena, total);
    if (dst) memcpy(dst, src, total);
    return dst;
}

/* ======================================================================
 * Cleanup at scope exit (GCC and Clang)
 * ====================================================================== */
static inline void _sc_auto_arena(sc_arena_t *p) { sc_arena_destroy(p); }
#define AUTO_ARENA AUTO_CLEANUP(_sc_auto_arena)

/* ======================================================================
 * Queries
 * ====================================================================== */

/* Bytes handed out since the last reset, including alignment padding. */
static inline size_t sc_arena_used(const sc_arena_t *arena) {
    return arena ? arena->used_before + arena->offset : 0;
}
/* Bytes left in the current block, before the arena has to grow. */
static inline size_t sc_arena_remaining(const sc_arena_t *arena) {
    return arena ? arena->capacity - arena->offset : 0;
}
/* Size of all blocks together. */
static inline size_t sc_arena_capacity(const sc_arena_t *arena) {
    return arena ? arena->total_capacity : 0;
}

SC_HEADER_END

#define SC_ARENA_VERSION_MAJOR 0
#define SC_ARENA_VERSION_MINOR 10
#define SC_ARENA_VERSION_PATCH 0

#endif /* SC_ARENA_H */
