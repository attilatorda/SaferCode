# Strings and text

C strings are easy to get wrong: a forgotten `+ 1`, `strcat` into a full buffer,
`strtok` changing its input, `atoi` accepting garbage. SaferCode has four tools,
and they work together.

| You want to | Use |
|---|---|
| look at text: search, split, trim, parse | a view, `sc_view_t` |
| build a text from many parts | a string builder, `sc_string_builder_t` |
| keep a string and its length | `SC_String` |
| join a few ordinary C strings | `sc_cstr_concat`, `sc_cstr_append` |

All new strings come from the [current scope](Context-Aware-Allocation): the heap,
an arena or the stack. All of them end with a null byte, so you can pass them to
any C function.

## Views

A view is a pointer and a length. It refers to text that exists somewhere else, so
nothing is copied.

```c
sc_view_t line = SC_VIEW("  port = 8080  "), key;
int64_t   port;

sc_view_split(&line, SC_VIEW("="), &key);        /* line keeps the rest */
if (sc_view_equal(sc_view_trim(key), SC_VIEW("port")) &&
    sc_view_to_i64(sc_view_trim(line), &port) == 0)
    printf("the port is %d\n", (int)port);

printf("key: " SC_VIEW_FMT "\n", SC_VIEW_ARG(key));
```

| | |
|---|---|
| Make one | `SC_VIEW("literal")`, `sc_view(cstr)`, `sc_view_n(data, length)`, `sc_view_of(string)` |
| Compare | `sc_view_equal`, `sc_view_equal_nocase`, `sc_view_compare`, `sc_view_starts_with`, `sc_view_ends_with` |
| Search | `sc_view_find`, `sc_view_rfind` (a position or `SC_VIEW_NOT_FOUND`), `sc_view_contains` |
| Cut | `sc_view_slice`, `sc_view_from`, `sc_view_trim`, `sc_view_trim_start`, `sc_view_trim_end` |
| Loop | `sc_view_split`, `sc_view_line` (understands `\r\n`) |
| Parse | `sc_view_to_i64`, `sc_view_to_u64`, `sc_view_to_f64` |
| New string | `sc_cstr_from_view`, `sc_string_from_view`, `sc_view_replace`, `sc_view_lower`, `sc_view_upper` |

Positions outside the text are cut to its end, so a slice cannot reach past it. The
number functions return -1 for anything that is not exactly one number in range:
`""`, `"12abc"`, `" 1"`, or too large. `"1.5"` is always 1.5, also after `setlocale` for a
language that writes `1,5`.

A view is only valid as long as the text it refers to. Do not keep a view of a
string that you free or append to.

## String builder

```c
#include "sc_string_builder.h"

SC_String *make_list(const int *values, int count) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (int i = 0; i < count; i++) {
        if (i > 0) sc_sb_append_cstr(&sb, ", ");
        sc_sb_append_printf(&sb, "%d", values[i]);
    }
    SC_String *result = sc_sb_finish(&sb);       /* NULL if anything failed */
    return result;
}
```

You need to check only once, at the end: after a failure the builder ignores
further appends, and `sc_sb_finish` returns `NULL`. Finishing does not copy the
text. If you give up before that, call `sc_sb_free`.

There are also `sc_sb_append_char`, `_string`, `_view`, and `_u8` to `_u64` for
binary data.

## SC_String

```c
SC_String *s = sc_string_from_cstr("Hello");
if (s && sc_string_append(&s, ", world", 7) == 0)
    printf("%s has %u bytes\n", s->data, (unsigned)s->length);
sc_string_free(s);
```

The length is stored in front of the text, so finding it takes no time, and the
text may contain null bytes. `sc_string_append` may move the string, which is why
it takes the address of your pointer. If it fails, the string is unchanged.

## Plain C strings

```c
char *path = sc_cstr_concat("/home/", "user");
if (path && sc_cstr_append(&path, "/notes.txt") == 0)
    puts(path);
FREE(path);
```

In an arena or stack scope the newest string grows in place.

## UTF-8

Everything above works on bytes. That is safe for UTF-8: searching, splitting and
replacing never cut a character in half. Use `sc_utf8.h` where single characters
matter:

```c
#include "sc_utf8.h"

void example(sc_view_t text) {
    printf("%d characters in %d bytes\n", (int)sc_utf8_count(text), (int)text.length);

    sc_view_t rest = text;
    uint32_t  c;
    while (sc_utf8_next(&rest, &c)) printf("U+%04X ", (unsigned)c);

    sc_view_t title = sc_utf8_cut(text, 80);     /* at most 80 bytes, no half character */
    printf(SC_VIEW_FMT "\n", SC_VIEW_ARG(title));
}
```

| | |
|---|---|
| `sc_utf8_valid(text)` | check what comes from outside |
| `sc_utf8_repair(text)` | a valid copy, with U+FFFD for each broken part |
| `sc_utf8_slice(text, start, count)` | like `sc_view_slice`, but counted in characters |
| `sc_utf8_encode(c, out)`, `sc_sb_append_codepoint(&sb, c)` | from a number to UTF-8 |
| `sc_utf8_to_utf16`, `sc_utf8_from_utf16` | for the Windows functions that end in `W` |

Broken text is never an error and never read past its end.

A character is a Unicode code point. What a reader sees as one letter can be several
of them, such as an emoji with a skin tone. Upper and lower case cover A to Z only.
