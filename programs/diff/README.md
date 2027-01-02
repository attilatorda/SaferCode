# diff: what has changed between two texts

```console
$ diff sample/old.txt sample/new.txt
    1   Pancakes
    2
      - 2 eggs
    3 + 3 eggs
    4   200 g flour
    5   300 ml milk
    6   a pinch of salt
    7 + butter
    8
    9   Mix everything.
```

The numbers are lines in the new file. The program ends with 0 if the files are the same, and
with 1 if they are not.

## How it works

[`diff.c`](diff.c) fills a table: how many lines does the rest of the first text have in common
with the rest of the second one? Then it walks through the table from the beginning, and always
takes the way on which more lines stay the same.

Such a table is where C programs often read one element too far. Here all of them are reached in
one place, which checks both numbers:

```c
static uint32_t *cell(const table_t *t, size_t a, size_t b) {
    return &t->cells[SC_INDEX(a, t->rows) * t->columns + SC_INDEX(b, t->columns)];
}
```

| Feature | What it does here |
|---|---|
| [checked access](../../docs/wiki/Containers.md) | A wrong line number stops the program with a message. It never reads other memory. |
| [`NEW_ZERO_ARRAY`](../../docs/wiki/Automatic-Cleanup.md) | If the size of the table does not fit into a number, it returns NULL instead of a table that is too small. |
| [vectors](../../docs/wiki/Containers.md), [string views](../../docs/wiki/Strings.md) | The lines. Their text is not copied. |
| [`SC_SCOPE`](../../docs/wiki/Automatic-Cleanup.md) | Frees the lists in one place, after every kind of error. |

## The tests

[`test.c`](test.c) compares 500 pairs of random texts. The result must contain both texts, and it
must have as few changes as possible. To know that, the test tries out everything.

## What it does not do

It needs 4 bytes for each pair of lines between the first and the last change. Two files with
10000 different lines need 400 MB.
