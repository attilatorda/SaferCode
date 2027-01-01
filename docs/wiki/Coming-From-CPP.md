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
| `std::vector` | `sc_vec.h`: `SC_VEC_PUSH(list, x)`, `list[i]` |
| `std::unordered_map` | `SC_MAP_DEFINE`, `SC_STRMAP_DEFINE` |
| `std::optional` | `SC_OPTIONAL(type)` |
| `std::shared_ptr`, `std::weak_ptr` | `SC_RC_NEW`, `sc_rc_retain`, `sc_rc_weak` |
| pointers that notice when their target is gone | `sc_reftracker_t` sets them to `NULL` |
| `std::ifstream` | `sc_memfile_load`, `sc_memfile_map` |
| `std::filesystem` | `sc_file.h`, for the most common operations |
| `.at()` | `SC_AT`, `GETS`, `SC_VEC_AT`; `sc_reader_t` for byte buffers |
| `std::thread`, `std::mutex`, `std::lock_guard` | `sc_thread_start`, `sc_mutex_t`, `SC_WITH_LOCK` |
| `std::atomic<int>`, `std::call_once` | `sc_atomic_t`, `sc_once` |
| a concurrent queue | `sc_queue_t`, or `sc_ringbuf_t` without a lock |
| virtual functions, abstract classes | `SC_INTERFACE`, `SC_IMPLEMENT`, `SC_CALL` |
| `class button : public widget` | `SC_EXTENDS(widget);` and `SC_CLASS(button, widget)` |
| `dynamic_cast`, `typeid` | `SC_CAST`, `SC_ISA`, `sc_obj_class_name` |
| a list of `std::function` callbacks | `SC_SIGNAL_DEFINE`, `SC_SIGNAL_EMIT` |
| `std::chrono` and other types with a unit | `SC_UNIT_DEFINE`, `SC_UNIT_CONVERT` |
| exceptions | return values that you check, and `SC_PANIC` for what must not happen |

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
