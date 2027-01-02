# Changelog

All notable changes to SaferCode are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- **Programs:** [14 small tools](https://github.com/attilatorda/SaferCode/tree/main/programs)
  that show how the features work together: an e-mail parser, a JSON checker, a to-do list, a
  word counter, a bill splitter, statistics of a web server, a key-value database, a reader for
  the size of pictures, a mail merge, a diff, a smart home, a maze solver, a Markdown converter
  and a file compressor. Each one has unit tests, which also let memory run out at every
  place, and a page with real output that shows how it works.
- **Proofs:** 63 proofs show for every possible input that important parts of the library do what
  they promise, with the model checker CBMC: sizes, `ALLOC` and `FREE`, arenas, pools, vectors, strings, UTF-8, text,
  the map, shared objects, queues between threads, binary data and money. 150 planted bugs show
  that the proofs notice mistakes. [How it works, and every proof in
  detail](https://github.com/attilatorda/SaferCode/blob/main/proofs/README.md)
- **Static analysis:** clang-tidy, cppcheck and GCC's analyzer check all headers, examples,
  tutorials and programs, with `tools/static_analysis.py` and in CI.
- `SC_ASSERT(condition, message)`: like `SC_CHECK`, but only while you develop. With `NDEBUG` it
  leaves no code behind, and the condition is not evaluated. `SC_ASSERT_ENABLED` decides without
  `NDEBUG`. [When to use which](https://github.com/attilatorda/SaferCode/wiki/Finding-Memory-Errors#assertions)
- `sc_thread_start_no_signals`: starts a thread that does not get the signals of the program, such
  as Ctrl+C. For libraries that start threads of their own.

### Fixed
- The second `FREE` of a block was not noticed if the block was at one of about 65,536 addresses
  and its memory could still be read, for example in an arena. A proof found this.
- `sc_cpu_count` counted all cores of the computer. Now it counts those that the program may use,
  which can be fewer, for example in a container or with `taskset`.
- On Linux and macOS, the program's signal handlers could run in the background threads of
  `sc_log.h` and of the sentinel.

## [2.0.1] - 2027-01-02

New tests for how the features work together, and corrections of what they and a review of
all headers found.

### Added
- **Tests:** a matrix of all 31 features. Each one runs inside of, beside and through every
  other one, in every kind of memory, and while one allocation after the other fails. The
  result is a new wiki page, [Feature matrix](https://github.com/attilatorda/SaferCode/wiki/Feature-Matrix), which also
  lists the rules to follow.
- **Tests:** strings, containers, allocators, files, UTF-8 and money are compared with
  simple models in thousands of random operations.
- **Tests:** CI also builds and tests for 32-bit Windows.
- **Wiki:** [Compared with modern C](https://github.com/attilatorda/SaferCode/wiki/Compared-With-Modern-C) says for each
  feature what C23 has, what is missing, and when C is enough. A program checks the claims.

### Fixed
- **If several threads or programs saved the same file at the same time**, `sc_file_save` and
  everything that uses it could write a mixture of both, or a part of one. Now they take
  turns. While a file is saved, its content can no longer be read with wider permissions
  than the file has, and a read-only file can be saved again after a crash.
- `SC_VEC_PUSH(v, SC_VEC_LEN(v))` stored the new length instead of the old one with GCC.
  The order was not defined, also for `SC_VEC_LAST`.
- `sc_view_to_f64` accepted `1e999` as infinity, although it promises to refuse numbers that
  are out of range.
- The data of posted messages was not aligned as memory from `malloc` is, which SSE vectors
  need.
- With `SC_LOG_HTTP`, every message waited for a server that does not answer. Now the
  fallback is used for 5 seconds before the next attempt, as for the other targets.
- A string builder with more than 4 GB of text gave a string that was cut. Now it reports an
  error, as it should. It also does so after `sc_sb_append_printf` with `NULL` as the format.
- **`sc_view_to_f64` refused `1.5`** after `setlocale` for a language that writes `1,5`, such
  as German. A point now works in every locale.
- `sc_sentinel_stop` could wait forever if another thread started the checker at the same
  moment, and with Windows also if a panic handler called it from the checker itself.
- A component whose destructor added more components to the same object could make
  `sc_rc_release` use freed memory. Now `SC_ADD_COMPONENT` returns -1 there.
- `sc_file_save` replaced a symbolic link if the file that it leads to did not exist yet. Now
  it creates that file.
- A hybrid arena with `NULL` as its buffer had no memory at all. It uses the heap now.
- `sc_reftracker_dump` read the tracker without its lock.
- The page of `sc_memviz_write_html` listed a line of a header once for each source file that
  uses it, and its curve was broken if a heap or arena had only blocks of 0 bytes.
- **sc_checker:** `abi-break` stopped with an error if a header includes another one from a
  different folder.
- `SC_VEC_INSERT(v, 0, v[2])` inserted the wrong element. A value from the same vector was
  read after the others had moved.
- `SC_VEC_FOREACH` did not compile without warnings, or not at all, if the elements are
  pointers, as in `SC_VEC_FOREACH(char *, name, names)`.
- Appending a part of a string builder's own text to it, with `sc_sb_append` or
  `sc_sb_append_view`, read freed memory if the builder had to grow.
- `sc_memfile_write` read freed memory if the data was a part of the same file in memory and
  the file had to grow.
- The comment of `sc_view_split` was wrong about an empty text. It gives one empty part.

## [2.0.0] - 2027-01-01

A checker for your code, types for money and units, and the end of the old log names.

### Added
- `tools/sc_checker` works. It has 21 rules, among them memory that is used before a
  test for `NULL`, files that an early `return` leaves open, headers that include each
  other, and structs whose layout changed since the last release. It writes text, JSON
  or SARIF, and needs only Python.
- A companion library, `SaferCode::types` in CMake:
  - `sc_money.h`: exact amounts of money. Overflow and mixed currencies are found, and
    rounding is always your choice.
  - `sc_units.h`: numbers with a unit. Mixing two units does not compile.
- **Log:** `SC_LOG_STDERR` writes to standard error, for programs that print their
  results on standard output.

### Removed
- **The log names without `sc_`**, which were deprecated in 0.10.0. They were in the way
  of `<syslog.h>`. Put `sc_` or `SC_` in front: `log_init` is `sc_log_init`, and
  `LOG_INFO` is `SC_LOG_INFO`. Nothing else in the library changed its name.

### Fixed
- The memory recorder forgot a block when `SC_REALLOC` could not make it larger.

## [1.3.0] - 2027-01-01

Objects: interfaces, classes, signals, messages and components.

### Added
- `sc_iface.h`: interfaces. Call a function without knowing the type behind it, with
  arguments that the compiler checks. A missing function stops the program with a
  message instead of calling `NULL`.
- `sc_obj.h`: classes with single inheritance, constructors, destructors, inherited
  interfaces, `SC_ISA` and `SC_CAST`. Objects are counted references.
- `sc_signal.h`: typed signals without allocations. Listeners may connect and
  disconnect while the signal is being emitted.
- `sc_msg.h`: messages that an object may or may not understand, sent now or posted
  to a queue for another thread.
- `sc_comp.h`: components that are added to single objects.

## [1.2.0] - 2027-01-01

Threads, UTF-8, a better log, and a picture of your memory.

### Added
- `sc_thread.h`: threads, mutexes, conditions, atomic numbers and one-time set-up for
  Windows, Linux and macOS. Locking twice, or unlocking what another thread holds,
  stops the program instead of hanging it. `SC_WITH_LOCK` always unlocks.
- `sc_ringbuf.h`: `sc_queue_t` hands items between any number of threads, and
  `sc_ringbuf_t` between two without a lock.
- `sc_memviz.h`: with `SC_MEMVIZ`, records every allocation and writes a page with
  the memory in use, a map of all blocks, and the lines that allocated them. Or CSV.
- `sc_utf8.h`: count, cut, check and repair UTF-8 text, and convert it to UTF-16 and
  back. `sc_sb_append_codepoint` for string builders.
- **Log:** `sc_log_start_async` writes messages in a background thread.
- **Log:** JSON lines (`sc_log_set_format`), file rotation (`sc_log_set_rotation`),
  and syslog, local or over the network (`SC_LOG_SYSLOG`).

### Changed
- If memory runs out while a long message is logged, 1,023 characters of the message
  are kept. The time stamp no longer counts.
- A log file that could not be opened again is tried again with the next message.

### Fixed
- With MinGW, including `<stdio.h>` before SaferCode caused warnings about `%zu`.
- `SC_REQUIRE_VERSION` also works for a header whose name is defined as a macro.

## [1.1.0] - 2027-01-01

Containers, shared objects, and a sentinel that misses less.

### Added
- `sc_vec.h`: a growing array of any type that is used like an ordinary pointer.
- `sc_map.h`: typed hash maps that keep their entries in order, with text or
  anything else as the key.
- `sc_pool.h`: objects of one size, allocated and freed in a few nanoseconds. Wrong
  and double frees are found in release builds, too. `SC_WITH_POOL` makes `ALLOC`
  use a pool.
- `sc_rc.h`: thread-safe reference counting with destructors and weak references.
- `sc_optional.h`: values that may be missing.
- `sc_access.h`: `GETS`, `WRITES` and `SC_AT` check an index, `GETM` and `WRITEM`
  wrap it around.
- **Sentinel:** guard pages (`SC_SENTINEL_GUARD_PAGES`). Reading or writing behind a
  block, or using it after it was freed, crashes at the line that does it.
- **Sentinel:** `sc_sentinel_report_leaks` and `sc_sentinel_report_leaks_at_exit`
  list the blocks that were not freed.
- **Sentinel:** stack traces (`SC_SENTINEL_STACK_DEPTH`) and size limits
  (`SC_SENTINEL_MIN_BYTES`, `SC_SENTINEL_MAX_BYTES`).

### Changed
- Sentinel reports and `sc_sentinel_live_bytes` leave out the 16 bytes that `ALLOC`
  adds to a block.

### Fixed
- The comparison with plain C failed about once in 256 runs: it "damaged" a byte
  with the value that the byte already had.

## [1.0.0] - 2027-01-01

The first stable release. From now on, nothing that works with 1.0 breaks before
2.0. Versions 0.11.0 to 0.13.1 had no release of their own, so their changes are
listed below.

### Added
- **Installation:** `cmake --install`, `find_package(SaferCode)`, `pkg-config`, and
  the CMake target `SaferCode::safercode`.
- **Comparison with plain C:** `compare/` makes 15 mistakes both ways and records
  what happens, including what SaferCode misses.
- **Benchmarks:** `benchmarks/` measures twelve tasks against handwritten C,
  including those where SaferCode is slower.
- **Guides:** `docs/wiki` covers each part of the library. Every C snippet in it is
  compiled by the tests.
- CMake presets for debug, release and coverage builds.
- `SC_VERSION_STRING`.

### Changed
- **The sentinel follows the build type.** The CMake option `SC_DEBUG_SENTINEL` is
  now `AUTO`: on in Debug builds, off in others. It used to be on in all of them.
  Set it to `ON` or `OFF` to choose yourself.
- The string builder is about a quarter faster when it appends short pieces.
- All seven tutorials are rewritten, with solutions that use the library.
- The API reference made by Doxygen now contains the functions and their
  descriptions.
- `tools/sc_checker` says that its checks do not exist yet. It used to report
  `PASS`.

### Tested
- The tests cover 97% of the lines in the headers. CI fails below 95%.
- All examples and tutorials run as tests, and a small project is built against an
  installed copy in every way described in the guide.

## [0.13.1] - 2027-01-01

### Fixed
- Optimised builds with GCC 12 or later no longer get wrong warnings about
  dangling pointers and sizes from `SC_WITH_ARENA`, `SC_WITH_STACK`,
  `sc_view_replace` and `sc_view_line`.
- CMake notices a new version number in an existing build directory.

## [0.13.0] - 2027-01-01

String views: search, split, trim and parse text without copying it, as with
`std::string_view` in C++.

### Added
- `sc_view.h`: views of C strings, `SC_String`s and any part of them.
  - comparing, `sc_view_find`, `sc_view_rfind`, `sc_view_slice`, `sc_view_trim`
  - `sc_view_split` and `sc_view_line`, which are made for loops
  - `sc_view_to_i64`, `sc_view_to_u64` and `sc_view_to_f64`, which reject
    anything that is not exactly one number in range
  - `sc_view_replace`, `sc_view_upper`, `sc_view_lower`, `sc_string_from_view`
    and `sc_cstr_from_view`, which return new strings in the active scope
- `sc_sb_append_view`.

### Fixed
- The headers compile on Linux in strict mode (`-std=c11`).
- `SC_VERSION` and `SC_MAKE_VERSION` can be used in `#if`.

## [0.12.0] - 2027-01-01

Files that survive a crash, and text that grows inside an arena. Much of this was
first written for the HashDB database and now lives here.

### Added
- **Memfile:** `SC_MEMFILE_MAPPED`, a read-only, memory-mapped mode that opens a
  file of any size at once. The file can be replaced while it is mapped.
- **Memfile:** `sc_memfile_load` (the file must exist), `sc_memfile_map`,
  `sc_memfile_create` (a file that exists only in memory) and
  `sc_memfile_save_as` (write the content to any path, atomically).
- **Memfile:** `sc_memfile_sync`, `sc_memfile_truncate`, `sc_memfile_reserve`,
  `sc_memfile_printf`, `sc_memfile_gets` and `sc_memfile_is_open`.
- `sc_file.h`: `sc_file_save`, `sc_file_replace`, `sc_file_sync`,
  `sc_file_sync_dir`, `sc_file_truncate`, `sc_file_exists`, `sc_file_size`, and
  `sc_file_lock` for a lock between processes that a crash cannot leave behind.
- `sc_reader.h`: bounds-checked reading of binary data. A wrong length in the
  input can not cause a read past the end.
- **Strings:** `sc_string_concat`, `sc_string_append`, `sc_cstr_concat` and
  `sc_cstr_append`. In an arena the newest string grows in place.
- **String builder:** `sc_sb_append_u8` to `sc_sb_append_u64` for binary data.
- **Arena:** `sc_arena_realloc`, for memory from `sc_arena_alloc`.
- `SC_CHECK(condition, message)`: an assertion that is also active in release
  builds.

### Changed behaviour
- Opening a file that does not exist returns `SC_MEMFILE_OPEN_NOT_FOUND` in
  `SC_MEMFILE_CLASSIC` mode. It used to be `SC_MEMFILE_OPEN_IO_ERROR`.
- `sc_memfile_seek` and `sc_memfile_tell` use `int64_t`, so files over 2 GB work
  on Windows.
- `sc_arena_strdup` returns an `ALLOC` block (16 bytes more), so that the string
  can be resized.

### Fixed
- **Memfile:** on Linux and macOS a saved file could lose its new name in a power
  failure, because the directory was not synced.
- **Memfile:** on Windows, saving waits up to a second if another program, such as
  a virus scanner, has the file open. It used to fail at once.
- Examples and tutorials check every allocation.

## [0.11.0] - 2027-01-01

Write a function once with `ALLOC`; its caller decides whether the memory comes
from the heap, an arena or the stack.

### Added
- `sc_alloc.h` with `ALLOC`, `CALLOC`, `REALLOC`, `FREE` and `ALLOC_OUTER`, which
  use the scope that is active on the current thread.
- `SC_WITH_ARENA`, `SC_WITH_STACK`, `SC_WITH_HEAP` and `SC_WITH_ALLOCATOR` open a
  scope. Scopes nest and apply to every function called from inside them.
- `FREE` works for any block in any scope. Freeing a pointer that did not come
  from `ALLOC` is a panic, also in release builds.
- Custom allocators: put an `sc_allocator_t` at the start of your own struct.
- `sc_arena_init_hybrid`: an arena that starts in your buffer and continues on
  the heap.
- `SC_AUTO_FREE`: scope cleanup for memory from `SC_ALLOC`.
- Example 10, `examples/10_context_alloc`.

### Changed behaviour
- `NEW`, `NEW_ARRAY` and the related macros allocate with `ALLOC`. Release the
  result with `FREE` or `FREE_PTR`, **not** with `SC_FREE`.
- `AUTO_FREE_PTR` and `AUTO_CHARBUF` call `FREE`. Use `SC_AUTO_FREE` for memory
  from `SC_ALLOC`.
- Strings and string builders allocate in the active scope. `sc_string_free` is
  now also correct for strings in an arena.

## [0.10.0] - 2027-01-01

This release fixes memory-safety bugs in the core. Upgrading is recommended for
everyone. The items marked **Changed behaviour** may need attention.

### Fixed
- **Arena:** growing an arena moved its buffer, which left every earlier pointer
  dangling. Arenas now add blocks, and nothing ever moves.
- **Arena:** fixed arenas returned misaligned memory if the caller's buffer was
  not aligned.
- **Sentinel:** on Windows, allocating before `sc_sentinel_start()` crashed.
- **Sentinel, log, panic:** state was duplicated in every `.c` file, so a block
  allocated in one file and freed in another leaked. State is now shared by the
  whole program.
- **Sizes:** `count * size` overflow in `NEW_ARRAY` and related macros, arenas,
  the string builder and memfile returned blocks that were too small. They now
  fail cleanly.
- **String builder:** appending after `sc_sb_finish()` freed an invalid pointer.
- **Strings:** comparing strings with very different lengths could give the
  wrong order.
- **Memfile:** if opening a file failed, a retry could empty it. Unreadable files
  were treated as empty and could be overwritten.
- **Memfile:** write-back is atomic. A crash leaves the old or the new content.
- **Log:** HTTP logging did not work on Windows, a network fallback never
  connected, and HTTP error replies counted as success.
- **Reference tracker:** clearing pointers relied on undefined behaviour that an
  optimiser may remove.

### Added
- Double frees and frees of foreign pointers are detected in sentinel builds, and
  reports name the file and line of the allocation.
- `SC_SCOPE` / `SC_FINALLY` / `SC_LEAVE`: scope cleanup on every compiler.
- `sc_arena_alloc_aligned`, `sc_arena_alloc_array`, `SC_ARENA_NEW`,
  `SC_ARENA_NEW_ARRAY`, `sc_sb_ok`, `sc_string_equal`, `sc_panicf`,
  `sc_memfile_discard`, `sc_size_add`, `sc_size_mul`, and sentinel statistics.
- Logging is thread-safe, supports host names and IPv6, and has timeouts.
- A test suite that checks every test for leaks and simulates failed allocations.

### Changed behaviour
- Sentinel errors panic by default. Use `sc_sentinel_set_mode(SC_SENTINEL_REPORT)`
  for the old print-and-continue behaviour.
- `AUTO_` macros are a compile error on MSVC. They used to do nothing and leak.
- After a failed append, `sc_sb_finish()` returns `NULL` instead of partial text.
- `sc_memfile_close()` keeps the file open if saving fails, so no data is lost.
- The fields of `sc_arena_t` and `sc_string_builder_t` changed.

### Deprecated
- `log_init`, `LOG_INFO` and the other unprefixed logging names, which clash with
  `<syslog.h>`. Use `sc_log_init`, `SC_LOG_INFO` and so on. The old names will be
  removed in 2.0.

## [0.9.2] - 2027-01-01

### Added
- Continuous integration on Linux, macOS and Windows (GCC, Clang, Apple Clang, MSVC, MinGW).
- Examples and tutorials are now built with the project.
- The design document and roadmap, `docs/safercode.html`.

### Changed
- `include/sc_version.h` is the only place the version is defined; CMake reads it from there.
- Tests and examples are only built when SaferCode is the top-level project.
- `SC_DEBUG_SENTINEL` now reaches projects that link the `safercode` target.

### Removed
- Generated API docs, Python bytecode and empty placeholder files from the repository.

## [0.9.1] - 2026-05-15

- Added explicit **experimental status** warning to project documentation.
- Enhanced `sc_log.h` with **HTTP (REST-style) logging** via `LOG_HTTP`.
- Added configurable logging fallback (`log_set_fallback` / `log_clear_fallback`) to support scenarios like network failure -> file logging.

## [0.9.0] - 2026-04-29

First public release.
