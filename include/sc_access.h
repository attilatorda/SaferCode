#ifndef SC_ACCESS_H
#define SC_ACCESS_H

/*
 * sc_access.h
 * Array access that checks the index, or wraps it around.
 *
 * @sc_version 1.1.0
 *
 *   int score[10];
 *   SC_AT(score, i) = 5;             // the array knows its length
 *   int x = GETS(list, i, count);    // panics unless i < count
 *   WRITES(list, i, count, x);
 *
 *   int y = GETM(ring, i, 8);        // ring[i % 8], also for i == -1
 *   WRITEM(ring, head++, 8, y);
 *
 * S stands for safe and M for modulo. A wrong index is a panic that names the
 * file and line (see sc_panic.h). Negative numbers are wrong for S.
 *
 * The checks stay active in release builds; the compiler drops those it can
 * prove. Define SC_ACCESS_UNCHECKED to remove them all from a program that you
 * have measured and that needs it.
 *
 * Define SC_NO_SHORT_NAMES to have only SC_GETS, SC_GETM, SC_WRITES, SC_WRITEM.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "sc_panic.h"

SC_HEADER_BEGIN

_SC_COLD_FUNCTION void _sc_index_panic(size_t index, size_t length, const char *file, int line) {
    if (index > SIZE_MAX / 2)
        sc_panicf("index -%zu is out of bounds (length %zu) at %s:%d", SIZE_MAX - index + 1, length, file, line);
    else
        sc_panicf("index %zu is out of bounds (length %zu) at %s:%d", index, length, file, line);
    abort();   /* there is nothing useful to return, even if the handler did */
}

static inline size_t _sc_index(size_t index, size_t length, const char *file, int line) {
#ifndef SC_ACCESS_UNCHECKED
    if (index >= length) _sc_index_panic(index, length, file, line);
#else
    (void)length; (void)file; (void)line;
#endif
    return index;
}

static inline size_t _sc_index_wrapped(int64_t index, size_t length, const char *file, int line) {
    if (length == 0) _sc_index_panic((size_t)index, length, file, line);
    int64_t n = (int64_t)length, r = index % n;
    return (size_t)(r < 0 ? r + n : r);
}

/* A checked index: list[SC_INDEX(i, count)] */
#define SC_INDEX(i, length) _sc_index((size_t)(i), (size_t)(length), __FILE__, __LINE__)
/* An index that wraps around at both ends. */
#define SC_INDEX_WRAPPED(i, length) _sc_index_wrapped((int64_t)(i), (size_t)(length), __FILE__, __LINE__)

/* The number of elements of an array. With GCC and Clang a pointer does not
 * compile; with MSVC it gives a wrong number, as sizeof does. */
#if defined(__GNUC__) || defined(__clang__)
#  define SC_COUNT(array) \
    (sizeof(array) / sizeof((array)[0]) + \
     0 * sizeof(char[1 - 2 * !!__builtin_types_compatible_p(__typeof__(array), __typeof__(&(array)[0]))]))
#else
#  define SC_COUNT(array) (sizeof(array) / sizeof((array)[0]))
#endif

/* An element of an array (not a pointer), to read or to write. */
#define SC_AT(array, i) ((array)[SC_INDEX((i), SC_COUNT(array))])

#define SC_GETS(list, i, length)          ((list)[SC_INDEX((i), (length))])
#define SC_GETM(list, i, length)          ((list)[SC_INDEX_WRAPPED((i), (length))])
#define SC_WRITES(list, i, length, value) ((list)[SC_INDEX((i), (length))] = (value))
#define SC_WRITEM(list, i, length, value) ((list)[SC_INDEX_WRAPPED((i), (length))] = (value))

#ifndef SC_NO_SHORT_NAMES
#  define GETS(list, i, length)          SC_GETS(list, i, length)
#  define GETM(list, i, length)          SC_GETM(list, i, length)
#  define WRITES(list, i, length, value) SC_WRITES(list, i, length, value)
#  define WRITEM(list, i, length, value) SC_WRITEM(list, i, length, value)
#endif

SC_HEADER_END

#define SC_ACCESS_VERSION_MAJOR 1
#define SC_ACCESS_VERSION_MINOR 1
#define SC_ACCESS_VERSION_PATCH 0

#endif /* SC_ACCESS_H */
