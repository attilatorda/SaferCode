#ifndef SC_MAP_H
#define SC_MAP_H

/*
 * sc_map.h
 * Hash maps with keys and values of any type.
 *
 * @sc_version 1.1.0
 *
 *   SC_STRMAP_DEFINE(ages, int);             // once, outside functions
 *
 *   ages_t ages = { 0 };                     // an empty map
 *   if (ages_put(&ages, SC_VIEW("Ada"), 36) != 0) ...   // -1: out of memory
 *   int *age = ages_get(&ages, SC_VIEW("Ada"));         // NULL if missing
 *   ages_remove(&ages, SC_VIEW("Ada"));
 *   ages_free(&ages);
 *
 * SC_STRMAP_DEFINE has text as its key and keeps its own copy. For other keys
 * use SC_MAP_DEFINE(name, key type, value type, hash, equal):
 *
 *   SC_MAP_DEFINE(names, int, const char *, sc_hash_int, SC_EQUAL);
 *
 * Both define the type name_t and these functions:
 *   name_init(&m)             empty; memory will come from the current scope
 *   name_put(&m, key, value)  add or replace: 0, or -1 if memory runs out
 *   name_get(&m, key)         pointer to the value, or NULL
 *   name_add(&m, key)         pointer to the value; if it is new it is zero.
 *                             (*counts_add(&m, word))++ counts words
 *   name_has(&m, key)         1 or 0
 *   name_remove(&m, key)      1 if it was there
 *   name_clear(&m), name_free(&m)
 *
 * All entries, in the order in which they were added (until you remove one: the
 * last entry then takes its place):
 *
 *   for (uint32_t i = 0; i < ages.count; i++)
 *       printf("%s %d\n", ages.entries[i].key.data, ages.entries[i].value);
 *
 * Rules
 *   - A pointer from get or add is valid until you add or remove an entry.
 *   - A map that is only set to { 0 } uses the heap. name_init() selects the
 *     current scope (see sc_alloc.h).
 *   - Do not change entries[i].key.
 *
 * Text is hashed with a secret that differs in every map, so that nobody can
 * slow a program down by sending keys that collide.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "sc_alloc.h"
#include "sc_view.h"

SC_HEADER_BEGIN

/* ======================================================================
 * Hash functions: hash(key, seed)
 * ====================================================================== */
static inline uint64_t _sc_rotl64(uint64_t x, int n) { return (x << n) | (x >> (64 - n)); }

static inline uint64_t _sc_mix64(uint64_t x) {
    x ^= x >> 30; x *= UINT64_C(0xBF58476D1CE4E5B9);
    x ^= x >> 27; x *= UINT64_C(0x94D049BB133111EB);
    return x ^ (x >> 31);
}

static inline void _sc_sip_round(uint64_t v[4]) {
    v[0] += v[1]; v[1] = _sc_rotl64(v[1], 13); v[1] ^= v[0]; v[0] = _sc_rotl64(v[0], 32);
    v[2] += v[3]; v[3] = _sc_rotl64(v[3], 16); v[3] ^= v[2];
    v[0] += v[3]; v[3] = _sc_rotl64(v[3], 21); v[3] ^= v[0];
    v[2] += v[1]; v[1] = _sc_rotl64(v[1], 17); v[1] ^= v[2]; v[2] = _sc_rotl64(v[2], 32);
}

/* SipHash-1-3 with the key (k0, k1). */
static inline uint64_t _sc_siphash13(const void *data, size_t size, uint64_t k0, uint64_t k1) {
    const unsigned char *p = (const unsigned char*)data;
    uint64_t v[4] = { k0 ^ UINT64_C(0x736f6d6570736575), k1 ^ UINT64_C(0x646f72616e646f6d),
                      k0 ^ UINT64_C(0x6c7967656e657261), k1 ^ UINT64_C(0x7465646279746573) };
    uint64_t last = (uint64_t)(size & 0xFF) << 56, word;
    size_t rest = size % 8;
    for (size_t i = 0; i + 8 <= size; i += 8) {
        word = 0;
        for (int b = 7; b >= 0; b--) word = word << 8 | p[i + (size_t)b];
        v[3] ^= word; _sc_sip_round(v); v[0] ^= word;
    }
    for (size_t b = 0; b < rest; b++) last |= (uint64_t)p[size - rest + b] << (8 * b);
    v[3] ^= last; _sc_sip_round(v); v[0] ^= last;
    v[2] ^= 0xFF;
    for (int i = 0; i < 3; i++) _sc_sip_round(v);
    return v[0] ^ v[1] ^ v[2] ^ v[3];
}

