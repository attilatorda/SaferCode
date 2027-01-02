/* sc_vec.h: a growing array of int. Each proof starts with any vector: any capacity up to 10^9
 * elements, any length, any content. So it holds after every sequence of operations. */
#include "contracts.h"
#include "sc_vec.h"

static size_t any_index;      /* stands for every position */

/* NULL, or a vector in any state. */
static size_t largest = 1000000000;
static int *any_vector(size_t *length, int *element) {
    size_t capacity = ANY(size_t);
    *length  = 0;
    *element = 0;
    any_index = ANY(size_t);
    if (ANY(_Bool)) return NULL;
    ASSUME(capacity <= largest);
    _sc_vec_head_t *head = (_sc_vec_head_t*)malloc(sizeof(_sc_vec_head_t) + capacity * sizeof(int));
    ASSUME(head != NULL);
    *length = ANY(size_t);
    ASSUME(*length <= capacity);
    head->f.length   = *length;
    head->f.capacity = capacity;
    int *v = (int*)(void*)(head + 1);
    if (any_index < *length) *element = v[any_index];
    return v;
}
static void free_vector(int *v) { if (v) free((_sc_vec_head_t*)(void*)v - 1); }

/* SC_VEC_PUSH adds the value behind the others, which do not change. If memory runs out, it
 * returns -1 and the vector is as before. Any vector up to 10^9 elements.
 *
 * uses: contract-of-alloc contract-of-grow
 * solver: bitwuzla
 * bug: sc_vec.h: if (extra <= capacity - length) return 0; => if (extra <= capacity - length + 1) return 0;
 * bug: sc_vec.h: if (!vec) head->f.length = 0; =>
 */
PROOF(vec_push) {
    size_t length;
    int element, value = ANY(int), *v = any_vector(&length, &element);
    int rc = SC_VEC_PUSH(v, value);
    PROVE(rc == 0 || rc == -1);
    PROVE(SC_VEC_LEN(v) == length + (rc == 0));
    PROVE(SC_VEC_LEN(v) <= SC_VEC_CAPACITY(v));
    PROVE(any_index >= length || v[any_index] == element);
    PROVE(rc == -1 || v[length] == value);
    free_vector(v);
    END_OF_PROOF;
}

/* SC_VEC_INSERT puts the value at the index, and the elements from there on move up by one. If
 * memory runs out, nothing changes. A wrong index stops the program. Any vector with room for up
 * to 6 elements, any index.
 *
 * uses: contract-of-alloc contract-of-grow
 * solver: bitwuzla
 * bug: sc_vec.h: memmove(start + n, start, (size_t)(end - start) - n); => memmove(start + n, start, (size_t)(end - start));
 * bug: sc_vec.h: (void)_sc_index(index, _sc_vec_length(vec) + 1, file, line); => (void)_sc_index(index, _sc_vec_length(vec) + 2, file, line);
 */
PROOF(vec_insert) {
    size_t length, index = ANY(size_t);
    largest = 6;
    int element, value = ANY(int), *v = any_vector(&length, &element);
    may_abort = index > length;
    int rc = SC_VEC_INSERT(v, index, value);
    PROVE(index <= length);
    PROVE(SC_VEC_LEN(v) == length + (rc == 0) && SC_VEC_LEN(v) <= SC_VEC_CAPACITY(v));
    PROVE(rc == -1 || v[index] == value);
    PROVE(any_index >= length || v[rc == 0 && any_index >= index ? any_index + 1 : any_index] == element);
    free_vector(v);
    END_OF_PROOF;
}

/* SC_VEC_REMOVE closes the gap and keeps the order, SC_VEC_REMOVE_SWAP puts the last element
 * into it. All other elements stay. A wrong index stops the program. Any
 * vector with room for up to 6 elements, any index.
 *
 * solver: bitwuzla
 * bug: sc_vec.h: (length - index - 1) * element); => (length - index) * element);
 * bug: sc_vec.h: else if (index + 1 < length) memcpy => else if (index + 2 < length) memcpy
 */
