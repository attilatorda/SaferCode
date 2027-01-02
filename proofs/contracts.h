/*
 * contracts.h
 * What ALLOC, REALLOC and FREE promise, as simple functions. alloc.c proves that the real
 * ones keep this promise; the proofs of everything built on them use these instead
 * (`uses: contract-of-alloc`), which is much faster.
 */
#ifndef SC_PROOF_CONTRACTS_H
#define SC_PROOF_CONTRACTS_H

#include "proof.h"
#include "sc_alloc.h"

/* CBMC 6.11 copies some arrays of structures wrongly: memcpy() does not change the last one. It
 * makes such an array if it sees a sizeof in the size. This hides it, so that blocks are bytes. */
static size_t plain(size_t size) { return size ^ 1 ^ 1; }

/* NULL, or a new block. */
void *model_alloc(sc_allocator_t *owner, size_t size, int zero, const char *file, int line) {
    (void)owner; (void)file; (void)line;
    if (size > ANY_SIZE || ANY(_Bool)) return NULL;
    return zero ? calloc(1, plain(size)) : malloc(plain(size));
}

/* NULL is ignored. Everything else must be a block that is not free yet. */
void model_free(void *block, const char *file, int line) {
    (void)file; (void)line;
    free(block);
}

/* NULL with the old block unchanged, or a block with the old content that has moved. Pointers
 * into the old one are invalid then. */
void *model_realloc(sc_allocator_t *fresh, void *block, size_t size, const char *file, int line) {
    if (!block) return model_alloc(fresh, size, 0, file, line);
    if (size == 0) { free(block); return NULL; }
    void *moved = model_alloc(fresh, size, 0, file, line);
    if (!moved) return NULL;
    size_t old = __CPROVER_OBJECT_SIZE(block);
    memcpy(moved, block, old < size ? old : size);
    free(block);
    return moved;
}

/* What numbers.c proves about _sc_grow_capacity(). */
size_t model_grow_capacity(size_t current, size_t needed, size_t minimum) {
    size_t capacity = ANY(size_t);
    PROVE(minimum > 0);
    if (needed <= current) return current;
    ASSUME(capacity >= needed && capacity > current);
    return capacity;
}

#endif