static inline uint64_t sc_hash_bytes(const void *data, size_t size, uint64_t seed) {
    return _sc_siphash13(data, size, seed, _sc_mix64(seed));
}
static inline uint64_t sc_hash_view(sc_view_t text, uint64_t seed) {
    return sc_hash_bytes(text.data, text.length, seed);
}
static inline uint64_t sc_hash_cstr(const char *text, uint64_t seed) {
    return sc_hash_view(sc_view(text), seed);
}
static inline uint64_t sc_hash_u64(uint64_t number, uint64_t seed) { return _sc_mix64(number ^ seed); }
static inline uint64_t sc_hash_int(int64_t number, uint64_t seed)  { return sc_hash_u64((uint64_t)number, seed); }
static inline uint64_t sc_hash_pointer(const void *p, uint64_t seed) { return sc_hash_u64((uint64_t)(uintptr_t)p, seed); }

/* For keys that can be compared with ==. */
#define SC_EQUAL(a, b) ((a) == (b))
/* For null-terminated strings that somebody else keeps alive. */
static inline int sc_equal_cstr(const char *a, const char *b) { return strcmp(a, b) == 0; }

/* ======================================================================
 * The index: a table of entry numbers, with linear probing
 *
 * Every entry begins with its uint32_t hash, so this part needs no types.
 * ====================================================================== */
#define _SC_MAP_NONE UINT32_MAX
#define _SC_MAP_MAX_ENTRIES (UINT32_C(1) << 30)

typedef struct {
    sc_allocator_t *allocator;    /* NULL means the heap */
    uint32_t       *slots;        /* entry number + 1; 0 is empty */
    uint32_t        slot_count;   /* zero or a power of two */
    uint64_t        seed;
} _sc_map_index_t;

SC_SHARED volatile int32_t _sc_map_counter = 0;

/* Different in every map and every run. Not for cryptography. */
static inline uint64_t _sc_map_new_seed(const void *somewhere) {
    uint64_t seed = _sc_mix64((uint64_t)(uintptr_t)somewhere ^ (uint64_t)time(NULL) << 32);
    seed = _sc_mix64(seed ^ (uint64_t)(uintptr_t)&_sc_map_counter ^ (uint64_t)clock() << 20);
    return _sc_mix64(seed + (uint64_t)(uint32_t)_sc_atomic_add_i32(&_sc_map_counter, 1));
}

static inline uint32_t _sc_map_entry_hash(const void *entries, size_t stride, uint32_t number) {
    uint32_t hash;
    memcpy(&hash, (const char*)entries + (size_t)number * stride, sizeof hash);
    return hash;
}

/* Room for one more entry, both in the table and in the array of entries.
 * Returns 0, or -1 with everything unchanged. */
static inline int _sc_map_grow(_sc_map_index_t *index, void *entries_variable, size_t stride,
                               uint32_t count, uint32_t *capacity) {
    void *entries;
    memcpy(&entries, entries_variable, sizeof entries);
    if (count >= _SC_MAP_MAX_ENTRIES) return -1;
    if (count == *capacity) {
        uint32_t bigger = *capacity ? *capacity * 2 : 8;
        size_t   total;
        if (sc_size_mul(bigger, stride, &total) != 0) return -1;
        void *moved = _sc_realloc_at(index->allocator, entries, total, __FILE__, __LINE__);
        if (!moved) return -1;
        entries   = moved;
        *capacity = bigger;
        memcpy(entries_variable, &entries, sizeof entries);
    }
    if ((uint64_t)(count + 1) * 4 > (uint64_t)index->slot_count * 3) {
        uint32_t  slots = index->slot_count ? index->slot_count * 2 : 16;
        uint32_t *table = (uint32_t*)_sc_calloc_from_at(index->allocator, slots, sizeof *table,
                                                        __FILE__, __LINE__);
        if (!table) return -1;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t at = _sc_map_entry_hash(entries, stride, i) & (slots - 1);
            while (table[at]) at = (at + 1) & (slots - 1);
            table[at] = i + 1;
        }
        SC_CTX_FREE(index->slots);
        index->slots      = table;
        index->slot_count = slots;
    }
    return 0;
}

