# kv: a small database in one file

```console
$ kv shop.kv set colour blue
$ kv shop.kv set size 12
$ kv shop.kv set colour green
$ kv shop.kv list
colour = green
size = 12
$ kv shop.kv get colour
green
$ kv shop.kv remove size
$ kv shop.kv get size
kv: there is no such key
$ kv shop.kv compact
27 bytes, before 95
```

## How it works

Every change is added to the end of the file, as one record with a check sum. The old value stays
where it is, so writing can never destroy it. `compact` removes what is no longer needed.

If the power fails while a record is written, it is incomplete. The next start notices this and
ignores it. All earlier changes are still there. If something *before* the last record is wrong,
the file is damaged, and the program says so instead of guessing.

| Feature | What it does here |
|---|---|
| [file in memory](../../docs/wiki/Files.md) | The `WRITETHRU` mode: reading is as fast as memory, and each change also goes to the disk. |
| [binary reader](../../docs/wiki/Files.md) | A record says how long it is. If that is a lie, the reader stops at the end of the data. One check is enough. |
| [string builder](../../docs/wiki/Strings.md) | Writes the record, with numbers that are the same on every computer. |
| [hash map](../../docs/wiki/Containers.md) | Where the value of each key is in the file. |
| [optional](../../docs/wiki/Containers.md) | `kv_get()` may find nothing. An empty value is something else. |
| [lock, safe saving](../../docs/wiki/Files.md) | One program at a time. `compact` replaces the file in one step. |

## The tests

[`test.c`](test.c) cuts the file off after every single byte, as a power failure would, and opens
it each time. Then it changes every single byte. It never gets a wrong value. It also lets each
memory allocation fail once: each change is made completely or not at all.
