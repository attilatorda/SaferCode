#ifndef SC_ARENA_H
#define SC_ARENA_H

/*
 * sc_arena.h
 * Arena allocator: many cheap allocations, freed all at once.
 *
 * @sc_version 2.0.1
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
 * ALLOC (see sc_alloc.h) uses an arena for as long as a scope is open, also in
 * the functions you call from there:
 *   SC_WITH_ARENA(&arena) { tree = parse(text); }
 *
 * SC_WITH_STACK(bytes) does the same with a temporary arena in the current
 * stack frame. If it fills up it continues on the heap. All of it is released
 * at the closing brace:
 *   SC_WITH_STACK(4096) { puts(describe(tree)); }
 *
 * A fixed arena works inside a buffer you supply and never uses the heap:
 *   uint8_t buffer[2048];
 *   sc_arena_init_fixed(&arena, buffer, sizeof buffer);
 *
 * Allocation returns NULL when memory runs out. An arena is not thread-safe.
 * Do not copy or move the sc_arena_t itself while blocks from ALLOC are in use:
 * they point back to it.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"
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
    SC_ARENA_DYNAMIC,    /* heap blocks */
    SC_ARENA_FIXED,      /* the caller's buffer only */
    SC_ARENA_HYBRID      /* the caller's buffer first, then heap blocks */
} sc_arena_type_t;

typedef struct sc_arena_block {
    struct sc_arena_block *next;
    uint8_t               *data;       /* aligned start of the usable bytes */
    size_t                 capacity;
} sc_arena_block_t;

