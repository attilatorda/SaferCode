# Questions and limits

## Which compilers and systems?

CI builds and tests every change with GCC and Clang on Linux, Clang on macOS, and
MSVC and MinGW GCC on Windows, plus the address, undefined-behaviour and thread
sanitizers. With MSVC also for 32 bits; there, memory from the heap is aligned to 8 bytes
and not to 16, as with `malloc`. SaferCode needs C11.

## Is it thread-safe?

- `ALLOC` and `FREE` are, like `malloc`. Each thread has its own scopes.
- The sentinel, the logger and `sc_queue_t` are. `sc_ringbuf_t` is for one thread that
  writes and one that reads.
- An arena, a container, a string, a builder, a signal or a memory file belongs to one thread
  at a time. `SC_POOL_THREAD_SAFE` gives every pool a lock.
- Counting the owners of an object (`sc_rc.h`) is, and posting a message to its queue
  (`sc_msg.h`).
- A reference tracker is, if you define `SC_REF_THREAD_SAFE` for the whole program.

## What is different with MSVC?

- The `AUTO_` macros do not compile. Use `SC_SCOPE` and `SC_FINALLY`.
- Leave `SC_WITH_ARENA`, `SC_WITH_STACK` and the other scopes with `break`, never
  with `return` or `goto`.
- Use `/std:c11` or `/std:c17`.

Clang on Windows behaves like GCC.

## Does C23 make the strings unnecessary?

No. C23 added `strdup`, `strndup`, `memccpy` and `memset_explicit`, which are
useful, but no string that knows its length or grows. There is a
[proposal](https://www.open-std.org/JTC1/SC22/wg14/www/docs/n3306.pdf) for a string
buffer type. See [Compared with modern C](Compared-With-Modern-C) for the other features.

## What does a block cost?

16 bytes for `ALLOC`, and 32 more plus a registry entry with the sentinel.
`SC_ALLOC` in a release build is `malloc` with nothing added.

## Can I use it in a library?

Yes, with two precautions:

- Memory that you keep between calls must not depend on your caller's scope. Use
  `SC_WITH_HEAP()` or your own arena.
- A DLL or shared library has its own copy of SaferCode's state. Free memory in the
  same module that allocated it.

## Can I mix it with malloc?

Yes, as long as each pointer goes back to where it came from: `malloc` with `free`,
`ALLOC` with `FREE`, `SC_ALLOC` with `SC_FREE`.

## What does it not do?

- It does not make C memory-safe. You can still index past an array or use a
  pointer too long. Use AddressSanitizer in your tests.
- Nothing finds every mistake inside an arena or a pool. To AddressSanitizer, the sentinel and
  guard pages, an arena is one large block. They do not see that you use memory after
  `sc_arena_reset` or `sc_pool_free`, or write from one object into the next. While you hunt
  such a bug, put `SC_WITH_HEAP()` around code that uses `ALLOC`.
- The sentinel is for development. Without guard pages it finds neither reads outside a block
  nor the use of freed memory. See [Finding memory errors](Finding-Memory-Errors).
- `sc_checker` does not know types and does not see everything. Use it together with the
  warnings of your compiler. See [Checker](Checker).
- A reference tracker clears the pointers that you registered, not copies of them.
- It cannot tell whether your program is right: that threads share data in a correct way, that
  several changes belong together, or that your files make sense after a crash. `sc_file_save`
  replaces one file completely or not at all. What belongs in it, and in which order several
  files are written, is up to you.
- It has no ordered map and no linked list.

## Will updates break my code?

From 1.0 on, versions follow [semantic versioning](https://semver.org). Names that
begin with `_sc_` or `_SC_` are internal and can change at any time. The
[changelog](https://github.com/attilatorda/SaferCode/blob/main/CHANGELOG.md) lists
every change.
