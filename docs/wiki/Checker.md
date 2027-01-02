# Checking your code

`sc_checker` reads C code and finds what the compiler accepts and SaferCode cannot see
at run time: memory that is used before a test for `NULL`, files that an early
`return` leaves open, pointers that a reference tracker still knows. It needs Python
3.9 or newer, and nothing else.

```sh
python tools/sc_checker/sc_check.py src include
```

```text
src/load.c:42:5: warning: item can be NULL: nothing tests the result of NEW in line 41 [unchecked-alloc]
src/load.c:58:15: warning: f: the return in line 61 leaves it open. Use AUTO_FILE or SC_SCOPE [raw-fopen]

            errors  warnings  notes
src/load.c       0         2      0

12 files: 0 errors, 2 warnings, 0 notes
```

It reads tokens and not text, so strings and comments do not confuse it. But it is no
compiler: it does not know types and does not expand macros. Expect it to miss things,
and now and then to be wrong. A comment switches a rule off for its line, or for the
next line if the comment stands alone:

```c
char *p = malloc(10);                       /* sc_check: ignore raw-alloc */
free(p);                                    /* sc_check: ignore */
```

## The rules

| Rule | Finds |
|---|---|
| `unchecked-alloc` | memory from `ALLOC`, `NEW`, `malloc` and others that is used before a test for `NULL` |
| `raw-alloc` | `malloc`, `calloc`, `realloc`, `strdup` and `free`, which SaferCode does not check |
| `raw-fopen` | a file that a `return` leaves open |
| `unchecked-index` | an index outside of an array, or a parameter used as an index without a test |
| `reftracker-balance` | a local pointer that is still registered when its function ends |
| `mixed-units` | `a.value + b.value` with two [units](Money-And-Units) |
| `log-not-closed` | `sc_log_init` in a file without `sc_log_close` |
| `recursion` | functions that call themselves, also through others |
| `include-cycle` | headers that include each other, and where to break the circle |
| `header-guard` | a header without an include guard, or with a misspelled one |
| `double-semicolon` | `;;`, which `--fix` repairs |
| `unused-define` | a macro that nothing uses |
| `macro-depth`, `function-length` | macros that are nested too deeply, long functions |
| `string-signature` | a header that takes text as `SC_String*` here and as `char*` there |
| `todo` | `TODO`, `FIXME` and `HACK` comments |
| `version-requirement` | `SC_REQUIRE_VERSION` for more than the header that is there |
| `version-tag`, `version-mismatch` | library headers without a version, or with two different ones |
| `version-bump` | names that were added or removed without the right new version |
| `abi-break` | structs whose layout changed without a new major version |

`--list-rules` shows all of them. `--only` and `--disable` take names with commas
between them.

## Before a release

`version-bump` and `abi-break` compare your headers with an older version, which can
be a tag, a commit or a folder. `abi-break` asks your compiler for the size of each
struct and the place of each member:

```sh
python tools/sc_checker/sc_check.py --baseline v1.3.0 --cc gcc include
```

## In CI

The exit code is 1 if there are warnings or errors, 2 if something prevented the
check, and otherwise 0. `--fail-on error` ignores warnings.

```sh
python tools/sc_checker/sc_check.py --format sarif --output checker.sarif src
```

GitHub's code scanning shows SARIF files next to the code. `--format json` is for your
own scripts. `--graph includes.dot` writes the include graph for Graphviz.

## Checkers for the library itself

`sc_checker` is small, and it is made for code that uses SaferCode. The library itself is also
checked by three well-known static analyzers:

| Checker | Good at |
|---|---|
| [clang-tidy](https://clang.llvm.org/extra/clang-tidy/) with the Clang static analyzer | following every path through a function |
| [cppcheck](https://cppcheck.sourceforge.io) | finding suspicious code without compiling it |
| GCC with `-fanalyzer` | memory that is freed twice, leaked or used after `free` |

```sh
python3 tools/static_analysis.py                # all that are installed
python3 tools/static_analysis.py clang-tidy     # one of them
```

The script looks at every function of every header, with and without the options for debugging,
and at all examples, tutorials and programs. Before that, each checker has to find a bug in a
copy of a header, so that "nothing found" means something.

These analyzers guess, and some of their warnings are wrong. Each one of those was looked at by
hand and is in the list `ACCEPTED` of the script, with the reason. Anything new makes CI fail.
To use clang-tidy for your own code, you can start with the file
[`.clang-tidy`](https://github.com/attilatorda/SaferCode/blob/main/.clang-tidy).

Analyzers find typical mistakes anywhere. [Proofs](Proofs) show for some functions that no input
at all gives a wrong result.
