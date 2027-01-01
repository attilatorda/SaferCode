# Tutorial: Find Memory Errors With the Sentinel

Let the program tell you which allocation was overrun, and where it was made.

**Uses:** `sc_sentinel.h`, `sc_alloc.h`

## 1. A bug that seems to work

```c
char *copy = ALLOC(strlen(name));      /* forgot the + 1 */
strcpy(copy, name);
```

This writes one byte too many. Usually nothing happens, until the day it breaks
something unrelated.

## 2. Turn the sentinel on

Define `SC_DEBUG_SENTINEL` for the whole program. With CMake, debug builds do it
for you; otherwise pass `-DSC_DEBUG_SENTINEL` for every `.c` file. No other change
is needed.

Every block now has guard bytes on both sides:

```
[ 16 guard bytes ][ your data ][ 16 guard bytes ]
```

They are checked when the block is freed or resized. The message names the line
that allocated it:

```
[SC_SENTINEL] OVERFLOW at block size 6, address 0000021f, allocated at solution.c:22
```

## 3. Check earlier

The guards say *that* something went wrong, not *when*. Narrow it down with
checks between the suspects:

```c
load_names();
sc_sentinel_check_all();               /* still fine? */
sort_names();
sc_sentinel_check_all();
```

`sc_sentinel_start()` does the same twice a second, in the background.

## 4. Stop or continue

By default a problem ends the program at once, so a debugger shows the place.
`sc_sentinel_set_mode(SC_SENTINEL_REPORT)` prints the message and goes on. The
solution uses that to show three bugs in one run.

## 5. Find leaks

`sc_sentinel_live_blocks()` is the number of blocks that were not freed. Compare
it before and after a piece of work. `sc_sentinel_report_leaks()` prints a list of
them, with the line that allocated each.

## What it cannot see

- reading outside a block
- a write that jumps over the guard bytes
- using memory after it was freed

Define `SC_SENTINEL_GUARD_PAGES` as well, and the program crashes at the very line
that does one of these. Or use the compiler's AddressSanitizer
(`-fsanitize=address`), which finds even more but does not exist for MinGW.

## Try it

- Delete the call to `sc_sentinel_set_mode`. How does the program end?
- Write to `copy[40]` instead. Is it found?

The complete program is in [`solution.c`](solution.c).
