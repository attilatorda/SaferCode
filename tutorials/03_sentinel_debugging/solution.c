/*
 * Tutorial solution: three memory errors, found by the sentinel.
 *
 * The mistakes are made on purpose. They print a message instead of ending the
 * program, so that one run shows all three.
 */
#ifndef SC_DEBUG_SENTINEL
#  define SC_DEBUG_SENTINEL   /* a real project sets this for every .c file */
#endif

#include <stdio.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_sentinel.h"

/* The compiler would notice these mistakes itself if it could see the values. */
static const char *const volatile input = "Attila";

static void overflow(void) {
    const char *name = input;
    char *copy = ALLOC(strlen(name));             /* forgot the + 1 */
    if (!copy) return;
    strcpy(copy, name);
    printf("Copied \"%s\". Nothing seems to be wrong.\n", copy);
    fflush(stdout);
    printf("Damaged blocks: %u\n", (unsigned)sc_sentinel_check_all());
    FREE(copy);
}

static void double_free(void) {
    char *p = SC_ALLOC(100);
    char *volatile same = p;
    SC_FREE(p);
    SC_FREE(same);
}

static void leak(void) {
    char *p = ALLOC(100);
    if (p) p[0] = '\0';
    /* forgot FREE(p) */
}

int main(void) {
    sc_sentinel_set_mode(SC_SENTINEL_REPORT);

    printf("1. Writing one byte too many\n");
    fflush(stdout);
    overflow();

    printf("\n2. Freeing twice\n");
    fflush(stdout);
    double_free();

    size_t before = sc_sentinel_live_blocks();
    leak();
    printf("\n3. Forgetting to free\nLeaked blocks: %u\n",
           (unsigned)(sc_sentinel_live_blocks() - before));
    fflush(stdout);
    sc_sentinel_report_leaks();

    printf("\nProblems reported: %u\n", (unsigned)sc_sentinel_error_count());
    return sc_sentinel_error_count() == 2 ? 0 : 1;
}
