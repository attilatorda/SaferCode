#include "sc_test.h"
#include "sc_raii.h"
#ifndef _WIN32
#  include <fcntl.h>
#endif

typedef struct { int a; double b; } pair_t;

TEST(raii_typed_allocation) {
    pair_t *one  = NEW(pair_t);
    pair_t *zero = NEW_ZERO(pair_t);
    int    *many = NEW_ZERO_ARRAY(int, 4);
    ASSERT(one && zero && many);
    ASSERT(zero->a == 0 && many[0] + many[3] == 0);
    many[0] = 7;
    int *bigger = RESIZE_ARRAY(int, many, 800);
    ASSERT(bigger != NULL);
    ASSERT_INT(7, bigger[0]);
    FREE_PTR(one);
    FREE_PTR(zero);
    FREE_PTR(bigger);
    ASSERT(one == NULL && zero == NULL && bigger == NULL);
    FREE_PTR(one);   /* freeing NULL is fine */
    PASS();
}
TEST(raii_array_size_overflow_returns_null) {
    volatile size_t n = SIZE_MAX / sizeof(pair_t) + 2;   /* wraps to a small size */
    ASSERT(NEW_ARRAY(pair_t, n) == NULL);
    ASSERT(NEW_ZERO_ARRAY(pair_t, n) == NULL);
    pair_t *p = NEW_ARRAY(pair_t, 1);
    ASSERT(p != NULL);
    p->a = 5;
    ASSERT(RESIZE_ARRAY(pair_t, p, n) == NULL);
    ASSERT_INT(5, p->a);   /* still valid */
    FREE(p);
    PASS();
}
TEST(raii_safe_versions_panic) {
    volatile size_t n = SIZE_MAX / sizeof(pair_t) + 2;
    sc_test_catch_panics();
    ASSERT(SAFE_NEW_ARRAY(pair_t, n) == NULL);
    ASSERT_CONTAINS(sc_test_last_panic(), "test_sc_raii.c:");
    ASSERT(SAFE_NEW_ZERO_ARRAY(pair_t, n) == NULL);
    ASSERT(SAFE_RESIZE_ARRAY(pair_t, NULL, n) == NULL);
    ASSERT_CONTAINS(sc_test_last_panic(), "reallocation failed");
    sc_test_fail_alloc(0);
    ASSERT(SAFE_NEW(pair_t) == NULL);
    sc_test_fail_alloc(0);
    ASSERT(SAFE_NEW_ZERO(pair_t) == NULL);
    ASSERT_INT(5, sc_test_panics());
    PASS();
}
TEST(raii_safe_versions_succeed_quietly) {
    sc_test_catch_panics();
    pair_t *a = SAFE_NEW(pair_t), *b = SAFE_NEW_ZERO(pair_t);
    int *c = SAFE_NEW_ARRAY(int, 3), *d = SAFE_NEW_ZERO_ARRAY(int, 3);
    c = SAFE_RESIZE_ARRAY(int, c, 30);
    ASSERT(a && b && c && d && d[2] == 0);
    FREE(a); FREE(b); FREE(d);
    ASSERT(SAFE_RESIZE_ARRAY(int, c, 0) == NULL);   /* frees c */
    ASSERT_INT(0, sc_test_panics());
    PASS();
}
static char out[2048];
TEST(raii_safe_new_aborts_by_default) {
    ASSERT(sc_test_run_child("safe_new_overflow", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "allocation failed at");
    ASSERT(strstr(out, "not reached") == NULL);
    PASS();
}

static int scope_steps(int leave_early) {
    int steps = 0;
    SC_SCOPE {
        steps += 1;
        if (leave_early) SC_LEAVE;
        steps += 10;
    } SC_FINALLY {
        steps += 100;
    }
    return steps;
}
TEST(raii_scope_always_runs_the_cleanup) {
    ASSERT_INT(111, scope_steps(0));
    ASSERT_INT(101, scope_steps(1));
    int order = 0;
    SC_SCOPE {
        SC_SCOPE { order = order * 10 + 1; } SC_FINALLY { order = order * 10 + 2; }
    } SC_FINALLY { order = order * 10 + 3; }
    ASSERT_INT(123, order);
    PASS();
}

#if SC_RAII_SUPPORTED
static int destroyed[2], destroy_count;
static void destroy_int(int *p) { destroyed[destroy_count++] = *p; }
static int early_return(int early) {
    AUTO_FREE_PTR char *buf = (char*)ALLOC(16);
    SC_AUTO_FREE char *raw = (char*)SC_ALLOC(16);
    AUTO_CHARBUF char *text = NEW_ARRAY(char, 16);
    if (early) return buf != NULL && raw != NULL;
    return text != NULL;
}
TEST(raii_auto_cleanup_on_every_path) {
    ASSERT_INT(1, early_return(0));
    ASSERT_INT(1, early_return(1));   /* the framework checks for leaks */
    destroy_count = 0;
    {
        DEFER(destroy_int) int first = 1;
        AUTODESTROY(int, destroy_int) second = 2;
        ASSERT(first + second == 3);
    }
    ASSERT_INT(2, destroyed[0]);      /* reverse order of declaration */
    ASSERT_INT(1, destroyed[1]);
    { AUTO_PTR char *never_set = NULL; ASSERT(never_set == NULL); }
    PASS();
}
TEST(raii_auto_file_closes) {
    const char *path = "raii_auto_file.tmp";
    {
        AUTO_FILE FILE *f = fopen(path, "w");
        ASSERT(f != NULL);
        fputs("closed", f);
    }
    char text[16];
    ASSERT_INT(6, sc_test_read_file(path, text, sizeof text));
    ASSERT_INT(0, remove(path));      /* fails on Windows if still open */
    { AUTO_FILE FILE *none = NULL; ASSERT(none == NULL); }
    PASS();
}
#  ifdef AUTO_FD
TEST(raii_auto_fd_and_dir_close) {
    int seen;
    {
        AUTO_FD int fd = open(".", O_RDONLY);
        AUTO_DIR DIR *d = opendir(".");
        ASSERT(fd >= 0 && d != NULL);
        seen = fd;
    }
    ASSERT(fcntl(seen, F_GETFD) == -1);
    PASS();
}
#  endif
#endif

void raii_suite(void) {
    RUN_TEST(raii_typed_allocation);
    RUN_TEST(raii_array_size_overflow_returns_null);
    RUN_TEST(raii_safe_versions_panic);
    RUN_TEST(raii_safe_versions_succeed_quietly);
    RUN_TEST(raii_safe_new_aborts_by_default);
    RUN_TEST(raii_scope_always_runs_the_cleanup);
#if SC_RAII_SUPPORTED
    RUN_TEST(raii_auto_cleanup_on_every_path);
    RUN_TEST(raii_auto_file_closes);
#  ifdef AUTO_FD
    RUN_TEST(raii_auto_fd_and_dir_close);
#  endif
#endif
}