PROOF(vec_remove) {
    size_t length, index = ANY(size_t);
    largest = 6;
    int element, *v = any_vector(&length, &element);
    _Bool swap = ANY(_Bool);
    may_abort = index >= length;
    if (swap) SC_VEC_REMOVE_SWAP(v, index);
    else      SC_VEC_REMOVE(v, index);
    PROVE(index < length && SC_VEC_LEN(v) == length - 1);
    if (any_index < length && any_index != index) {
        size_t now = swap ? (any_index == length - 1 ? index : any_index) : any_index - (any_index > index);
        PROVE(now < length - 1 && v[now] == element);
    }
    free_vector(v);
    END_OF_PROOF;
}

/* SC_VEC_APPEND adds all elements of an array, also if the array is a part of the vector
 * itself, which may move. Any vector with room for up to 6 elements, any part of it.
 *
 * uses: contract-of-alloc contract-of-grow
 * solver: bitwuzla
 * bug: sc_vec.h: inside ? vec + (from - start) : (const char*)data => (const char*)data
 * bug: sc_vec.h: _sc_vec_head(vec)->f.length = length + count; => _sc_vec_head(vec)->f.length += 1;
 */
PROOF(vec_append_itself) {
    size_t length, from = ANY(size_t), count = ANY(size_t), k = ANY(size_t);
    largest = 6;
    int element, *v = any_vector(&length, &element);
    ASSUME(v && from <= length && count <= length - from);
    int added = k < count ? v[from + k] : 0;
    int rc = SC_VEC_APPEND(v, v + from, count);
    PROVE(rc == 0 || rc == -1);
    PROVE(SC_VEC_LEN(v) == (rc == 0 ? length + count : length) && SC_VEC_LEN(v) <= SC_VEC_CAPACITY(v));
    PROVE(any_index >= length || v[any_index] == element);
    PROVE(rc == -1 || k >= count || v[length + k] == added);
    free_vector(v);
    END_OF_PROOF;
}

/* Removing the last element gives its value. Every index that does not exist stops the program,
 * and so does SC_VEC_POP of an empty vector. Any vector up to 10^9 elements, any index.
 *
 * bug: sc_vec.h: return _sc_vec_head(vec)->f.length = length - 1; => return (_sc_vec_head(vec)->f.length = length - 1) + 1;
 * bug: sc_vec.h: if (length == 0) { sc_panicf("SC_VEC_POP => if (length == 1) { sc_panicf("SC_VEC_POP
 */
PROOF(vec_at_pop) {
    size_t length, index = ANY(size_t);
    int element, *v = any_vector(&length, &element);
    if (ANY(_Bool)) {
        may_abort = index >= length;
        int got = SC_VEC_AT(v, index);
        PROVE(index < length);
        PROVE(index != any_index || got == element);
    } else {
        may_abort = length == 0;
        int got = SC_VEC_POP(v);
        PROVE(length > 0 && SC_VEC_LEN(v) == length - 1);
        PROVE(any_index != length - 1 || got == element);
        PROVE(any_index >= length - 1 || v[any_index] == element);
    }
    free_vector(v);
    END_OF_PROOF;
}

/* SC_VEC_RESIZE sets the length. New elements are zero, the others stay. If memory runs out,
 * nothing changes. Any vector up to 10^9 elements, any new length.
 *
 * uses: contract-of-alloc contract-of-grow
 * solver: bitwuzla
 * bug: sc_vec.h: memset(vec + length * element, 0, (count - length) * element); =>
 * bug: sc_vec.h: if (capacity <= _sc_vec_capacity(vec)) return 0; => if (capacity <= _sc_vec_capacity(vec) + 1) return 0;
 */
PROOF(vec_resize) {
    size_t length, count = ANY(size_t);
    int element, *v = any_vector(&length, &element);
    int rc = SC_VEC_RESIZE(v, count);
    size_t now = SC_VEC_LEN(v);
    PROVE(rc == 0 || (rc == -1 && count > length));
    PROVE(now == (rc == 0 ? count : length) && now <= SC_VEC_CAPACITY(v));
    if (any_index < now) PROVE(v[any_index] == (any_index < length ? element : 0));
    free_vector(v);
    END_OF_PROOF;
}
