/* sc_pool.h: many objects of one size. */
#include "contracts.h"
#include "sc_pool.h"

typedef struct { char bytes[24]; } object_t;

/* In whatever order objects are allocated and freed: each one is aligned, no two overlap, their
 * content stays, and at the end all memory is given back. All orders of 4 steps with up to 2
 * objects at a time, in slabs of 1.
 *
 * unwind: 5
 * uses: contract-of-alloc
 * bug: sc_pool.h: if (slab) memcpy(&pool->free_list, object, sizeof(void*)); =>
 * bug: sc_pool.h: number = slab->fresh++; => number = slab->fresh;
 * bug: sc_pool.h: pool->stride = rounded / 16 * 16; => pool->stride = 16;
 */
PROOF(pool_any_order) {
    sc_pool_t pool;
    object_t *live[2] = { NULL, NULL };
    int count = 0;
    PROVE(SC_POOL_INIT(&pool, object_t, 1) == 0);
    for (int step = 0; step < 4; step++) {
        unsigned i = ANY(uint32_t), k = ANY(uint32_t);
        ASSUME(i < 2 && k < sizeof(object_t));
        if (live[i]) {
            sc_pool_free(&pool, live[i]);
            live[i] = NULL;
            count--;
        } else if ((live[i] = (object_t*)sc_pool_alloc(&pool)) != NULL) {
            PROVE((uintptr_t)live[i] % 16 == 0);
            live[i]->bytes[k] = 9;                 /* any byte */
            live[i]->bytes[0] = live[i]->bytes[23] = (char)i;   /* both ends say whose it is */
            count++;
        }
        for (unsigned j = 0; j < 2; j++)
            PROVE(!live[j] || (live[j]->bytes[0] == (char)j && live[j]->bytes[23] == (char)j));
        PROVE(sc_pool_live(&pool) == (size_t)count);
    }
    PROVE(panics == 0);
    sc_pool_destroy(&pool);
    END_OF_PROOF;
}

/* A pool with one slab of up to 40 objects, of which any ones are in use. */
#define STRIDE 32
static unsigned char slab_memory[40 * STRIDE];
static uint32_t      bits[2];
static _sc_pool_slab_t slab;
static sc_pool_t any_pool(void) {
    sc_pool_t pool;
    memset(&pool, 0, sizeof pool);
    pool.object_size = 20;
    pool.stride      = STRIDE;
    pool.slabs       = &slab;
    slab.next        = NULL;
    slab.objects     = slab_memory;
    slab.in_use      = bits;
    slab.count       = ANY(size_t);
    slab.fresh       = ANY(size_t);
    ASSUME(slab.count >= 1 && slab.count <= 40 && slab.fresh <= slab.count);
    bits[0] = ANY(uint32_t);
    bits[1] = ANY(uint32_t);
    pool.live = ANY(size_t);
    ASSUME(pool.live >= 1);
    return pool;
}

/* sc_pool_free() accepts an address only if an object starts there that is in use. Otherwise,
 * also after a second free, it panics and changes nothing. Any address, any objects in use.
 *
 * solver: cadical
 * bug: sc_pool.h: return (at - start) % pool->stride == 0 ? slab : NULL; => return slab;
 * bug: sc_pool.h: slab->in_use[number / 32] &= ~(UINT32_C(1) << (number % 32)); => slab->in_use[0] &= ~(UINT32_C(1) << (number % 32));
 * bug: sc_pool.h: if (at < start || at - start >= slab->count * pool->stride) continue; => if (at < start || at - start > slab->count * pool->stride) continue;
 */
PROOF(pool_free) {
    sc_pool_t pool = any_pool();
    size_t at = ANY(size_t), other = ANY(size_t), live = pool.live;
    ASSUME(at < sizeof slab_memory && other < 40);
    size_t number = at / STRIDE;
    _Bool good = at % STRIDE == 0 && number < slab.count && (bits[number / 32] >> (number % 32) & 1);
    uint32_t before = bits[other / 32] >> (other % 32) & 1;
    sc_pool_free(&pool, slab_memory + at);
    PROVE(panics == !good);
    PROVE(pool.live == live - good && (pool.free_list == slab_memory + at) == good);
    PROVE((bits[other / 32] >> (other % 32) & 1) == (good && other == number ? 0 : before));
    END_OF_PROOF;
}

/* A pool in your own buffer stays inside of it: the list of used objects is in front of the
 * objects, and the last object ends before the buffer does. Any buffer up to 200 bytes at any
 * address, any size of the objects up to 48 bytes.
 *
 * unwind: 12
 * solver: bitwuzla
 * bug: sc_pool.h: count * pool->stride > size) count--; => count * pool->stride > size + 16) count--;
 * bug: sc_pool.h: if (size < skip || size - skip < head) return -1; =>
 */
PROOF(pool_fixed) {
    static char memory[200];
    sc_pool_t pool;
    size_t start = ANY(size_t), size = ANY(size_t), object = ANY(size_t);
    ASSUME(start <= sizeof memory && size <= sizeof memory - start && object <= 48);
    char *buffer = memory + start;
    if (sc_pool_init_fixed(&pool, buffer, size, object) == 0) {
        _sc_pool_slab_t *s = pool.slabs;
        size_t n = sc_pool_capacity(&pool);
        PROVE(object > 0 && n > 0 && pool.stride >= object && pool.stride % 16 == 0);
        PROVE((char*)s >= buffer && (char*)s->in_use >= (char*)(s + 1));
        PROVE((char*)s->objects >= (char*)s->in_use + (n + 31) / 32 * 4);
        PROVE((uintptr_t)s->objects % 16 == 0);
        PROVE((char*)s->objects + n * pool.stride <= buffer + size);
        PROVE(sc_pool_alloc(&pool) == s->objects);
    }
    END_OF_PROOF;
}
