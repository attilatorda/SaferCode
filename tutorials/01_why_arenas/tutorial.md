# Tutorial: Why Arenas?

Allocate a hundred things, free them with one call.

**Uses:** `sc_arena.h`

## 1. The usual way

```c
int   *items  = malloc(count * sizeof *items);
char **labels = calloc(count, sizeof *labels);
for (int i = 0; i < count; i++) labels[i] = malloc(32);
```

Every one of these calls can fail, and each needs its own `free`. If the
fiftieth label fails, you have to free forty-nine labels and two arrays, in code
that almost never runs and that nobody has tested. This is where C programs leak.

## 2. With an arena

```c
sc_arena_t arena;
if (sc_arena_init(&arena, 4096) != 0) return;

int   *items  = SC_ARENA_NEW_ARRAY(&arena, int, count);
char **labels = SC_ARENA_NEW_ARRAY(&arena, char*, count);
for (int i = 0; i < count; i++) labels[i] = sc_arena_alloc(&arena, 32);

sc_arena_destroy(&arena);
```

An arena hands out memory from a large block, one piece after the other. There is
nothing to search and no header per piece to maintain, which makes it fast. And
because everything ends together, success and failure share the same clean-up: one
`sc_arena_destroy`.

You still have to check for `NULL`. An arena takes a new block when one is full,
and the system can refuse it.

## 3. Pointers stay valid

A growing arena adds blocks. It never moves what it has already given you, so a
pointer into an arena is good until you reset or destroy the arena.

## 4. Reset or destroy?

- `sc_arena_reset` throws the content away and keeps the memory for the next
  round. Use it inside a loop.
- `sc_arena_destroy` gives the memory back to the system.

## When not to use one

If objects live for different lengths of time, an arena holds on to all of them
until the last one is done. Use `ALLOC` and `FREE` for those.

## Try it

- Start with an arena of 64 bytes. Does the program still work? Print
  `sc_arena_capacity` at the end.
- Write the error handling of the `malloc` version yourself before you look at
  the solution.

The complete program is in [`solution.c`](solution.c). It does the same work both
ways.
