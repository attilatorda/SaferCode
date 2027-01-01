#ifndef SC_IFACE_H
#define SC_IFACE_H

/*
 * sc_iface.h
 * Interfaces: call a function without knowing which type is behind it.
 *
 * @sc_version 1.3.0
 *
 * Like an abstract class in C++, without a hidden pointer in your structs:
 *
 *   SC_INTERFACE(shape,
 *       double (*area)(const void *self);
 *       void   (*scale)(void *self, double factor);
 *   );
 *
 *   static double circle_area(const void *self) {
 *       const circle_t *c = self;
 *       return 3.14159 * c->radius * c->radius;
 *   }
 *   static void circle_scale(void *self, double factor) { ... }
 *
 *   SC_IMPLEMENT(shape, circle_t, .area = circle_area, .scale = circle_scale);
 *
 *   circle_t c = { 2.0 };
 *   shape    s = SC_AS(shape, circle_t, &c);      // refers to c, no copy
 *   SC_CALL(s, scale, 1.5);
 *   printf("%f\n", SC_CALL(s, area));
 *
 * `shape` is a small struct with two pointers that you can pass around, store
 * in arrays and copy. It does not own the object.
 *
 * The compiler checks the types of all functions and arguments. Calling a
 * function that was not implemented stops the program with a message, also in
 * release builds. Define SC_IFACE_UNCHECKED to remove that check.
 *
 * Every function takes the object as its first argument, as a void pointer.
 * SC_CALL uses its first argument more than once, so it should be a variable.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>

#include "sc_panic.h"

/* One per interface and program; its address identifies the interface. */
typedef struct { const char *name; } sc_iface_id_t;

/* At file level, usually in a header. Defines the type `name`. */
#define SC_INTERFACE(name, ...) \
    SC_SHARED const sc_iface_id_t SC_IfaceId_##name = { #name }; \
    typedef struct SC_Iface_##name { __VA_ARGS__ } SC_Iface_##name; \
    typedef struct name { void *self; const SC_Iface_##name *methods; } name

/* At file level, in the .c file of the type. What you leave out is NULL. */
#define SC_IMPLEMENT(name, type, ...) \
    static const SC_Iface_##name SC_Impl_##name##_##type _SC_UNUSED = { __VA_ARGS__ }

/* An interface value for an object whose type is known. For objects from
 * sc_obj.h, whose type is only known at run time, see SC_OBJ_AS. */
#define SC_AS(name, type, object) \
    ((name){ (void*)(1 ? (object) : (type*)0), &SC_Impl_##name##_##type })

static inline void _sc_iface_check(int found, const char *method, const char *file, int line) {
#ifdef SC_IFACE_UNCHECKED
    (void)found; (void)method; (void)file; (void)line;
#else
    if (found) return;
    sc_panicf("call of %s at %s:%d: the object does not implement it", method, file, line);
    abort();                     /* a panic handler returned; there is nothing to call */
#endif
}

/* SC_CALL(value, function, arguments...) */
#define SC_CALL(value, ...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_CALL_0, _SC_CALL_N, __VA_ARGS__)(value, __VA_ARGS__))
#define _SC_CALL_0(value, method) \
    (_sc_iface_check(SC_HAS(value, method), #method, __FILE__, __LINE__), (value).methods->method((value).self))
#define _SC_CALL_N(value, method, ...) \
    (_sc_iface_check(SC_HAS(value, method), #method, __FILE__, __LINE__), \
     (value).methods->method((value).self, __VA_ARGS__))

/* 1 if the object implements this function, for functions that are optional. */
#define SC_HAS(value, method) ((value).methods != NULL && (value).methods->method != NULL)

#define SC_IFACE_VERSION_MAJOR 1
#define SC_IFACE_VERSION_MINOR 3
#define SC_IFACE_VERSION_PATCH 0

#endif /* SC_IFACE_H */