static inline void _sc_map_link(_sc_map_index_t *index, uint32_t hash, uint32_t number) {
    uint32_t mask = index->slot_count - 1, at = hash & mask;
    while (index->slots[at]) at = (at + 1) & mask;
    index->slots[at] = number + 1;
}

/* Take the entry in `slot` out of the table, and give its number to the last
 * entry, which will move into its place. Returns the number. */
static inline uint32_t _sc_map_unlink(_sc_map_index_t *index, uint32_t slot, const void *entries,
                                      size_t stride, uint32_t count) {
    uint32_t mask = index->slot_count - 1, number = index->slots[slot] - 1, hole = slot;
    for (uint32_t at = (hole + 1) & mask; index->slots[at]; at = (at + 1) & mask) {
        uint32_t home = _sc_map_entry_hash(entries, stride, index->slots[at] - 1) & mask;
        if (((at - home) & mask) >= ((at - hole) & mask)) {
            index->slots[hole] = index->slots[at];
            hole = at;
        }
    }
    index->slots[hole] = 0;
    if (number != count - 1) {
        uint32_t at = _sc_map_entry_hash(entries, stride, count - 1) & mask;
        while (index->slots[at] != count) at = (at + 1) & mask;
        index->slots[at] = number + 1;
    }
    return number;
}

/* ======================================================================
 * Typed maps
 * ====================================================================== */
#define SC_MAP_DEFINE(name, key_type, value_type, hash_function, equal_function) \
    typedef struct { uint32_t hash; key_type key; value_type value; } name##_entry_t; \
    typedef struct { \
        name##_entry_t *entries; \
        uint32_t        count, capacity; \
        _sc_map_index_t index; \
    } name##_t; \
    \
    _SC_GENERATED void name##_init(name##_t *m) { \
        memset(m, 0, sizeof *m); \
        m->index.allocator = _sc_ctx.current; \
    } \
    _SC_GENERATED uint32_t _sc_##name##_slot(const name##_t *m, key_type key, uint32_t hash) { \
        if (!m->index.slots) return _SC_MAP_NONE; \
        uint32_t mask = m->index.slot_count - 1, number; \
        for (uint32_t at = hash & mask; (number = m->index.slots[at]) != 0; at = (at + 1) & mask) \
            if (m->entries[number - 1].hash == hash && equal_function(m->entries[number - 1].key, key)) \
                return at; \
        return _SC_MAP_NONE; \
    } \
    _SC_GENERATED uint32_t _sc_##name##_hash(const name##_t *m, key_type key) { \
        return (uint32_t)(hash_function(key, m->index.seed) >> 32); \
    } \
    _SC_GENERATED name##_entry_t *_sc_##name##_entry(const name##_t *m, key_type key) { \
        uint32_t slot = m->count ? _sc_##name##_slot(m, key, _sc_##name##_hash(m, key)) : _SC_MAP_NONE; \
        return slot == _SC_MAP_NONE ? NULL : &m->entries[m->index.slots[slot] - 1]; \
    } \
    _SC_GENERATED value_type *name##_get(const name##_t *m, key_type key) { \
        name##_entry_t *e = _sc_##name##_entry(m, key); \
        return e ? &e->value : NULL; \
    } \
    _SC_GENERATED int name##_has(const name##_t *m, key_type key) { \
        return _sc_##name##_entry(m, key) != NULL; \
    } \
    _SC_GENERATED value_type *name##_add(name##_t *m, key_type key) { \
        if (!m->index.seed) m->index.seed = _sc_map_new_seed(m) | 1; \
        uint32_t hash = _sc_##name##_hash(m, key), slot = _sc_##name##_slot(m, key, hash); \
        if (slot != _SC_MAP_NONE) return &m->entries[m->index.slots[slot] - 1].value; \
        if (_sc_map_grow(&m->index, &m->entries, sizeof *m->entries, m->count, &m->capacity) != 0) \
            return NULL; \
        name##_entry_t *e = &m->entries[m->count]; \
        memset(e, 0, sizeof *e); \
        e->hash = hash; \
        e->key  = key; \
        _sc_map_link(&m->index, hash, m->count++); \
        return &e->value; \
    } \
    _SC_GENERATED int name##_put(name##_t *m, key_type key, value_type value) { \
        value_type *v = name##_add(m, key); \
        if (!v) return -1; \
        *v = value; \
        return 0; \
    } \
    _SC_GENERATED int name##_remove(name##_t *m, key_type key) { \
        uint32_t slot = m->count ? _sc_##name##_slot(m, key, _sc_##name##_hash(m, key)) : _SC_MAP_NONE; \
        if (slot == _SC_MAP_NONE) return 0; \
        uint32_t at = _sc_map_unlink(&m->index, slot, m->entries, sizeof *m->entries, m->count); \
        m->count--; \
        if (at != m->count) m->entries[at] = m->entries[m->count]; \
        return 1; \
    } \
    _SC_GENERATED void name##_clear(name##_t *m) { \
        m->count = 0; \
        if (m->index.slots) memset(m->index.slots, 0, m->index.slot_count * sizeof *m->index.slots); \
    } \
    _SC_GENERATED void name##_free(name##_t *m) { \
        SC_CTX_FREE(m->entries); \
        SC_CTX_FREE(m->index.slots); \
        m->entries = NULL; \
        m->index.slots = NULL; \
        m->index.slot_count = m->count = m->capacity = 0; \
    } \
    struct _sc_##name##_needs_a_semicolon

