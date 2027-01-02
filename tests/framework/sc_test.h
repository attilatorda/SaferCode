#ifndef SC_TEST_H
#define SC_TEST_H

/*
 * sc_test.h: the small test framework used by SaferCode's own tests.
 *
 * Include it before any SaferCode header. It replaces the library's underlying
 * allocator, which lets every test
 *   - check for leaks automatically, including in error paths
 *   - make the n-th allocation fail (sc_test_fail_alloc)
 */

/* Each variant chooses the sentinel itself, whatever the build option says. */
#undef SC_DEBUG_SENTINEL
#ifdef SC_TEST_GUARDED
#  define SC_DEBUG_SENTINEL
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What malloc() promises: 16, or 8 on 32-bit systems. */
enum { SC_TEST_ALIGNMENT = 2 * sizeof(void*) };

void *sc_test_malloc(size_t size);
void *sc_test_calloc(size_t count, size_t size);
void *sc_test_realloc(void *ptr, size_t size);
void  sc_test_free(void *ptr);
#define SC_RAW_MALLOC(sz)       sc_test_malloc(sz)
#define SC_RAW_CALLOC(n, sz)    sc_test_calloc((n), (sz))
#define SC_RAW_REALLOC(ptr, sz) sc_test_realloc((ptr), (sz))
#define SC_RAW_FREE(ptr)        sc_test_free(ptr)

/* Let `skip` allocations succeed and make the next one fail. -1 turns it off. */
void sc_test_fail_alloc(int skip);
/* 1 if the failure requested above has happened. */
int  sc_test_alloc_failed(void);
long sc_test_live_allocs(void);
/* Requests for memory so far, also those that failed. */
long sc_test_requests(void);

/* Record panics instead of aborting. Ends with the test. */
void        sc_test_catch_panics(void);
int         sc_test_panics(void);
const char *sc_test_last_panic(void);

/* Run a function from test_children.c in a new process. Returns its exit
 * status and captures everything it prints. */
int sc_test_run_child(const char *name, char *out, size_t out_size);

typedef const char *(*sc_test_fn)(void);   /* NULL means passed */
void sc_test_run(const char *name, sc_test_fn fn);
const char *sc_test_failure(const char *file, int line, const char *what);

#define TEST(name)     static const char *name(void)
#define RUN_TEST(name) sc_test_run(#name, name)
#define PASS()         return NULL

#define ASSERT(cond) \
    do { if (!(cond)) return sc_test_failure(__FILE__, __LINE__, #cond); } while (0)
#define ASSERT_INT(expected, actual) \
    do { \
        long long e_ = (long long)(expected), a_ = (long long)(actual); \
        if (e_ != a_) { \
            char m_[256]; \
            (void)snprintf(m_, sizeof m_, "%s: expected %lld, got %lld", #actual, e_, a_); \
            return sc_test_failure(__FILE__, __LINE__, m_); \
        } \
    } while (0)
#define ASSERT_STR(expected, actual) \
    do { \
        const char *e_ = (expected), *a_ = (actual); \
        if (!a_ || strcmp(e_, a_) != 0) { \
            char m_[512]; \
            (void)snprintf(m_, sizeof m_, "%s: expected \"%.150s\", got \"%.150s\"", \
                           #actual, e_, a_ ? a_ : "(null)"); \
            return sc_test_failure(__FILE__, __LINE__, m_); \
        } \
    } while (0)
#define ASSERT_CONTAINS(text, part) \
    do { \
        const char *t_ = (text), *p_ = (part); \
        if (!strstr(t_, p_)) { \
            char m_[512]; \
            (void)snprintf(m_, sizeof m_, "\"%.150s\" not found in \"%.250s\"", p_, t_); \
            return sc_test_failure(__FILE__, __LINE__, m_); \
        } \
    } while (0)

/* Small file helpers */
int  sc_test_write_file(const char *path, const char *text);
/* Returns the length and null-terminates, or -1 if the file cannot be read. */
long sc_test_read_file(const char *path, char *out, size_t out_size);

/* helper_tu.c: the same library used from another translation unit */
void *helper_alloc(size_t size);
void  helper_free(void *ptr);
void *helper_ctx_alloc(size_t size);
void  helper_ctx_free(void *ptr);
void  helper_log(const char *text);
void  helper_panic(const char *text);

#endif /* SC_TEST_H */
