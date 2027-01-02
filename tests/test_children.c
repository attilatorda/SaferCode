/* Functions that are expected to end the process. See sc_test_run_child(). */
#include "sc_test.h"
#include "sc_arena.h"
#include "sc_file.h"
#include "sc_iface.h"
#include "sc_log.h"
#include "sc_panic.h"
#include "sc_raii.h"
#include "sc_optional.h"
#include "sc_vec.h"

SC_OPTIONAL_DEFINE(int);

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
static int list_of_3[3] = { 1, 2, 3 };
static volatile int minus_one = -1, three = 3;
static void child_gets(void)     { printf("%d\n", GETS(list_of_3, three, 3)); }
static void child_writes(void)   { sc_set_panic_handler(returning_handler); WRITES(list_of_3, minus_one, 3, 9); puts("survived"); }
static void child_at(void)       { SC_AT(list_of_3, three) = 1; puts("survived"); }
static void child_getm(void)     { printf("%d\n", GETM(list_of_3, 1, three - 3)); }
static void child_unwrap(void)   { printf("%d\n", SC_UNWRAP(int, SC_NONE(int))); }
static void child_vec_at(void)   { int *v = NULL; SC_VEC_PUSH(v, 1); SC_VEC_AT(v, three) = 1; puts("survived"); }
static void child_vec_pop(void)  { int *v = NULL; printf("%d\n", SC_VEC_POP(v)); }
static void child_vec_last(void) { int *v = NULL; printf("%d\n", SC_VEC_LAST(v)); }
static void child_vec_remove(void) { int *v = NULL; SC_VEC_PUSH(v, 1); SC_VEC_REMOVE(v, 1); puts("survived"); }
static void child_vec_insert(void) { int *v = NULL; SC_VEC_INSERT(v, 1, 5); puts("survived"); }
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
    static char *p, *q;                    /* static, or LeakSanitizer reports them as well */
    p = (char*)ALLOC(100);
    q = (char*)SC_ALLOC(23);
    if (p && q) { p[0] = 1; q[0] = 2; }
}
SC_INTERFACE(talker, const char *(*speak)(const void *self););
typedef struct { int unused; } mute_t;
SC_IMPLEMENT(talker, mute_t, .speak = NULL);
static void child_iface_missing(void) {
    mute_t m = { 0 };
    talker t = SC_AS(talker, mute_t, &m);
    sc_set_panic_handler(returning_handler);
    puts(SC_CALL(t, speak));
    puts("survived");
}
static void child_log_stderr(void) {
    if (!freopen("log_stdout.tmp", "w", stdout)) return;
    puts("a result");
    if (sc_log_init(SC_LOG_STDERR, SC_LOG_INFO, NULL) == 0) sc_log_message(SC_LOG_ERROR, "a problem");
    sc_log_close();
}
static void child_log_async_exit(void) {
    if (sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "log_exit.tmp") != 0) return;
    if (sc_log_start_async(100, SC_LOG_WAIT) != 0) return;
    for (int i = 0; i < 50; i++) sc_log_message(SC_LOG_INFO, "on the way out");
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
        { "iface_missing", child_iface_missing },
        { "log_async_exit", child_log_async_exit },
        { "log_stderr", child_log_stderr },
        { "failed_check", child_failed_check },
        { "take_lock", child_take_lock },
        { "gets", child_gets }, { "writes", child_writes }, { "at", child_at }, { "getm", child_getm },
        { "unwrap", child_unwrap },
        { "vec_at", child_vec_at }, { "vec_pop", child_vec_pop }, { "vec_last", child_vec_last },
        { "vec_remove", child_vec_remove }, { "vec_insert", child_vec_insert },
        { "context_double_free", child_context_double_free },
    };
    for (size_t i = 0; i < sizeof children / sizeof children[0]; i++) {
        if (strcmp(children[i].name, name) == 0) { children[i].fn(); return 0; }
    }
    return 99;
}
