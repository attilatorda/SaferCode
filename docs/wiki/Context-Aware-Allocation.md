# One ALLOC for every kind of memory

A C function that returns new memory has to decide where it comes from. If it
calls `malloc`, the caller cannot use an arena. If it takes an arena, everybody
needs one. Libraries end up with two versions of each function.

With SaferCode the function writes `ALLOC`, and its caller decides:

```c
#include "sc_arena.h"

char *greet(const char *name) {
    size_t n = strlen(name) + 8;
    char *s = ALLOC(n);
    if (s) snprintf(s, n, "Hello, %s", name);
    return s;
}
```

<!-- needs: char *greet(const char *name); sc_arena_t arena; -->
```c
char *a = greet("heap");            /* no scope: malloc */
FREE(a);

SC_WITH_ARENA(&arena) {
    char *b = greet("arena");       /* released together with the arena */
    puts(b);
}

SC_WITH_STACK(1024) {
    char *c = greet("stack");       /* a buffer on the stack */
    puts(c);
}
```

The choice applies to every function called from inside the block, however deep.

## Which memory?

| Scope | Memory | Released |
|---|---|---|
| none | heap | by `FREE` |
| `SC_WITH_ARENA(&arena)` | the arena | when the arena is reset or destroyed |
| `SC_WITH_STACK(bytes)` | a stack buffer, then the heap if it is full | at the end of the block |
| `SC_WITH_POOL(&pool)` | a [pool](Containers), if the block fits | by `FREE` |
| `SC_WITH_HEAP()` | heap, even inside other scopes | by `FREE` |
| `SC_WITH_ALLOCATOR(&mine)` | your own allocator | up to you |

Without a scope `ALLOC` uses the heap, not the stack: memory from a function's
own stack would be gone when it returns.

## The macros

| | Like | Different |
|---|---|---|
| `ALLOC(size)` | `malloc` | |
| `CALLOC(count, size)` | `calloc` | |
| `REALLOC(ptr, size)` | `realloc` | grows in place if it is the newest block of an arena |
| `FREE(ptr)` | `free` | finds out where the block came from |
| `NEW(type)`, `NEW_ARRAY(type, count)` | `malloc(count * sizeof(type))` | checked for overflow, typed result |
| `ALLOC_OUTER(size)` | | uses the scope around the current one |

Each block has 16 bytes in front of it that say where it came from. `FREE` is
therefore right in any scope, and it stops the program if the pointer did not come
from `ALLOC`.

Strings, string builders and everything else in SaferCode that returns new memory
use the same scopes. Release these strings with `FREE`.

## Returning something from a scope

Use the stack for intermediate steps and `ALLOC_OUTER` for the result:

```c
#include "sc_arena.h"

char *full_path(const char *dir, const char *name) {
    char *result = NULL;
    SC_WITH_STACK(512) {
        char *path = sc_cstr_concat(dir, "/");
        if (!path || sc_cstr_append(&path, name) != 0) break;
        result = ALLOC_OUTER(strlen(path) + 1);
        if (result) strcpy(result, path);
    }
    return result;
}
```

## Rules

1. Do not use memory from a scope after the scope has ended.
2. Leave a scope with `break` or by reaching its end. `return` also works with GCC
   and Clang, but with MSVC the scope would stay active.
3. Memory that your code keeps between calls must not depend on the caller's
   scope. Allocate it inside `SC_WITH_HEAP()` or from your own arena.
4. Pair `ALLOC` with `FREE`. `SC_ALLOC` and `SC_FREE` are a separate, lower level:
   always the heap, and exactly `malloc` and `free` in release builds.

Every thread has its own scopes and starts without one.

## If the names are taken

Define `SC_NO_SHORT_NAMES` and use `SC_CTX_ALLOC`, `SC_CTX_CALLOC`,
`SC_CTX_REALLOC`, `SC_CTX_FREE` and `SC_CTX_ALLOC_OUTER`.

## Your own allocator

```c
#include "sc_alloc.h"

typedef struct { sc_allocator_t base; size_t allocated; } counting_t;

static void *counting_alloc(sc_allocator_t *self, size_t size, int zero, const char *file, int line) {
    (void)file; (void)line;
    ((counting_t*)self)->allocated += size;
    return zero ? calloc(1, size) : malloc(size);
}
static void *counting_resize(sc_allocator_t *self, void *block, size_t old_size, size_t new_size,
                             const char *file, int line) {
    (void)file; (void)line;
    ((counting_t*)self)->allocated += new_size - old_size;
    return realloc(block, new_size);
}
static void counting_release(sc_allocator_t *self, void *block, size_t size, const char *file, int line) {
    (void)file; (void)line;
    ((counting_t*)self)->allocated -= size;
    free(block);
}
static const sc_allocator_ops_t counting_ops = { counting_alloc, counting_resize, counting_release };

void example(void) {
    counting_t counter = { { &counting_ops }, 0 };
    SC_WITH_ALLOCATOR(&counter.base) {
        char *p = ALLOC(100);
        FREE(p);
    }
}
```