typedef struct sc_arena {
    sc_allocator_t    allocator;       /* must stay first; lets ALLOC use the arena */
    uint8_t          *buffer;          /* block being filled */
    size_t            capacity;        /* its size */
    size_t            offset;          /* bytes used in it */
    size_t            used_before;     /* bytes used in earlier blocks */
    size_t            total_capacity;  /* all blocks together */
    sc_arena_block_t *first;           /* heap blocks, in order of use */
    sc_arena_block_t *current;         /* NULL while in the caller's buffer */
    uint8_t          *own_buffer;      /* the caller's buffer, if any */
    size_t            own_capacity;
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

/* Defined below; they connect the arena to ALLOC. */
static inline void *_sc_arena_op_alloc(sc_allocator_t *self, size_t size, int zero,
                                       const char *file, int line);
static inline void *_sc_arena_op_resize(sc_allocator_t *self, void *block, size_t old_size,
                                        size_t new_size, const char *file, int line);
static inline void  _sc_arena_op_release(sc_allocator_t *self, void *block, size_t size,
                                         const char *file, int line);
static const sc_allocator_ops_t _sc_arena_ops = {
    _sc_arena_op_alloc, _sc_arena_op_resize, _sc_arena_op_release
};

static inline void _sc_arena_clear(sc_arena_t *arena, sc_arena_type_t type) {
    memset(arena, 0, sizeof *arena);
    arena->allocator.ops = &_sc_arena_ops;
    arena->type = type;
}

/* ======================================================================
 * Lifecycle
 * ====================================================================== */

/* 0 on success, -1 if out of memory. A capacity of 0 selects a small default.
 * After a failure the arena is empty and safe to destroy. */
static inline int sc_arena_init(sc_arena_t *arena, size_t initial_capacity) {
    if (!arena) return -1;
    _sc_arena_clear(arena, SC_ARENA_DYNAMIC);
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
    _sc_arena_clear(arena, SC_ARENA_FIXED);
    if (!buffer) return;
    arena->buffer   = arena->own_buffer     = (uint8_t*)buffer;
    arena->capacity = arena->total_capacity = arena->own_capacity = size;
}

/* Use the caller's buffer first and heap blocks once it is full, or from the start if
 * the buffer is NULL. Needs sc_arena_destroy(), which frees the heap blocks but not
 * the buffer. */
static inline void sc_arena_init_hybrid(sc_arena_t *arena, void *buffer, size_t size) {
    if (!arena) return;
    if (buffer) sc_arena_init_fixed(arena, buffer, size);
    else        sc_arena_init_fixed(arena, arena, 0);      /* an address, but no room */
    arena->type = SC_ARENA_HYBRID;
}

/* Free everything. Calling it twice is harmless. */
static inline void sc_arena_destroy(sc_arena_t *arena) {
    if (!arena) return;
    _SC_RECORD_RESET(arena);
    sc_arena_block_t *b = arena->first;
    while (b) {
        sc_arena_block_t *next = b->next;
        SC_FREE(b);
        b = next;
    }
    _sc_arena_clear(arena, arena->type);
}

/* Forget all allocations but keep the memory for reuse. */
static inline void sc_arena_reset(sc_arena_t *arena) {
    if (!arena) return;
    _SC_RECORD_RESET(arena);
    arena->used_before = 0;
    arena->offset      = 0;
    if (arena->own_buffer) {
        arena->current  = NULL;
        arena->buffer   = arena->own_buffer;
        arena->capacity = arena->own_capacity;
    } else if (arena->first) {
        _sc_arena_use_block(arena, arena->first);
    }
}

/* ======================================================================
 * Allocation
 * ====================================================================== */

static inline void *_sc_arena_take(sc_arena_t *arena, size_t size, size_t align) {
    if (!arena || size == 0 || align == 0 || (align & (align - 1)) != 0) return NULL;

    void *p = _sc_arena_bump(arena, size, align);
    if (p || arena->type == SC_ARENA_FIXED || !arena->buffer) return p;

    /* After a reset there may be later blocks waiting to be reused. */
    sc_arena_block_t *next;
    while ((next = arena->current ? arena->current->next : arena->first) != NULL) {
        arena->used_before += arena->offset;
        _sc_arena_use_block(arena, next);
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
    if (arena->current) arena->current->next = b;
    else                arena->first         = b;
    arena->used_before    += arena->offset;
    arena->total_capacity += next_capacity;
    _sc_arena_use_block(arena, b);
    return _sc_arena_bump(arena, size, align);
#endif
}

/* Uninitialised memory at the given power-of-two alignment. NULL if size is 0,
 * the alignment is invalid, or memory runs out. */
static inline void *sc_arena_alloc_aligned(sc_arena_t *arena, size_t size, size_t align) {
    void *p = _sc_arena_take(arena, size, align);
    _SC_RECORD_ALLOC(arena, p, size, "sc_arena_alloc()", 0);
    return p;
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

/* True if the block is the last thing allocated in the current buffer. */
static inline int _sc_arena_is_newest(const sc_arena_t *arena, const void *block, size_t size) {
    uintptr_t end = (uintptr_t)block + size;
    return arena->buffer && size <= arena->offset
        && end == (uintptr_t)arena->buffer + arena->offset;
}

static inline void *_sc_arena_resize(sc_arena_t *arena, void *block, size_t old_size,
                                     size_t new_size, size_t align) {
    if (_sc_arena_is_newest(arena, block, old_size)) {
        size_t start = arena->offset - old_size;
        if (new_size <= arena->capacity - start) {
            arena->offset = start + new_size;
            return block;
        }
    } else if (new_size <= old_size) {
        return block;
    }
    void *moved = _sc_arena_take(arena, new_size, align);
    if (moved) memcpy(moved, block, old_size < new_size ? old_size : new_size);
    return moved;
}

/* Resize memory from sc_arena_alloc(), which does not record its size, so you
 * have to pass it. (REALLOC does the same for memory from ALLOC and knows the
 * size.) The newest allocation grows in place; any other is copied. NULL on
 * failure, and the old memory then stays valid. */
static inline void *sc_arena_realloc(sc_arena_t *arena, void *ptr, size_t old_size,
                                     size_t new_size) {
    if (!arena || new_size == 0) return NULL;
    if (!ptr) return sc_arena_alloc(arena, new_size);
    void *p = _sc_arena_resize(arena, ptr, old_size, new_size, SC_ARENA_DEFAULT_ALIGNMENT);
    if (p) _SC_RECORD_FREE(arena, ptr, old_size, NULL, 0);
    _SC_RECORD_ALLOC(arena, p, new_size, "sc_arena_realloc()", 0);
    return p;
}

#define SC_ARENA_NEW(arena, type) \
    ((type*)sc_arena_alloc((arena), sizeof(type)))
#define SC_ARENA_NEW_ARRAY(arena, type, count) \
    ((type*)sc_arena_alloc_array((arena), (count), sizeof(type)))

/* Copies of strings. They are ALLOC blocks, so REALLOC, sc_cstr_append() and
 * sc_string_append() can extend them later. */
static inline char *sc_arena_strdup(sc_arena_t *arena, const char *s) {
    if (!arena || !s) return NULL;
    size_t len = strlen(s) + 1;
    char *p = (char*)SC_ALLOC_FROM(&arena->allocator, len);
    if (p) memcpy(p, s, len);
    return p;
}

static inline SC_String *sc_arena_string_dup(sc_arena_t *arena, const SC_String *src) {
    if (!arena || !src) return NULL;
    size_t total;
    if (sc_size_add(sizeof(SC_String), src->length, &total) != 0) return NULL;
    SC_String *dst = (SC_String*)SC_ALLOC_FROM(&arena->allocator, total);
    if (dst) memcpy(dst, src, total);
    return dst;
}

/* ======================================================================
 * ALLOC support
 * ====================================================================== */
static inline void *_sc_arena_op_alloc(sc_allocator_t *self, size_t size, int zero,
                                       const char *file, int line) {
    sc_arena_t *arena = (sc_arena_t*)(void*)self;
    (void)file; (void)line;
    void *p = _sc_arena_take(arena, size, 16);
    if (p && zero) memset(p, 0, size);
    return p;
}

static inline void *_sc_arena_op_resize(sc_allocator_t *self, void *block, size_t old_size,
                                        size_t new_size, const char *file, int line) {
    (void)file; (void)line;
    return _sc_arena_resize((sc_arena_t*)(void*)self, block, old_size, new_size, 16);
}

static inline void _sc_arena_op_release(sc_allocator_t *self, void *block, size_t size,
                                        const char *file, int line) {
    sc_arena_t *arena = (sc_arena_t*)(void*)self;
    (void)file; (void)line;
    if (_sc_arena_is_newest(arena, block, size)) arena->offset -= size;
}

/* SC_WITH_ARENA(sc_arena_t *) { ... } */
#define SC_WITH_ARENA(arena) SC_WITH_ALLOCATOR(&(arena)->allocator)

typedef struct {
    sc_ctx_scope_t scope;
    sc_arena_t     arena;
} sc_stack_scope_t;

static inline int sc_stack_enter(sc_stack_scope_t *s, void *buffer, size_t size) {
    if (s->scope.state != 0) return 0;
    sc_arena_init_hybrid(&s->arena, buffer, size);
    return sc_ctx_enter(&s->scope, &s->arena.allocator);
}
static inline void sc_stack_leave(sc_stack_scope_t *s) {
    if (s->scope.state != 1) return;
    sc_ctx_leave(&s->scope);
    sc_arena_destroy(&s->arena);
}

/* SC_WITH_STACK(bytes) { ... }
 * `bytes` must be a constant and small enough for the stack: a few kilobytes. */
#define SC_WITH_STACK(bytes) \
    _SC_WITH_STACK(bytes, _SC_JOIN(_sc_buf_, __LINE__), _SC_JOIN(_sc_once_, __LINE__), \
                   _SC_JOIN(_sc_scope_, __LINE__), _SC_JOIN(_sc_run_, __LINE__))
#define _SC_WITH_STACK(bytes, buf, once, stack, run) \
    for (_Alignas(16) unsigned char buf[(bytes)], *once = buf; once; once = NULL) \
        for (_SC_ON_EXIT(sc_stack_leave) sc_stack_scope_t stack = { .scope = { .state = 0 } }; \
             sc_stack_enter(&stack, buf, sizeof buf); sc_stack_leave(&stack)) \
            _SC_BODY_ONCE(run)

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

#define SC_ARENA_VERSION_MAJOR 2
#define SC_ARENA_VERSION_MINOR 0
#define SC_ARENA_VERSION_PATCH 1

#endif /* SC_ARENA_H */
