# Automatic clean-up

## GCC and Clang

Put a macro in front of a variable, and its resource is released when the variable
goes out of scope, on every path:

```c
#include "sc_raii.h"

int first_line(const char *path, char *out, int size) {
    AUTO_FILE FILE *f = fopen(path, "r");
    if (!f) return -1;
    AUTO_FREE_PTR char *line = ALLOC(1024);
    if (!line || !fgets(line, 1024, f)) return -1;
    snprintf(out, (size_t)size, "%s", line);
    return 0;
}
```

| Macro | Releases |
|---|---|
| `AUTO_FREE_PTR` | memory from `ALLOC`, `NEW` or a SaferCode string |
| `SC_AUTO_FREE` | memory from `SC_ALLOC` |
| `AUTO_FILE` | a `FILE*` |
| `AUTO_FD`, `AUTO_DIR` | a file descriptor or `DIR*` (Linux and macOS) |
| `AUTO_ARENA` | an arena |
| `AUTO_STRING_BUILDER` | a string builder |
| `AUTO_CLEANUP(func)` | anything: calls `func(&variable)` |

Variables are released in reverse order. Always give a pointer a value when you
declare it. To keep a resource, set the variable to `NULL` before the end.

## Every compiler

With MSVC the `AUTO_` macros do not compile. `SC_SCOPE` works everywhere:

```c
#include "sc_raii.h"

int work(void) {
    int   result = -1;
    char *buffer = NULL;
    SC_SCOPE {
        buffer = ALLOC(64);
        if (!buffer) SC_LEAVE;          /* goes to SC_FINALLY */
        strcpy(buffer, "done");
        result = 0;
    } SC_FINALLY {
        FREE(buffer);
    }
    return result;
}
```

Leave the block with `SC_LEAVE`, not with `return`.

## Typed allocation

| | On failure |
|---|---|
| `NEW(type)`, `NEW_ZERO(type)` | `NULL` |
| `NEW_ARRAY(type, count)`, `NEW_ZERO_ARRAY(type, count)` | `NULL` |
| `RESIZE_ARRAY(type, ptr, count)` | `NULL`, and the old array is still valid |
| `SAFE_NEW(type)`, `SAFE_NEW_ARRAY(type, count)`, ... | stops the program |
| `FREE_PTR(ptr)` | frees and sets the variable to `NULL` |

They check `count * sizeof(type)` for overflow and use the
[current scope](Context-Aware-Allocation).
