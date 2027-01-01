/* Functions that are expected to end the process. See sc_test_run_child(). */
#include "sc_test.h"
#include "sc_arena.h"
#include "sc_file.h"
#include "sc_panic.h"
#include "sc_raii.h"

static void child_ok(void)            { puts("child ran"); }
static void child_default_panic(void) { SC_PANIC("the sky is falling"); }

static void hook(const char *msg)     { fprintf(stderr, "hook saw: %s\n", msg); fflush(stderr); }
static void child_log_hook(void)      { sc_set_panic_log_hook(hook); SC_PANIC("via hook"); }

static void bad_hook(const char *msg) { (void)msg; SC_PANIC("panic inside the hook"); }
static void child_recursive_panic(void) { sc_set_panic_log_hook(bad_hook); SC_PANIC("first"); }

static void child_safe_new_overflow(void) {
    volatile size_t n = SIZE_MAX / 2;
    int *p = SAFE_NEW_ARRAY(int, n);
    printf("not reached %p\n", (void*)p);
}
static void child_overflow(void) {
    char *p = (char*)SC_ALLOC(8);
    if (p) { volatile char *v = p; v[8] = 1; }
    SC_FREE(p);
    puts("survived");
}
static void returning_handler(const char *msg) { fprintf(stderr, "%s\n", msg); fflush(stderr); }
static void child_failed_check(void) {
    sc_set_panic_handler(returning_handler);
    volatile int one = 1;
    SC_CHECK(one + 1 == 3, "the impossible happened");
    puts("survived");
}
static void child_take_lock(void) {
    sc_file_lock_t lock;
    int rc = sc_file_lock(&lock, "file_lock2.tmp");
    puts(rc == SC_FILE_LOCKED ? "locked" : rc == SC_FILE_OK ? "got it" : "error");
    fflush(stdout);
    if (rc == SC_FILE_OK) abort();
}
static void child_context_double_free(void) {
    char *p = (char*)ALLOC(8);
    FREE(p);
    FREE(p);
    puts("survived");
}
static void child_leak(void) {
    sc_sentinel_report_leaks_at_exit();
    sc_sentinel_report_leaks_at_exit();
    char *p = (char*)ALLOC(100), *q = (char*)SC_ALLOC(23);
    if (p && q) { p[0] = 1; q[0] = 2; }
}
static void child_double_free(void) {
    char *p = (char*)SC_ALLOC(8);
    SC_FREE(p);
    SC_FREE(p);
    puts("survived");
}

int run_child_function(const char *name) {
    static const struct { const char *name; void (*fn)(void); } children[] = {
        { "ok", child_ok },
        { "default_panic", child_default_panic },
        { "log_hook", child_log_hook },
        { "recursive_panic", child_recursive_panic },
        { "safe_new_overflow", child_safe_new_overflow },
        { "overflow", child_overflow },
        { "double_free", child_double_free },
        { "leak", child_leak },
        { "failed_check", child_failed_check },
        { "take_lock", child_take_lock },
        { "context_double_free", child_context_double_free },
    };
    for (size_t i = 0; i < sizeof children / sizeof children[0]; i++) {
        if (strcmp(children[i].name, name) == 0) { children[i].fn(); return 0; }
    }
    return 99;
}
