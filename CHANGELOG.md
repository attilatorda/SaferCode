# Changelog

All notable changes to SaferCode are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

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
