/*
 * Tutorial solution: cleanup that cannot be forgotten.
 *
 * AUTO_ macros need GCC or Clang. SC_SCOPE works on every compiler.
 */
#include <stdio.h>
#include <string.h>
#include "sc_arena.h"
#include "sc_raii.h"

/* Every exit needs its own cleanup, and forgetting one is a leak. */
static int manual_cleanup(int fail_early) {
    char *buffer = (char*)SC_ALLOC(64);
    if (!buffer) return -1;
    if (fail_early) {
        SC_FREE(buffer);        /* easy to forget */
        return -1;
    }
    strcpy(buffer, "manual cleanup");
    printf("%s\n", buffer);
    SC_FREE(buffer);
    return 0;
}

/* One cleanup block. SC_LEAVE jumps to it from anywhere in the body. */
static int scoped_cleanup(int fail_early) {
    int   result = -1;
    char *buffer = NULL;
    SC_SCOPE {
        buffer = (char*)SC_ALLOC(64);
        if (!buffer || fail_early) SC_LEAVE;
        strcpy(buffer, "SC_SCOPE cleanup");
        printf("%s\n", buffer);
        result = 0;
    } SC_FINALLY {
        SC_FREE(buffer);
    }
    return result;
}

#if SC_RAII_SUPPORTED
/* No cleanup code at all: it happens when the variable goes out of scope. */
static int automatic_cleanup(int fail_early) {
    AUTO_FREE_PTR char *buffer = (char*)SC_ALLOC(64);
    if (!buffer || fail_early) return -1;

    AUTO_ARENA sc_arena_t arena;
    if (sc_arena_init(&arena, 512) != 0) return -1;

    strcpy(buffer, "automatic cleanup");
    printf("%s, %s\n", buffer, sc_arena_strdup(&arena, "arena included"));
    return 0;
}
#endif

int main(void) {
    for (int fail = 0; fail <= 1; fail++) {
        int manual = manual_cleanup(fail), scoped = scoped_cleanup(fail);
        printf("fail=%d: manual %d, scoped %d\n", fail, manual, scoped);
#if SC_RAII_SUPPORTED
        printf("fail=%d: automatic %d\n", fail, automatic_cleanup(fail));
#endif
    }
#ifdef SC_DEBUG_SENTINEL
    printf("blocks still allocated: %zu\n", sc_sentinel_live_blocks());
#endif
    return 0;
}
