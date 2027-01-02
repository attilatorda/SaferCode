#ifndef TESTING_H
#define TESTING_H

/*
 * testing.h: what the tests of all programs share.
 *
 *   #include "testing.h"           // first: it puts itself between SaferCode and malloc
 *   #include "mail.c"              // the program that is tested
 *
 *   static void test_something(void) { CHECK(1 + 1 == 2); }
 *   int main(void) {
 *       RUN(test_something);
 *       return TEST_RESULT();
 *   }
 *
 * After each test, everything that was allocated has to be free again.
 *
 * Memory runs out rarely, so nobody notices when a program handles it badly.
 * RUN_OUT_OF_MEMORY(job) runs `int job(void)` again and again. The first time the first
 * allocation fails, then the second, and so on until none fails any more. The job has to
 * return -1, or 0 with the right result, and must not leak.
 */

#include <stddef.h>

static inline void *test_malloc(size_t size);
static inline void *test_calloc(size_t count, size_t size);
static inline void *test_realloc(void *ptr, size_t size);
static inline void  test_free(void *ptr);
#define SC_RAW_MALLOC(size)        test_malloc(size)
#define SC_RAW_CALLOC(count, size) test_calloc((count), (size))
#define SC_RAW_REALLOC(ptr, size)  test_realloc((ptr), (size))
#define SC_RAW_FREE(ptr)           test_free(ptr)

#include "sc_alloc.h"
#include "sc_thread.h"              /* atomic counters: some programs have threads */
#include "sc_view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sc_atomic_t test_live_blocks;             /* allocated and not yet free */
static sc_atomic_t test_until_failure = { -1 };  /* allocations that still work; -1: all */
static sc_atomic_t test_allocations;             /* so far, including those that failed */
static sc_atomic_t test_checks, test_failures;

/* ======================================================================
 * Memory
 * ====================================================================== */
static inline int test_memory_is_out(void) {
    (void)sc_atomic_add(&test_allocations, 1);
    return sc_atomic_get(&test_until_failure) >= 0 && sc_atomic_add(&test_until_failure, -1) == -1;
}
static inline void *test_count(void *block) {
    if (block) (void)sc_atomic_add(&test_live_blocks, 1);
    return block;
}
static inline void *test_malloc(size_t size) {
    return test_memory_is_out() ? NULL : test_count(malloc(size));
}
static inline void *test_calloc(size_t count, size_t size) {
    return test_memory_is_out() ? NULL : test_count(calloc(count, size));
}
static inline void *test_realloc(void *ptr, size_t size) {
    if (!ptr) return test_malloc(size);
    return test_memory_is_out() ? NULL : realloc(ptr, size);
}
static inline void test_free(void *ptr) {
    if (ptr) (void)sc_atomic_add(&test_live_blocks, -1);
    free(ptr);
}

/* ======================================================================
 * Checks
 * ====================================================================== */
static inline void test_check(int ok, const char *what, const char *file, int line) {
    (void)sc_atomic_add(&test_checks, 1);
    if (ok) return;
    (void)sc_atomic_add(&test_failures, 1);
    printf("%s:%d: wrong: %s\n", file, line, what);
}
static inline void test_check_int(long long is, long long expected, const char *what,
                                  const char *file, int line) {
    test_check(is == expected, what, file, line);
    if (is != expected) printf("  it is %lld, not %lld\n", is, expected);
}
static inline void test_check_text(sc_view_t is, const char *expected, const char *what,
                                   const char *file, int line) {
    int ok = sc_view_equal(is, sc_view(expected));
    test_check(ok, what, file, line);
    if (!ok) printf("  it is     \"" SC_VIEW_FMT "\"\n  and not   \"%s\"\n", SC_VIEW_ARG(is), expected);
}

#define CHECK(condition) test_check((condition) != 0, #condition, __FILE__, __LINE__)
#define CHECK_INT(is, expected) \
    test_check_int((long long)(is), (long long)(expected), #is, __FILE__, __LINE__)
/* A view. For others, write CHECK_TEXT(sc_view(cstr), "...") or sc_view_of(string). */
#define CHECK_TEXT(is, expected) test_check_text((is), (expected), #is, __FILE__, __LINE__)

/* ======================================================================
 * Files. These functions need no memory, so they also work when there is none.
 * ====================================================================== */
static inline int test_write(const char *path, const char *text) {
    FILE  *f       = fopen(path, "wb");
    size_t written = f ? fwrite(text, 1, strlen(text), f) : 0;
    int    closed  = f ? fclose(f) : -1;
    return closed == 0 && written == strlen(text) ? 0 : -1;
}
static inline void test_check_file(const char *path, const char *expected, const char *file, int line) {
    char   text[1000];
    FILE  *f    = fopen(path, "rb");
    size_t size = f ? fread(text, 1, sizeof text, f) : 0;
    if (f) (void)fclose(f);
    test_check_text(sc_view_n(text, size), expected, path, file, line);
}
/* Up to 1000 bytes */
#define CHECK_FILE(path, expected) test_check_file((path), (expected), __FILE__, __LINE__)

/* ======================================================================
 * Tests
 * ====================================================================== */

/* A number from 0 to below - 1. They are the same ones in every run. */
static inline uint32_t test_random(uint32_t below) {
    static uint64_t state = 42;
    state = state * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
    return (uint32_t)(state >> 33) % below;
}

/* In a debug build, SaferCode keeps a table of all blocks. It is created with the first
 * one, and stays. */
static inline int test_blocks_before(void) {
    FREE(ALLOC(1));
    return sc_atomic_get(&test_live_blocks);
}

static inline void test_run(const char *name, void (*test)(void)) {
    int blocks = test_blocks_before();
    test();
    if (sc_atomic_get(&test_live_blocks) == blocks) return;
    printf("  in %s\n", name);
    test_check(0, "everything was freed", name, 0);
}

static inline void test_out_of_memory(const char *name, int (*job)(void)) {
    int blocks = test_blocks_before(), failed = 1, n = 0;
    for (; failed; n++) {
        sc_atomic_set(&test_until_failure, n);
        int rc = job();
        failed = sc_atomic_get(&test_until_failure) < 0;
        sc_atomic_set(&test_until_failure, -1);
        if (!failed) test_check(rc == 0, "it works when there is enough memory", name, n);
        if (sc_atomic_get(&test_live_blocks) != blocks) {
            test_check(0, "everything was freed after this allocation failed", name, n);
            blocks = sc_atomic_get(&test_live_blocks);
        }
    }
    test_check(n > 1, "it allocates memory at all", name, 0);
}

#define RUN(test)              test_run(#test, test)
#define RUN_OUT_OF_MEMORY(job) test_out_of_memory(#job, job)

static inline int test_result(const char *file) {
    int checks = sc_atomic_get(&test_checks), failures = sc_atomic_get(&test_failures);
    if (failures) printf("%s: %d of %d checks failed\n", file, failures, checks);
    else          printf("all %d checks passed\n", checks);
    return failures != 0;
}
#define TEST_RESULT() test_result(__FILE__)

#endif /* TESTING_H */
