# SaferCode

<p align="center">
  <img src="logo.png" alt="SaferCode logo" width="180" />
</p>

SaferCode is a header-only C library focused on practical memory-safety building blocks for real-world projects.

> ⚠️ **Experimental status**
> This project is currently experimental. APIs and behavior may change between minor releases.

## Write `ALLOC` once, choose the memory later

In C, a function that returns new memory has to pick where it comes from. With
SaferCode it writes `ALLOC`, and the code that calls it decides:

```c
#include "sc_arena.h"

char *greet(const char *name) {
    size_t n = strlen(name) + 8;
    char *s = ALLOC(n);
    if (s) snprintf(s, n, "Hello, %s", name);
    return s;
}

char *a = greet("heap");          /* no scope: malloc */
FREE(a);

SC_WITH_ARENA(&arena) {
    char *b = greet("arena");     /* freed together with the arena */
}

SC_WITH_STACK(1024) {
    char *c = greet("stack");     /* a stack buffer; no malloc unless it fills up */
}
```

`ALLOC`, `CALLOC`, `REALLOC` and `FREE` work like their C counterparts. Every
block remembers where it came from, so `FREE` is correct in any scope, and
freeing a wrong pointer stops the program instead of corrupting the heap.
Strings and the string builder follow the same scopes.

See [`examples/10_context_alloc`](examples/10_context_alloc).

## What it includes

- **Context-aware allocation** (`sc_alloc.h`): heap, arena or stack, chosen by the caller
- **Sentinel allocator** (`sc_sentinel.h`) for debug-time overflow/underflow detection
- **RAII-style cleanup helpers** (`sc_raii.h`) with safe allocation macros
- **Arena allocator** (`sc_arena.h`) for fast linear allocation patterns
- **Length-prefixed strings** (`sc_string.h`)
- **String views** (`sc_view.h`): search, split, trim and parse text without copying it
- **Mutable string builder** (`sc_string_builder.h`)
- **Cross-platform logging** (`sc_log.h`) with console, file, TCP, HTTP (REST-style), and fallback targets
- **Reference tracker** (`sc_reftracker.h`) to null tracked pointers on object teardown
- **Panic helper** (`sc_panic.h`)
- **Memory files** (`sc_memfile.h`): one file interface for in-memory, write-back, memory-mapped and ordinary files
- **Crash-safe file operations** (`sc_file.h`): atomic save, sync, and a lock between processes
- **Bounds-checked binary reader** (`sc_reader.h`)
- **Version helpers** (`sc_version.h`)

## Build and test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## API docs (Doxygen)

```sh
doxygen docs/Doxyfile
```

Generated HTML output is written to `build/docs/api/`.

## License

MIT — see [LICENSE](LICENSE).
