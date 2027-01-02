#ifndef SC_VEC_H
#define SC_VEC_H

/*
 * sc_vec.h
 * A growing array of any type, used like an ordinary pointer.
 *
 * @sc_version 2.0.1
 *
 *   int *numbers = NULL;                     // an empty vector
 *   if (SC_VEC_PUSH(numbers, 42) != 0) ...   // -1 if memory runs out
 *   numbers[0]++;                            // like any array
 *   SC_VEC_AT(numbers, i) = 7;               // the same, with a check
 *   for (size_t i = 0; i < SC_VEC_LEN(numbers); i++) ...
 *   SC_VEC_FREE(numbers);                    // and NULL again
 *
 * The length is stored in front of the first element. Always start with NULL,
 * and only use these macros on a pointer that came from them.
 *
 * Memory comes from the scope in which the vector gets its first element (see
 * sc_alloc.h), and it stays there when the vector grows. In an arena the newest
 * vector grows in place.
 *
 * Rules
 *   - Growing may move the elements. Pointers to them are invalid after
 *     PUSH, INSERT, APPEND, RESIZE and RESERVE, as with std::vector.
 *   - Macros may evaluate the vector and the index more than once. The pushed
 *     value is evaluated once. It may read the vector, as in
 *     SC_VEC_PUSH(v, SC_VEC_LAST(v)), but must not add to it or remove from it.
 *   - To let a function add to your vector, pass it the address of the pointer
 *     and write SC_VEC_PUSH(*list, x).
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_access.h"
#include "sc_alloc.h"
#include "sc_raii.h"

SC_HEADER_BEGIN

typedef union {
    struct { size_t length, capacity; } f;
    unsigned char pad[16];      /* keeps the elements aligned */
} _sc_vec_head_t;

static inline _sc_vec_head_t *_sc_vec_head(const void *vec) {
    return (_sc_vec_head_t*)(uintptr_t)vec - 1;
}
static inline size_t _sc_vec_length(const void *vec)   { return vec ? _sc_vec_head(vec)->f.length : 0; }
static inline size_t _sc_vec_capacity(const void *vec) { return vec ? _sc_vec_head(vec)->f.capacity : 0; }
/* NULL for an empty vector. */
static inline const void *_sc_vec_end(const void *vec, size_t element) {
    size_t length = _sc_vec_length(vec);
    return length ? (const char*)vec + length * element : NULL;
}
/* Makes an expression usable as a statement without a warning. */
static inline int _sc_vec_status(int status) { return status; }

/* `variable` is the address of the vector, whatever its type. */
_SC_COLD_FUNCTION int _sc_vec_reserve(void *variable, size_t element, size_t capacity,
                                      const char *file, int line) {
    void  *vec;
    size_t total;
    memcpy(&vec, variable, sizeof vec);
    if (capacity <= _sc_vec_capacity(vec)) return 0;
    if (sc_size_mul(capacity, element, &total) != 0 ||
        sc_size_add(total, sizeof(_sc_vec_head_t), &total) != 0) return -1;
    _sc_vec_head_t *head = (_sc_vec_head_t*)_sc_realloc_at(
        _sc_ctx.current, vec ? _sc_vec_head(vec) : NULL, total, file, line);
    if (!head) return -1;
    if (!vec) head->f.length = 0;
    head->f.capacity = capacity;
    vec = head + 1;
    memcpy(variable, &vec, sizeof vec);
    return 0;
}

/* Make room for `extra` more elements. */
static inline int _sc_vec_grow(void *variable, const void *vec, size_t element, size_t extra,
                               const char *file, int line) {
    size_t length = _sc_vec_length(vec), capacity = _sc_vec_capacity(vec), needed;
    if (extra <= capacity - length) return 0;
    if (sc_size_add(length, extra, &needed) != 0) return -1;
    return _sc_vec_reserve(variable, element, _sc_grow_capacity(capacity, needed, 8), file, line);
}

