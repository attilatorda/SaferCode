#ifndef SC_RC_H
#define SC_RC_H

/*
 * sc_rc.h
 * Objects with several owners: the last one to let go frees them.
 *
 * @sc_version 1.1.0
 *
 *   static void close_image(void *p) { FREE(((image_t*)p)->pixels); }
 *
 *   image_t *a = SC_RC_NEW(image_t, close_image);   // one owner, zeroed memory
 *   image_t *b = sc_rc_retain(a);                   // two owners
 *   sc_rc_release(a);                               // still there
 *   sc_rc_release(b);                               // close_image(), then freed
 *
 * The destructor may be NULL. It releases what the object owns, not the object.
 *
 * Two objects that own each other are never freed. Let one of them hold a weak
 * reference, which does not keep the object alive:
 *
 *   sc_weak_t *w = sc_rc_weak(a);
 *   image_t *c = sc_weak_lock(w);      // one more owner, or NULL if it is gone
 *   if (c) { draw(c); sc_rc_release(c); }
 *   sc_weak_release(w);
 *
 * Counting is thread-safe: threads may share an object if each of them owns a
 * reference. The content of the object needs its own protection.
 *
 * Memory comes from the current scope (see sc_alloc.h). Objects that outlive the
 * scope have to be created inside SC_WITH_HEAP().
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_raii.h"

SC_HEADER_BEGIN

typedef void (*sc_rc_destructor_t)(void *object);

/* In front of every object. All owners together hold one weak reference, so the
 * memory lives until the last weak reference is gone. */
typedef union sc_weak {
    struct {
        volatile int32_t   owners, weak;
        sc_rc_destructor_t destructor;
        uint64_t           check;
    } f;
    unsigned char pad[32];
} sc_weak_t;

_SC_STATIC_ASSERT(sizeof(sc_weak_t) == 32, "the header must keep the object aligned");

static inline uint64_t _sc_rc_check(const sc_weak_t *w) {
    return (uint64_t)(uintptr_t)w * UINT64_C(0x9E3779B97F4A7C15) ^ UINT64_C(0x5AFEC0DE00C0C0A7);
}

/* The header of an object, or NULL after a panic. */
static inline sc_weak_t *_sc_rc_open(const void *object, const char *what) {
    sc_weak_t *w = (sc_weak_t*)(uintptr_t)object - 1;
    if ((uintptr_t)object % 8 == 0 && w->f.check == _sc_rc_check(w)) return w;
    sc_panicf("%s of %p: not an object from SC_RC_NEW, or already freed", what, object);
    return NULL;
}

/* Add one to a counter that must not be zero. Returns 0 if it was. */
static inline int _sc_rc_increment(volatile int32_t *counter) {
    for (;;) {
        int32_t n = _sc_atomic_load_i32(counter);
        if (n <= 0) return 0;
        if (n == INT32_MAX) { SC_PANIC("sc_rc: too many references to one object"); return 0; }
        if (_sc_atomic_cas_i32(counter, n, n + 1)) return 1;
    }
}

/* ======================================================================
 * Owners
 * ====================================================================== */
static inline void *_sc_rc_new_at(size_t size, sc_rc_destructor_t destructor, const char *file, int line) {
    size_t total;
    if (sc_size_add(size, sizeof(sc_weak_t), &total) != 0) return NULL;
    sc_weak_t *w = (sc_weak_t*)_sc_alloc_from_at(_sc_ctx.current, total, 1, file, line);
    if (!w) return NULL;
    w->f.owners     = 1;
    w->f.weak       = 1;
    w->f.destructor = destructor;
    w->f.check      = _sc_rc_check(w);
    return w + 1;
}
/* A zeroed object with one owner. NULL if memory runs out. */
#define SC_RC_NEW(type, destructor) ((type*)_sc_rc_new_at(sizeof(type), (destructor), __FILE__, __LINE__))
/* The same for a size in bytes. */
#define SC_RC_ALLOC(size, destructor) _sc_rc_new_at((size), (destructor), __FILE__, __LINE__)

/* One more owner. Returns the object. NULL stays NULL. */
static inline void *sc_rc_retain(void *object) {
    if (!object) return NULL;
    sc_weak_t *w = _sc_rc_open(object, "sc_rc_retain");
    if (!w) return NULL;
    if (!_sc_rc_increment(&w->f.owners)) {
        SC_PANIC("sc_rc_retain: the object is already being destroyed");
        return NULL;
    }
    return object;
}

/* Let go of a weak reference. NULL is ignored. */
static inline void sc_weak_release(sc_weak_t *w) {
    if (!w) return;
    if (w->f.check != _sc_rc_check(w)) { SC_PANIC("sc_weak_release: not a weak reference, or released too often"); return; }
    if (_sc_atomic_add_i32(&w->f.weak, -1) != 0) return;
    w->f.check = 0;
    SC_CTX_FREE(w);
}

/* One owner less. The last one destroys the object. NULL is ignored. */
static inline void sc_rc_release(void *object) {
    if (!object) return;
    sc_weak_t *w = _sc_rc_open(object, "sc_rc_release");
    if (!w) return;
    int32_t left = _sc_atomic_add_i32(&w->f.owners, -1);
    if (left > 0) return;
    if (left < 0) { SC_PANIC("sc_rc_release: released more often than retained"); return; }
    if (w->f.destructor) w->f.destructor(object);
    sc_weak_release(w);
}

/* The number of owners. Only a hint if other threads have references. */
static inline size_t sc_rc_count(const void *object) {
    sc_weak_t *w = object ? _sc_rc_open(object, "sc_rc_count") : NULL;
    return w ? (size_t)_sc_atomic_load_i32(&w->f.owners) : 0;
}

/* ======================================================================
 * Weak references
 * ====================================================================== */

/* A reference that does not keep the object alive. Call this as an owner. */
static inline sc_weak_t *sc_rc_weak(void *object) {
    sc_weak_t *w = object ? _sc_rc_open(object, "sc_rc_weak") : NULL;
    return w && _sc_rc_increment(&w->f.weak) ? w : NULL;
}

/* Become an owner. Returns NULL if the object is gone. Release the result with
 * sc_rc_release(). */
static inline void *sc_weak_lock(sc_weak_t *w) {
    return w && _sc_rc_increment(&w->f.owners) ? (void*)(w + 1) : NULL;
}

static inline void _sc_auto_rc(void *variable) { sc_rc_release(_sc_take_pointer(variable)); }
/* AUTO_RC image_t *a = ...; is released at the end of the scope. GCC, Clang. */
#define AUTO_RC AUTO_CLEANUP(_sc_auto_rc)

SC_HEADER_END

#define SC_RC_VERSION_MAJOR 1
#define SC_RC_VERSION_MINOR 1
#define SC_RC_VERSION_PATCH 0

#endif /* SC_RC_H */
