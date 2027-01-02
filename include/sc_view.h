#ifndef SC_VIEW_H
#define SC_VIEW_H

/*
 * sc_view.h
 * String views: look at part of a text without copying it.
 *
 * @sc_version 1.0.1
 *
 * A view is a pointer and a length. It can show a C string, an SC_String, a
 * line of a memfile, or a piece of any of them. Taking a view allocates
 * nothing and never reads past the end of the text.
 *
 *   sc_view_t rest = sc_view("name = SaferCode ; size = 12"), item;
 *   while (sc_view_split(&rest, SC_VIEW(";"), &item)) {
 *       sc_view_t key;
 *       sc_view_split(&item, SC_VIEW("="), &key);       // item is now the value
 *       key  = sc_view_trim(key);
 *       item = sc_view_trim(item);
 *       printf(SC_VIEW_FMT "\n", SC_VIEW_ARG(key));
 *   }
 *
 * A view does not own the text: it is valid for as long as the text is. To keep
 * it, copy it with sc_string_from_view() or sc_cstr_from_view(). Those and the
 * other functions that return a new string use ALLOC (see sc_alloc.h), so they
 * follow the arena or stack scope you are in.
 *
 * Everything here works on bytes. UTF-8 text is fine, but upper and lower case
 * only covers A to Z.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_string.h"

SC_HEADER_BEGIN

typedef struct {
    const char *data;      /* not null-terminated; never NULL if length > 0 */
    size_t      length;
} sc_view_t;

/* A string literal, with its length known at compile time. */
#define SC_VIEW(literal) sc_view_n("" literal, sizeof(literal) - 1)

/* For printf: printf("<" SC_VIEW_FMT ">", SC_VIEW_ARG(v)); */
#define SC_VIEW_FMT      "%.*s"
#define SC_VIEW_ARG(v)   ((v).length > INT32_MAX ? INT32_MAX : (int)(v).length), \
                         ((v).data ? (v).data : "")

#define SC_VIEW_NOT_FOUND SIZE_MAX

/* ======================================================================
 * Making views
 * ====================================================================== */
static inline sc_view_t sc_view_n(const char *data, size_t length) {
    sc_view_t v;
    v.data   = data ? data : "";
    v.length = data ? length : 0;
    return v;
}

/* A null-terminated string. NULL gives an empty view. */
static inline sc_view_t sc_view(const char *cstr) {
    return sc_view_n(cstr, cstr ? strlen(cstr) : 0);
}

static inline sc_view_t sc_view_of(const SC_String *s) {
    return sc_view_n(s ? s->data : NULL, s ? s->length : 0);
}

/* Up to `length` bytes from position `start`, cut to what there is. */
static inline sc_view_t sc_view_slice(sc_view_t v, size_t start, size_t length) {
    if (start > v.length) start = v.length;
    if (length > v.length - start) length = v.length - start;
    return sc_view_n(v.data ? v.data + start : NULL, length);
}

/* Everything from position `start`. */
static inline sc_view_t sc_view_from(sc_view_t v, size_t start) {
    return sc_view_slice(v, start, SIZE_MAX);
}

/* ======================================================================
 * Comparing
 * ====================================================================== */
static inline int sc_view_equal(sc_view_t a, sc_view_t b) {
    return a.length == b.length && (a.length == 0 || memcmp(a.data, b.data, a.length) == 0);
}

/* Byte-wise order: negative, 0 or positive. */
static inline int sc_view_compare(sc_view_t a, sc_view_t b) {
    size_t common = a.length < b.length ? a.length : b.length;
    int cmp = common ? memcmp(a.data, b.data, common) : 0;
    return cmp != 0 ? cmp : (a.length > b.length) - (a.length < b.length);
}

static inline char _sc_ascii_lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static inline char _sc_ascii_upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

static inline int sc_view_equal_nocase(sc_view_t a, sc_view_t b) {
    if (a.length != b.length) return 0;
    for (size_t i = 0; i < a.length; i++)
        if (_sc_ascii_lower(a.data[i]) != _sc_ascii_lower(b.data[i])) return 0;
    return 1;
}

static inline int sc_view_starts_with(sc_view_t v, sc_view_t prefix) {
    return v.length >= prefix.length && sc_view_equal(sc_view_slice(v, 0, prefix.length), prefix);
}
static inline int sc_view_ends_with(sc_view_t v, sc_view_t suffix) {
    return v.length >= suffix.length && sc_view_equal(sc_view_from(v, v.length - suffix.length), suffix);
}

