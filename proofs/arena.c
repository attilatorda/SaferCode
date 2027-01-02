/* sc_arena.h: pieces of memory that never overlap. */
#include <stdlib.h>

/* Remembers if the system had no memory. */
static _Bool refused;
static void *system_memory(size_t size) {
    void *p = malloc(size);
    if (!p) refused = 1;
    return p;
}
#define SC_RAW_MALLOC(size)           system_memory(size)
#define SC_RAW_CALLOC(count, size)    calloc((count), (size))
#define SC_RAW_REALLOC(pointer, size) realloc((pointer), (size))
#define SC_RAW_FREE(pointer)          free(pointer)

#include "contracts.h"
#include "sc_arena.h"

/* An arena in any state: a buffer of any size at any address, used up to any point. */
static sc_arena_t any_arena(char **memory) {
    sc_arena_t arena;
    size_t size, skip = ANY(size_t);
    *memory = any_block(ANY_SIZE, &size);
    ASSUME(skip <= size && skip < 4096);      /* CBMC puts blocks at aligned addresses */
    sc_arena_init_fixed(&arena, *memory + skip, size - skip);
    arena.offset = ANY(size_t);
    ASSUME(arena.offset <= arena.capacity);
    return arena;
}

/* The heart of the arena. A new piece is inside of the buffer, behind everything that is in
 * use, and aligned; it wastes less than one alignment. If it does not fit, nothing changes.
 * So no two pieces overlap. Any buffer, any fill level, any size, all alignments up to 4096.
 *
 * bug: sc_arena.h: if (pad > left || size > left - pad) return NULL; => if (pad + size > left) return NULL;
 * bug: sc_arena.h: arena->offset += pad + size; => arena->offset += size;
 * bug: sc_arena.h: (0u - ((uintptr_t)arena->buffer + arena->offset)) & (align - 1) => (0u - arena->offset) & (align - 1)
 */
PROOF(arena_bump) {
    char *memory;
    sc_arena_t arena = any_arena(&memory);
    size_t size = ANY(size_t), align = ANY(size_t), before = arena.offset;
    ASSUME(align != 0 && (align & (align - 1)) == 0 && align <= 4096);
    uint8_t *p = (uint8_t*)_sc_arena_bump(&arena, size, align), *used = arena.buffer + before;
    PROVE(arena.offset <= arena.capacity);
    if (p) {
        PROVE((uintptr_t)p % align == 0);
        PROVE(p >= used && (size_t)(p - used) < align);
        PROVE(p + size == arena.buffer + arena.offset);
    } else {
        PROVE(arena.offset == before);
        PROVE(size > arena.capacity - before || align > arena.capacity - before - size + 1
              || (uintptr_t)used % align != 0);
    }
    free(memory);
    END_OF_PROOF;
}

/* Resizing keeps the content, and never reaches into another piece. If it fails, the old
 * piece is unchanged, and so is every other one. Any buffer up to 96 bytes, any sizes; the
 * piece is the newest one or not.
 *
 * solver: bitwuzla
 * bug: sc_arena.h: if (new_size <= arena->capacity - start) { => if (new_size <= arena->capacity) {
 * bug: sc_arena.h: return arena->buffer && size <= arena->offset => return 1 || size <= arena->offset
 * bug: sc_arena.h: } else if (new_size <= old_size) { => } else if (new_size <= old_size + 1) {
 */
PROOF(arena_resize) {
    char memory[96];
    sc_arena_t arena;
    size_t skip = ANY(size_t);
    ASSUME(skip <= sizeof memory);
    sc_arena_init_fixed(&arena, memory + skip, sizeof memory - skip);
    arena.offset = ANY(size_t);
    ASSUME(arena.offset <= arena.capacity);
    size_t old_size = ANY(size_t), size = ANY(size_t), other_size = ANY(size_t), k = ANY(size_t), j = ANY(size_t),
           at = ANY(size_t), other_at = ANY(size_t);
    /* any piece of what is in use, and any other one that does not overlap it */
    ASSUME(at <= arena.offset && old_size <= arena.offset - at && old_size > 0 && size > 0);
    ASSUME(other_at <= arena.offset && other_size <= arena.offset - other_at);
    ASSUME(other_at + other_size <= at || at + old_size <= other_at);
    ASSUME(k < old_size && j < other_size);
    char *p = (char*)arena.buffer + at, *other = (char*)arena.buffer + other_at;
    ASSUME((uintptr_t)p % 16 == 0);
    p[k] = 1;
    other[j] = 2;
    char *q = (char*)_sc_arena_resize(&arena, p, old_size, size, 16);
    PROVE(arena.offset <= arena.capacity);
    PROVE(other[j] == 2);
    if (q) {
        size_t to = (size_t)(q - (char*)arena.buffer);
        PROVE(to <= arena.offset && size <= arena.offset - to && (uintptr_t)q % 16 == 0);
        PROVE(k >= size || q[k] == 1);
        PROVE(to + size <= other_at || other_at + other_size <= to);
    } else {
        PROVE(p[k] == 1);
    }
    END_OF_PROOF;
}

/* An arena that grows: pieces do not overlap, also if they are in different blocks, all of
 * their bytes can be used, a piece is only refused if the system has no memory, after a reset
 * the memory is used again, and sc_arena_destroy() gives everything back. Any sizes up to
 * 1000 bytes, two pieces, a reset and a third one.
 *
 * unwind: 5
 * solver: bitwuzla
 * bug: sc_arena.h: b->capacity = capacity; => b->capacity = capacity + 16;
 * bug: sc_arena.h: if (next_capacity < needed) next_capacity = needed; =>
 * bug: sc_arena.h: arena->offset += pad + size; => arena->offset += (pad + size) / 2;
 */
PROOF(arena_grows) {
    sc_arena_t arena;
    size_t first = ANY(size_t), second = ANY(size_t), third = ANY(size_t), start = ANY(size_t);
    size_t k = ANY(size_t), n = ANY(size_t);      /* any byte of the first one, and of the others */
    ASSUME(first <= 1000 && second <= 1000 && third <= 1000 && start <= 1000);
    if (sc_arena_init(&arena, start) == 0) {
        char *p = (char*)sc_arena_alloc(&arena, first), *q = (char*)sc_arena_alloc(&arena, second);
        if (p && k < first)  p[k] = 1;
        if (q && n < second) q[n] = 2;
        PROVE((p != NULL) == (first > 0) || refused);
        PROVE((q != NULL) == (second > 0) || refused);
        PROVE(!p || k >= first || p[k] == 1);
        PROVE(!q || (uintptr_t)q % 16 == 0);
        sc_arena_reset(&arena);
        char *r = (char*)sc_arena_alloc(&arena, third);
        PROVE((r != NULL) == (third > 0) || refused);
        if (r && n < third) r[n] = 3;
    }
    sc_arena_destroy(&arena);
    sc_arena_destroy(&arena);                     /* twice is harmless */
    END_OF_PROOF;
}
