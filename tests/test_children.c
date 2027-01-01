/* Functions that are expected to end the process. See sc_test_run_child(). */
#include "sc_test.h"
#include "sc_arena.h"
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
static void child_context_double_free(void) {
    char *p = (char*)ALLOC(8);
    FREE(p);
    FREE(p);
    puts("survived");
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
        { "context_double_free", child_context_double_free },
    };
    for (size_t i = 0; i < sizeof children / sizeof children[0]; i++) {
        if (strcmp(children[i].name, name) == 0) { children[i].fn(); return 0; }
    }
    return 99;
}
