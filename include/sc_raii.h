#ifndef SC_RAII_H
#define SC_RAII_H

/*
 * sc_raii.h
 * Allocation macros and scope-based cleanup.
 *
 * @sc_version 0.10.0
 *
 * Allocation
 *   SC_ALLOC / SC_ALLOC_ZERO / SC_REALLOC / SC_FREE go through the sentinel
 *   (sc_sentinel.h) when SC_DEBUG_SENTINEL is defined and straight to malloc
 *   and free when it is not. Always pair SC_ALLOC with SC_FREE, never with
 *   free().
 *
 *   NEW, NEW_ARRAY and RESIZE_ARRAY add the type and return NULL on failure,
 *   including when count * sizeof(type) overflows. The SAFE_ versions panic
 *   with the file and line instead.
 *
 * Cleanup at the end of a scope (GCC and Clang)
 *   void example(void) {
 *       AUTO_FREE_PTR char *buf = SC_ALLOC(256);   // SC_FREE at scope exit
 *       AUTO_FILE FILE *f = fopen("x.txt", "r");   // fclose at scope exit
 *   }
 *   Always initialise AUTO_ variables, even if only to NULL.
 *
 * MSVC has no equivalent attribute, so AUTO_ macros do not compile there. Use
 *   SC_SCOPE { ... if (err) SC_LEAVE; ... } SC_FINALLY { cleanup }
 * which works on every compiler.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sc_platform.h"
#include "sc_panic.h"
#include "sc_sentinel.h"

SC_HEADER_BEGIN

#if defined(__clang__) || defined(__GNUC__)
#  define SC_RAII_SUPPORTED 1
#else
#  define SC_RAII_SUPPORTED 0
#endif

/* ======================================================================
 * Core allocation
 * ====================================================================== */
#define _SC_ALLOC_AT(sz, file, line)        sc_sentinel_alloc_at((sz), (file), (line))
#define _SC_ALLOC_ZERO_AT(sz, file, line)   sc_sentinel_alloc_zero_at((sz), (file), (line))
#define _SC_REALLOC_AT(p, sz, file, line)   sc_sentinel_realloc_at((p), (sz), (file), (line))

#define SC_ALLOC(sz)          _SC_ALLOC_AT((sz), __FILE__, __LINE__)
#define SC_ALLOC_ZERO(sz)     _SC_ALLOC_ZERO_AT((sz), __FILE__, __LINE__)
#define SC_REALLOC(ptr, sz)   _SC_REALLOC_AT((ptr), (sz), __FILE__, __LINE__)
#define SC_FREE(ptr)          sc_sentinel_free_at((ptr), __FILE__, __LINE__)

/* NULL if count * size does not fit in size_t. */
static inline void *_sc_alloc_array(size_t count, size_t size, int zero,
                                    const char *file, int line) {
    size_t total;
    if (sc_size_mul(count, size, &total) != 0) return NULL;
    return zero ? _SC_ALLOC_ZERO_AT(total, file, line) : _SC_ALLOC_AT(total, file, line);
}

static inline void *_sc_resize_array(void *ptr, size_t count, size_t size,
                                     const char *file, int line) {
    size_t total;
    if (sc_size_mul(count, size, &total) != 0) return NULL;
    return _SC_REALLOC_AT(ptr, total, file, line);
}

/* ======================================================================
 * Typed allocation: NULL on failure
 * ====================================================================== */
#define NEW(type)      ((type*)SC_ALLOC(sizeof(type)))
#define NEW_ZERO(type) ((type*)SC_ALLOC_ZERO(sizeof(type)))
#define NEW_ARRAY(type, count) \
    ((type*)_sc_alloc_array((count), sizeof(type), 0, __FILE__, __LINE__))
#define NEW_ZERO_ARRAY(type, count) \
    ((type*)_sc_alloc_array((count), sizeof(type), 1, __FILE__, __LINE__))

/* Returns the resized array. On failure it returns NULL and the old array is
 * still valid, so keep the old pointer until you have checked the result. */
#define RESIZE_ARRAY(type, ptr, count) \
    ((type*)_sc_resize_array((ptr), (count), sizeof(type), __FILE__, __LINE__))

/* Free and set the variable to NULL. */
#define FREE_PTR(p) \
    do { SC_FREE(p); (p) = NULL; } while (0)

/* ======================================================================
 * Typed allocation: panic on failure
 * ====================================================================== */
static inline void *_sc_checked_array(size_t count, size_t size, int zero,
                                      const char *file, int line) {
    void *p = _sc_alloc_array(count, size, zero, file, line);
    if (!p) sc_panicf("allocation failed at %s:%d (%zu x %zu bytes)", file, line, count, size);
    return p;
}

