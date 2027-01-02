# letters: one letter for everybody in a table

```console
$ cat sample/letter.txt
Dear {{name}},

your order of {{goods}} will arrive on {{day}}.
Please have {{price}} EUR ready.

The little shop
$ cat sample/orders.csv
name,goods,day,price
Ada,"2 books, 1 pen",Monday,31.50
Zoë,"a ""real"" teapot",Tuesday,18.00
$ letters sample/letter.txt sample/orders.csv
Dear Ada,

your order of 2 books, 1 pen will arrive on Monday.
Please have 31.50 EUR ready.

The little shop
----------------------------------------
Dear Zoë,

your order of a "real" teapot will arrive on Tuesday.
Please have 18.00 EUR ready.

The little shop
```

If there is a mistake, nothing is written, and the log says where it is:

`[2027-01-02 16:08:45] [ERROR] orders.csv, line 1: the table has no column with this name adress`

## How it works

[`letters.c`](letters.c) has two arenas: one for the names of the columns, and one for a single
letter. The second one is emptied after each letter.

```c
SC_WITH_ARENA(&one) {
    ...                         /* read a row, fill in the letter, write it */
}
sc_arena_reset(&one);           /* a million letters need no more memory than the longest one */
```

| Feature | What it does here |
|---|---|
| [arena](../../docs/wiki/Arenas.md) | See above. 20000 letters need as many calls of `malloc` as a single one. |
| [hash map](../../docs/wiki/Containers.md) | The number of the column for each name. |
| [string views](../../docs/wiki/Strings.md), [string builder](../../docs/wiki/Strings.md) | Take the letter apart, and put it together again. |
| [logging](../../docs/wiki/Logging.md) | Messages go to the log, and letters to the standard output. |

## The tests

[`test.c`](test.c) has CSV files with quotes, commas and line breaks inside of fields, short rows,
and files from Windows. It also writes 20000 letters, and counts the calls of `malloc`.
