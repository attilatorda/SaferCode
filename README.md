# SaferCode

<p align="center">
  <img src="logo.png" alt="SaferCode logo" width="180" />
</p>

[![CI](https://github.com/attilatorda/SaferCode/actions/workflows/ci.yml/badge.svg)](https://github.com/attilatorda/SaferCode/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/attilatorda/SaferCode)](https://github.com/attilatorda/SaferCode/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

SaferCode is a header-only C11 library that gives C the everyday safety of C++:
strings that know their length, memory that is released on every path, and errors
that are found where they happen. It is plain C on top of `malloc` and `free`, with
no dependencies, for Linux, macOS and Windows.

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
```

<!-- needs: char *greet(const char *name); sc_arena_t arena; -->
```c
char *a = greet("heap");          /* no scope: malloc */
FREE(a);

SC_WITH_ARENA(&arena) {
    char *b = greet("arena");     /* released together with the arena */
}

SC_WITH_STACK(1024) {
    char *c = greet("stack");     /* a stack buffer; no malloc unless it fills up */
}
```

Every block remembers where it came from, so `FREE` is right in any scope, and a
wrong pointer stops the program instead of corrupting the heap. Strings and string
builders follow the same scopes, and grow in place in an arena.

## Text without buffer sizes

```c
sc_view_t list = SC_VIEW("red, green, blue"), color;

SC_WITH_STACK(256) {
    while (sc_view_split(&list, SC_VIEW(","), &color)) {
        char *line = sc_cstr_from_view(sc_view_trim(color));
        if (!line || sc_cstr_append(&line, " paint") != 0) break;
        puts(line);
    }
}                                 /* everything is released here */
```

## What is in it

| Instead of | SaferCode has | Header |
|---|---|---|
| `new`/`delete`, `std::pmr` | `ALLOC`, `NEW`, `FREE` with heap, arena and stack scopes | `sc_alloc.h`, `sc_arena.h` |
| destructors | `AUTO_FILE`, `AUTO_FREE_PTR`, `AUTO_CLEANUP`, `SC_SCOPE` | `sc_raii.h` |
| `std::string` | strings with a length that grow | `sc_string.h` |
| `std::string_view`, `std::from_chars` | views: search, split, trim, parse | `sc_view.h` |
| `std::ostringstream` | string builder | `sc_string_builder.h` |
| `std::weak_ptr` | pointers that become `NULL` | `sc_reftracker.h` |
| `std::ifstream` | files in memory, memory-mapped, saved crash-safely | `sc_memfile.h`, `sc_file.h` |
| `.at()` on bytes | bounds-checked binary reader | `sc_reader.h` |
| a debug heap | guard bytes, double-free and leak detection | `sc_sentinel.h` |
| | logging to console, file, TCP and HTTP | `sc_log.h` |

## Compared with plain C

[`compare/`](compare) makes the same 15 mistakes in plain C and with SaferCode, and
records what really happens:

| | Plain C | SaferCode, debug build | SaferCode, release build |
|---|---:|---:|---:|
| Handled, or stopped with a message | 0 | 12 | 11 |
| Crashed | 3 | 0 | 0 |
| Not noticed | 12 | 3 | 4 |

What it does not notice: reading outside a block, writing far outside one, and
using memory after it was freed. AddressSanitizer finds those, so use it in your
tests as well.

[`benchmarks/`](benchmarks) measures the price. An arena builds and frees a list 9
times faster than `malloc`; heap allocation, string building and number parsing
take the same time as by hand; bounds-checked reading takes twice as long as
unchecked. The full tables are in
[the wiki pages](docs/wiki/Compared-With-Plain-C.md).

## Install

Copy the [`include/`](include) folder into your project, or use CMake:

```cmake
include(FetchContent)
FetchContent_Declare(SaferCode
    GIT_REPOSITORY https://github.com/attilatorda/SaferCode.git
    GIT_TAG        v1.0.0)
FetchContent_MakeAvailable(SaferCode)

target_link_libraries(app PRIVATE SaferCode::safercode)
```

`cmake --install` also sets up `find_package(SaferCode)` and `pkg-config`. See
[Getting started](docs/wiki/Getting-Started.md).

Define `SC_DEBUG_SENTINEL` for the whole program to turn on the memory checks. The
CMake target does it in Debug builds.

## Learn

- [Guides](docs/wiki/Home.md), one for each part of the library
- [Tutorials](tutorials): arenas, clean-up, finding memory errors, a config reader,
  an expression evaluator and an HTTP parser
- [Examples](examples): one small program for each feature
- [Changelog](CHANGELOG.md)

## Build and test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

CI runs the tests with GCC, Clang and MSVC on Linux, macOS and Windows, and with
the address, undefined-behaviour and thread sanitizers. They cover 97% of the lines.

`doxygen docs/Doxyfile` writes the API reference to `build/docs/api/`.

## License

MIT, see [LICENSE](LICENSE).
