# Feature matrix

Do the parts of SaferCode work together? This table has every feature as a row and as
a column. Look up two of them:

- ● One can be used inside of the other or through it, and there is nothing special
  to know.
- ◐ The same, but there is a rule to follow. It is [below](#rules-to-follow-).
- · They have nothing to do with each other. They still work side by side.

Nobody filled in this table by hand. A
[test program](https://github.com/attilatorda/SaferCode/tree/main/tests/matrix) writes
it, and another test fails if this page is out of date. See
[what is tested](#what-is-tested).

<!-- generated: begin -->
● **210** pairs can be used through each other, ◐ **87** can if you follow a rule, and
· **199** have nothing to do with each other.

| | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 | 24 | 25 | 26 | 27 | 28 | 29 | 30 | 31 |
|---|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|
| 1 [`ALLOC` on the heap](Context-Aware-Allocation) | ● | ● | ● | ● | ● | ● | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | · | ● | · | ● | ● | ● | ● | ● | ● | ● | ● | ● | ● |
| 2 [arenas](Arenas) | ● | ● | ● | ● | ◐ | ◐ | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | · | ◐ | · | ◐ | ◐ | ◐ | ● | ◐ | ◐ | ◐ | · | ◐ | ● |
| 3 [stack scopes](Context-Aware-Allocation) | ● | ● | ● | ● | ◐ | ◐ | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | · | ◐ | · | ◐ | ◐ | ● | ● | ◐ | ◐ | ◐ | · | ◐ | ● |
| 4 [pools](Containers) | ● | ● | ● | ● | ◐ | ◐ | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | · | ◐ | · | ◐ | ◐ | ◐ | ● | ◐ | ◐ | ◐ | ● | ◐ | ● |
| 5 [automatic clean-up](Automatic-Cleanup) | ● | ◐ | ◐ | ◐ | ● | ● | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | · | ● | · | ● | ● | ◐ | ● | ● | ◐ | ● | · | · | · |
| 6 [shared objects](Containers) | ● | ◐ | ◐ | ◐ | ● | ◐ | ● | ● | ◐ | ● | ● | ◐ | ◐ | · | · | · | · | · | ◐ | ● | ◐ | ● | ● | ● | ● | ● | ◐ | ● | ● | ● | ● |
| 7 [reference trackers](Finding-Memory-Errors) | ● | ● | ● | ● | ● | ● | · | · | · | · | · | ◐ | ◐ | · | · | · | · | · | ◐ | ● | ● | · | ● | ◐ | ◐ | · | · | · | · | ● | ● |
| 8 [strings](Strings) | ● | ● | ● | ● | ● | ● | · | ● | ◐ | ● | ● | ◐ | ● | · | · | ● | · | · | · | ● | · | ◐ | ● | ◐ | ● | ● | ● | · | · | ● | ● |
| 9 [string views](Strings) | · | · | · | · | · | ◐ | · | ◐ | ● | ● | ● | ◐ | ◐ | ● | ● | ● | ● | ● | · | · | · | ◐ | · | · | ◐ | ● | ● | ● | · | · | · |
| 10 [string builders](Strings) | ● | ● | ● | ● | ● | ● | · | ● | ● | ● | ● | ◐ | ◐ | · | · | ● | ● | · | ● | ● | · | · | ● | ◐ | ● | ● | ● | · | · | ● | ● |
| 11 [UTF-8](Strings) | ● | ● | ● | ● | ● | ● | · | ● | ● | ● | · | ● | ◐ | · | ◐ | ◐ | · | · | · | ● | · | · | ● | · | · | · | ◐ | · | · | ● | ● |
| 12 [vectors](Containers) | ● | ● | ● | ● | ● | ◐ | ◐ | ◐ | ◐ | ◐ | ● | ◐ | ◐ | ● | ● | ◐ | ● | ● | ● | ◐ | ◐ | ◐ | ● | ◐ | ● | ● | ◐ | · | ● | ● | ● |
| 13 [hash maps](Containers) | ● | ● | ● | ● | ● | ◐ | ◐ | ● | ◐ | ◐ | ◐ | ◐ | ◐ | ● | · | ◐ | ◐ | ● | ● | ◐ | ◐ | ◐ | ● | ◐ | ● | · | ◐ | · | · | ● | ● |
| 14 [optionals](Containers) | · | · | · | · | · | · | · | · | ● | · | · | ● | ● | · | · | ● | ● | ● | · | · | · | · | · | · | ● | · | · | · | ● | · | · |
| 15 [checked access](Containers) | · | · | · | · | · | · | · | · | ● | · | ◐ | ● | · | · | · | · | · | · | · | · | · | · | · | · | · | · | ● | · | ● | ● | · |
| 16 [binary reader](Files) | · | · | · | · | · | · | · | ● | ● | ● | ◐ | ◐ | ◐ | ● | · | ● | ● | · | · | · | · | · | · | · | ◐ | · | ● | · | · | · | · |
| 17 [money](Money-And-Units) | · | · | · | · | · | · | · | · | ● | ● | · | ● | ◐ | ● | · | ● | ● | · | · | · | · | · | · | · | ● | · | · | ● | ◐ | · | · |
| 18 [units](Money-And-Units) | · | · | · | · | · | · | · | · | ● | · | · | ● | ● | ● | · | · | · | ● | · | · | · | · | · | · | ● | · | · | · | · | · | · |
| 19 [interfaces](Objects) | · | · | · | · | · | ◐ | ◐ | · | · | ● | · | ● | ● | · | · | · | · | · | ● | ● | · | · | ● | · | ◐ | · | ● | · | ● | · | · |
| 20 [classes](Objects) | ● | ◐ | ◐ | ◐ | ● | ● | ● | ● | · | ● | ● | ◐ | ◐ | · | · | · | · | · | ● | ● | ◐ | ● | ● | ◐ | ● | ● | ◐ | ● | · | ● | ● |
| 21 [signals](Objects) | · | · | · | · | · | ◐ | ● | · | · | · | · | ◐ | ◐ | · | · | · | · | · | · | ◐ | ● | ● | ◐ | ◐ | ● | · | · | · | · | · | · |
| 22 [messages](Objects) | ● | ◐ | ◐ | ◐ | ● | ● | · | ◐ | ◐ | · | · | ◐ | ◐ | · | · | · | · | · | · | ● | ● | ● | ● | ● | ◐ | · | · | · | · | ● | ● |
| 23 [components](Objects) | ● | ◐ | ◐ | ◐ | ● | ● | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | ● | ● | ◐ | ● | ● | ◐ | ● | ● | ◐ | ● | · | ● | ● |
| 24 [threads and locks](Threads) | ● | ◐ | ● | ◐ | ◐ | ● | ◐ | ◐ | · | ◐ | · | ◐ | ◐ | · | · | · | · | · | · | ◐ | ◐ | ● | ◐ | ● | ● | ● | ◐ | ● | ● | ● | ● |
| 25 [queues](Threads) | ● | ● | ● | ● | ● | ● | ◐ | ● | ◐ | ● | · | ● | ● | ● | · | ◐ | ● | ● | ◐ | ● | ● | ◐ | ● | ● | ◐ | · | ● | · | ● | ● | ● |
| 26 [crash-safe files](Files) | ● | ◐ | ◐ | ◐ | ● | ● | · | ● | ● | ● | · | ● | · | · | · | · | · | · | · | ● | · | · | ● | ● | · | ● | ● | · | · | ● | ● |
| 27 [files in memory](Files) | ● | ◐ | ◐ | ◐ | ◐ | ◐ | · | ● | ● | ● | ◐ | ◐ | ◐ | · | ● | ● | · | · | ● | ◐ | · | · | ◐ | ◐ | ● | ● | ● | · | · | ● | ● |
| 28 [logging](Logging) | ● | ◐ | ◐ | ◐ | ● | ● | · | · | ● | · | · | · | · | · | · | · | ● | · | · | ● | · | · | ● | ● | · | · | · | · | ● | · | · |
| 29 [panics](Finding-Memory-Errors) | ● | · | · | ● | · | ● | · | · | · | · | · | ● | · | ● | ● | · | ◐ | · | ● | · | · | · | · | ● | ● | · | · | ● | · | ● | · |
| 30 [sentinel](Finding-Memory-Errors) | ● | ◐ | ◐ | ◐ | · | ● | ● | ● | · | ● | ● | ● | ● | · | ● | · | · | · | · | ● | · | ● | ● | ● | ● | ● | ● | · | ● | · | ● |
| 31 [memory map](Finding-Memory-Errors) | ● | ● | ● | ● | · | ● | ● | ● | · | ● | ● | ● | ● | · | · | · | · | · | · | ● | · | ● | ● | ● | ● | ● | ● | · | · | ● | · |

## Rules to follow ◐

| Together | Rule |
|---|---|
| arenas × automatic clean-up<br>stack scopes × automatic clean-up<br>pools × automatic clean-up<br>automatic clean-up × threads and locks | Inside of `SC_WITH_...`, `SC_LEAVE` and `break` leave only that block. Put the whole `SC_SCOPE` inside of it, or test a variable after it. |
| arenas × shared objects<br>arenas × classes<br>arenas × components<br>stack scopes × shared objects<br>stack scopes × classes<br>stack scopes × components<br>pools × shared objects<br>pools × classes<br>pools × components | The memory goes with the scope, but destructors do not run by themselves. Release the objects first. |
| arenas × messages<br>arenas × crash-safe files<br>arenas × files in memory<br>arenas × logging<br>stack scopes × messages<br>stack scopes × crash-safe files<br>stack scopes × files in memory<br>stack scopes × logging<br>pools × messages<br>pools × threads and locks<br>pools × crash-safe files<br>pools × files in memory<br>pools × logging | It always takes its memory from the heap. The scope does not release it, so end it yourself. |
| arenas × threads and locks | An arena belongs to one thread at a time. A new thread starts without a scope, so give each one an arena of its own. |
| arenas × sentinel<br>stack scopes × sentinel<br>pools × sentinel | The guards are around the whole arena or pool and not around each piece. Damage in between is noticed by `FREE`, not by `sc_sentinel_check_all()`. Use the heap to hunt such a bug. |
| automatic clean-up × files in memory<br>shared objects × files in memory<br>classes × files in memory<br>components × files in memory | Closing a file can fail, and clean-up cannot tell you. Call `sc_memfile_close()` yourself and check it; let the clean-up only discard. |
| shared objects × shared objects | Two objects that own each other are never freed. Let one of them hold a weak reference. |
| shared objects × string views | A view does not keep its text. Keep a reference to the object that owns the text. |
| shared objects × vectors<br>shared objects × hash maps<br>vectors × classes<br>hash maps × classes | A container does not count references. Retain what you put in, and release it when you take it out or free the container. |
| shared objects × interfaces<br>interfaces × queues | An interface value is not an owner. Keep a reference to the object for as long as you use it. |
| shared objects × signals | A listener may release the object that the signal belongs to. Hold a reference while you emit. |
| reference trackers × vectors<br>reference trackers × hash maps | Elements move when the container grows, and the tracker would write to their old place. Register elements only if the container has its final size. |
| reference trackers × interfaces | `value.self` can be tracked. The functions stay, so test `value.self` before you call one. |
| reference trackers × threads and locks<br>strings × threads and locks<br>string builders × threads and locks<br>vectors × threads and locks<br>hash maps × threads and locks<br>classes × threads and locks<br>signals × threads and locks<br>components × threads and locks<br>threads and locks × files in memory | It belongs to one thread at a time. Share it with `SC_WITH_LOCK`, or give each thread its own. |
| reference trackers × queues<br>vectors × messages<br>hash maps × messages<br>messages × queues<br>queues × queues | It has to stay where it is, and elements move when the container grows. Store pointers to it. |
| strings × string views<br>string views × vectors<br>string views × hash maps<br>string views × queues | A view does not keep its text. The text has to live longer than the view, or copy it with `sc_string_from_view()`. |
| strings × vectors<br>string builders × vectors<br>string builders × hash maps<br>vectors × vectors<br>vectors × hash maps<br>vectors × files in memory<br>hash maps × hash maps<br>hash maps × files in memory | A container does not know how to release its elements. Do that before you free it. |
| strings × messages<br>string views × messages | A message is copied, but not what it points to. Point to something that lives on, or post it to an object that holds the text. |
| UTF-8 × hash maps | Keys are compared byte by byte. `ü` can also be written as `u` with two dots, and that is another key. |
| UTF-8 × checked access | An index counts bytes, not characters. Use `sc_utf8_slice()` or `sc_utf8_next()`. |
| UTF-8 × binary reader<br>UTF-8 × files in memory | Text from outside can be broken. Ask `sc_utf8_valid()`, or use `sc_utf8_repair()`. |
| vectors × binary reader | Compare a length from outside with `reader.left` before you reserve memory for it. |
| vectors × signals<br>hash maps × signals | Elements move when the container grows. Keep pointers to signals in it, and give a listener the address of the container's variable, not of an element. |
| hash maps × binary reader<br>binary reader × queues | A reader does not keep its data. The data has to live longer than the reader. |
| hash maps × money | A new entry is zero, which is no amount in any currency. Use `put` with the first amount. |
| money × panics | Comparing two currencies, or an invalid amount, is a panic. Ask `sc_money_ok()` first. |
| classes × signals<br>signals × components | Disconnect a listener before its data goes away: `name_disconnect_user(&signal, self)` in the destructor. |

## What you can build ●

| Together | |
|---|---|
| `ALLOC` on the heap × arenas | `FREE` and `REALLOC` know where a block came from, whichever scope is open. |
| `ALLOC` on the heap × threads and locks | One thread can free what another one has allocated. A new thread starts without a scope. |
| `ALLOC` on the heap × panics | `FREE` of a wrong pointer is a panic, also in release builds. |
| arenas × arenas | Scopes nest. `ALLOC_OUTER` puts a result into the scope around the current one. |
| arenas × stack scopes | Draft in a stack scope, keep the result in the arena. Neither of them calls `malloc`. |
| arenas × pools | A pool that is initialised in an arena scope takes its memory from there. Destroying the arena is enough. |
| arenas × memory map<br>stack scopes × memory map<br>pools × memory map | The page shows every arena, pool and stack scope on its own. Choose their sizes from it, and name them with `sc_memviz_name()`. |
| stack scopes × stack scopes | Scopes nest, also in functions that call each other. What does not fit goes to the heap. |
| stack scopes × threads and locks | Another thread may use memory from your stack scope if you join it before the scope ends. |
| pools × panics | Freeing twice, or something that is not from the pool, is a panic, also in release builds. |
| automatic clean-up × automatic clean-up | `SC_SCOPE` blocks nest, and `SC_LEAVE` leaves the inner one. |
| shared objects × reference trackers<br>reference trackers × classes | Clear the tracker in the destructor: pointers that are no owners become `NULL` with the last reference. |
| shared objects × messages | A message that waits in a queue keeps its receiver alive. |
| shared objects × components | Several objects can share one component: `SC_COMPONENT(texture, sc_rc_release)`. |
| shared objects × threads and locks | Threads may share an object without a lock if each has its own reference. Its content needs one. |
| shared objects × panics | Releasing too often, or something that is no object, is a panic. |
| reference trackers × signals | Give a listener the address of a tracked pointer. It can then see that its target is gone. |
| reference trackers × components | A tracker as a component gives this ability to objects whose class does not know it. |
| strings × strings | A text can be appended to itself, also if it has to move for that. |
| strings × string builders | The builder writes straight into the string that you get in the end. Nothing is copied. |
| strings × UTF-8 | Finding, splitting, replacing and comparing work with UTF-8 as it is. |
| strings × hash maps | Look up any part of a text without making a C string first. The map keeps its own copies of the keys. |
| strings × binary reader | `sc_reader_take()` points into the data. Make a string of what has to stay. |
| strings × crash-safe files<br>string builders × crash-safe files<br>string builders × files in memory | Put the whole text together, then save it at once. After a crash, the file is either old or new. |
| strings × files in memory | `sc_memfile_printf()` and `sc_memfile_gets()` work as with `FILE`, without a file. |
| string views × string views | Split a text, then split the parts. That needs no memory, and empty parts are not lost. |
| string views × string builders | Append any part of a text, also of the builder's own. |
| string views × UTF-8 | `sc_utf8_cut()` and `sc_utf8_slice()` never cut a character in half, and they copy nothing. |
| string views × optionals | An optional view tells a text that is empty from one that is not there. |
| string views × checked access | `GETS(v.data, i, v.length)` checks an index against the part, not against the whole text. |
| string views × binary reader | Texts in a packet can be used in place. A wrong length gives `NULL`. |
| string views × money | `sc_money_parse()` reads a part of a text, and refuses what is not exactly an amount. |
| string views × units | Read the number with `sc_view_to_f64()`, and give it its unit at once. |
| string views × crash-safe files<br>string views × files in memory | Map a file and cut it into lines and words. Nothing is copied. |
| string views × logging | `SC_VIEW_FMT` and `SC_VIEW_ARG` print a view. |
| string builders × string builders | Build the parts in a second builder. `sc_sb_reset()` keeps its memory for the next one. |
| string builders × UTF-8 | `sc_sb_append_codepoint()` writes only valid text. |
| string builders × binary reader | `sc_sb_append_u32()` and its relatives write what the reader reads, on every computer. |
| string builders × money<br>money × logging | `sc_money_text()` writes an amount into a small array, without a `double`. |
| string builders × interfaces | An interface with `print(self, builder)` gives every type a text. |
| UTF-8 × vectors | Decode a text into a vector of characters if you need the one at an index. |
| vectors × optionals | A search returns an index that may be missing, instead of -1. |
| vectors × checked access | `SC_VEC_AT()` and `SC_VEC_POP()` check against the length, which the vector knows. |
| vectors × money | `sc_money_split()` into a vector: the parts always add up to the whole. |
| vectors × units | A vector of `meters` is as small as one of `double`. |
| vectors × interfaces | One container for objects of different types. Call them all in one loop. |
| vectors × queues | Hand a whole vector to another thread by pushing the pointer. The receiver frees it. |
| vectors × crash-safe files | Elements are in one piece, so that a vector can be saved in one call. |
| vectors × panics<br>checked access × panics | An index that does not exist is a panic with file and line, also in release builds. |
| hash maps × optionals | Copy what you find into an optional. The pointer from `get` is only valid until the map changes. |
| hash maps × units | A new entry is zero of its unit, so you can add to it at once. |
| hash maps × interfaces | Find the object that does the work by its name. |
| optionals × binary reader | Read everything, ask `sc_reader_ok()` once, and return all or nothing. |
| optionals × money<br>optionals × units | Tells a missing value from zero. |
| optionals × panics | `SC_UNWRAP()` of a missing value is a panic, not a wrong number. |
| checked access × files in memory | Look at single bytes with `GETS(sc_memfile_data(f), i, sc_memfile_size(f))`. |
| checked access × sentinel | `SC_AT()` also finds what no guard can: an index that hits the next member of the same struct. |
| binary reader × binary reader | `sc_reader_sub()` gives each part a reader of its own. An error in one part does not hurt the next. |
| binary reader × money | Save an amount as the integer that it is, with `sc_money_to_minor()`. |
| binary reader × files in memory | Read a file format straight from `sc_memfile_data()`. Nothing is copied. |
| money × money | Two currencies or an overflow make the sum invalid, and it stays so. One `sc_money_ok()` at the end is enough. |
| units × units | Only conversions that you wrote down compile. |
| interfaces × interfaces | An object can wrap another one of the same interface and change what it does. |
| interfaces × classes | A class takes over the interfaces of its parent, and can replace them. |
| interfaces × components | A component that holds an interface value is behaviour that you can change while the program runs. |
| interfaces × files in memory | Write against an interface: a real file in the program, memory in its tests. |
| interfaces × panics | Calling a function that is missing is a panic with its name, not a jump to `NULL`. |
| classes × classes | Constructors run from parent to child, destructors the other way round. If one fails, the rest is undone. |
| classes × messages | A class understands the messages of its parents. To others it answers -1. |
| signals × signals | A listener may emit another signal, and also the same one again. |
| signals × messages | A signal belongs to one thread. To tell another one, let a listener post a message. |
| signals × queues | A signal belongs to one thread. To tell another one, let a listener push into a queue. |
| messages × messages | A handler may post more messages, also into the same queue. They wait for the next `sc_msg_dispatch()`. |
| messages × threads and locks | Any thread can post. Only the one that dispatches touches the objects, so they need no locks. |
| components × components | An object can have one component of each type. They know nothing of each other. |
| threads and locks × threads and locks | `SC_WITH_LOCK` with a condition: threads wait for each other without using the processor. |
| threads and locks × queues | Queues between threads need no other locks. A full one slows its writer down, and closing it ends its readers. |
| threads and locks × crash-safe files | Saving is safe from any thread, but read, change and save are one step only inside of a lock. |
| threads and locks × logging | Lines of different threads never mix. |
| threads and locks × panics | Locking twice, or unlocking what is not locked, is a panic instead of a program that hangs. |
| queues × panics | An item of the wrong size is a panic, not a damaged queue. |
| crash-safe files × crash-safe files | Lock a file next to the data, then replace the data. The lock survives that. |
| crash-safe files × files in memory | Change a file in memory, then replace the old one in one step with `sc_memfile_save_as()`. |
| files in memory × files in memory | Copy from one to another with `sc_memfile_data()`, also within the same file. |
| logging × panics | Write the reason of a panic into the log, with a handler of your own or with `sc_set_panic_log_hook()`. |
| panics × sentinel | Damage is a panic that names the line of the allocation. Your panic handler gets it, too. |
| sentinel × memory map | Both can be switched on together. |
<!-- generated: end -->

## What is tested

Every feature has a small piece of work that runs in steps and checks its result: a
vector grows, a map loses keys, an object is shared. The program then does this work
in three ways.

- **Inside:** every feature within every one that can hold or surround others. These
  are the heap, arenas, stack scopes, pools, clean-up blocks, shared objects, classes,
  components, vectors, maps, threads, queues, the sentinel and the memory map. For
  example, a string is half built, moves to another thread through a queue, and is
  finished there.
- **Beside:** all 496 pairs take turns, step by step, on the heap, in an arena, in a
  stack scope and in a pool. This is also true for the pairs with a dot.
- **Through:** tests for pairs that are made for each other, such as a file that is
  mapped and split into views. All notes on this page belong to such a test.

Each test runs once with enough memory. Then it runs again and again, and each time
another allocation fails. Whichever one that is, nothing may leak, panic or lose data.

The whole matrix is built four times: plain, with the
[sentinel](Finding-Memory-Errors), with guard pages, and with the memory map. CI runs
it with GCC, Clang and MSVC on Linux, Windows and macOS, and with the address,
undefined behaviour and thread sanitizers.

What it cannot tell: three features at once are only tested where one of them is the
scope that the memory comes from, and a passed test is not a proof.

To run it yourself, or to write the table again after you changed a feature:

```sh
ctest --test-dir build -R matrix
cmake --build build --target wiki-tables
```
