#include "sc_test.h"
#include "sc_panic.h"
#include "sc_sync.h"

#ifdef _WIN32
#  include <io.h>
#  define popen  _popen
#  define pclose _pclose
#else
#  include <sys/wait.h>
#endif

static _sc_mutex_t lock = _SC_MUTEX_INIT;
static long live_allocs, requests;
static int  fail_countdown = -1;
static int  alloc_failed;
static int  tests_run, tests_failed;
static int  panics;
static char last_panic[1024];
static const char *own_path = "";

/* ---- allocator -------------------------------------------------------- */
static int should_fail(void) {
    int fail = 0;
    _sc_mutex_lock(&lock);
    requests++;
    if (fail_countdown == 0) { fail = 1; alloc_failed = 1; }
    if (fail_countdown >= 0) fail_countdown--;
    if (!fail) live_allocs++;
    _sc_mutex_unlock(&lock);
    return fail;
}
static void forget_one(void) {
    _sc_mutex_lock(&lock);
    live_allocs--;
    _sc_mutex_unlock(&lock);
}
void *sc_test_malloc(size_t size) {
    if (should_fail()) return NULL;
    void *p = malloc(size ? size : 1);
    if (!p) forget_one();
    return p;
}
void *sc_test_calloc(size_t count, size_t size) {
    if (should_fail()) return NULL;
    void *p = calloc(count ? count : 1, size ? size : 1);
    if (!p) forget_one();
    return p;
}
void *sc_test_realloc(void *ptr, size_t size) {
    if (!ptr) return sc_test_malloc(size);
    if (should_fail()) return NULL;
    forget_one();
    return realloc(ptr, size ? size : 1);
}
void sc_test_free(void *ptr) {
    if (ptr) forget_one();
    free(ptr);
}
void sc_test_fail_alloc(int skip) {
    _sc_mutex_lock(&lock);
    fail_countdown = skip;
    alloc_failed   = 0;
    _sc_mutex_unlock(&lock);
}
int sc_test_alloc_failed(void) {
    _sc_mutex_lock(&lock);
    int failed = alloc_failed;
    _sc_mutex_unlock(&lock);
    return failed;
}
long sc_test_live_allocs(void) {
    _sc_mutex_lock(&lock);
    long n = live_allocs;
    _sc_mutex_unlock(&lock);
    return n;
}
long sc_test_requests(void) {
    _sc_mutex_lock(&lock);
    long n = requests;
    _sc_mutex_unlock(&lock);
    return n;
}

/* ---- panics ----------------------------------------------------------- */
static void record_panic(const char *msg) {
    _sc_mutex_lock(&lock);
    panics++;
    (void)snprintf(last_panic, sizeof last_panic, "%s", msg);
    _sc_mutex_unlock(&lock);
}
void sc_test_catch_panics(void) { sc_set_panic_handler(record_panic); }
int sc_test_panics(void) {
    _sc_mutex_lock(&lock);
    int n = panics;
    _sc_mutex_unlock(&lock);
    return n;
}
const char *sc_test_last_panic(void) { return last_panic; }

/* ---- running ---------------------------------------------------------- */
const char *sc_test_failure(const char *file, int line, const char *what) {
    static char text[1024];
    (void)snprintf(text, sizeof text, "%s:%d: %s", file, line, what);
    return text;
}

void sc_test_run(const char *name, sc_test_fn fn) {
    panics = 0;
    last_panic[0] = '\0';
    sc_test_fail_alloc(-1);
    long before = sc_test_live_allocs();
    const char *failure = fn();
    sc_test_fail_alloc(-1);
    sc_set_panic_handler(NULL);
    long leaked = sc_test_live_allocs() - before;
    char leak_text[64];
    if (!failure && leaked != 0) {
        (void)snprintf(leak_text, sizeof leak_text, "leaked %ld allocation(s)", leaked);
        failure = leak_text;
    }
    tests_run++;
    if (failure) {
        tests_failed++;
        printf("[FAIL] %s\n       %s\n", name, failure);
    } else {
        printf("[ OK ] %s\n", name);
    }
    fflush(stdout);
}

int sc_test_run_child(const char *name, char *out, size_t out_size) {
    char command[1200];
#ifdef _WIN32
    /* cmd.exe strips the outermost pair of quotes */
    (void)snprintf(command, sizeof command, "\"\"%s\" --child %s 2>&1\"", own_path, name);
#else
    (void)snprintf(command, sizeof command, "'%s' --child %s 2>&1", own_path, name);
#endif
    fflush(stdout);
    FILE *p = popen(command, "r");
    if (!p) return -1;
    size_t n = fread(out, 1, out_size - 1, p);
    out[n] = '\0';
    char rest[256];
    while (fread(rest, 1, sizeof rest, p) > 0) { }
    int status = pclose(p);
#ifndef _WIN32
    if (WIFEXITED(status)) status = WEXITSTATUS(status);
#endif
    return status;
}

int sc_test_write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t n = strlen(text);
    int ok = fwrite(text, 1, n, f) == n;
    return fclose(f) == 0 && ok ? 0 : -1;
}
long sc_test_read_file(const char *path, char *out, size_t out_size) {
    out[0] = '\0';
    FILE *f = fopen(path, "r");   /* text mode: \n on every platform */
    if (!f) return -1;
    size_t n = fread(out, 1, out_size - 1, f);
    out[n] = '\0';
    (void)fclose(f);
    return (long)n;
}

#ifndef SC_TEST_NO_SUITES   /* the feature matrix has a main() of its own */
/* ---- main ------------------------------------------------------------- */
typedef struct { const char *name; void (*run)(void); } suite_t;
#define SUITE(name) void name##_suite(void);
#include "suites.inc"
#undef SUITE
static const suite_t suites[] = {
#define SUITE(name) { #name, name##_suite },
#include "suites.inc"
#undef SUITE
};
int run_child_function(const char *name);

int main(int argc, char **argv) {
#ifdef _WIN32
    /* No pop-up windows when a child aborts on purpose. */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#  ifdef _MSC_VER
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#  endif
#endif
    own_path = argv[0];
    if (argc == 3 && strcmp(argv[1], "--child") == 0) return run_child_function(argv[2]);

    helper_free(helper_alloc(1));   /* the sentinel keeps its table once created */

    int matched = 0;
    for (size_t i = 0; i < sizeof suites / sizeof suites[0]; i++) {
        if (argc > 1 && strcmp(argv[1], suites[i].name) != 0) continue;
        matched = 1;
        printf("== %s\n", suites[i].name);
        suites[i].run();
    }
    if (!matched) { fprintf(stderr, "no such suite\n"); return 2; }
    printf("%d test(s), %d failed\n", tests_run, tests_failed);
    return tests_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
#endif /* SC_TEST_NO_SUITES */
