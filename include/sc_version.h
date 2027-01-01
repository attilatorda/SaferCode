#ifndef SC_VERSION_H
#define SC_VERSION_H

/*
 * sc_version.h
 * Library version, and compile-time checks against it.
 *
 * @sc_version 1.2.0
 *
 *   SC_REQUIRE_VERSION(SC, 1, 0, 0);          // the library as a whole
 *   SC_REQUIRE_VERSION(SC_ARENA, 1, 0, 0);    // one header
 *
 * A header's own version is the library release in which it last changed.
 * CMake, the installed package and the documentation all read the numbers
 * below; they are not repeated anywhere else.
 */

#define SC_VERSION_MAJOR 1
#define SC_VERSION_MINOR 2
#define SC_VERSION_PATCH 0

/* One comparable number: 1.2.3 becomes 1002003. Also works in #if. */
#define SC_MAKE_VERSION(maj, min, pat) \
    ((maj) * 1000000ul + (min) * 1000ul + (pat))

#define SC_VERSION SC_MAKE_VERSION(SC_VERSION_MAJOR, SC_VERSION_MINOR, SC_VERSION_PATCH)

/* "1.2.3" */
#define _SC_VERSION_TEXT2(maj, min, pat) #maj "." #min "." #pat
#define _SC_VERSION_TEXT(maj, min, pat)  _SC_VERSION_TEXT2(maj, min, pat)
#define SC_VERSION_STRING _SC_VERSION_TEXT(SC_VERSION_MAJOR, SC_VERSION_MINOR, SC_VERSION_PATCH)

#define SC_HEADER_VERSION(HEADER) \
    SC_MAKE_VERSION(HEADER##_VERSION_MAJOR, HEADER##_VERSION_MINOR, HEADER##_VERSION_PATCH)

/* Older MSVC modes lack _Static_assert but accept static_assert in C. */
#if defined(_MSC_VER) && !defined(__clang__) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L)
#  define _SC_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#  define _SC_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/* The names are put together here, not in SC_HEADER_VERSION: HEADER can also be
 * a macro, as SC_MEMVIZ is when it is switched on. */
#define SC_REQUIRE_VERSION(HEADER, maj, min, pat) \
    _SC_STATIC_ASSERT(SC_MAKE_VERSION(HEADER##_VERSION_MAJOR, HEADER##_VERSION_MINOR, \
                                      HEADER##_VERSION_PATCH) >= SC_MAKE_VERSION((maj), (min), (pat)), \
                      #HEADER " version too old")

#endif /* SC_VERSION_H */
