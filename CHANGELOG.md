# Changelog

All notable changes to SaferCode are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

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
