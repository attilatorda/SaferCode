/* The sentinel with size limits and stack traces. The options apply to a whole
 * program, so this is a program of its own. Guard pages are tested in compare/. */
#undef SC_DEBUG_SENTINEL
#define SC_DEBUG_SENTINEL
#define SC_SENTINEL_MIN_BYTES   32
#define SC_SENTINEL_MAX_BYTES   1000
#define SC_SENTINEL_STACK_DEPTH 8
#include <stdio.h>

#include "sc_alloc.h"

static int failures;
#define EXPECT(condition) \
    do { if (!(condition)) { printf("line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

/* Writes one byte behind the block, inside memory that belongs to it anyway. */
static size_t errors_after_overflow(size_t size) {
    size_t before = sc_sentinel_error_count();
    volatile char *p = (volatile char*)SC_ALLOC(size);
    if (!p) { failures++; return 0; }
    int guarded = size >= 32 && size <= 1000;
    if (guarded) p[size] = 1;
    EXPECT(sc_sentinel_check_all() == (size_t)guarded);
    SC_FREE((void*)(uintptr_t)p);
    return sc_sentinel_error_count() - before;
}

int main(void) {
    int not_a_block[8] = { 0 };
    sc_sentinel_set_mode(SC_SENTINEL_REPORT);

    EXPECT(errors_after_overflow(31) == 0);
    EXPECT(errors_after_overflow(32) == 1);
    EXPECT(errors_after_overflow(1000) == 1);
    EXPECT(errors_after_overflow(1001) == 0);

    /* Blocks without guards are still known. */
    size_t before = sc_sentinel_error_count();
    void *small = SC_ALLOC(5), *none = SC_ALLOC(0);
    EXPECT(small && none && sc_sentinel_live_blocks() == 2);
    small = SC_REALLOC(small, 5000);
    EXPECT(small && sc_sentinel_live_bytes() == 5000);
    SC_FREE(small); SC_FREE(none);
    SC_FREE(not_a_block);
    EXPECT(sc_sentinel_error_count() == before + 1);

    /* ALLOC's own bytes do not appear in the numbers. */
    char *p = (char*)ALLOC(100), *q = (char*)ALLOC(20);
    EXPECT(sc_sentinel_live_bytes() == 120);
    EXPECT(sc_sentinel_report_leaks() == 2);
    p = (char*)REALLOC(p, 300);
    EXPECT(sc_sentinel_live_bytes() == 320);
    FREE(p); FREE(q);
    EXPECT(sc_sentinel_live_bytes() == 0 && sc_sentinel_report_leaks() == 0);
    return failures ? 1 : 0;
}
