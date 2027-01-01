# Finding memory errors

## The sentinel

Define `SC_DEBUG_SENTINEL` for the whole program. Every heap block from SaferCode
then has guard bytes on both sides, and every block is registered.

```
[SC PANIC] [SC_SENTINEL] OVERFLOW at block size 22, address 0x55d0c2a4, allocated at names.c:22
```

It finds

- writes just before or just after a block
- freeing something twice, or something that is not a block
- leaks, if you compare `sc_sentinel_live_blocks()` before and after

Guards are checked when a block is freed or resized, when you call
`sc_sentinel_check_all()`, and twice a second if you call `sc_sentinel_start()`.

```c
#include "sc_sentinel.h"

void check_for_leaks(void (*work)(void)) {
    size_t before = sc_sentinel_live_blocks();
    work();
    sc_sentinel_check_all();
    if (sc_sentinel_live_blocks() != before) puts("work() leaks");
}
```

Without `SC_DEBUG_SENTINEL` the same calls do nothing and cost nothing, so you can
leave them in.

**It does not find** reads outside a block, writes that jump over the guards, or
use of memory after it was freed. Use AddressSanitizer for those. Both work
together.

## Without the sentinel

Some checks are always there, also in release builds:

- `FREE` and `REALLOC` recognise pointers that did not come from `ALLOC`, and
  nearly always a second `FREE`.
- Every size calculation is checked for overflow.

## Panics

When SaferCode cannot continue safely, it prints a message and calls `abort()`. You
can install your own handler, for example to write a log entry first:

```c
#include "sc_panic.h"

static void on_panic(const char *message) {
    fprintf(stderr, "fatal: %s\n", message);
    exit(EXIT_FAILURE);
}

void install(void) { sc_set_panic_handler(on_panic); }
```

`SC_PANIC(message)` and `SC_CHECK(condition, message)` do the same for your own
code. `SC_CHECK` is an `assert` that stays active in release builds.

## Pointers to objects that go away

A `sc_reftracker_t` in an object remembers who points to it, and sets those
pointers to `NULL` when the object is destroyed:

```c
#include "sc_reftracker.h"

typedef struct { sc_reftracker_t observers; int health; } enemy_t;

void destroy(enemy_t *enemy) {
    sc_reftracker_clear(&enemy->observers);     /* every registered pointer: NULL */
    sc_reftracker_free(&enemy->observers);
    FREE(enemy);
}

void example(enemy_t *enemy) {
    enemy_t *target = enemy;
    sc_reftracker_add(&enemy->observers, (void**)&target);
    destroy(enemy);
    if (!target) puts("the target is gone");
}
```

Unregister a pointer variable with `sc_reftracker_remove` if it goes out of scope
before the object does.
