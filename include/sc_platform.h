#ifndef SC_PLATFORM_H
#define SC_PLATFORM_H

/*
 * sc_platform.h
 * Small portability layer shared by the other SaferCode headers.
 *
 * @sc_version 1.3.0
 *
 * You normally do not include this yourself. It provides:
 *   - SC_SHARED            one copy of a global per program, from a header
 *   - sc_size_add/_mul     overflow-checked size arithmetic
 *   - SC_RAW_MALLOC & co.  the allocator everything else is built on
 *   - _sc_atomic_*         the few atomic operations the library needs
 *
 * This header never includes <windows.h>.
 */

/* Strict -std=c11 hides POSIX functions on glibc; ask for them unless the
 * program has already chosen a feature set. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE) && !defined(_DEFAULT_SOURCE) && \
    !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE)
#  define _DEFAULT_SOURCE 1
#endif

/* Makes MinGW's printf family follow the C standard (%zu, %lld). Has no
 * effect if <stdio.h> was included earlier; the CMake target sets it too. */
#if defined(__MINGW32__) && !defined(__USE_MINGW_ANSI_STDIO)
#  define __USE_MINGW_ANSI_STDIO 1
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "sc_version.h"

/* MSVC's own compiler, as opposed to clang targeting the MSVC ABI. */
#if defined(_MSC_VER) && !defined(__clang__)
#  define SC_COMPILER_MSVC 1
#  include <intrin.h>
#else
#  define SC_COMPILER_MSVC 0
#endif

/* ======================================================================
 * Warning control for code inside SaferCode headers
 *
 * Microsoft's C library marks fopen, strerror and friends as deprecated in
 * favour of non-portable *_s variants.
 * ====================================================================== */
#if SC_COMPILER_MSVC
#  define SC_HEADER_BEGIN __pragma(warning(push)) __pragma(warning(disable: 4996 4200))
#  define SC_HEADER_END   __pragma(warning(pop))
#elif defined(__clang__)
#  define SC_HEADER_BEGIN _Pragma("clang diagnostic push") \
                          _Pragma("clang diagnostic ignored \"-Wdeprecated-declarations\"")
#  define SC_HEADER_END   _Pragma("clang diagnostic pop")
#else
#  define SC_HEADER_BEGIN
#  define SC_HEADER_END
#endif

#if defined(__GNUC__) || defined(__clang__)
#  if defined(__MINGW32__) && !defined(__clang__)
#    define SC_PRINTF_LIKE(fmt_index, first_arg) \
        __attribute__((format(gnu_printf, fmt_index, first_arg)))
#  else
#    define SC_PRINTF_LIKE(fmt_index, first_arg) \
        __attribute__((format(printf, fmt_index, first_arg)))
#  endif
#else
#  define SC_PRINTF_LIKE(fmt_index, first_arg)
#endif

/* A function in a header that is called rarely and should not be inlined. */
#if SC_COMPILER_MSVC
#  define _SC_COLD_FUNCTION __declspec(noinline) static __inline
#else
#  define _SC_COLD_FUNCTION __attribute__((noinline, unused)) static
#endif

/* A function that a macro defines in the user's file, where it may stay unused. */
#if SC_COMPILER_MSVC
#  define _SC_GENERATED static __inline
#else
#  define _SC_GENERATED __attribute__((unused)) static inline
#endif

/* Something that a macro defines and the program may leave unused. */
#if SC_COMPILER_MSVC
#  define _SC_UNUSED
#else
#  define _SC_UNUSED __attribute__((unused))
#endif

/* _SC_ONE_OR_MORE(one, more, ...) is `one` if the rest is a single argument and
 * `more` if there are 2 to 16. Standard C has no other way to leave out the comma
 * in front of an empty __VA_ARGS__. MSVC needs the extra _SC_EXPAND. */
#define _SC_EXPAND(x) x
#define _SC_17TH(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, chosen, ...) chosen
#define _SC_ONE_OR_MORE(one, more, ...) \
    _SC_EXPAND(_SC_17TH(__VA_ARGS__, more, more, more, more, more, more, more, more, \
                        more, more, more, more, more, more, more, one, _))

/* ======================================================================
 * SC_SHARED: a global defined in a header, one instance per program
 *
 * The linker merges the copies from every .c file. Without this, memory
 * allocated in one file could not be found when another file frees it.
 * A DLL or shared object still has its own instance.
 * The definition must have an initialiser.
 * ====================================================================== */
#if defined(_WIN32)
#  define SC_SHARED __declspec(selectany)
#else
#  define SC_SHARED __attribute__((weak))
#endif

#if SC_COMPILER_MSVC
#  define _SC_THREAD_LOCAL __declspec(thread)
#else
#  define _SC_THREAD_LOCAL __thread
#endif

/* ======================================================================
 * Building blocks for SC_WITH_...() { } scopes
 * ====================================================================== */
#if SC_COMPILER_MSVC
#  define _SC_ON_EXIT(func)
#else
#  define _SC_ON_EXIT(func) __attribute__((cleanup(func)))
#endif
#define _SC_JOIN2(a, b) a##b
#define _SC_JOIN(a, b)  _SC_JOIN2(a, b)

