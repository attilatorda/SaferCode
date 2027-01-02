/* sc_rc.h: objects with several owners. */
#include "contracts.h"
#include "sc_rc.h"

static int   destroyed;
static void *destroyed_object;
static void count_destroyed(void *object) { destroyed++; destroyed_object = object; }

/* An object with any number of owners and weak references. */
static int *any_object(int32_t *owners, int32_t *weak) {
    int *object = SC_RC_NEW(int, count_destroyed);
    *owners = ANY(int);
    *weak   = ANY(int);
    ASSUME(object != NULL && *owners >= 1 && *weak >= 1);
    sc_weak_t *w = (sc_weak_t*)object - 1;
    w->f.owners = *owners;
    w->f.weak   = *weak;            /* all owners together have one of them */
    return object;
}

/* A new object is zero, belongs to one owner, and retain adds one. At the limit of 2^31 - 1
 * owners it panics instead of starting again at 0. Any size, any number of owners.
 *
 * uses: contract-of-alloc
 * bug: sc_rc.h: if (n == INT32_MAX) { => if (0) {
 * bug: sc_rc.h: if (_sc_atomic_cas_i32(counter, n, n + 1)) return 1; => if (_sc_atomic_cas_i32(counter, n, n)) return 1;
 */
PROOF(rc_retain) {
    size_t size = ANY(size_t), k = ANY(size_t);
    char *bytes = (char*)SC_RC_ALLOC(size, NULL);
    if (bytes) {
        PROVE(sc_rc_count(bytes) == 1);
        PROVE(k >= size || bytes[k] == 0);
        sc_rc_release(bytes);
    }
    int32_t owners, weak;
    int *object = any_object(&owners, &weak);
    void *same = sc_rc_retain(object);
    PROVE((same == object) == (owners < INT32_MAX) && (same || panics > 0));
    PROVE(sc_rc_count(object) == (size_t)owners + (same != NULL));
    free((sc_weak_t*)object - 1);
    END_OF_PROOF;
}

/* The last owner, and only the last one, runs the destructor, once. The memory is given back
 * exactly when there is no weak reference either. Any number of owners and weak references.
 *
 * uses: contract-of-alloc
 * bug: sc_rc.h: if (left > 0) return; => if (left > 1) return;
 * bug: sc_rc.h: if (_sc_atomic_add_i32(&w->f.weak, -1) != 0) return; => if (_sc_atomic_add_i32(&w->f.weak, -1) > 1) return;
 * bug: sc_rc.h: if (w->f.destructor) w->f.destructor(object); => if (w->f.destructor) w->f.destructor(w);
 */
PROOF(rc_release) {
    int32_t owners, weak;
    int *object = any_object(&owners, &weak);
    sc_weak_t *w = (sc_weak_t*)object - 1;
    sc_rc_release(object);
    PROVE(destroyed == (owners == 1));
    PROVE(!destroyed || destroyed_object == object);
    PROVE(panics == 0);
    if (owners > 1 || weak > 1) {                 /* otherwise the memory is gone */
        PROVE(w->f.owners == owners - 1);
        PROVE(w->f.weak == weak - (owners == 1));
        free(w);
    }
    END_OF_PROOF;
}

/* A weak reference gives the object while it has an owner, and NULL after that. It can always be
 * released, also after the object is gone. Any number of owners and weak references.
 *
 * uses: contract-of-alloc
 * bug: sc_rc.h: if (n <= 0) return 0; => if (n < 0) return 0;
 * bug: sc_rc.h: return w && _sc_rc_increment(&w->f.weak) ? w : NULL; => return w;
 */
PROOF(rc_weak) {
    int32_t owners, weak;
    int *object = any_object(&owners, &weak);
    ASSUME(weak < INT32_MAX && owners < INT32_MAX);
    sc_weak_t *w = sc_rc_weak(object);
    PROVE(w != NULL);
    sc_rc_release(object);
    int *again = (int*)sc_weak_lock(w);
    PROVE((again != NULL) == (owners > 1) && (!again || again == object));
    PROVE(destroyed == (owners == 1));
    if (again) sc_rc_release(again);
    PROVE(destroyed == (owners == 1));
    sc_weak_release(w);
    PROVE(panics == 0);
    if (owners > 1 || weak > 1) free((sc_weak_t*)object - 1);
    END_OF_PROOF;
}
