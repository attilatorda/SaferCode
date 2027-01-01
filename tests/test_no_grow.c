/* SC_ARENA_NO_GROW is a compile-time choice, so it gets its own program. */
#define SC_ARENA_NO_GROW 1
#include <stdio.h>
#include "sc_arena.h"

static int panics;
static void count(const char *msg) { (void)msg; panics++; }

int main(void) {
    sc_arena_t a;
    sc_set_panic_handler(count);
    if (sc_arena_init(&a, 64) != 0) return 1;
    int fits     = sc_arena_alloc(&a, 64) != NULL && panics == 0;
    int refused  = sc_arena_alloc(&a, 1) == NULL && panics == 1;
    int same_cap = sc_arena_capacity(&a) == 64;
    sc_arena_destroy(&a);
    printf("fits=%d refused=%d same_cap=%d\n", fits, refused, same_cap);
    return fits && refused && same_cap ? 0 : 1;
}