/* Where the next element goes. Only after _sc_vec_grow(): the vector is not NULL. */
static inline size_t _sc_vec_next(const void *vec) { return _sc_vec_head(vec)->f.length; }
/* The new element is in its place. */
static inline int _sc_vec_added(void *vec) {
    _sc_vec_head(vec)->f.length++;
    return 0;
}

/* Returns the index of the element that is removed. */
static inline size_t _sc_vec_pop(void *vec, const char *file, int line) {
    size_t length = _sc_vec_length(vec);
    if (length == 0) { sc_panicf("SC_VEC_POP from an empty vector at %s:%d", file, line); abort(); }
    return _sc_vec_head(vec)->f.length = length - 1;
}

/* SC_VEC_INSERT puts the new element behind the last one and then moves it to its
 * place. So the value may come from the same vector: nothing has moved when it is read. */
static inline int _sc_vec_insert_begin(void *variable, size_t element, size_t index,
                                       const char *file, int line) {
    void *vec;
    memcpy(&vec, variable, sizeof vec);
    (void)_sc_index(index, _sc_vec_length(vec) + 1, file, line);
    return _sc_vec_grow(variable, vec, element, 1, file, line);
}
static inline void _sc_vec_insert_end(void *vec, size_t element, size_t index) {
    size_t length = ++_sc_vec_head(vec)->f.length;
    char  *start  = (char*)vec + index * element, *end = (char*)vec + length * element;
    char   piece[256];
    for (size_t n; element > 0; element -= n) {
        n = element < sizeof piece ? element : sizeof piece;
        memcpy(piece, end - n, n);
        memmove(start + n, start, (size_t)(end - start) - n);
        memcpy(start, piece, n);
    }
}

static inline void _sc_vec_remove(void *vec, size_t element, size_t index, int keep_order,
                                  const char *file, int line) {
    size_t length = _sc_vec_length(vec);
    char  *gap;
    (void)_sc_index(index, length, file, line);
    gap = (char*)vec + index * element;
    if (keep_order)              memmove(gap, gap + element, (length - index - 1) * element);
    else if (index + 1 < length) memcpy(gap, (char*)vec + (length - 1) * element, element);
    _sc_vec_head(vec)->f.length = length - 1;
}

static inline int _sc_vec_append(void *variable, size_t element, const void *data, size_t count,
                                 const char *file, int line) {
    char *vec;
    memcpy(&vec, variable, sizeof vec);
    size_t length = _sc_vec_length(vec);
    if (count == 0) return 0;
    if (!data) return -1;
    /* The data may be a part of this vector, which is about to move. */
    uintptr_t from = (uintptr_t)data, start = (uintptr_t)vec;
    int inside = vec && from >= start && from < start + length * element;
    if (_sc_vec_grow(variable, vec, element, count, file, line) != 0) return -1;
    memcpy(&vec, variable, sizeof vec);
    memmove(vec + length * element, inside ? vec + (from - start) : (const char*)data, count * element);
    _sc_vec_head(vec)->f.length = length + count;
    return 0;
}

static inline int _sc_vec_resize(void *variable, size_t element, size_t count, const char *file, int line) {
    char *vec;
    memcpy(&vec, variable, sizeof vec);
    size_t length = _sc_vec_length(vec);
    if (count > length) {
        if (_sc_vec_grow(variable, vec, element, count - length, file, line) != 0) return -1;
        memcpy(&vec, variable, sizeof vec);
        memset(vec + length * element, 0, (count - length) * element);
    }
    if (vec) _sc_vec_head(vec)->f.length = count;
    return 0;
}

static inline void _sc_vec_free(void *variable, const char *file, int line) {
    void *vec, *none = NULL;
    memcpy(&vec, variable, sizeof vec);
    if (vec) _sc_free_at(_sc_vec_head(vec), file, line);
    memcpy(variable, &none, sizeof none);
}
static inline void _sc_auto_vec(void *variable) { _sc_vec_free(variable, "AUTO_VEC", 0); }

/* ======================================================================
 * Size. NULL is an empty vector.
 * ====================================================================== */