/* The innermost loop makes `break` in the body end up at the scope's end. */
#define _SC_BODY_ONCE(run) for (int run = 1; run; run = 0)

/* ======================================================================
 * Underlying allocator. Override all four together, before the first
 * SaferCode include and identically in every file.
 * ====================================================================== */
#ifndef SC_RAW_MALLOC
#  define SC_RAW_MALLOC(sz)       malloc(sz)
#  define SC_RAW_CALLOC(n, sz)    calloc((n), (sz))
#  define SC_RAW_REALLOC(ptr, sz) realloc((ptr), (sz))
#  define SC_RAW_FREE(ptr)        free(ptr)
#endif

/* ======================================================================
 * Checked size arithmetic: 0 on success, -1 on overflow (*out untouched)
 * ====================================================================== */
static inline int sc_size_add(size_t a, size_t b, size_t *out) {
    if (b > SIZE_MAX - a) return -1;
    *out = a + b;
    return 0;
}

static inline int sc_size_mul(size_t a, size_t b, size_t *out) {
    if (b != 0 && a > SIZE_MAX / b) return -1;
    *out = a * b;
    return 0;
}

/* Next capacity when growing geometrically from `current` to hold `needed`. */
static inline size_t _sc_grow_capacity(size_t current, size_t needed, size_t minimum) {
    size_t cap = current ? current : minimum;
    while (cap < needed) {
        if (cap > SIZE_MAX / 2) return needed;
        cap *= 2;
    }
    return cap;
}

/* ======================================================================
 * Atomics. MSVC still hides C11 <stdatomic.h> behind an experimental flag.
 * Loads acquire, stores release, read-modify-write is sequentially consistent.
 * ====================================================================== */
#if defined(__GNUC__) || defined(__clang__)

static inline int32_t _sc_atomic_load_i32(const volatile int32_t *p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
static inline void _sc_atomic_store_i32(volatile int32_t *p, int32_t v) {
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}
/* Returns the new value. */
static inline int32_t _sc_atomic_add_i32(volatile int32_t *p, int32_t v) {
    return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST);
}
static inline int _sc_atomic_cas_i32(volatile int32_t *p, int32_t expected, int32_t desired) {
    return __atomic_compare_exchange_n(p, &expected, desired, 0,
                                       __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE);
}
static inline size_t _sc_atomic_load_size(const volatile size_t *p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
static inline void _sc_atomic_store_size(volatile size_t *p, size_t v) {
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}

#elif SC_COMPILER_MSVC

/* x86/x64 loads and stores are already ordered; only the compiler must be
 * held back. Elsewhere use a full interlocked operation. */
#  if defined(_M_IX86) || defined(_M_X64)
#    define _SC_MSVC_ORDERED 1
#  else
#    define _SC_MSVC_ORDERED 0
#  endif

static inline int32_t _sc_atomic_load_i32(const volatile int32_t *p) {
#  if _SC_MSVC_ORDERED
    int32_t v = *p;
    _ReadWriteBarrier();
    return v;
#  else
    return (int32_t)_InterlockedOr((volatile long*)p, 0);
#  endif
}
static inline void _sc_atomic_store_i32(volatile int32_t *p, int32_t v) {
#  if _SC_MSVC_ORDERED
    _ReadWriteBarrier();
    *p = v;
#  else
    (void)_InterlockedExchange((volatile long*)p, (long)v);
#  endif
}
static inline int32_t _sc_atomic_add_i32(volatile int32_t *p, int32_t v) {
    return (int32_t)(_InterlockedExchangeAdd((volatile long*)p, (long)v) + (long)v);
}
static inline int _sc_atomic_cas_i32(volatile int32_t *p, int32_t expected, int32_t desired) {
    return _InterlockedCompareExchange((volatile long*)p, (long)desired, (long)expected)
           == (long)expected;
}
static inline size_t _sc_atomic_load_size(const volatile size_t *p) {
#  if _SC_MSVC_ORDERED
    size_t v = *p;
    _ReadWriteBarrier();
    return v;
#  elif defined(_WIN64)
    return (size_t)_InterlockedOr64((volatile __int64*)p, 0);
#  else
    return (size_t)_InterlockedOr((volatile long*)p, 0);
#  endif
}
static inline void _sc_atomic_store_size(volatile size_t *p, size_t v) {
#  if _SC_MSVC_ORDERED
    _ReadWriteBarrier();
    *p = v;
#  elif defined(_WIN64)
    (void)_InterlockedExchange64((volatile __int64*)p, (__int64)v);
#  else
    (void)_InterlockedExchange((volatile long*)p, (long)v);
#  endif
}

#else
#  error "SaferCode needs GCC, Clang or MSVC"
#endif

#define SC_PLATFORM_VERSION_MAJOR 1
#define SC_PLATFORM_VERSION_MINOR 3
#define SC_PLATFORM_VERSION_PATCH 0

#endif /* SC_PLATFORM_H */
