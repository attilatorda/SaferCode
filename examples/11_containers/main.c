/*
 * The containers: a vector, a map, a pool and shared objects.
 */
#include <stdio.h>
#include <stdlib.h>

#include "sc_map.h"
#include "sc_optional.h"
#include "sc_pool.h"
#include "sc_rc.h"
#include "sc_vec.h"

SC_STRMAP_DEFINE(counts, int);
SC_OPTIONAL_DEFINE(int);

/* ---- a map and a vector: the most frequent words ------------------------ */
static int by_count(const void *a, const void *b) {
    const counts_entry_t *x = *(const counts_entry_t *const*)a, *y = *(const counts_entry_t *const*)b;
    return (y->value > x->value) - (y->value < x->value);
}
static int count_words(void) {
    sc_view_t text = SC_VIEW("the cat and the dog and the bird"), word;
    counts_t  counts = { 0 };
    const counts_entry_t **sorted = NULL;
    int rc = -1;

    while (sc_view_split(&text, SC_VIEW(" "), &word)) {
        int *n = counts_add(&counts, word);      /* 0 if the word is new */
        if (!n) goto done;
        (*n)++;
    }
    for (uint32_t i = 0; i < counts.count; i++)
        if (SC_VEC_PUSH(sorted, &counts.entries[i]) != 0) goto done;
    if (sorted) qsort(sorted, SC_VEC_LEN(sorted), sizeof *sorted, by_count);
    for (size_t i = 0; i < 2; i++)
        printf("%s: %d\n", SC_VEC_AT(sorted, i)->key.data, SC_VEC_AT(sorted, i)->value);
    rc = 0;
done:
    SC_VEC_FREE(sorted);
    counts_free(&counts);
    return rc;
}

/* ---- an optional: no magic number for "not found" ------------------------ */
static SC_OPTIONAL(int) find(const int *list, int count, int what) {
    for (int i = 0; i < count; i++)
        if (GETS(list, i, count) == what) return SC_SOME(int, i);
    return SC_NONE(int);
}

/* ---- a pool: objects that come and go ------------------------------------ */
typedef struct { float x, y; int lifetime; } particle_t;
static int simulate(void) {
    sc_pool_t   pool;
    particle_t *alive[50];
    size_t      count = 0, most = 0;
    if (SC_POOL_INIT(&pool, particle_t, 64) != 0) return -1;
    for (int step = 0; step < 100; step++) {
        if (count < SC_COUNT(alive)) {
            particle_t *p = (particle_t*)sc_pool_calloc(&pool);
            if (!p) break;
            p->lifetime = 1 + step % 20;
            alive[count++] = p;
        }
        for (size_t i = 0; i < count; ) {
            if (--alive[i]->lifetime > 0) { i++; continue; }
            sc_pool_free(&pool, alive[i]);
            alive[i] = alive[--count];
        }
        if (count > most) most = count;
    }
    printf("100 particles, at most %u at a time, memory for %u\n", (unsigned)most, (unsigned)sc_pool_capacity(&pool));
    sc_pool_destroy(&pool);
    return 0;
}

/* ---- shared ownership: a tree whose children know their parent ------------ */
typedef struct person { const char *name; struct person *child; sc_weak_t *parent; } person_t;
static void forget_person(void *object) {
    person_t *p = (person_t*)object;
    printf("%s is gone\n", p->name);
    sc_rc_release(p->child);
    sc_weak_release(p->parent);
}
static int family(void) {
    person_t *ada = SC_RC_NEW(person_t, forget_person), *byron = SC_RC_NEW(person_t, forget_person);
    if (!ada || !byron) { sc_rc_release(ada); sc_rc_release(byron); return -1; }
    byron->name  = "Byron";
    byron->child = ada;                          /* owns her */
    ada->name    = "Ada";
    ada->parent  = sc_rc_weak(byron);            /* knows him, but does not own him */

    person_t *parent = (person_t*)sc_weak_lock(ada->parent);
    if (parent) printf("The parent of %s is %s\n", ada->name, parent->name);
    sc_rc_release(parent);
    sc_rc_release(byron);                        /* the last owner: both are freed */
    return 0;
}

int main(void) {
    static const int primes[] = { 2, 3, 5, 7, 11 };
    if (count_words() != 0) return 1;
    printf("7 is at index %d\n", SC_UNWRAP(int, find(primes, 5, 7)));
    printf("8 is at index %d\n", SC_VALUE_OR(int, find(primes, 5, 8), -1));
    if (simulate() != 0 || family() != 0) return 1;
    return 0;
}
