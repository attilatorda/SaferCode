/* SC_ASSERT with and without NDEBUG, and with SC_ASSERT_ENABLED. The options apply to
 * a whole file, so this is compiled once for each of them: WITH_NDEBUG is 0 or 1, and
 * EXPECT_ON says what has to come out. */
#undef NDEBUG
#if WITH_NDEBUG
#  define NDEBUG
#endif
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "sc_thread.h"

static int     failures, evaluated, wrong_line;
static char    message[512];
static jmp_buf after_panic;

#define EXPECT(condition) \
    do { if (!(condition)) { printf("line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

static void keep(const char *msg) {
    (void)snprintf(message, sizeof message, "%s", msg);
    longjmp(after_panic, 1);
}

/* 1 if the assertion ended fn. */
static int panics(int (*fn)(void)) {
    message[0] = '\0';
    if (setjmp(after_panic) != 0) return 1;
    (void)fn();
    return 0;
}

/* These must not cause a warning in any build. */
static int only_used_in_an_assertion(int value) { evaluated++; return value == 3; }
static int is_wrong(void) {
    int         only_here = 2;
    const char *why = "two is not three";
    enum { WRONG_LINE = __LINE__ + 2 };
    wrong_line = WRONG_LINE;
    SC_ASSERT(only_used_in_an_assertion(only_here), why);
    return 0;
}
static int is_right(void) { SC_ASSERT(only_used_in_an_assertion(3), "three"); return 0; }
static int is_expression(void) {
    int n = 0;
    if (n == 0) SC_ASSERT(n + 1 == 1, "in an if without braces");
    else SC_ASSERT(n > 0, "and its else");
    return SC_ASSERT(&n != NULL || NULL, "after a comma"), n;
}
static sc_mutex_t lock = SC_MUTEX_INIT;
static int needs_the_lock(void) { SC_ASSERT(sc_mutex_held(&lock), "needs the lock"); return 0; }
static int always_checked(void) { SC_CHECK(evaluated < 0, "always"); return 0; }

int main(void) {
    char where[300];
    sc_set_panic_handler(keep);
    int enabled = SC_ASSERT_ENABLED;
    EXPECT(enabled == EXPECT_ON);

    EXPECT(panics(is_wrong) == EXPECT_ON);
    EXPECT(evaluated == EXPECT_ON);
    (void)snprintf(where, sizeof where, "two is not three (only_used_in_an_assertion(only_here)) at %s:%d",
                   __FILE__, wrong_line);
    EXPECT(strcmp(message, EXPECT_ON ? where : "") == 0);

    EXPECT(!panics(is_right) && !panics(is_expression));
    EXPECT(evaluated == 2 * EXPECT_ON);

    EXPECT(panics(needs_the_lock) == EXPECT_ON);
    SC_WITH_LOCK(&lock) { EXPECT(!panics(needs_the_lock)); }

    EXPECT(panics(always_checked));                        /* SC_CHECK stays in every build */
    return failures != 0;
}
