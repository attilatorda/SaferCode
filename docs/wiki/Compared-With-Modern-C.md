# Compared with modern C

C is not standing still. C11 brought threads and atomics, and C23 a long list of
improvements. So why a library? This page goes through all features of SaferCode: what
modern C has for the same job, what is missing, and when you do not need the library.

"Modern C" means C11 to C23 and what GCC and Clang add to it. For the old mistakes and
what happens when you make them, see [Compared with plain C](Compared-With-Plain-C).

## What C23 already solves

Use these if all of your compilers have them. Many do not yet.

| New in C23 | What it means for SaferCode |
|---|---|
| `ckd_add`, `ckd_sub`, `ckd_mul` in `<stdckdint.h>` | As good as `sc_size_add` and `sc_size_mul`, and for all integer types |
| `strdup`, `strndup` | Enough for a copy of a text that never grows |
| `memset_explicit` | Clears passwords so that the compiler cannot leave it out. SaferCode has nothing for that |
| `nullptr`, `constexpr`, `typeof`, `[[nodiscard]]`, enums with a type | A better language. They work well together with SaferCode |
| `_BitInt`, `#embed` | SaferCode has nothing for that |

The [full list](https://www.cppreference.com/w/c/23.html) is longer, but it has no
growing array, no hash map, no string that knows its length, no arena and no clean-up.

`defer` is coming, as a
[technical specification](https://thephd.dev/c2y-the-defer-technical-specification-its-time-go-go-go)
next to the standard. Clang has an
[experimental version](https://lists.llvm.org/pipermail/cfe-commits/Week-of-Mon-20251208/784609.html).
Once your compilers have it, you can use it instead of `SC_SCOPE`.

## All features at a glance

A [program](https://github.com/attilatorda/SaferCode/blob/main/compare/modern.c) writes
this table. It runs the code behind each row, in C and with SaferCode, and fails if one
of them is not true. Undefined behaviour is the exception: it is not run, because
nobody can promise what happens then.

<!-- generated: begin -->
| Feature | Modern C | SaferCode |
|---|---|---|
| [`ALLOC` on the heap](Context-Aware-Allocation) | `malloc` always means the heap. A function that should also work with an arena needs one more parameter, or a second version. | The caller decides with a scope. The same function uses the heap, an arena, a pool or the stack. |
| [arenas](Arenas) | 1,000 nodes of a list are 1,000 calls of `malloc`, and later a loop with 1,000 calls of `free`. | Fewer than 20 calls of `malloc`. One call releases everything. |
| [stack scopes](Context-Aware-Allocation) | A local array has a fixed size, and `snprintf` cuts off what does not fit. Arrays of variable length are optional since C11, and cannot report that the stack is full. | `SC_WITH_STACK` starts on the stack and goes on on the heap when the text is longer. |
| [pools](Containers) | Freeing an object twice is undefined behaviour. | Objects of one type share large blocks. Freeing one twice stops the program with a message, also in release builds. |
| [automatic clean-up](Automatic-Cleanup) | C23 has no `defer`. Each early `return` has to free everything itself, and one that forgets something goes unnoticed. | `SC_FINALLY` runs on every way out, with every compiler. |
| [shared objects](Containers) | `_Atomic` can count, but who owns an object is only written in comments. A pointer cannot tell that its object is gone. | The last owner frees the object. A weak reference gives `NULL` when it is gone. |
| [reference trackers](Finding-Memory-Errors) | `free(p)` cannot change `p` or its copies. Using one of them is undefined behaviour. | All pointers that you registered become `NULL`. |
| [strings](Strings) | C23 added `strdup` and `strndup`, but a string still does not know its length or its room. `strlen` stops at the first zero byte. | `SC_String` knows its length, holds any bytes, and grows when you append. |
| [string views](Strings) | `strtok` changes the text and skips empty fields: `a,,b` has two. `atoi` reads `12abc` as 12, and `strtol` needs four checks to refuse it. | Views split without changing or copying anything: `a,,b` has three fields. `12abc` is not a number. |
| [string builders](Strings) | `n += snprintf(buffer + n, size - n, ...)` counts what would have been written. After the first text that does not fit, `n` is larger than the buffer. | The builder grows. Check once at the end: you never get a text with a piece missing. |
| [UTF-8](Strings) | `strlen` counts the 6 letters of `Zürich` as 7. C23 has `char8_t` and converts single characters, but cannot count, cut or check a text. | Counts 6, cuts only between characters, and finds and repairs broken text. |
| [vectors](Containers) | There is no growing array. `p = realloc(p, size)` loses the old block if it fails, and length and capacity are two more variables. | `SC_VEC_PUSH` keeps everything together. If memory runs out, the vector is as it was before. |
| [hash maps](Containers) | Only `qsort` and `bsearch`. `bsearch` does not find what was added at the end until everything is sorted again. | Hash maps with keys and values of any type. The compiler checks the types. |
| [optionals](Containers) | A missing value is a magic number: `atoi("none")` and `atoi("0")` are both 0. | The type says that there may be no value. Using it without a check stops the program. |
| [checked access](Containers) | An index past the end is undefined behaviour, and the compiler only sees it if the index is a constant. Clang 18 and GCC 15 have `counted_by`, for arrays at the end of a struct, and it is checked only with a sanitizer. | `SC_AT` and `GETS` stop with file and line, also in release builds. `GETM` counts from the end. |
| [binary reader](Files) | `memcpy(&length, p, 4)` believes the input, and the result depends on the byte order of the computer. | Reading past the end gives 0 and is remembered. One check at the end is enough. |
| [money](Money-And-Units) | Ten times 0.1 is not 1.0. Integer cents are exact, but 1.00 in three parts is 0.99. C23's decimal types are optional and know no currencies. | Whole cents. Parts always add up, and adding euros to dollars is an error. |
| [units](Money-And-Units) | `typedef double meters;` is only another name for `double`. Adding meters to seconds compiles. | Each unit is a type of its own. Adding meters to seconds does not compile, and it costs nothing at run time. |
| [interfaces](Objects) | A struct of function pointers works. If one is missing, it is `NULL`, and calling it is undefined behaviour. | The same idea with the object included. Calling a missing function stops with its name and the line. |
| [classes](Objects) | Structs in structs give inheritance, but the cast `(button *)widget` always succeeds, also if it is a slider. | `SC_CAST` gives `NULL` if it is something else. Destructors of all parents run by themselves. |
| [signals](Objects) | One function pointer and one `void *`: the second listener replaces the first. | Any number of listeners, up to a limit that you choose. They may disconnect at any time, also while they are called. |
| [messages](Objects) | An `enum`, a `void *` and a large `switch`. Nobody checks whether the data belongs to the message. | Each message has its type of data, which the compiler checks. An object that does not know it answers -1. Messages can wait in a queue for another thread. |
| [components](Objects) | A new member makes every object larger, also those that do not use it. A table next to the objects has to be cleaned up by hand. | Give a single object something extra. It is destroyed together with the object. |
| [threads and locks](Threads) | `<threads.h>` is optional, and not every system has it. Locking an ordinary `mtx_t` twice is undefined behaviour. Often the program hangs. | The same on all systems. Locking twice stops with a message, and the lock is released at the end of its block. |
| [queues](Threads) | None. There are atomics, mutexes and conditions to build one from. | A queue that waits while it is full or empty and ends its readers when it is closed, and one without locks for two threads. |
| [crash-safe files](Files) | `fopen(path, "w")` empties the file before the new content is written. After a crash in between, the old content is lost. `rename` need not replace a file that exists, and nothing waits for the disk. | `sc_file_save` writes next to the old file and then replaces it in one step. If that fails, the old one is still there. |
| [files in memory](Files) | A `FILE` is a file on the disk. `fmemopen` is POSIX and does not exist on Windows, and there is no standard way to map a file. | The same functions for a file on the disk, in memory or mapped. Tests need no disk. |
| [logging](Logging) | `fprintf(stderr, ...)`. Levels, time, rotation and network are up to you, and a quotation mark in the text breaks a JSON line. | Levels, files that rotate, JSON, syslog, HTTP and a background thread. The text is escaped. |
| [panics](Finding-Memory-Errors) | `assert` disappears with `NDEBUG`, which most release builds set. | `SC_CHECK` stays, `SC_ASSERT` disappears: you choose. Your own handler decides what happens, for example to write a log first. |
| [sentinel](Finding-Memory-Errors) | The sanitizers find more, and you should use them. But they need a build of their own, and do not exist for every compiler and system. | Two macros instead of `malloc` and `free`. Works with every compiler, names the line of the allocation, and can look at all blocks at any time. |
| [memory map](Finding-Memory-Errors) | Nothing. A profiler shows calls of `malloc`, but knows nothing of arenas. | A page with every block, arena and pool over time, and the line each of them came from. |
<!-- generated: end -->

## Memory

### `ALLOC`, the main idea

A C function that returns memory has to know where it comes from. Modern C did not change
that: there is one `malloc`. Libraries that care pass an allocator through every function:

```c
#include "sc_arena.h"

/* C: everybody on the way has to pass it along. */
typedef struct { void *(*get)(void *from, size_t size); void *from; } source_t;

char *join_c(const char *a, const char *b, source_t memory) {
    char *s = memory.get(memory.from, strlen(a) + strlen(b) + 1);
    if (s) strcat(strcpy(s, a), b);
    return s;
}

/* SaferCode: the caller decides, and nobody in between has to know. */
char *join(const char *a, const char *b) {
    char *s = ALLOC(strlen(a) + strlen(b) + 1);
    if (s) strcat(strcpy(s, a), b);
    return s;
}
```

All strings and containers of SaferCode work like `join`, so they can live in an arena
without a second version of each function. `FREE` finds out where a block came from.
Read more in [One ALLOC for every kind of memory](Context-Aware-Allocation).

**C is enough if** your program only uses the heap, or if your functions write into a
buffer that the caller gives them.

### Arenas

Most memory leaks are one forgotten `free` among many. In an [arena](Arenas), things that
live equally long are released together, so there is nothing to forget. It is also faster:
1,000 small blocks take about a tenth of the time. The standard library has no arena, and
your own one does not work with functions that call `malloc`.

**C is enough if** you have few blocks, or if each of them lives for a different time.

### Stack scopes

A local array is the fastest memory there is, but you have to guess its size. Too small,
and the text is cut or the program crashes. Too large, and you waste the stack. With
`SC_WITH_STACK(1024)` the usual case needs no `malloc`, and the rare long one still works.

**C is enough if** you know the largest size. Then a local array is several times faster.

### Pools

For many objects of the same type that come and go. `malloc` can do that, but is slower,
and it cannot know that a pointer was freed already or never belonged to it.

**C is enough if** you have not measured that `malloc` takes much of your time.

### Automatic clean-up

The usual way in C is `goto cleanup;`, which is fine until somebody adds a `return` above
it. GCC and Clang have `__attribute__((cleanup))`. The `AUTO_` macros are made of it, with
a ready function for each type of resource. `SC_SCOPE` also works with MSVC. See
[Automatic clean-up](Automatic-Cleanup).

**C is enough if** your functions hold one resource at a time, or once you have `defer`.

### Shared objects

If two parts of a program use the same object, which one frees it? In C the answer is in a
comment. With `SC_RC_NEW` the last one does, in whatever order they finish, also in
different threads. A weak reference lets you look at an object without keeping it alive.

**C is enough if** each object has one owner. That is simpler, so prefer it.

### Reference trackers

An enemy dies, and three other objects still aim at it. C has no way to find those
pointers. Register them, and they become `NULL`, which is easy to test.

**C is enough if** you store an index or a number instead of a pointer and look it up each
time.

## Text

### Strings

`strdup` and `strndup` in C23 save a few lines, but the result is still a `char *`: its
length must be counted again and again, and nobody knows whether there is room for one more
character. `SC_String` knows its length, `sc_string_append` makes room, and a zero byte in
the middle is no problem.

**C is enough if** your texts are constant, or have a limit and you check what `snprintf`
returns.

### String views

Looking at a part of a text should not need a copy. In C it does, because every function
looks for the zero byte at the end, so `strtok` writes zeros into your text:

```c
char line[] = "a,,b";
for (char *f = strtok(line, ","); f; f = strtok(NULL, ","))
    printf("<%s>", f);                                            /* <a><b> */

sc_view_t rest = SC_VIEW("a,,b"), field;
while (sc_view_split(&rest, SC_VIEW(","), &field))
    printf("<" SC_VIEW_FMT ">", SC_VIEW_ARG(field));              /* <a><><b> */
```

The functions for numbers are strict: `12abc`, an empty text and a number that is too large
are errors. With `strtol` you have to check `errno` and the end, and it still accepts
spaces in front.

**C is enough if** your own program wrote the text that you read.

### String builders

Putting a text together with `snprintf` needs a sum, a difference and a check after each
piece, and a mistake in one of them writes past the end. The builder does this for you. If
memory runs out, it remembers that, so you check once.

**C is enough if** one `snprintf` into a large enough array does the job.

### UTF-8

C23 made `char8_t` a type, but the library still works with bytes. Cutting a text to 20
bytes can leave half a character, which other programs reject. `sc_utf8_cut` cannot do that,
and `sc_utf8_repair` makes text from outside safe to use.

**C is enough if** you only pass text on. Comparing and searching works with bytes.

## Data

### Vectors

This is what it takes in C to add one number correctly, and one line with SaferCode:

```c
int *list = NULL, *numbers = NULL;
size_t count = 0, capacity = 0;

if (count == capacity) {
    size_t larger = capacity ? capacity * 2 : 8;
    int *moved = larger <= SIZE_MAX / sizeof *list ? realloc(list, larger * sizeof *list) : NULL;
    if (!moved) { free(list); return; }
    list     = moved;
    capacity = larger;
}
list[count++] = 42;
free(list);

if (SC_VEC_PUSH(numbers, 42) != 0) return;
SC_VEC_FREE(numbers);
```

A vector is an ordinary pointer, so `numbers[0]` works, and you can give it to functions
that expect an array.

**C is enough if** you know the number of elements before you start.

### Hash maps

C has `bsearch`, which needs a sorted array. POSIX has `hcreate`, which allows one table
per program and cannot remove anything. `SC_STRMAP_DEFINE(ages, int)` gives you a map that
the compiler checks, and that nobody can slow down by sending keys that collide.

**C is enough if** you have a few dozen entries. A loop over an array is then simple and
fast.

### Optionals

Returning -1 for "not found" works until -1 is a valid result, or until somebody uses it as
an index. An optional makes the two cases different types of answer.

**C is enough if** you return a pointer, where `NULL` says the same, or a status together
with an `out` parameter, and your callers check it.

### Checked access

This is where C has changed the least: `a[i]` does not check `i`. `-fsanitize=bounds` and
[`counted_by`](https://opensource.googleblog.com/2024/07/bounds-checking-flexible-array-members.html)
help in test builds of GCC and Clang. `SC_AT(a, i)` is a check that is always there, with
every compiler, where you ask for it.

**C is enough if** the index comes from your own loop. Check indexes that come from
outside.

### Binary reader

Copying a struct out of a packet with `memcpy` has three traps: the packet may be shorter,
its lengths may be wrong, and another computer may have a different byte order. The reader
handles all three, and one `sc_reader_ok()` at the end finds any of them.

**C is enough if** the data never leaves your program.

### Money

Everybody knows not to use `double`. With `int64_t` cents, three problems are left: dividing
loses cents, a large product overflows silently, and nothing stops you from adding euros to
dollars. C23's decimal types solve none of the three, are optional, and
[GCC has them only in part](https://gcc.gnu.org/onlinedocs/gcc/Decimal-Float.html).

**C is enough if** you have one currency and only add.

### Units

A `typedef` is a comment that looks like a type. A struct is a real type, and since it only
contains one number, it is as fast:

```c
#include "sc_units.h"

typedef double speed_c;                        /* C: any double fits */
typedef double weight_c;
double nonsense(speed_c v, weight_c w) { return v + w; }

SC_UNIT_DEFINE(meters, double);                /* SaferCode: only meters fit */
SC_UNIT_DEFINE(feet, double);
SC_UNIT_CONVERT(feet, meters, 0.3048);
meters climb(meters height, feet more) { return meters_add(height, feet_to_meters(more)); }
```

**C is enough if** each quantity has the same unit everywhere, and a name such as
`height_m` says so.

## Objects

### Interfaces

Structs of function pointers are good C, and `SC_INTERFACE` is nothing else. It adds what is
easy to get wrong by hand: the object always comes with its functions, and calling one that
is missing tells you its name instead of jumping to address 0.

**C is enough if** it is one function, such as the comparison for `qsort`.

### Classes

C can put the parent in front and cast. What it cannot do is notice a wrong cast, or run
the destructors of all parents in the right order. `SC_CLASS` does both.

**C is enough if** your types are not a family. Most are not, and a struct with functions is
all they need.

### Signals

One `callback` and one `void *user` are the C way, until a second listener is needed. Then
somebody writes a list, and it breaks when a listener removes itself while it is called.
Signals are that list, tested.

**C is enough if** there is exactly one listener.

### Messages

To ask an object for something it may not know, C uses an `enum` and a `void *`. The
compiler checks neither that the data fits nor that anybody answers. Messages do both, and
they can wait in a queue, so that another thread handles them.

**C is enough if** you know the receiver. Then call a function.

### Components

Sometimes one widget in a hundred has a tooltip. C offers a member that 99 do not use, or a
table that somebody has to clean up. A component belongs to its object and goes with it.

**C is enough if** most objects have it. Then it should be a member.

## Threads

### Threads and locks

`<threads.h>` is in the standard since C11, but it is optional. Microsoft added it
[in 2023](https://devblogs.microsoft.com/cppblog/c11-threads-in-visual-studio-2022-version-17-8-preview-2/).
SaferCode has the same few functions on every system, and its locks notice mistakes: one
that is locked twice, or unlocked by the wrong thread, stops the program with a message
instead of hanging it. `SC_WITH_LOCK` cannot forget to unlock.

**C is enough if** all of your systems have `<threads.h>` or POSIX threads, and you test
with the thread sanitizer.

### Queues

The usual way for threads to work together is a queue, and C has none. To build one from a
mutex and two conditions is a good exercise, and the end is the hard part: how do waiting
threads notice that no more work will come? `sc_queue_close()` answers that.

**C is enough if** your threads only share a result at the end.

## Files and logging

### Crash-safe files

Between `fopen(path, "w")` and `fclose` your file is incomplete. If the program crashes or the
disk is full, the old version is gone, too. The safe way is to write a second file, wait for
the disk, and then replace the first one, which needs different functions on Windows and
POSIX. `sc_file_save` does that.

**C is enough if** you can create the file again. Waiting for the disk makes saving many
times slower.

### Files in memory

Code that takes a `FILE *` needs a disk in its tests. With `sc_memfile_t` the same code
works on a file in memory, one that is mapped, or one that is saved when it is closed.

**C is enough if** you read a file once from start to end.

### Logging

The standard has `fprintf(stderr, ...)`. Programs that run for months also need files that do
not grow forever, and lines that other programs can read. `sc_log.h` is one header for that.

**C is enough if** somebody is watching the program while it runs.

## Finding mistakes

### Panics

`assert` is for bugs, and most release builds remove it. But memory that is damaged must not
be used in a release build either. `SC_CHECK` stays, and your handler can save what there is
to save. For checks that are too slow for a release there is `SC_ASSERT`. It calls the same
handler, and a variable that only an assertion uses causes no warning in release builds.

**C is enough if** the checks only make sense while you develop, and `abort` is all that
should happen.

### Sentinel

[AddressSanitizer](Finding-Memory-Errors) finds more: it also sees wrong reads, and mistakes
in local arrays. Use it where you can. The sentinel is for the other cases: a compiler
without it, a device or a customer's computer, or a debug build that you use all day.

**C is enough if** all of your tests run with the sanitizers.

### Memory map

How large should the arena be? Who allocates 10,000 blocks at the start? Profilers show calls
of `malloc`, but an arena is one large block to them. `sc_memviz_write_html` draws a page in
which you see every block, and which line it came from.

**C is enough if** you only use `malloc`. Then a profiler shows more.

## The price

- 16 bytes for each block from `ALLOC`.
- Macros. Error messages of the compiler get longer, and a debugger shows what is behind
  them.
- One more thing to learn. SaferCode is small and has no dependencies, but it is not the
  standard, and new people in your team will not know it.

Each header can be used on its own. You can start with one and change nothing else. And they
work together: see the [feature matrix](Feature-Matrix).
