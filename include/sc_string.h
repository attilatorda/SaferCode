#ifndef SC_STRING_H
#define SC_STRING_H

/*
 * sc_string.h
 * Length-prefixed string.
 *
 * @sc_version 0.10.0
 *
 * Layout: struct { uint32_t length; char data[]; }
 *   - data is NOT null-terminated. Print it with "%.*s", (int)s->length, s->data.
 *   - length counts bytes, so UTF-8 and embedded zeros are fine.
 *   - one contiguous block, so it can be copied or stored as it is.
 *
 * Functions that create a string return NULL if memory runs out or the text
 * does not fit in 32 bits. Free the result with sc_string_free(), unless it
 * came from an arena.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_raii.h"

SC_HEADER_BEGIN

typedef struct {
    uint32_t length;
    char     data[];
} SC_String;

/* Copy len bytes from src. If src is NULL the content is zero-filled. */
static inline SC_String *sc_string_new(const char *src, uint32_t len) {
    size_t total;
    if (sc_size_add(sizeof(SC_String), len, &total) != 0) return NULL;
    SC_String *s = (SC_String*)SC_ALLOC(total);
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

/* For heap strings only; arena strings are freed with their arena. */
static inline void sc_string_free(SC_String *s) {
    SC_FREE(s);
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
#define SC_STRING_VERSION_MINOR 10
#define SC_STRING_VERSION_PATCH 0

#endif /* SC_STRING_H */
