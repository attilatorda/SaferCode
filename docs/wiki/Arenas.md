# Arenas

An arena hands out pieces of large blocks and releases all of them at once. Use
one when many allocations end together: a parsed file, one request, one frame.

<!-- needs: typedef struct { int x; } point_t; -->
```c
sc_arena_t arena;
if (sc_arena_init(&arena, 4096) != 0) return;

point_t *p    = SC_ARENA_NEW(&arena, point_t);
int     *list = SC_ARENA_NEW_ARRAY(&arena, int, 100);
char    *name = sc_arena_strdup(&arena, "origin");
if (!p || !list || !name) puts("out of memory");

sc_arena_reset(&arena);      /* forget everything, keep the memory */
sc_arena_destroy(&arena);    /* give the memory back */
```

To let existing functions allocate from it, use
[`SC_WITH_ARENA`](Context-Aware-Allocation).

## Three kinds

| | Memory | When it is full |
|---|---|---|
| `sc_arena_init(&a, capacity)` | heap | adds a block |
| `sc_arena_init_fixed(&a, buffer, size)` | your buffer | returns `NULL` |
| `sc_arena_init_hybrid(&a, buffer, size)` | your buffer first, if it is not `NULL` | continues on the heap |

A growing arena never moves what it has handed out, so pointers into it stay valid
until you reset or destroy it.

## Resizing

The newest block in an arena grows in place. Others are copied to a new place, and
the old one is reclaimed with the arena.

- For blocks from `ALLOC`, use `REALLOC`.
- For memory from `sc_arena_alloc`, use `sc_arena_realloc(&arena, p, old, new)`.
- `sc_string_append`, `sc_cstr_append` and the string builder do it for you.

## Details

- Memory is aligned for every basic type. `sc_arena_alloc_aligned` gives you more.
- A size of 0, an overflowing size and running out of memory all return `NULL`.
- `sc_arena_used`, `sc_arena_remaining` and `sc_arena_capacity` report the state.
- An arena belongs to one thread at a time. Give each thread its own.
- `AUTO_ARENA sc_arena_t arena;` destroys it at the end of the scope, with GCC and
  Clang.
- The [sentinel](Finding-Memory-Errors) guards the blocks of an arena, not each
  piece in them.
