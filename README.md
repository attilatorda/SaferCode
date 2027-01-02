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
| `std::vector`, `std::unordered_map` | vectors used like arrays, typed hash maps | `sc_vec.h`, `sc_map.h` |
| `std::shared_ptr`, `std::weak_ptr` | reference counting, weak references, pointers that become `NULL` | `sc_rc.h`, `sc_reftracker.h` |
| `std::optional` | values that may be missing | `sc_optional.h` |
| a pool allocator | fast objects of one size, with double-free checks | `sc_pool.h` |
| `std::ifstream` | files in memory, memory-mapped, saved crash-safely | `sc_memfile.h`, `sc_file.h` |
| `.at()` | checked array access, bounds-checked binary reader | `sc_access.h`, `sc_reader.h` |
| a debug heap | guard bytes, guard pages, double-free and leak reports | `sc_sentinel.h` |
| virtual functions, inheritance, `dynamic_cast` | interfaces, classes, safe casts, components | `sc_iface.h`, `sc_obj.h`, `sc_comp.h` |
| a list of callbacks | signals that listeners can leave at any time, messages that can wait | `sc_signal.h`, `sc_msg.h` |
| `std::thread`, `std::mutex` | threads, locks that notice misuse, queues | `sc_thread.h`, `sc_ringbuf.h` |
| `std::chrono` and other types with a unit | units that cannot be mixed up, exact money | `sc_units.h`, `sc_money.h` in [`companion/`](companion/include) |
| | characters instead of bytes: UTF-8 | `sc_utf8.h` |
| | logging to console, file, network and syslog; JSON, rotation, in the background | `sc_log.h` |
| | a picture of every allocation | `sc_memviz.h` |

## See your memory

Define `SC_MEMVIZ`, and a program can write a page that shows every block: where it
was, how long it lived, and who allocated it. This is an arena that is reset after
each frame:

![Memory in use and a map of all blocks over time](docs/images/memory-map.png)

## Check your code

[`sc_checker`](docs/wiki/Checker.md) finds what the compiler accepts and a test run may
miss: memory that is used before a test for `NULL`, files that an early `return` leaves
open, headers that include each other, structs whose layout changed since the last
release. It needs only Python.

```sh
python tools/sc_checker/sc_check.py src include
```

## Compared with plain C

[`compare/`](compare) makes the same 15 mistakes in plain C and with SaferCode, and
records what really happens:

| | Plain C | Debug build | Debug with guard pages | Release build |
|---|---:|---:|---:|---:|
| Handled, or stopped with a message | 0 | 12 | 11 | 11 |
| Crashed, at the exact line | 0 | 0 | 4 | 0 |
| Crashed somewhere | 4 | 0 | 0 | 0 |
| Not noticed | 11 | 3 | 0 | 4 |

Without guard pages it does not notice reading outside a block, writing far outside
one, and using memory after it was freed. AddressSanitizer finds those, too.

[`benchmarks/`](benchmarks) measures the price. An arena builds and frees a list 9
times faster than `malloc`, and a pool 6 times; heap allocation, hash maps, string
building and number parsing take about as long as by hand; bounds-checked reading
takes twice as long as unchecked. The full tables are in
[the wiki pages](docs/wiki/Compared-With-Plain-C.md).

Is C23 not enough? [Compared with modern C](docs/wiki/Compared-With-Modern-C.md) goes
through each feature, and also says when you do not need it.

## Install

Copy the [`include/`](include) folder into your project, or use CMake:

```cmake
include(FetchContent)
FetchContent_Declare(SaferCode
    GIT_REPOSITORY https://github.com/attilatorda/SaferCode.git
    GIT_TAG        v2.0.1)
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
- [Programs](programs): 14 small tools with unit tests, such as an e-mail parser, a JSON
  checker, a database in one file, and statistics with threads
- [Proofs](proofs/README.md): what has been shown for every possible input, and how
- [Changelog](CHANGELOG.md)

## Build and test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

CI runs the tests with GCC, Clang and MSVC on Linux, macOS and Windows, and with
the address, undefined-behaviour and thread sanitizers. They cover 97% of the lines.

- **Unit tests** for each header.
- **A matrix** of all features: each one inside of, beside and through every other one,
  while one allocation after the other fails. The result is a
  [table in the wiki](docs/wiki/Feature-Matrix.md).
- **Models:** thousands of random operations give the same result as a second, very simple
  implementation. `SC_TEST_SEED=42 ctest --test-dir build -R models` tries others.
- **[Proofs](proofs/README.md):** 63 proofs show that the most important functions are right for
  every possible input, not only for those of a test. The page explains how that works from zero.
- **Static analysis:** clang-tidy, cppcheck and GCC's analyzer look at all headers and programs.
- **The documentation:** all code in it is compiled, and the tables that compare features
  are written by programs.

`doxygen docs/Doxyfile` writes the API reference to `build/api/`.

## License

MIT, see [LICENSE](LICENSE).
