#ifndef SC_PANIC_H
#define SC_PANIC_H

/*
 * sc_panic.h
 * Configurable fatal error handler for SaferCode.
 *
 * @sc_version 2.1.0
 *
 * SaferCode calls SC_PANIC() when it cannot continue safely: corrupted guard
 * bytes, an invalid free, or a failed SAFE_NEW. By default that prints the
 * message to stderr and calls abort(). Install a handler to change it:
 *
 *   static void my_handler(const char *msg) {
 *       fprintf(stderr, "PANIC: %s\n", msg);
 *       exit(EXIT_FAILURE);
 *   }
 *
 *   int main(void) {
 *       sc_set_panic_handler(my_handler);
 *       ...
 *   }
 *
 * The handler applies to the whole program, not just the file that set it.
 * It may run on any thread, and it should not return. If it does return, the
 * SaferCode function that panicked reports failure (usually NULL) instead of
 * carrying on.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

/* PRINT_ONLY ignores the log hook. HYBRID (default) uses it when one is set. */
#define SC_PANIC_MODE_PRINT_ONLY 0
#define SC_PANIC_MODE_HYBRID     1

#ifndef SC_PANIC_MODE
#  define SC_PANIC_MODE SC_PANIC_MODE_HYBRID
#endif
#if SC_PANIC_MODE != SC_PANIC_MODE_HYBRID && SC_PANIC_MODE != SC_PANIC_MODE_PRINT_ONLY
#  error "Invalid SC_PANIC_MODE value"
#endif

typedef void (*sc_panic_handler_t)(const char *msg);
typedef void (*sc_panic_log_hook_t)(const char *msg);

typedef struct {
    sc_panic_handler_t  handler;      /* NULL selects the default handler */
    sc_panic_log_hook_t log_hook;
    volatile int32_t    in_progress;
} _sc_panic_state_t;

SC_SHARED _sc_panic_state_t _sc_panic_state = { NULL, NULL, 0 };

static inline void _sc_default_panic(const char *msg) {
    const char *text = msg ? msg : "unknown error";
#if SC_PANIC_MODE == SC_PANIC_MODE_HYBRID
    /* If the hook itself panics, skip it the second time round. */
    if (_sc_atomic_cas_i32(&_sc_panic_state.in_progress, 0, 1) && _sc_panic_state.log_hook) {
        _sc_panic_state.log_hook(text);
        abort();
    }
#endif
    fprintf(stderr, "[SC PANIC] %s\n", text);
    fflush(stderr);
    abort();
}

/* Install a handler. NULL restores the default. */
static inline void sc_set_panic_handler(sc_panic_handler_t handler) {
    _sc_panic_state.handler = handler;
}

static inline sc_panic_handler_t sc_get_panic_handler(void) {
    return _sc_panic_state.handler ? _sc_panic_state.handler : _sc_default_panic;
}

/* Called by the default handler instead of printing to stderr. NULL removes it. */
static inline void sc_set_panic_log_hook(sc_panic_log_hook_t hook) {
    _sc_panic_state.log_hook = hook;
}

static inline sc_panic_log_hook_t sc_get_panic_log_hook(void) {
    return _sc_panic_state.log_hook;
}

static inline void sc_panic(const char *msg) {
    sc_get_panic_handler()(msg ? msg : "unknown error");
}

/* printf-style panic. Messages longer than 511 bytes are cut. */
SC_PRINTF_LIKE(1, 2)
static inline void sc_panicf(const char *fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    (void)vsnprintf(msg, sizeof msg, fmt, args);
    va_end(args);
    sc_panic(msg);
}

#define SC_PANIC(msg) sc_panic(msg)

/* Like assert(), but also in release builds. For states that only a bug or
 * overwritten memory can produce. Always ends the program if cond is false,
 * even when the panic handler returns. */
#define SC_CHECK(cond, what) \
    ((cond) ? (void)0 : _sc_check_failed((what), #cond, __FILE__, __LINE__))

/* The same, but only while you are developing: with NDEBUG, as in release builds,
 * it costs nothing and cond is not evaluated. For mistakes in the program itself,
 * in places where a check would be too slow for a release:
 *
 *   static inline int get(const list_t *l, size_t i) {
 *       SC_ASSERT(i < l->count, "index out of bounds");
 *       return l->items[i];
 *   }
 *
 * The compiler still reads cond, so a wrong name in it is always an error. cond
 * must not change anything. Define SC_ASSERT_ENABLED as 1 or 0 to decide without
 * NDEBUG, for example to test a release build with its assertions. */
#ifndef SC_ASSERT_ENABLED
#  ifdef NDEBUG
#    define SC_ASSERT_ENABLED 0
#  else
#    define SC_ASSERT_ENABLED 1
#  endif
#endif
#if SC_ASSERT_ENABLED || !SC_COMPILER_MSVC
#  define SC_ASSERT(cond, what) \
    ((!(SC_ASSERT_ENABLED) || (cond)) ? (void)0 : _sc_check_failed((what), #cond, __FILE__, __LINE__))
#else   /* MSVC would warn about a variable that only an assertion uses */
#  define SC_ASSERT(cond, what) ((void)sizeof((cond) ? (what) : ""))
#endif

static inline _Noreturn void _sc_check_failed(const char *what, const char *cond,
                                              const char *file, int line) {
    sc_panicf("%s (%s) at %s:%d", what ? what : "check failed", cond, file, line);
    abort();
}

#define SC_PANIC_VERSION_MAJOR 2
#define SC_PANIC_VERSION_MINOR 1
#define SC_PANIC_VERSION_PATCH 0

#endif /* SC_PANIC_H */
