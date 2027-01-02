# SaferCode

SaferCode is a header-only C11 library. It gives C the everyday safety that C++
programmers take for granted: strings that know their length, memory that is
released on every path, and errors that are found where they happen. It is plain
C on top of `malloc`, `calloc`, `realloc` and `free`, with no dependencies.

**Start here**

1. [Getting started](Getting-Started): install it and write a first program
2. [One ALLOC for every kind of memory](Context-Aware-Allocation): the main idea
3. [Coming from C++](Coming-From-CPP): what to use instead of `std::string`,
   destructors and the rest

**Guides**

| Page | Headers |
|---|---|
| [Context-aware allocation](Context-Aware-Allocation) | `sc_alloc.h`, `sc_arena.h` |
| [Arenas](Arenas) | `sc_arena.h` |
| [Strings and text](Strings) | `sc_string.h`, `sc_view.h`, `sc_string_builder.h`, `sc_utf8.h` |
| [Containers and shared objects](Containers) | `sc_vec.h`, `sc_map.h`, `sc_pool.h`, `sc_rc.h`, `sc_optional.h`, `sc_access.h` |
| [Automatic clean-up](Automatic-Cleanup) | `sc_raii.h` |
| [Objects](Objects) | `sc_iface.h`, `sc_obj.h`, `sc_signal.h`, `sc_msg.h`, `sc_comp.h` |
| [Threads](Threads) | `sc_thread.h`, `sc_ringbuf.h` |
| [Money and units](Money-And-Units) | `sc_money.h`, `sc_units.h` |
| [Finding memory errors](Finding-Memory-Errors) | `sc_sentinel.h`, `sc_memviz.h`, `sc_panic.h`, `sc_reftracker.h` |
| [Files and binary data](Files) | `sc_memfile.h`, `sc_file.h`, `sc_reader.h` |
| [Logging](Logging) | `sc_log.h` |
| [Checking your code](Checker) | the tool `sc_checker` |

**Facts**

- [Compared with plain C](Compared-With-Plain-C): what it catches, what it
  misses, and what it costs
- [Compared with modern C](Compared-With-Modern-C): what C23 already gives you, what each
  feature adds to it, and when C is enough
- [Feature matrix](Feature-Matrix): which features work together, and the rules to follow
- [Proofs](Proofs): what has been shown for every possible input, and what has not
- [Questions and limits](Questions-And-Limits): threads, MSVC, C23, and when not
  to use it

The [tutorials](https://github.com/attilatorda/SaferCode/tree/main/tutorials)
build small programs step by step: a config reader, an expression evaluator and
an HTTP request parser.

The [programs](https://github.com/attilatorda/SaferCode/tree/main/programs) are 14 small
tools that use many features at once: an e-mail parser, a JSON checker, a database in one
file, a Markdown converter, a smart home and more. Each one has unit tests and a page that
shows how it works.