static inline void *_sc_checked_resize(void *ptr, size_t count, size_t size,
                                       const char *file, int line) {
    void *p = _sc_resize_array(ptr, count, size, file, line);
    if (!p && count > 0 && size > 0)
        sc_panicf("reallocation failed at %s:%d (%zu x %zu bytes)", file, line, count, size);
    return p;
}

#define SAFE_NEW(type) \
    ((type*)_sc_checked_array(1, sizeof(type), 0, __FILE__, __LINE__))
#define SAFE_NEW_ZERO(type) \
    ((type*)_sc_checked_array(1, sizeof(type), 1, __FILE__, __LINE__))
#define SAFE_NEW_ARRAY(type, count) \
    ((type*)_sc_checked_array((count), sizeof(type), 0, __FILE__, __LINE__))
#define SAFE_NEW_ZERO_ARRAY(type, count) \
    ((type*)_sc_checked_array((count), sizeof(type), 1, __FILE__, __LINE__))
#define SAFE_RESIZE_ARRAY(type, ptr, count) \
    ((type*)_sc_checked_resize((ptr), (count), sizeof(type), __FILE__, __LINE__))

/* ======================================================================
 * Scope cleanup
 * ====================================================================== */
#if SC_RAII_SUPPORTED
#  define AUTO_CLEANUP(func) __attribute__((cleanup(func)))
#else
   /* Deliberately undefined: a silent no-op here would leak. */
#  define AUTO_CLEANUP(func) SC_ERROR_AUTO_macros_need_GCC_or_Clang_use_SC_SCOPE_instead
#endif

#define DEFER(func) AUTO_CLEANUP(func)
#define AUTODESTROY(TYPE, func) AUTO_CLEANUP(func) TYPE

/*
 * SC_SCOPE { body } SC_FINALLY { cleanup }
 *
 * The cleanup block runs after the body, or as soon as the body executes
 * SC_LEAVE. For code that must behave the same on every compiler, do not use
 * return, goto or break to get out of the body, and do not use SC_LEAVE inside
 * a loop or switch nested in it.
 */
#if SC_COMPILER_MSVC
#  define SC_SCOPE   __try
#  define SC_FINALLY __finally
#  define SC_LEAVE   __leave
#else
#  define _SC_SCOPE_LOOP(name) for (int name = 1; name; name = 0)
#  define _SC_SCOPE_NAME(line) _SC_SCOPE_LOOP(_sc_scope_at_line_##line)
#  define _SC_SCOPE_LINE(line) _SC_SCOPE_NAME(line)
#  define SC_SCOPE   _SC_SCOPE_LINE(__LINE__)
#  define SC_FINALLY
#  define SC_LEAVE   break
#endif

/* The cleanup attribute passes the address of the variable. Going through
 * memcpy keeps this valid for any pointer type under strict aliasing. */
static inline void *_sc_take_pointer(void *variable) {
    void *value, *null_value = NULL;
    memcpy(&value, variable, sizeof value);
    memcpy(variable, &null_value, sizeof null_value);
    return value;
}

static inline void _sc_auto_free_ptr(void *p) { SC_FREE(_sc_take_pointer(p)); }
#define AUTO_FREE_PTR AUTO_CLEANUP(_sc_auto_free_ptr)
#define AUTO_PTR      AUTO_FREE_PTR
#define AUTO_CHARBUF  AUTO_FREE_PTR

static inline void _sc_close_FILE(void *p) {
    FILE *f = (FILE*)_sc_take_pointer(p);
    if (f) (void)fclose(f);
}
#define AUTO_FILE AUTO_CLEANUP(_sc_close_FILE)

#if defined(__unix__) || defined(__APPLE__)
#  include <dirent.h>
#  include <unistd.h>

static inline void _sc_close_fd(int *fd) {
    if (*fd >= 0) { (void)close(*fd); *fd = -1; }
}
#define AUTO_FD AUTO_CLEANUP(_sc_close_fd)

static inline void _sc_close_DIR(DIR **dp) {
    if (*dp) { (void)closedir(*dp); *dp = NULL; }
}
#define AUTO_DIR AUTO_CLEANUP(_sc_close_DIR)
#endif

/* ======================================================================
 * Optional tracing: define SC_RAII_DEBUG
 * ====================================================================== */
#ifdef SC_RAII_DEBUG
#  define SC_RAII_LOG(...) \
    (fprintf(stderr, "[SC_RAII] "), fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#else
#  define SC_RAII_LOG(...) ((void)0)
#endif

SC_HEADER_END

#define SC_RAII_VERSION_MAJOR 0
#define SC_RAII_VERSION_MINOR 10
#define SC_RAII_VERSION_PATCH 0

#endif /* SC_RAII_H */
