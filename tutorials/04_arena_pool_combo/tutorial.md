# Tutorial: One Arena for Each Lifetime

A server keeps some data for as long as it runs and needs other data only while
it answers one request. Give each kind its own arena.

**Uses:** `sc_arena.h`

## 1. Two arenas

```c
typedef struct {
    sc_arena_t main;     /* until the program ends */
    sc_arena_t pool;     /* until the request is answered */
} AppContext;
```

## 2. Decide for each allocation how long it has to live

```c
Item *item  = sc_arena_alloc(&ctx->main, sizeof(Item));
char *temp1 = sc_arena_strdup(&ctx->pool, "Temporary string 1");
```

Check both for `NULL`, as with `malloc`.

## 3. Reset after every request

```c
sc_arena_reset(&ctx->pool);
```

`temp1` is gone and `item` is still there. The pool keeps its memory, even if it
had to grow, so after a few requests the program stops asking the system for
more.

## 4. Functions that should not know

`process_request` has to know both arenas. A helper function should not have to.
Let it use `ALLOC`, and choose the arena where you call it:

```c
SC_WITH_ARENA(&ctx->pool) { line = format_line(item); }
```

[Tutorial 6](../06_expression_evaluator/tutorial.md) builds on that.

## The one rule

Never store a pointer to short-lived memory in something that lives longer. An
`Item` in `main` must not point to a string in `pool`. If it has to keep the
string, copy it: `sc_arena_strdup(&ctx->main, temp1)`.

## Try it

- Add a third arena that is reset after every item within a request.
- Print `sc_arena_capacity(&ctx.pool)` after each request. When does it stop
  growing?

The complete program is in [`solution.c`](solution.c).