/* ======================================================================
 * Searching: a position, or SC_VIEW_NOT_FOUND
 * ====================================================================== */
static inline size_t sc_view_find(sc_view_t v, sc_view_t what) {
    if (what.length == 0) return 0;
    for (size_t at = 0; what.length <= v.length - at; at++) {
        /* jump to the next place where the first byte fits */
        const char *p = (const char*)memchr(v.data + at, what.data[0], v.length - at - what.length + 1);
        if (!p) break;
        at = (size_t)(p - v.data);
        if (memcmp(p, what.data, what.length) == 0) return at;
    }
    return SC_VIEW_NOT_FOUND;
}

/* The last occurrence. */
static inline size_t sc_view_rfind(sc_view_t v, sc_view_t what) {
    if (what.length > v.length) return SC_VIEW_NOT_FOUND;
    if (what.length == 0) return v.length;
    for (size_t at = v.length - what.length + 1; at-- > 0; )
        if (memcmp(v.data + at, what.data, what.length) == 0) return at;
    return SC_VIEW_NOT_FOUND;
}

static inline int sc_view_contains(sc_view_t v, sc_view_t what) {
    return sc_view_find(v, what) != SC_VIEW_NOT_FOUND;
}

/* ======================================================================
 * Trimming and splitting
 * ====================================================================== */
static inline int _sc_is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

static inline sc_view_t sc_view_trim_start(sc_view_t v) {
    size_t n = 0;
    while (n < v.length && _sc_is_space(v.data[n])) n++;
    return sc_view_from(v, n);
}
static inline sc_view_t sc_view_trim_end(sc_view_t v) {
    while (v.length > 0 && _sc_is_space(v.data[v.length - 1])) v.length--;
    return v;
}
static inline sc_view_t sc_view_trim(sc_view_t v) {
    return sc_view_trim_end(sc_view_trim_start(v));
}

/* Take the part up to the next separator off the front of *rest. Returns 1 and
 * sets *part, or 0 when nothing is left. Made for loops:
 *
 *   while (sc_view_split(&rest, SC_VIEW(","), &part)) { ... }
 *
 * "a,,b" gives "a", "" and "b". "a," gives "a" and "". An empty text gives one
 * empty part. After the last part, rest.data is NULL. */
static inline int sc_view_split(sc_view_t *rest, sc_view_t separator, sc_view_t *part) {
    if (!rest || !part || !rest->data) return 0;
    size_t at = separator.length ? sc_view_find(*rest, separator) : SC_VIEW_NOT_FOUND;
    *part = sc_view_slice(*rest, 0, at);
    if (at == SC_VIEW_NOT_FOUND) { rest->data = NULL; rest->length = 0; }
    else *rest = sc_view_from(*rest, at + separator.length);
    return 1;
}

/* The same for lines, without their \n or \r\n. A newline at the very end does
 * not start another line. */
static inline int sc_view_line(sc_view_t *rest, sc_view_t *line) {
    if (!rest || rest->length == 0 || !sc_view_split(rest, sc_view_n("\n", 1), line)) return 0;
    if (line->length > 0 && line->data[line->length - 1] == '\r') line->length--;
    return 1;
}

/* ======================================================================
 * Numbers: 0 on success, -1 if the view is not exactly one number that fits
 *
 * Unlike atoi() and strtol(), these reject "", "12abc", " 12" and values that
 * are out of range. *out is only set on success.
 * ====================================================================== */
static inline int sc_view_to_u64(sc_view_t v, uint64_t *out) {
    uint64_t n = 0;
    if (!out || v.length == 0) return -1;
    for (size_t i = 0; i < v.length; i++) {
        unsigned digit = (unsigned)(unsigned char)v.data[i] - '0';
        if (digit > 9 || n > (UINT64_MAX - digit) / 10) return -1;
        n = n * 10 + digit;
    }
    *out = n;
    return 0;
}

static inline int sc_view_to_i64(sc_view_t v, int64_t *out) {
    uint64_t n;
    int negative = v.length > 0 && v.data[0] == '-';
    if (!out) return -1;
    if (v.length > 1 && (v.data[0] == '-' || v.data[0] == '+')) v = sc_view_from(v, 1);
    if (sc_view_to_u64(v, &n) != 0) return -1;
    if (n > (uint64_t)INT64_MAX + (negative ? 1 : 0)) return -1;
    *out = !negative ? (int64_t)n : n == 0 ? 0 : -(int64_t)(n - 1) - 1;
    return 0;
}

