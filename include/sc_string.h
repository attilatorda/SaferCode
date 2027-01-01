#ifndef SC_STRING_H
#define SC_STRING_H

/*
 * sc_string.h
 * Length-prefixed string.
 *
 * @sc_version 0.13.0
 *
 * Layout: struct { uint32_t length; char data[]; }
 *   - data is NOT null-terminated. Print it with "%.*s", (int)s->length, s->data.
 *   - length counts bytes, so UTF-8 and embedded zeros are fine.
 *   - one contiguous block, so it can be copied or stored as it is.
 *
 * Functions that create a string return NULL if memory runs out or the text
 * does not fit in 32 bits. They use ALLOC (see sc_alloc.h), so inside an arena
 * or stack scope the string lives there. sc_string_free() is always correct.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"

SC_HEADER_BEGIN

typedef struct {
    uint32_t length;
    char     data[];
} SC_String;

/* Copy len bytes from src. If src is NULL the content is zero-filled. */
static inline SC_String *sc_string_new(const char *src, uint32_t len) {
    size_t total;
    if (sc_size_add(sizeof(SC_String), len, &total) != 0) return NULL;
    SC_String *s = (SC_String*)SC_CTX_ALLOC(total);
    if (!s) return NULL;
    s->length = len;
    if (len > 0) {
        if (src) memcpy(s->data, src, len);
        else     memset(s->data, 0, len);
    }
    return s;
}

/* Copy a null-terminated string. NULL gives an empty string. */
static inline SC_String *sc_string_from_cstr(const char *cstr) {
    size_t len = cstr ? strlen(cstr) : 0;
    if (len > UINT32_MAX) return NULL;
    return sc_string_new(cstr, (uint32_t)len);
}

static inline SC_String *sc_string_clone(const SC_String *src) {
    return src ? sc_string_new(src->data, src->length) : NULL;
}

/* a followed by b. NULL counts as empty. */
static inline SC_String *sc_string_concat(const SC_String *a, const SC_String *b) {
    uint32_t la = a ? a->length : 0, lb = b ? b->length : 0;
    if (lb > UINT32_MAX - la) return NULL;
    SC_String *s = sc_string_new(NULL, la + lb);
    if (!s) return NULL;
    if (la > 0) memcpy(s->data, a->data, la);
    if (lb > 0) memcpy(s->data + la, b->data, lb);
    return s;
}

/* The same for C strings, e.g. to build a path. Release with FREE. */
static inline char *sc_cstr_concat(const char *a, const char *b) {
    size_t la = a ? strlen(a) : 0, lb = b ? strlen(b) : 0, total;
    if (sc_size_add(la, lb, &total) != 0 || sc_size_add(total, 1, &total) != 0) return NULL;
    char *s = (char*)SC_CTX_ALLOC(total);
    if (!s) return NULL;
    if (la > 0) memcpy(s, a, la);
    if (lb > 0) memcpy(s + la, b, lb);
    s[la + lb] = '\0';
    return s;
}

/* Append to *s, which may be NULL. *s moves if it cannot grow where it is; the
 * newest string in an arena grows in place. The data may be part of *s itself.
 * Returns 0, or -1 and leaves *s as it was. For many small pieces use
 * sc_string_builder.h, which does not resize every time. */
static inline int sc_string_append(SC_String **s, const char *data, size_t len) {
    if (!s || (!data && len > 0)) return -1;
    uint32_t old = *s ? (*s)->length : 0;
    size_t total, inside = SIZE_MAX;
    if (len > UINT32_MAX - old || sc_size_add(sizeof(SC_String) + old, len, &total) != 0) return -1;
    if (old > 0 && (uintptr_t)data - (uintptr_t)(*s)->data < old)
        inside = (size_t)((uintptr_t)data - (uintptr_t)(*s)->data);
    SC_String *bigger = (SC_String*)SC_CTX_REALLOC(*s, total);
    if (!bigger) return -1;
    if (len > 0) memmove(bigger->data + old, inside == SIZE_MAX ? data : bigger->data + inside, len);
    bigger->length = old + (uint32_t)len;
    *s = bigger;
    return 0;
}

/* The same for a C string that came from ALLOC, or NULL. */
static inline int sc_cstr_append(char **s, const char *more) {
    if (!s || !more) return -1;
    size_t old = *s ? strlen(*s) : 0, len = strlen(more), total, inside = SIZE_MAX;
    if (sc_size_add(old, len, &total) != 0 || sc_size_add(total, 1, &total) != 0) return -1;
    if (*s && (uintptr_t)more - (uintptr_t)*s <= old)
        inside = (size_t)((uintptr_t)more - (uintptr_t)*s);
    char *bigger = (char*)SC_CTX_REALLOC(*s, total);
    if (!bigger) return -1;
    if (len > 0) memmove(bigger + old, inside == SIZE_MAX ? more : bigger + inside, len);
    bigger[old + len] = '\0';
    *s = bigger;
    return 0;
}

static inline void sc_string_free(SC_String *s) {
    SC_CTX_FREE(s);
}

/* Byte-wise order: negative, 0 or positive. NULL sorts before everything. */
static inline int sc_string_compare(const SC_String *a, const SC_String *b) {
    if (!a || !b) return (a != NULL) - (b != NULL);
    uint32_t common = a->length < b->length ? a->length : b->length;
    int cmp = common ? memcmp(a->data, b->data, common) : 0;
    if (cmp != 0) return cmp;
    return (a->length > b->length) - (a->length < b->length);
}

static inline int sc_string_equal(const SC_String *a, const SC_String *b) {
    return sc_string_compare(a, b) == 0;
}

/* Copy into a buffer and null-terminate, cutting the text if it is too long. */
static inline void sc_string_to_cstr(const SC_String *s, char *out, size_t out_size) {
    if (!out || out_size == 0) return;
    size_t n = 0;
    if (s) {
        n = s->length < out_size - 1 ? s->length : out_size - 1;
        memcpy(out, s->data, n);
    }
    out[n] = '\0';
}

SC_HEADER_END

#define SC_STRING_VERSION_MAJOR 0
#define SC_STRING_VERSION_MINOR 13
#define SC_STRING_VERSION_PATCH 0

#endif /* SC_STRING_H */
