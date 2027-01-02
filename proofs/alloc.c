/* sc_alloc.h: ALLOC, REALLOC and FREE keep the promise in contracts.h. */
#include "proof.h"
#include "sc_alloc.h"

/* The check value in front of a block. The proofs hold for every function that only depends on
 * these three numbers, and so for the real one. */
uint64_t __CPROVER_uninterpreted_checksum(const void*, const void*, uint64_t);
uint64_t model_block_check(const _sc_block_t *b, const sc_allocator_t *owner, uint64_t size) {
    return __CPROVER_uninterpreted_checksum(b, owner, size) & ~_SC_BLOCK_MAX_SIZE;
}

/* ALLOC gives NULL or a block in which all bytes can be used, aligned to 16 bytes, which knows
 * its size. CALLOC gives zeros. FREE gives all memory back. Nothing of it panics. Any size.
 *
 * uses: any-checksum
 * solver: bitwuzla
 * bug: sc_alloc.h: sc_size_add(size, sizeof(_sc_block_t), &total) != 0 || (uint64_t)size > _SC_BLOCK_MAX_SIZE)
 *   return NULL;
 *   _sc_block_t *b; => sc_size_add(size, 8, &total) != 0) return NULL;
 *   _sc_block_t *b;
 * bug: sc_alloc.h: owner->ops->release(owner, b, size + sizeof *b, file, line); =>
 */
PROOF(alloc_free) {
    size_t size = ANY(size_t), k = ANY(size_t);
    _Bool zero = ANY(_Bool);
    unsigned char *p = (unsigned char*)(zero ? CALLOC(1, size) : ALLOC(size));
    if (p) {
        PROVE((uintptr_t)p % 16 == 0);
        PROVE(sc_alloc_size(p) == size);
        PROVE(_sc_block_owner(p) == sc_heap_allocator());
        if (k < size) {
            PROVE(!zero || p[k] == 0);
            p[k] = 42;
        }
        PROVE(sc_alloc_size(p) == size);      /* writing to the block damages nothing */
        FREE(p);
    }
    PROVE(panics == 0);
    END_OF_PROOF;
}

/* REALLOC keeps the content, up to the smaller one of both sizes. If it fails, the old block is
 * still valid. Size 0 frees. Any two sizes.
 *
 * uses: any-checksum
 * solver: bitwuzla
 * bug: sc_alloc.h: if (!moved) { => if (!moved) { _sc_free_at(ptr, file, line);
 * bug: sc_alloc.h: return _sc_block_seal(moved, owner, size); => return _sc_block_seal(moved, owner, old_size);
 */
PROOF(alloc_realloc) {
    size_t old_size = ANY(size_t), size = ANY(size_t), k = ANY(size_t);
    char *p = (char*)ALLOC(old_size), byte = 0;
    if (p) {
        if (k < old_size) byte = p[k];
        char *q = (char*)REALLOC(p, size);
        if (q) {
            PROVE(size > 0 && (uintptr_t)q % 16 == 0 && sc_alloc_size(q) == size);
            PROVE(k >= old_size || k >= size || q[k] == byte);
            FREE(q);
        } else if (size > 0) {
            PROVE(sc_alloc_size(p) == old_size && (k >= old_size || p[k] == byte));
            FREE(p);
        }
    }
    PROVE(panics == 0);
    END_OF_PROOF;
}

/* An allocator whose memory stays readable after FREE, as in an arena. */
static char kept[4096];
static int  releases;
static void *kept_alloc(sc_allocator_t *self, size_t size, int zero, const char *file, int line) {
    (void)self; (void)zero; (void)file; (void)line;
    return size <= sizeof kept ? kept : NULL;
}
static void kept_release(sc_allocator_t *self, void *block, size_t size, const char *file, int line) {
    (void)self; (void)file; (void)line;
    PROVE(block == kept && size <= sizeof kept);
    releases++;
}
static const sc_allocator_ops_t kept_ops = { kept_alloc, NULL, kept_release };
static sc_allocator_t kept_allocator = { &kept_ops };

/* A second FREE of the same block is always found, as long as nothing has overwritten it: it
 * panics, and the allocator does not see it. Any size.
 *
 * uses: any-checksum
 * solver: bitwuzla
 * bug: sc_alloc.h: b->f.size_and_check ^= ~_SC_BLOCK_MAX_SIZE; => b->f.size_and_check = 0;
 * bug: sc_alloc.h: b->f.size_and_check ^= ~_SC_BLOCK_MAX_SIZE; =>
 */
PROOF(alloc_double_free) {
    size_t size = ANY(size_t);
    void *p = SC_ALLOC_FROM(&kept_allocator, size);
    if (p) {
        PROVE(_sc_block_owner(p) == &kept_allocator && sc_alloc_size(p) == size);
        FREE(p);
        PROVE(releases == 1 && panics == 0);
        FREE(p);
        PROVE(releases == 1 && panics == 1);
        PROVE(REALLOC(p, 10) == NULL && panics == 2);
    }
    END_OF_PROOF;
}

/* Inside of SC_WITH_ALLOCATOR, ALLOC uses that allocator, ALLOC_OUTER the one around it, and
 * after the block everything is as before, also if it is left with break. Any two
 * allocators, one inside of the other.
 *
 * bug: sc_alloc.h: _sc_ctx = scope->saved; =>
 * bug: sc_alloc.h: _sc_ctx.outer = _sc_ctx.current; => _sc_ctx.outer = allocator;
 */
PROOF(alloc_scopes) {
    sc_allocator_t a, b;
    int rounds = 0;
    _Bool early = ANY(_Bool);
    SC_WITH_ALLOCATOR(&a) {
        PROVE(sc_ctx_current() == &a && sc_ctx_outer() == sc_heap_allocator());
        SC_WITH_ALLOCATOR(&b) {
            PROVE(sc_ctx_current() == &b && sc_ctx_outer() == &a);
            rounds++;
            if (early) break;
            rounds++;
        }
        PROVE(sc_ctx_current() == &a && sc_ctx_outer() == sc_heap_allocator());
        SC_WITH_HEAP() PROVE(sc_ctx_current() == sc_heap_allocator() && sc_ctx_outer() == &a);
        PROVE(sc_ctx_current() == &a);
        rounds += 10;
    }
    PROVE(sc_ctx_current() == sc_heap_allocator() && sc_ctx_outer() == sc_heap_allocator());
    PROVE(rounds == (early ? 11 : 12));
    END_OF_PROOF;
}