/* After setlocale(), strtod() wants the decimal sign of that language, such as a comma,
 * in place of the point. Returns the new length. */
static inline size_t _sc_view_local_point(char *text, size_t length, size_t room) {
    char   sample[32], *point = strchr(text, '.');
    int    n     = snprintf(sample, sizeof sample, "%.1f", 1.0);
    size_t width = n > 2 && (size_t)n < sizeof sample ? (size_t)n - 2 : 0;
    if (!point || width == 0 || length + width > room) return length;
    memmove(point + width, point + 1, length - (size_t)(point - text));
    memcpy(point, sample + 1, width);
    return length + width - 1;
}

/* Up to 127 characters, in any form strtod() knows, also "inf" and "nan". A point works
 * in every locale; if the current one has another decimal sign, that works, too. 1e999
 * is out of range. 1e-999 is not: the nearest number is 0. */
static inline int sc_view_to_f64(sc_view_t v, double *out) {
    enum { LONGEST = 127 };
    char   text[LONGEST + 9], *end;
    size_t length = v.length;
    if (!out || length == 0 || length > LONGEST || _sc_is_space(v.data[0])) return -1;
    memcpy(text, v.data, length);
    text[length] = '\0';
    int before = errno;
    errno = 0;
    double d = strtod(text, &end);
    if (end != text + length) {
        length = _sc_view_local_point(text, length, sizeof text);
        errno = 0;
        d = strtod(text, &end);
    }
    int too_large = errno == ERANGE && (d > 1 || d < -1);
    errno = before;
    if (too_large || end != text + length) return -1;
    *out = d;
    return 0;
}

/* ======================================================================
 * New strings: NULL if memory runs out
 * ====================================================================== */
static inline SC_String *sc_string_from_view(sc_view_t v) {
    return v.length > UINT32_MAX ? NULL : sc_string_new(v.data ? v.data : "", (uint32_t)v.length);
}

/* A null-terminated copy, for functions that need one. Release with FREE. */
static inline char *sc_cstr_from_view(sc_view_t v) {
    size_t total;
    if (sc_size_add(v.length, 1, &total) != 0) return NULL;
    char *s = (char*)SC_CTX_ALLOC(total);
    if (!s) return NULL;
    if (v.length > 0) memcpy(s, v.data, v.length);
    s[v.length] = '\0';
    return s;
}

static inline SC_String *sc_view_lower(sc_view_t v) {
    SC_String *s = sc_string_from_view(v);
    for (uint32_t i = 0; s && i < s->length; i++) s->data[i] = _sc_ascii_lower(s->data[i]);
    return s;
}
static inline SC_String *sc_view_upper(sc_view_t v) {
    SC_String *s = sc_string_from_view(v);
    for (uint32_t i = 0; s && i < s->length; i++) s->data[i] = _sc_ascii_upper(s->data[i]);
    return s;
}

/* A copy in which every `from` is replaced by `to`. */
static inline SC_String *sc_view_replace(sc_view_t v, sc_view_t from, sc_view_t to) {
    size_t count = 0, at, length;
    sc_view_t rest = v;
    if (from.length == 0) return sc_string_from_view(v);
    while ((at = sc_view_find(rest, from)) != SC_VIEW_NOT_FOUND) {
        count++;
        rest = sc_view_from(rest, at + from.length);
    }
    if (sc_size_mul(count, to.length, &length) != 0 ||
        sc_size_add(length, v.length - count * from.length, &length) != 0 ||
        length > UINT32_MAX) return NULL;

    SC_String *s = sc_string_new(NULL, (uint32_t)length);
    if (!s) return NULL;
    char *out = s->data;
    for (rest = v; (at = sc_view_find(rest, from)) != SC_VIEW_NOT_FOUND; ) {
        if (at > 0)         { memcpy(out, rest.data, at);      out += at; }
        if (to.length > 0)  { memcpy(out, to.data, to.length); out += to.length; }
        rest = sc_view_from(rest, at + from.length);
    }
    if (rest.length > 0) memcpy(out, rest.data, rest.length);
    return s;
}

SC_HEADER_END

#define SC_VIEW_VERSION_MAJOR 1
#define SC_VIEW_VERSION_MINOR 0
#define SC_VIEW_VERSION_PATCH 1

#endif /* SC_VIEW_H */
