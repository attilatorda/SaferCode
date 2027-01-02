/* sc_map.h: the hash map, with any hash function, also a bad one. */
#include "contracts.h"
#include "sc_map.h"

/* A function about which only one thing is known: equal keys give equal results. */
uint64_t __CPROVER_uninterpreted_hash(uint32_t, uint64_t);
static uint64_t any_hash(uint32_t key, uint64_t seed) { return __CPROVER_uninterpreted_hash(key, seed); }

SC_MAP_DEFINE(numbers, uint32_t, int, any_hash, SC_EQUAL);

#define SLOTS   8                    /* the smallest real table has 16; the code is the same */
#define ENTRIES (SLOTS * 3 / 4)      /* it grows when it would be fuller than that */
static uint32_t          slots[SLOTS];
static numbers_entry_t   entries[ENTRIES + 1];

/* The rule of the table. Entry number n is in exactly one slot, and there is no empty slot on
 * the way from its home (hash modulo size) to that slot. Then searching finds it. */
static _Bool on_the_way(uint32_t from, uint32_t to, uint32_t slot) {
    return ((slot - from) & (SLOTS - 1)) < ((to - from) & (SLOTS - 1));
}
static _Bool entry_ok(uint32_t n, uint32_t at) {          /* n + 1 is in slot `at` */
    uint32_t home = entries[n].hash & (SLOTS - 1);
    if (at >= SLOTS || slots[at] != n + 1) return 0;
    for (uint32_t s = 0; s < SLOTS; s++) {
        if (s != at && slots[s] == n + 1) return 0;
        if (on_the_way(home, at, s) && slots[s] == 0) return 0;
    }
    return 1;
}
static uint32_t place_of(uint32_t n) {
    for (uint32_t s = 0; s < SLOTS; s++) if (slots[s] == n + 1) return s;
    return SLOTS;
}

/* A map in any state that keeps the rule: any entries, any hashes, in any order. */
static numbers_t any_table(void) {
    numbers_t m;
    memset(&m, 0, sizeof m);
    m.entries          = entries;
    m.capacity         = ENTRIES + 1;
    m.count            = ANY(uint32_t);
    m.index.slots      = slots;
    m.index.slot_count = SLOTS;
    m.index.seed       = ANY(uint64_t);
    ASSUME(m.count <= ENTRIES && m.index.seed != 0);
    for (uint32_t s = 0; s < SLOTS; s++) slots[s] = 0;
    for (uint32_t n = 0; n < ENTRIES + 1; n++) {
        entries[n].hash  = ANY(uint32_t);
        entries[n].key   = ANY(uint32_t);
        entries[n].value = ANY(int);
        if (n >= m.count) continue;
        uint32_t at = ANY(uint32_t);                      /* put it into any empty slot */
        ASSUME(at < SLOTS && slots[at] == 0);
        slots[at] = n + 1;
    }
    for (uint32_t s = 0; s < SLOTS; s++) {                /* and the way to it is not empty */
        if (slots[s] == 0) continue;
        uint32_t home = entries[slots[s] - 1].hash & (SLOTS - 1);
        for (uint32_t t = 0; t < SLOTS; t++) ASSUME(!on_the_way(home, s, t) || slots[t] != 0);
    }
    return m;
}
/* The same, and the keys are all different and have their hashes. */
static numbers_t any_map(void) {
    numbers_t m = any_table();
    for (uint32_t n = 0; n < ENTRIES; n++) {
        if (n >= m.count) break;
        ASSUME(entries[n].hash == (uint32_t)(any_hash(entries[n].key, m.index.seed) >> 32));
        for (uint32_t k = 0; k < n; k++) ASSUME(entries[k].key != entries[n].key);
    }
    return m;
}

/* A key that is in the map is always found, with its value, and one that is not there never.
 * Any map of 8 slots, any hash function.
 *
 * unwind: 9
 * solver: bitwuzla
 * bug: sc_map.h: (number = m->index.slots[at]) != 0; at = (at + 1) & mask) => (number = m->index.slots[at]) != 0; at = (at + 2) & mask)
 * bug: sc_map.h: uint32_t mask = m->index.slot_count - 1, number; => uint32_t mask = m->index.slot_count - 2, number;
 */
PROOF(map_get) {
    numbers_t m = any_map();
    uint32_t key = ANY(uint32_t), found = ENTRIES + 1;
    for (uint32_t n = 0; n < ENTRIES; n++) if (n < m.count && entries[n].key == key) found = n;
    int *value = numbers_get(&m, key);
    PROVE((value != NULL) == (found <= ENTRIES));
    PROVE(!value || value == &entries[found].value);
    PROVE(numbers_has(&m, key) == (value != NULL));
    END_OF_PROOF;
}

/* Adding an entry keeps the rule, so that it and all others will be found. Any map of 8 slots
 * with room for one more, any hash.
 *
 * unwind: 9
 * solver: bitwuzla
 * bug: sc_map.h: while (index->slots[at]) at = (at + 1) & mask; => while (index->slots[at]) at = (at + 3) & mask;
 */
PROOF(map_link) {
    numbers_t m = any_map();
    uint32_t n = ANY(uint32_t);
    ASSUME(m.count < ENTRIES);
    _sc_map_link(&m.index, entries[m.count].hash, m.count);
    ASSUME(n <= m.count);
    PROVE(entry_ok(n, place_of(n)));
    END_OF_PROOF;
}

