# Tutorial: Clean-up That Cannot Be Forgotten

Release files and memory on every path out of a function, as a C++ destructor
would.

**Uses:** `sc_raii.h`, `sc_arena.h`

## 1. The problem

```c
int load(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char *line = malloc(1024);
    if (!line) return -1;              /* the file stays open */
    if (!fgets(line, 1024, f)) {
        fclose(f);
        return -1;                     /* the memory is lost */
    }
    ...
```

Each `return` must repeat the clean-up for everything acquired so far.

## 2. Automatic variables

```c
int load(const char *path) {
    AUTO_FILE FILE *f = fopen(path, "r");
    if (!f) return -1;
    AUTO_FREE_PTR char *line = ALLOC(1024);
    if (!line || !fgets(line, 1024, f)) return -1;
    ...
    return 0;
}
```

When a variable goes out of scope, its resource is released, the last one first.

| Macro | Releases |
|---|---|
| `AUTO_FREE_PTR` | memory from `ALLOC`, `NEW` or a SaferCode string |
| `SC_AUTO_FREE` | memory from `SC_ALLOC` |
| `AUTO_FILE` | a `FILE*` |
| `AUTO_FD`, `AUTO_DIR` | a file descriptor or a `DIR*` (Linux and macOS) |
| `AUTO_ARENA` | an arena |
| `AUTO_CLEANUP(func)` | anything else: calls `func(&variable)` |

Use `ALLOC` with `AUTO_FREE_PTR`, not `malloc`. Give a pointer a value when you
declare it, even if it is only `NULL`.

To hand the memory to the caller, keep it from being released:

```c
char *result = line;
line = NULL;
return result;
```

## 3. Microsoft's compiler

The `AUTO_` macros need GCC or Clang. With MSVC they do not compile, which is
better than leaking silently. `SC_SCOPE` works everywhere:

```c
SC_SCOPE {
    buffer = ALLOC(64);
    if (!buffer) SC_LEAVE;
    ...
} SC_FINALLY {
    FREE(buffer);
}
```

Leave the block with `SC_LEAVE`, not with `return`.

## Try it

- Remove a `FREE` from `manual_cleanup()` and build in debug mode. What does the
  last line of the output say?
- Return the buffer from `automatic_cleanup()` instead of printing it.

The complete program is in [`solution.c`](solution.c).
