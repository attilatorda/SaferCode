# Finding memory errors

## The sentinel

Define `SC_DEBUG_SENTINEL` for the whole program. Every heap block from SaferCode
then has guard bytes on both sides, and every block is registered.

```
[SC PANIC] [SC_SENTINEL] OVERFLOW at block size 6, address 0x55d0c2a4, allocated at names.c:22
```

It finds

- writes just before or just after a block
- freeing something twice, or something that is not a block
- leaks, with the line that allocated each block

Guards are checked when a block is freed or resized, when you call
`sc_sentinel_check_all()`, and twice a second if you call `sc_sentinel_start()`.

```c
#include "sc_alloc.h"

int main(void) {
    sc_sentinel_report_leaks_at_exit();
    char *p = ALLOC(100);
    if (p) p[0] = '\0';
    return 0;               /* LEAK of 100 bytes, allocated at ... */
}
```

`sc_sentinel_live_blocks()` tells how many blocks there are, to compare before and
after a piece of work.

Without `SC_DEBUG_SENTINEL` the same calls do nothing and cost nothing, so you can
leave them in.

**It does not find** reads outside a block, writes that jump over the guards, or
use of memory after it was freed. There are two ways to find those: guard pages, or
the compiler's AddressSanitizer. Both work together with the sentinel.

None of them looks inside an arena or a pool, which is a single block for them. Using an object
after `sc_arena_reset` or `sc_pool_free` is not noticed. To look for such a bug, put
`SC_WITH_HEAP()` around the code that uses `ALLOC`: then every object is a block of its own.

## Guard pages

Define `SC_SENTINEL_GUARD_PAGES` as well. Every block then gets memory pages of its
own, with a page behind it that nobody may touch. Reading or writing behind the
block, or anywhere in it after it was freed, crashes at the line that does it. Run
the program in a debugger to see where.

This needs no support from the compiler, so it also works with MinGW. It takes at
least 8 KB per block and is slow, so use it to hunt a bug.

Blocks start at a multiple of 16 bytes. If the size is not one, up to 15 bytes
behind the block are still readable; writes to them are found when you free it.

## A picture of all memory

`sc_memviz.h` records every allocation and writes a page that you open in a browser.
It shows how much memory was in use, where each block was, how long it lived, and
which lines of the program allocated how much:

![Memory map of an arena that is reset after each frame](https://raw.githubusercontent.com/attilatorda/SaferCode/main/docs/images/memory-map.png)

```c
#include "sc_alloc.h"
#include "sc_memviz.h"

int main(void) {
    sc_memviz_start(100000);                 /* remember this many events */
    FREE(ALLOC(100));
    sc_memviz_write_html("memory.html");     /* or sc_memviz_write_csv() */
    sc_memviz_close();
    return 0;
}
```

Define `SC_MEMVIZ` for the whole program. Without it these functions do nothing and
cost nothing. Give arenas and pools a name with `sc_memviz_name(&arena, "level")`.

## More options

Define these for the whole program:

| | Default | |
|---|---|---|
| `SC_SENTINEL_STACK_DEPTH` | 0 | remember this many calls for each block and print them in reports |
| `SC_SENTINEL_MIN_BYTES`, `SC_SENTINEL_MAX_BYTES` | no limit | no guards for blocks outside these sizes |
| `SC_SENTINEL_SIZE` | 16 | guard bytes on each side |
| `SC_SENTINEL_CHECK_INTERVAL_MS` | 500 | how often the background thread checks |
| `SC_SENTINEL_QUARANTINE` | 256 | how many freed blocks guard pages keep untouchable |

## Without the sentinel

Some checks are always there, also in release builds:

- Vectors, pools and the macros in `sc_access.h` check every index or pointer.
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

`SC_PANIC(message)` does the same for your own code.

## Assertions

```c
#include "sc_panic.h"

typedef struct { size_t count; int *items; } list_t;

/* Called millions of times: checked while you develop, free of charge in a release. */
static inline int list_get(const list_t *l, size_t i) {
    SC_ASSERT(i < l->count, "index out of bounds");
    return l->items[i];
}

/* A wrong number here would destroy data: always checked. */
void list_cut(list_t *l, size_t count) {
    SC_CHECK(count <= l->count, "a list cannot be cut to a larger size");
    l->count = count;
}
```

If the condition is false, both panic with the message, the condition, the file and the line.
Which one is right depends on who can cause the problem, and on what happens then:

| | Use | In a release build |
|---|---|---|
| Only a mistake in the program itself can cause it, and the place is too slow with a check | `SC_ASSERT` | gone |
| Only a mistake or damaged memory can cause it, and going on would lose data or write to the wrong place | `SC_CHECK` | stays |
| Anything else can cause it: a user, a file, the network, a full disk, no more memory | neither: return an error | |

`SC_ASSERT` follows `NDEBUG`, like C's own `assert`. To decide yourself, define
`SC_ASSERT_ENABLED` as `1` or `0` before the first SaferCode header, or for the whole program
with `-DSC_ASSERT_ENABLED=1`. That is how you test a release build with its assertions.

Without assertions, the machine code is the same as if the line was not there, and the
condition is not evaluated. So it must not change anything: `SC_ASSERT(next(&it), "...")` would
skip an element only in debug builds. Unlike with `assert`, the compiler still reads the
condition. If you rename a variable, you see the error in every build, and a variable that only
an assertion uses causes no warning.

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