/* When the table gets too full, a larger one is built, and the rule holds there, too. If memory
 * runs out, the map stays as it was. Any map of 4 slots that grows to 8, any hashes.
 *
 * unwind: 9
 * uses: contract-of-alloc
 * solver: bitwuzla
 * bug: sc_map.h: while (table[at]) at = (at + 1) & (slots - 1); =>
 * bug: sc_map.h: if (!table) return -1; => if (!table) { index->slots = NULL; return -1; }
 * bug: sc_map.h: index->slot_count = slots; } => }
 */
PROOF(map_grow_table) {
    _sc_map_index_t index = { NULL, NULL, 4, 1 };
    uint32_t count = 3, capacity = ENTRIES, i = ANY(uint32_t);
    numbers_entry_t *list = entries;
    uint32_t *old_slots = (uint32_t*)malloc(4 * sizeof *old_slots);
    ASSUME(old_slots && i < count);
    index.slots = old_slots;
    for (uint32_t n = 0; n < count; n++) entries[n].hash = ANY(uint32_t);
    int rc = _sc_map_grow(&index, &list, sizeof *list, count, &capacity);
    PROVE(rc == 0 || rc == -1);
    PROVE(list == entries && capacity == ENTRIES);
    if (rc == 0) {
        PROVE(index.slot_count == SLOTS);
        for (uint32_t s = 0; s < SLOTS; s++) slots[s] = index.slots[s];
        PROVE(entry_ok(i, place_of(i)));
    } else {
        PROVE(index.slots == old_slots && index.slot_count == 4);
    }
    free(index.slots);
    END_OF_PROOF;
}

/* When the list of entries is full, it becomes larger, and the entries do not change. If memory
 * runs out, the map stays as it was. Any list of 3 entries.
 *
 * uses: contract-of-alloc
 * solver: bitwuzla
 * bug: sc_map.h: if (!moved) return -1; => if (!moved) { *capacity = bigger; return -1; }
 * bug: sc_map.h: if (count == *capacity) { => if (count > *capacity) {
 */
PROOF(map_grow_entries) {
    _sc_map_index_t index = { NULL, slots, SLOTS, 1 };
    uint32_t capacity = 3, i = ANY(uint32_t);
    numbers_entry_t *list = (numbers_entry_t*)malloc(3 * sizeof *list);
    ASSUME(list && i < 3);
    numbers_entry_t entry = list[i];
    int rc = _sc_map_grow(&index, &list, sizeof *list, 3, &capacity);
    PROVE(capacity == (rc == 0 ? 6 : 3) && __CPROVER_r_ok(list, capacity * sizeof *list));
    PROVE(list[i].key == entry.key && list[i].hash == entry.hash && list[i].value == entry.value);
    PROVE(index.slots == slots && index.slot_count == SLOTS);
    free(list);
    END_OF_PROOF;
}

/* Taking an entry out of the table keeps the rule for all others, without marks for deleted
 * entries: later ones move up if the gap would be on their way. The last entry gets the number of
 * the removed one. This is the most difficult part of the map. Any table of 8 slots, any entry.
 *
 * unwind: 9
 * solver: bitwuzla
 * bug: sc_map.h: if (((at - home) & mask) >= ((at - hole) & mask)) { => if (((at - home) & mask) > ((at - hole) & mask)) {
 * bug: sc_map.h: if (((at - home) & mask) >= ((at - hole) & mask)) { => {
 * bug: sc_map.h: index->slots[at] = number + 1; } return number; => } return number;
 */
PROOF(map_unlink) {
    numbers_t m = any_table();
    uint32_t slot = ANY(uint32_t), i = ANY(uint32_t);
    ASSUME(slot < SLOTS && slots[slot] != 0);
    uint32_t number = slots[slot] - 1, last = m.count - 1;
    PROVE(_sc_map_unlink(&m.index, slot, entries, sizeof *entries, m.count) == number);
    ASSUME(i < last);
    /* the caller moves the last entry to this number */
    if (i == number) entries[i] = entries[last];
    PROVE(entry_ok(i, place_of(i)));
    END_OF_PROOF;
}

/* What the proof above says, as far as numbers_remove() needs it. */
static _Bool unlinked;
uint32_t model_unlink(_sc_map_index_t *index, uint32_t slot, const void *list, size_t stride, uint32_t count) {
    PROVE(index->slots == slots && slot < SLOTS && slots[slot] != 0 && !unlinked);
    PROVE(list == entries && stride == sizeof *entries && count > 0);
    unlinked = 1;
    return slots[slot] - 1;
}

/* Removing a key removes this entry and no other one, and says if it was there. Any map of 8
 * slots, any key, any hash function.
 *
 * unwind: 9
 * uses: contract-of-unlink
 * solver: bitwuzla
 * bug: sc_map.h: if (at != m->count) m->entries[at] = m->entries[m->count]; =>
 * bug: sc_map.h: m->count--; \ => \
 */
PROOF(map_remove) {
    numbers_t m = any_map();
    uint32_t key = ANY(uint32_t), before = m.count, old = ANY(uint32_t), number = ENTRIES;
    for (uint32_t n = 0; n < ENTRIES; n++) if (n < before && entries[n].key == key) number = n;
    ASSUME(old < before);
    numbers_entry_t other = entries[old];                 /* any entry */
    unlinked = 0;
    int removed = numbers_remove(&m, key);
    PROVE(removed == (number < ENTRIES) && removed == unlinked && m.count == before - unlinked);
    if (old != number) {
        uint32_t now = removed && old == before - 1 ? number : old;
        PROVE(now < m.count && entries[now].key == other.key && entries[now].hash == other.hash
              && entries[now].value == other.value);
    }
    END_OF_PROOF;
}