/* Keys are sc_view_t. The map keeps a null-terminated copy of each. */
#define SC_STRMAP_DEFINE(name, value_type) \
    SC_MAP_DEFINE(name##_by_view, sc_view_t, value_type, sc_hash_view, sc_view_equal); \
    typedef name##_by_view_t       name##_t; \
    typedef name##_by_view_entry_t name##_entry_t; \
    \
    _SC_GENERATED void name##_init(name##_t *m) { name##_by_view_init(m); } \
    _SC_GENERATED value_type *name##_get(const name##_t *m, sc_view_t key) { \
        return name##_by_view_get(m, key); \
    } \
    _SC_GENERATED int name##_has(const name##_t *m, sc_view_t key) { return name##_by_view_has(m, key); } \
    _SC_GENERATED value_type *name##_add(name##_t *m, sc_view_t key) { \
        value_type *v = name##_by_view_get(m, key); \
        size_t size; \
        if (v) return v; \
        if (sc_size_add(key.length, 1, &size) != 0) return NULL; \
        char *copy = (char*)SC_ALLOC_FROM(m->index.allocator, size); \
        if (!copy) return NULL; \
        if (key.length > 0) memcpy(copy, key.data, key.length); \
        copy[key.length] = '\0'; \
        v = name##_by_view_add(m, sc_view_n(copy, key.length)); \
        if (!v) SC_CTX_FREE(copy); \
        return v; \
    } \
    _SC_GENERATED int name##_put(name##_t *m, sc_view_t key, value_type value) { \
        value_type *v = name##_add(m, key); \
        if (!v) return -1; \
        *v = value; \
        return 0; \
    } \
    _SC_GENERATED int name##_remove(name##_t *m, sc_view_t key) { \
        name##_entry_t *e = _sc_##name##_by_view_entry(m, key); \
        if (!e) return 0; \
        sc_view_t own = e->key; \
        (void)name##_by_view_remove(m, own); \
        SC_CTX_FREE((void*)(uintptr_t)own.data); \
        return 1; \
    } \
    _SC_GENERATED void name##_clear(name##_t *m) { \
        for (uint32_t i = 0; i < m->count; i++) SC_CTX_FREE((void*)(uintptr_t)m->entries[i].key.data); \
        name##_by_view_clear(m); \
    } \
    _SC_GENERATED void name##_free(name##_t *m) { \
        name##_clear(m); \
        name##_by_view_free(m); \
    } \
    struct _sc_##name##_needs_a_semicolon

SC_HEADER_END

#define SC_MAP_VERSION_MAJOR 1
#define SC_MAP_VERSION_MINOR 1
#define SC_MAP_VERSION_PATCH 0

#endif /* SC_MAP_H */