#define SC_VEC_LEN(vec)      _sc_vec_length(vec)
#define SC_VEC_CAPACITY(vec) _sc_vec_capacity(vec)
#define SC_VEC_CLEAR(vec)    ((void)_sc_vec_resize(&(vec), sizeof *(vec), 0, __FILE__, __LINE__))

/* ======================================================================
 * Changing: 0, or -1 if memory runs out. The vector is then unchanged.
 * ====================================================================== */
#define SC_VEC_PUSH(vec, ...) \
    _sc_vec_status(_sc_vec_grow(&(vec), (vec), sizeof *(vec), 1, __FILE__, __LINE__) == 0 \
        ? ((vec)[_sc_vec_next(vec)] = (__VA_ARGS__), _sc_vec_added(vec)) : -1)

/* Insert in front of the element at `index`. The length is allowed, too. */
#define SC_VEC_INSERT(vec, index, ...) \
    _sc_vec_status(_sc_vec_insert_begin(&(vec), sizeof *(vec), (size_t)(index), __FILE__, __LINE__) == 0 \
        ? ((vec)[_sc_vec_next(vec)] = (__VA_ARGS__), \
           _sc_vec_insert_end((vec), sizeof *(vec), (size_t)(index)), 0) : -1)

/* Add `count` elements from an array of the same type. */
#define SC_VEC_APPEND(vec, data, count) \
    ((void)sizeof((vec) == (data)), \
     _sc_vec_append(&(vec), sizeof *(vec), (data), (size_t)(count), __FILE__, __LINE__))

/* Set the length. New elements are zero. */
#define SC_VEC_RESIZE(vec, count) \
    _sc_vec_resize(&(vec), sizeof *(vec), (size_t)(count), __FILE__, __LINE__)

/* Room for at least `count` elements in total, without changing the length. */
#define SC_VEC_RESERVE(vec, count) \
    _sc_vec_reserve(&(vec), sizeof *(vec), (size_t)(count), __FILE__, __LINE__)

/* ======================================================================
 * Elements. An index that does not exist is a panic.
 * ====================================================================== */
#define SC_VEC_AT(vec, index) ((vec)[SC_INDEX((index), _sc_vec_length(vec))])
#define SC_VEC_LAST(vec)      ((vec)[SC_INDEX(_sc_vec_length(vec) - 1, _sc_vec_length(vec))])
/* Remove the last element and return it. */
#define SC_VEC_POP(vec)       ((vec)[_sc_vec_pop((vec), __FILE__, __LINE__)])
/* Remove one element and close the gap. */
#define SC_VEC_REMOVE(vec, index) \
    _sc_vec_remove((vec), sizeof *(vec), (size_t)(index), 1, __FILE__, __LINE__)
/* Faster: the last element takes its place. */
#define SC_VEC_REMOVE_SWAP(vec, index) \
    _sc_vec_remove((vec), sizeof *(vec), (size_t)(index), 0, __FILE__, __LINE__)

/* SC_VEC_FOREACH(int, n, numbers) { sum += *n; } Do not add or remove inside.
 * The outer loop runs once. `0 ? (vec) : ...` only lets the compiler check the type. */
#define SC_VEC_FOREACH(type, item, vec) \
    for (const void *_sc_vec_##item = (vec), *_sc_end_##item = _sc_vec_end(_sc_vec_##item, sizeof(type)); \
         _sc_end_##item; _sc_end_##item = NULL) \
        for (type *item = 0 ? (vec) : (type*)(uintptr_t)_sc_vec_##item; item != _sc_end_##item; item++)

#define SC_VEC_FREE(vec) _sc_vec_free(&(vec), __FILE__, __LINE__)
/* AUTO_VEC int *numbers = NULL; is freed at the end of the scope. GCC, Clang. */
#define AUTO_VEC AUTO_CLEANUP(_sc_auto_vec)

SC_HEADER_END

#define SC_VEC_VERSION_MAJOR 2
#define SC_VEC_VERSION_MINOR 0
#define SC_VEC_VERSION_PATCH 1

#endif /* SC_VEC_H */
