#ifndef SC_OPTIONAL_H
#define SC_OPTIONAL_H

/*
 * sc_optional.h
 * A value that may be missing, without a magic number such as -1.
 *
 * @sc_version 1.1.0
 *
 *   SC_OPTIONAL_DEFINE(int);                 // once per type, outside functions
 *
 *   SC_OPTIONAL(int) find(const int *list, int count, int what) {
 *       for (int i = 0; i < count; i++)
 *           if (list[i] == what) return SC_SOME(int, i);
 *       return SC_NONE(int);
 *   }
 *
 *   SC_OPTIONAL(int) at = find(list, count, 42);
 *   if (at.has_value) use(at.value);
 *   int i = SC_VALUE_OR(int, at, 0);         // or a default
 *   int j = SC_UNWRAP(int, at);              // or a panic if it is missing
 *
 * For a type whose name is more than one word, choose a name:
 *
 *   SC_OPTIONAL_DEFINE_AS(text, const char *);
 *   SC_OPTIONAL(text) name = SC_SOME(text, "Ada");
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stdlib.h>
#include <string.h>

#include "sc_panic.h"

SC_HEADER_BEGIN

_SC_COLD_FUNCTION void _sc_optional_panic(const char *name, const char *file, int line) {
    sc_panicf("the optional %s has no value at %s:%d", name, file, line);
    abort();
}

#define SC_OPTIONAL_DEFINE(type) SC_OPTIONAL_DEFINE_AS(type, type)

#define SC_OPTIONAL_DEFINE_AS(name, type) \
    typedef struct { int has_value; type value; } sc_optional_##name; \
    _SC_GENERATED sc_optional_##name sc_some_##name(type value) { \
        sc_optional_##name o; \
        o.has_value = 1; \
        o.value     = value; \
        return o; \
    } \
    _SC_GENERATED sc_optional_##name sc_none_##name(void) { \
        sc_optional_##name o; \
        memset(&o, 0, sizeof o); \
        return o; \
    } \
    _SC_GENERATED type _sc_unwrap_##name(sc_optional_##name o, const char *file, int line) { \
        if (!o.has_value) _sc_optional_panic(#name, file, line); \
        return o.value; \
    } \
    _SC_GENERATED type _sc_value_or_##name(sc_optional_##name o, type fallback) { \
        return o.has_value ? o.value : fallback; \
    } \
    struct _sc_optional_##name##_needs_a_semicolon

#define SC_OPTIONAL(name)        sc_optional_##name
#define SC_SOME(name, value)     sc_some_##name(value)
#define SC_NONE(name)            sc_none_##name()
/* The value. A panic if there is none. */
#define SC_UNWRAP(name, optional) _sc_unwrap_##name((optional), __FILE__, __LINE__)
/* The value, or `fallback` if there is none. */
#define SC_VALUE_OR(name, optional, fallback) _sc_value_or_##name((optional), (fallback))

SC_HEADER_END

#define SC_OPTIONAL_VERSION_MAJOR 1
#define SC_OPTIONAL_VERSION_MINOR 1
#define SC_OPTIONAL_VERSION_PATCH 0

#endif /* SC_OPTIONAL_H */
