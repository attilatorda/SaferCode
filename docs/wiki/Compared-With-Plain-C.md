# Compared with plain C

This page is about mistakes and speed. For what each feature adds to the language, see
[Compared with modern C](Compared-With-Modern-C).

Both tables come from programs in the repository, so you can repeat them on your
own machine: [`compare/`](https://github.com/attilatorda/SaferCode/tree/main/compare)
and [`benchmarks/`](https://github.com/attilatorda/SaferCode/tree/main/benchmarks).

## The same mistake, twice

Each mistake runs in its own process, once in plain C and once with SaferCode. The
table shows what happened. "Debug" has the
[sentinel](Finding-Memory-Errors), "release" does not.

| Mistake | Plain C | Debug | Debug with guard pages | Release |
|---|---|---|---|---|
| Write 1 byte past the end | **not noticed**: heap damaged | stopped with a message | stopped with a message | **not noticed** |
| Write 1 byte before the start | crashed | stopped with a message | stopped with a message | stopped with a message |
| Free twice | crashed | stopped with a message | crashed at the line | stopped with a message |
| Free twice, using `FREE_PTR` | crashed | handled | handled | handled |
| Free a pointer into a block | crashed | stopped with a message | stopped with a message | stopped with a message |
| `count * size` overflows | **not noticed**: got 16 bytes for 2^60 items | handled | handled | handled |
| Believe a length in a packet | **not noticed**: read 196 bytes past the packet | handled | handled | handled |
| Append to a string that is too small | **not noticed**: overwrote the next variable | handled | handled | handled |
| Parse `12abc` as a number | **not noticed**: "12abc" is 12 | handled | handled | handled |
| Keep a pointer while a container grows | **not noticed**: an older pointer is dangling | handled | handled | handled |
| Return early without freeing | **not noticed**: lost 200 bytes | handled | handled | handled |
| Crash while saving a file | **not noticed**: the old content is lost | handled | handled | handled |
| Write far past the end | **not noticed** | **not noticed** | crashed at the line | **not noticed** |
| Read 1 byte past the end | **not noticed** | **not noticed** | crashed at the line | **not noticed** |
| Write to freed memory | **not noticed** | **not noticed** | crashed at the line | **not noticed** |

Measured with MinGW GCC 13.2 on Windows 10. What plain C does depends on the
system: another C library may notice more or fewer of the first five.

Without guard pages, SaferCode misses the last three rows. The compiler's
AddressSanitizer finds them, too. Use one of the two in your tests.

## Speed

| Task | Plain C | SaferCode | Difference | With the sentinel |
|---|---|---|---|---|
| 1,000 nodes: `malloc`/`free` vs. `NEW` in an arena | 57.1 µs | 6.3 µs | 9.1x faster | 6.3 µs |
| 1,000 nodes: `malloc`/`free` vs. `NEW`/`FREE` on the heap | 58.2 µs | 57.0 µs | same | 203.8 µs |
| 1,000 nodes: `malloc`/`free` vs. a pool | 58.4 µs | 10.3 µs | 5.7x faster | 10.2 µs |
| Push 10,000 numbers: `realloc` vs. `SC_VEC_PUSH` | 6.4 µs | 8.2 µs | 1.3x slower | 11.1 µs |
| Count 4,096 words 4 times: simple hash map vs. `SC_STRMAP` | 920.1 µs | 1.0 ms | same | 1.4 ms |
| 200-byte buffer: `malloc`/`free` vs. `SC_WITH_STACK` | 46 ns | 32 ns | 1.4x faster | 36 ns |
| 200-byte buffer: local array vs. `SC_WITH_STACK` | 4 ns | 32 ns | 7.7x slower | 36 ns |
| Join 3 strings, 100 times: `malloc` vs. `SC_WITH_STACK` | 9.6 µs | 2.7 µs | 3.6x faster | 2.7 µs |
| Build a text from 10,000 words: `realloc` vs. string builder | 79.3 µs | 88.2 µs | same | 81.5 µs |
| Split 1 MB of CSV: `memchr` vs. views | 1.1 ms | 1.3 ms | same | 1.3 ms |
| Parse numbers in 1 MB of CSV: `strtoll` vs. views | 1.0 ms | 975.1 µs | same | 939.3 µs |
| 10,000 binary records: unchecked `memcpy` vs. checked reader | 5.4 µs | 10.5 µs | 2.0x slower | 10.3 µs |
| Read a 4 MB file: `fread` vs. `sc_memfile_load` | 2.0 ms | 2.1 ms | same | 1.9 ms |
| Read a 4 MB file: `fread` vs. `sc_memfile_map` | 1.8 ms | 1.2 ms | 1.5x faster | 1.3 ms |
| Save 64 KB: `fwrite` vs. crash-safe `sc_file_save` | 391.9 µs | 12.4 ms | 31.6x slower | 11.6 ms |

Medians of 41 samples on a Ryzen 5 2600X with Windows 10 and GCC 13.2 `-O3`.
Differences under 15% count as the same. Allocators and disks vary a lot between
systems, so measure your own case before you decide anything important.

What it means:

- **Arenas and pools are where you win.** They replace many `malloc` calls with a few.
- **Small temporary buffers:** the stack scope beats `malloc`. A local array of a
  size you know is still faster.
- **Checks cost little.** Reading a record with bounds checks takes about half a
  nanosecond longer.
- **Crash-safe saving is slow** because it waits for the disk. `fwrite` returns
  before the data is safe.
- **The sentinel makes heap allocation three to four times slower.** It is for
  debug builds.

## Run it yourself

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSAFERCODE_BUILD_BENCHMARKS=ON
cmake --build build
build/compare/sc_compare build/compare/sc_compare_pages build/compare/sc_compare_release
build/benchmarks/sc_benchmark build/benchmarks/sc_benchmark_checked
```
