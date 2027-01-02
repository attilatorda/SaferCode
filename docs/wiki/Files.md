# Files and binary data

## Memory files

`sc_memfile_t` is one interface for several ways to treat a file:

| Mode | Behaviour |
|---|---|
| `SC_MEMFILE_MEMORY_WRITEBACK` | works in memory, saves on flush and close |
| `SC_MEMFILE_MEMORY_VOLATILE` | works in memory, never saves |
| `SC_MEMFILE_MEMORY_WRITETHRU` | works in memory, writes each change to the file at once |
| `SC_MEMFILE_MAPPED` | read-only, opens a file of any size at once |
| `SC_MEMFILE_CLASSIC` | an ordinary `FILE*`, nothing in memory |

```c
sc_memfile_t file;
if (sc_memfile_open(&file, "notes.txt", NULL, SC_MEMFILE_MEMORY_WRITEBACK) != SC_MEMFILE_OPEN_OK)
    return;

sc_memfile_seek(&file, 0, SEEK_END);
sc_memfile_printf(&file, "line %d\n", 42);

if (sc_memfile_close(&file) != 0) {        /* this saves the file */
    puts("could not save");
    sc_memfile_discard(&file);
}
```

**Always check `sc_memfile_close`.** If it fails, the file stays open so that you
can try again or give up with `sc_memfile_discard`.

Saving writes a temporary file, makes sure it has reached the disk, and then swaps
it in. After a crash, a power failure or on a full disk you still have the
previous version.

To read a whole file, use the shortcuts:

```c
sc_memfile_t file;
if (sc_memfile_load(&file, "data.txt") == SC_MEMFILE_OPEN_OK) {   /* or sc_memfile_map */
    sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file)), line;
    while (sc_view_line(&text, &line)) printf(SC_VIEW_FMT "\n", SC_VIEW_ARG(line));
    sc_memfile_discard(&file);
}
```

`sc_memfile_create` makes a file that exists only in memory, and
`sc_memfile_save_as` writes any memory file to a path.

While a file is mapped, you may replace it, but nobody may shorten it or write
into it.

## Single operations

| | |
|---|---|
| `sc_file_save(path, data, size)` | write a whole file, crash-safe |
| `sc_file_replace(from, to)` | rename over an existing file, also on Windows |
| `sc_file_sync(fp)`, `sc_file_sync_dir(path)` | wait until the disk has it |
| `sc_file_exists`, `sc_file_size`, `sc_file_truncate` | |
| `sc_file_lock(&lock, path)` | a lock between programs; the system releases it if yours crashes |

`sc_file_lock` returns `SC_FILE_LOCKED` if another program has the lock.

Crash-safe saving waits for the disk, which takes milliseconds rather than
microseconds. Do not use it for every small change.

If several threads or programs save the same file, they take turns, and the last one wins.
The new content is put together in `<path>.sc-tmp`. On Windows, `<path>.sc-lock` exists for
the same moment.

## Reading binary data

A length in a file or packet is a claim by whoever wrote it. `sc_reader_t` checks
every step:

```c
#include "sc_reader.h"

int parse_packet(const void *data, size_t size) {
    sc_reader_t r    = sc_reader_make(data, size);
    uint16_t    type = sc_reader_u16(&r);
    uint32_t    length = sc_reader_u32(&r);
    const void *body = sc_reader_take(&r, length);    /* NULL if it is not there */
    if (!sc_reader_ok(&r)) return -1;                 /* one check for all of it */
    printf("type %u, %u bytes at %p\n", (unsigned)type, (unsigned)length, body);
    return 0;
}
```

After the first step that does not fit, the reader stays failed, and every further
read returns 0 or `NULL`. Numbers are little-endian; the string builder's
`sc_sb_append_u8` to `sc_sb_append_u64` write them.
