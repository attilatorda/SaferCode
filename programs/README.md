# Programs

Fourteen small tools that do something useful. Each one shows how a few features of SaferCode
work together in a real program. The logic of each has between 75 and 390 lines. Each has unit
tests, and a page that shows how it works.

| Program | What it does | Shows |
|---|---|---|
| [bill](bill) | says who owes whom after a holiday | money, hash map, stack scope |
| [diff](diff) | shows what has changed between two texts | checked access, vectors |
| [home](home) | simulates a smart home | classes, interfaces, messages, signals, components, units |
| [json](json) | checks, formats and searches JSON | arena, hash map, vectors, UTF-8 |
| [kv](kv) | keeps keys and values in one file, and survives a power failure | files in memory, binary reader, lock |
| [letters](letters) | writes a letter to everybody in a table | arena that is emptied after each letter, logging |
| [mail](mail) | reads e-mails and saves attachments | arena, string views, string builder, UTF-8 |
| [markdown](markdown) | turns Markdown into HTML | string builder with one check for all errors |
| [maze](maze) | finds the shortest way through a maze | ring buffer, stack scope, checked access |
| [pack](pack) | makes files smaller, and gets them back | memory pool, binary reader |
| [picture](picture) | tells the size of PNG, GIF, BMP, JPEG and WebP pictures | binary reader, optional |
| [todo](todo) | keeps a to-do list | safe saving, lock, clean-up in one place |
| [weblog](weblog) | counts what is in the log of a web server | threads, queue, mapped file |
| [words](words) | finds the most frequent words of a text | stack scope, hash map, UTF-8 |

## Try them

```sh
cmake -S . -B build
cmake --build build
build/programs/words programs/words/sample/alice.txt
ctest --test-dir build -R program
```

With Visual Studio, the programs are in `build\programs\Debug`, and `ctest` needs `-C Debug`. If a
Windows terminal shows wrong characters instead of "é", enter `chcp 65001` first.

## What is in a folder

| File | |
|---|---|
| `NAME.h`, `NAME.c` | The logic. It prints nothing and knows nothing about the command line, so you can use it in a program of your own. |
| `main.c` | The command line: reads files, prints results and errors. |
| `test.c` | The unit tests. |
| `README.md` | What it does, with real output, and how it works. |
| `sample/` | Something to try it with. |

## Patterns to copy

- **Put everything that belongs together into an arena**, and remove it with one line, also after
  an error: [mail](mail), [json](json). In a loop, empty the arena each time: [letters](letters).
- **Use a stack scope for what you need only for a moment.** The functions you call do not change,
  and there is no `malloc`: [words](words), [bill](bill), [maze](maze).
- **Let errors add up, and check once:** [markdown](markdown) with a string builder,
  [picture](picture) with a reader, [bill](bill) with money.
- **Never write over the only copy:** [todo](todo) replaces the whole file in one step, and
  [kv](kv) only adds to the end.
- **Give each thread its own data**, and add up the results: [weblog](weblog).

## How they are tested

[`testing.h`](testing.h) is all they need. It has a few macros, and it puts itself between
SaferCode and `malloc`. This gives every test two things that are hard to get otherwise:

- **Leaks.** After each test, everything must be free again.
- **No memory.** `RUN_OUT_OF_MEMORY(job)` runs the same job again and again. The first time the
  first allocation fails, then the second, and so on. Each time, the program has to report the
  error or give the right result, and must not leak.

```c
#include "testing.h"           /* first */
#include "words.c"             /* the program that is tested */

static void test_simple(void) {
    word_counts_t counts = { 0 };
    CHECK_INT(words_count(&counts, SC_VIEW("The cat and the dog")), 0);
    CHECK_INT(*word_counts_get(&counts, SC_VIEW("the")), 2);
    word_counts_free(&counts);
}

int main(void) {
    RUN(test_simple);
    return TEST_RESULT();
}
```

Forget the line with `word_counts_free`, and it says:

```
  in test_simple
test_simple:0: wrong: everything was freed
program.c: 1 of 3 checks failed
```

Programs that read files also get thousands of damaged ones. CI runs all of this with GCC, Clang
and MSVC on Linux, macOS and Windows, and with the address, undefined-behaviour and thread
sanitizers. The output in the README files is checked as well, by
[`check_readmes.py`](check_readmes.py).
