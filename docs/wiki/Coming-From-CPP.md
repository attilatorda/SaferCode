# Coming from C++

What to use in C with SaferCode for the things you know from C++:

| C++ | SaferCode |
|---|---|
| `new`, `delete` | `NEW(type)`, `FREE(ptr)` |
| `new T[n]` | `NEW_ARRAY(T, n)`: checks the size for overflow |
| `std::pmr` allocators | `ALLOC` in `SC_WITH_ARENA`, `SC_WITH_STACK` or `SC_WITH_ALLOCATOR` |
| destructors, `std::unique_ptr` | `AUTO_FREE_PTR`, `AUTO_FILE`, `AUTO_CLEANUP(func)` |
| `std::string` | `SC_String`, or `char *` with `sc_cstr_append` |
| `std::string_view` | `sc_view_t` |
| `std::ostringstream`, `std::format` | `sc_string_builder_t` |
| `std::from_chars` | `sc_view_to_i64`, `sc_view_to_u64`, `sc_view_to_f64` |
| `std::getline`, `std::views::split` | `sc_view_line`, `sc_view_split` |
| `std::weak_ptr` | `sc_reftracker_t`: pointers become `NULL` |
| `std::ifstream` | `sc_memfile_load`, `sc_memfile_map` |
| `std::filesystem` | `sc_file.h`, for the most common operations |
| `.at()` on a byte buffer | `sc_reader_t` |
| exceptions | return values that you check, and `SC_PANIC` for what must not happen |

Not there yet: `std::vector`, `std::unordered_map`, `std::optional` and
`std::shared_ptr`. They are planned for version 1.1. Until then, `RESIZE_ARRAY`
grows an array safely.

## Two habits to change

**There is no automatic copy.** Assigning an `SC_String*` or a view copies the
pointer. Use `sc_string_clone` or `sc_cstr_from_view` when you need your own.

**Appending may move a string.** Pass the address of your pointer, and do not keep
other pointers or views into it:

```c
char *s = sc_cstr_concat("a", "b");
if (s && sc_cstr_append(&s, "c") == 0) puts(s);
FREE(s);
```

## Side by side

```cpp
std::string join(const std::vector<std::string>& parts) {
    std::string out;
    for (const auto& p : parts) { if (!out.empty()) out += ", "; out += p; }
    return out;
}
```

```c
#include "sc_string_builder.h"

SC_String *join(const char *const *parts, size_t count) {
    sc_string_builder_t out;
    sc_sb_init(&out, 0);
    for (size_t i = 0; i < count; i++) {
        if (i > 0) sc_sb_append_cstr(&out, ", ");
        sc_sb_append_cstr(&out, parts[i]);
    }
    return sc_sb_finish(&out);          /* NULL if memory ran out */
}
```
