# Containers and shared objects

All of them allocate from the [current scope](Context-Aware-Allocation): the heap,
an arena or the stack.

## Vector: `sc_vec.h`

A growing array that you use like an ordinary pointer. An empty vector is `NULL`.

```c
int *numbers = NULL;
for (int i = 0; i < 100; i++)
    if (SC_VEC_PUSH(numbers, i * i) != 0) puts("out of memory");

numbers[3]++;                                 /* like any array */
SC_VEC_AT(numbers, 4) = 0;                    /* the same, but checked */
SC_VEC_FOREACH(int, n, numbers) printf("%d\n", *n);

SC_VEC_FREE(numbers);                         /* and NULL again */
```

| | |
|---|---|
| Add | `SC_VEC_PUSH(v, x)`, `SC_VEC_INSERT(v, i, x)`, `SC_VEC_APPEND(v, array, n)` |
| Remove | `SC_VEC_POP(v)`, `SC_VEC_REMOVE(v, i)`, `SC_VEC_REMOVE_SWAP(v, i)`, `SC_VEC_CLEAR(v)` |
| Size | `SC_VEC_LEN(v)`, `SC_VEC_RESIZE(v, n)`, `SC_VEC_RESERVE(v, n)`, `SC_VEC_CAPACITY(v)` |
| Read | `v[i]`, `SC_VEC_AT(v, i)`, `SC_VEC_LAST(v)`, `SC_VEC_FOREACH(type, item, v)` |
| Free | `SC_VEC_FREE(v)`, or `AUTO_VEC int *v = NULL;` with GCC and Clang |

Everything that adds returns 0, or -1 if memory runs out; the vector is then
unchanged. An index that does not exist stops the program.

Adding may move the elements. Do not keep pointers to them while you add.

## Map: `sc_map.h`

Define a map type once, outside of functions. `SC_STRMAP_DEFINE` has text as its
key and keeps its own copy of it:

```c
#include "sc_map.h"

SC_STRMAP_DEFINE(ages, int);

int example(void) {
    ages_t ages = { 0 };
    if (ages_put(&ages, SC_VIEW("Ada"), 36) != 0) return -1;

    int *age = ages_get(&ages, SC_VIEW("Ada"));       /* NULL if missing */
    if (age) printf("%d\n", *age);

    for (uint32_t i = 0; i < ages.count; i++)
        printf("%s: %d\n", ages.entries[i].key.data, ages.entries[i].value);

    ages_free(&ages);
    return 0;
}
```

For other keys, name a hash function and a comparison:

```c
#include "sc_map.h"

SC_MAP_DEFINE(names, int, const char *, sc_hash_int, SC_EQUAL);

void example(void) {
    names_t names = { 0 };
    names_put(&names, 7, "seven");
    puts(*names_get(&names, 7));
    names_free(&names);
}
```

There are `sc_hash_int`, `sc_hash_u64`, `sc_hash_pointer`, `sc_hash_cstr`,
`sc_hash_view` and `sc_hash_bytes`, with `SC_EQUAL`, `sc_equal_cstr` and
`sc_view_equal`. A struct with padding needs functions of its own.

| | |
|---|---|
| `name_put(&m, key, value)` | add or replace: 0, or -1 if memory runs out |
| `name_get(&m, key)` | pointer to the value, or `NULL` |
| `name_add(&m, key)` | pointer to the value; a new one is zero. `(*counts_add(&m, word))++` counts words |
| `name_has`, `name_remove`, `name_clear`, `name_free` | |
| `name_init(&m)` | use the current scope. A map that is only set to `{ 0 }` uses the heap |

Entries stay in the order in which you added them, until you remove one. A pointer
to a value is valid until you add or remove something.

## Pool: `sc_pool.h`

Many objects of one size that come and go in any order. Allocating and freeing
takes a few nanoseconds, and objects never move.

```c
#include "sc_pool.h"

typedef struct { float x, y; } particle_t;

void example(void) {
    sc_pool_t pool;
    if (SC_POOL_INIT(&pool, particle_t, 1000) != 0) return;
    particle_t *p = sc_pool_alloc(&pool);
    if (p) sc_pool_free(&pool, p);
    sc_pool_destroy(&pool);                   /* and everything that is left */
}
```

A pool notices when you free something twice, or something that is not one of its
objects, also in release builds. `sc_pool_init_fixed` uses your own buffer.

`SC_WITH_POOL(&pool)` makes `ALLOC` use a pool:

<!-- needs: typedef struct { int x; } node_t; node_t *parse(const char *); -->
```c
sc_pool_t pool;
if (sc_pool_init(&pool, sizeof(node_t) + SC_ALLOC_OVERHEAD, 100) != 0) return;
SC_WITH_POOL(&pool) { node_t *tree = parse("1 + 2"); }
```

## Shared objects: `sc_rc.h`

When it is not clear who uses an object last, count its owners:

```c
#include "sc_rc.h"

typedef struct { char *pixels; } image_t;

static void close_image(void *p) { FREE(((image_t*)p)->pixels); }

void example(void) {
    image_t *a = SC_RC_NEW(image_t, close_image);   /* one owner */
    image_t *b = sc_rc_retain(a);                   /* two */
    sc_rc_release(a);
    sc_rc_release(b);                               /* close_image(), then freed */
}
```

Two objects that own each other are never freed. Let one of them hold a weak
reference (`sc_rc_weak`). `sc_weak_lock` turns it into an owner, or returns `NULL`
if the object is gone.

Counting is thread-safe. The content of the object is your responsibility.

## Optional: `sc_optional.h`

A return value that may be missing, without a magic number:

```c
#include "sc_optional.h"

SC_OPTIONAL_DEFINE(int);

SC_OPTIONAL(int) find(const int *list, int count, int what) {
    for (int i = 0; i < count; i++)
        if (list[i] == what) return SC_SOME(int, i);
    return SC_NONE(int);
}

void example(const int *list, int count) {
    SC_OPTIONAL(int) at = find(list, count, 42);
    if (at.has_value) printf("at %d\n", at.value);
    printf("%d\n", SC_VALUE_OR(int, at, -1));
}
```

`SC_UNWRAP(int, at)` returns the value and stops the program if there is none.

## Checked arrays: `sc_access.h`

```c
#include "sc_access.h"

void example(int *list, int count, int i) {
    int score[10] = { 0 };
    SC_AT(score, i) = 5;                 /* the array knows its length */
    int x = GETS(list, i, count);        /* stops unless 0 <= i < count */
    WRITES(list, i, count, x + 1);
    int y = GETM(list, i, count);        /* wraps around, for ring buffers */
    WRITEM(list, i + 1, count, y);
}
```

The checks stay in release builds. `SC_ACCESS_UNCHECKED` removes them.
