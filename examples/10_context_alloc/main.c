/*
 * One function, three kinds of memory.
 *
 * join() and greet() use ALLOC instead of malloc. The code that calls them
 * decides where the memory comes from.
 */
#include <stdio.h>
#include <string.h>

#include "sc_arena.h"

static char *join(const char *a, const char *b) {
    size_t n = strlen(a) + strlen(b) + 1;
    char *s = (char*)ALLOC(n);
    if (s) (void)snprintf(s, n, "%s%s", a, b);
    return s;
}

/* Needs a temporary string on the way to its result. The temporary one goes
 * into a small buffer on the stack, the result to wherever the caller wants. */
static char *greet(const char *name) {
    char *result = NULL;
    SC_WITH_STACK(256) {
        char *start = join("Hello, ", name);
        if (!start) break;
        size_t n = strlen(start) + 2;
        result = (char*)ALLOC_OUTER(n);
        if (result) (void)snprintf(result, n, "%s!", start);
    }
    return result;
}

int main(void) {
    /* 1. No scope: the heap, as with malloc. */
    char *on_heap = greet("heap");
    if (!on_heap) return 1;
    puts(on_heap);
    FREE(on_heap);

    /* 2. An arena: many allocations, one clean-up. */
    sc_arena_t arena;
    if (sc_arena_init(&arena, 1024) != 0) return 1;
    SC_WITH_ARENA(&arena) {
        for (int i = 0; i < 3; i++) {
            char number[16];
            (void)snprintf(number, sizeof number, "arena %d", i);
            char *in_arena = greet(number);
            if (in_arena) puts(in_arena);
        }
    }
    printf("The arena holds %u bytes\n", (unsigned)sc_arena_used(&arena));
    sc_arena_destroy(&arena);

    /* 3. The stack: no malloc, and gone after the closing brace. */
    SC_WITH_STACK(512) {
        char *on_stack = greet("stack");
        if (on_stack) puts(on_stack);
    }
    return 0;
}
