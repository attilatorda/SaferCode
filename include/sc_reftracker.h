#ifndef SC_REFTRACKER_H
#define SC_REFTRACKER_H

/*
 * sc_reftracker.h
 * Sets every registered pointer to NULL when the object it points to goes away.
 *
 * @sc_version 1.2.1
 *
 * Ported from https://github.com/attilatorda/ReferenceTracker (MIT)
 *
 *   sc_reftracker_t tracker;
 *   sc_reftracker_init(&tracker);
 *
 *   MyObj *ref1 = obj, *ref2 = obj;
 *   sc_reftracker_add(&tracker, (void**)&ref1);
 *   sc_reftracker_add(&tracker, (void**)&ref2);
 *
 *   sc_reftracker_clear(&tracker);   // ref1 == NULL, ref2 == NULL
 *   sc_reftracker_free(&tracker);
 *   free(obj);
 *
 * Rules
 *   - Only pointers you register are tracked. Copies of them are not.
 *   - Unregister a pointer variable before it goes out of scope, or the
 *     tracker will later write to memory that no longer belongs to it.
 *   - Define SC_REF_THREAD_SAFE for the whole program to lock each tracker.
 *     That protects the tracker, not the pointers: another thread reading ref1
 *     while it is cleared still needs its own synchronisation.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "sc_raii.h"

#ifdef SC_REF_THREAD_SAFE
#  include "sc_sync.h"
#endif

#ifndef SC_REF_INITIAL_CAPACITY
#  define SC_REF_INITIAL_CAPACITY 8
#endif

SC_HEADER_BEGIN

typedef struct {
    void  ***refs;       /* addresses of the registered pointer variables */
    size_t   count;
    size_t   capacity;
#ifdef SC_REF_THREAD_SAFE
    _sc_mutex_t mutex;
#endif
} sc_reftracker_t;

#ifdef SC_REF_THREAD_SAFE
#  define _SC_REF_LOCK(rt)   _sc_mutex_lock(&(rt)->mutex)
#  define _SC_REF_UNLOCK(rt) _sc_mutex_unlock(&(rt)->mutex)
#else
#  define _SC_REF_LOCK(rt)   ((void)0)
#  define _SC_REF_UNLOCK(rt) ((void)0)
#endif

/* 0 on success, -1 if out of memory. */
static inline int sc_reftracker_init(sc_reftracker_t *rt) {
    if (!rt) return -1;
    memset(rt, 0, sizeof *rt);
#ifdef SC_REF_THREAD_SAFE
    _sc_mutex_init(&rt->mutex);
#endif
    rt->refs     = NEW_ARRAY(void**, SC_REF_INITIAL_CAPACITY);
    rt->capacity = rt->refs ? SC_REF_INITIAL_CAPACITY : 0;
    return rt->refs ? 0 : -1;
}

/* Release the tracker itself. Does not touch the registered pointers; call
 * sc_reftracker_clear() first if they should become NULL. */
static inline void sc_reftracker_free(sc_reftracker_t *rt) {
    if (!rt) return;
    FREE_PTR(rt->refs);
    rt->count    = 0;
    rt->capacity = 0;
#ifdef SC_REF_THREAD_SAFE
    _sc_mutex_destroy(&rt->mutex);
#endif
}

/* Register a pointer variable. Registering it twice has no effect.
 * 0 on success, -1 if out of memory. */
static inline int sc_reftracker_add(sc_reftracker_t *rt, void **ref) {
    if (!rt || !ref) return -1;
    int rc = 0;
    _SC_REF_LOCK(rt);
    for (size_t i = 0; i < rt->count; i++) {
        if (rt->refs[i] == ref) goto done;
    }
    if (rt->count == rt->capacity) {
        size_t new_cap = _sc_grow_capacity(rt->capacity, rt->count + 1, SC_REF_INITIAL_CAPACITY);
        void ***bigger = RESIZE_ARRAY(void**, rt->refs, new_cap);
        if (!bigger) { rc = -1; goto done; }
        rt->refs     = bigger;
        rt->capacity = new_cap;
    }
    rt->refs[rt->count++] = ref;
done:
    _SC_REF_UNLOCK(rt);
    return rc;
}

/* Unregister a pointer variable. Unknown ones are ignored. */
static inline void sc_reftracker_remove(sc_reftracker_t *rt, void **ref) {
    if (!rt || !ref) return;
    _SC_REF_LOCK(rt);
    for (size_t i = 0; i < rt->count; i++) {
        if (rt->refs[i] == ref) {
            rt->refs[i] = rt->refs[--rt->count];
            break;
        }
    }
    _SC_REF_UNLOCK(rt);
}

/* Set every registered pointer to NULL and unregister them all. */
static inline void sc_reftracker_clear(sc_reftracker_t *rt) {
    if (!rt) return;
    _SC_REF_LOCK(rt);
    for (size_t i = 0; i < rt->count; i++) {
        /* The variable is really a MyObj*, not a void*, so an ordinary store
         * through void** could be optimised away. memcpy cannot. */
        void *null_value = NULL;
        memcpy(rt->refs[i], &null_value, sizeof null_value);
    }
    rt->count = 0;
    _SC_REF_UNLOCK(rt);
}

static inline void sc_reftracker_dump(const sc_reftracker_t *rt) {
    if (!rt) return;
    _SC_REF_LOCK((sc_reftracker_t*)(uintptr_t)rt);
    size_t count = rt->count, capacity = rt->capacity;
    _SC_REF_UNLOCK((sc_reftracker_t*)(uintptr_t)rt);
    fprintf(stderr, "[SC_REFTRACKER] %llu reference(s) registered (capacity %llu)\n",
            (unsigned long long)count, (unsigned long long)capacity);
}

SC_HEADER_END

#define SC_REFTRACKER_VERSION_MAJOR 1
#define SC_REFTRACKER_VERSION_MINOR 2
#define SC_REFTRACKER_VERSION_PATCH 1

#endif /* SC_REFTRACKER_H */
