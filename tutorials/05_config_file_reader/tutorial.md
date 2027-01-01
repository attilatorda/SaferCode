# Tutorial: Config File Reader

Read a file with lines like `port = 8080`, report the number of the first bad
line, and free everything with one call.

**Uses:** `sc_memfile.h`, `sc_view.h`, `sc_arena.h`

## 1. Load the file

```c
sc_memfile_t file;
if (sc_memfile_load(&file, path) != SC_MEMFILE_OPEN_OK) return -1;
```

`sc_memfile_load` reads the whole file into memory and fails if it does not
exist. There is no line buffer whose size you could get wrong.

## 2. Look at it through views

A view is a pointer and a length. Going through lines, splitting at `=` and
trimming spaces only moves those two; nothing is copied or changed:

```c
while (sc_view_line(&text, &line)) { ... }

sc_view_split(&value, SC_VIEW("="), &key);   /* value keeps the rest */
key = sc_view_trim(key);
```

A view never reaches past the end of the text, so a line without `=` or an empty
file needs no special care.

## 3. Keep what you need in an arena

Views into the file are useless once the file is closed, so the settings are
copied. Inside `SC_WITH_ARENA`, every `NEW` and `sc_cstr_from_view` allocates
from the arena:

```c
SC_WITH_ARENA(&config->arena) {
    s = NEW(setting_t);
    if (!s) break;
    s->key   = sc_cstr_from_view(key);
    s->value = sc_cstr_from_view(value);
}
```

Leave the block with `break`, not with `return`: that works on every compiler.

## 4. Free it all at once

A config with a thousand settings is still one `sc_arena_destroy`. That also
makes the error path simple: a bad line in the middle of the file needs the same
single call.

## Try it

- Later lines win over earlier ones with the same key. Why? Make it an error.
- Report *what* is wrong with a line, not only where.

The complete program is in [`solution.c`](solution.c).
