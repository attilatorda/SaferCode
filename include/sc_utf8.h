#ifndef SC_UTF8_H
#define SC_UTF8_H

/*
 * sc_utf8.h
 * Work with the characters of UTF-8 text instead of its bytes.
 *
 * @sc_version 1.2.0
 *
 *   sc_view_t rest = sc_view("Zürich");
 *   uint32_t  c;
 *   while (sc_utf8_next(&rest, &c)) printf("U+%04X\n", (unsigned)c);
 *
 *   sc_utf8_count(text)          6, while text.length is 7
 *   sc_utf8_slice(text, 0, 2)    "Zü"
 *   sc_utf8_cut(text, 2)         "Z", because "ü" needs two bytes
 *
 * Everything else in sc_view.h and sc_string.h works with UTF-8 as it is:
 * finding, splitting, replacing and comparing never cut a character in half.
 *
 * Broken text is never an error and never read past its end. Each broken part
 * counts as one U+FFFD, the replacement character, as in web browsers.
 *
 * A "character" here is a Unicode code point. What a reader sees as one letter
 * can be several of them, for example a letter and an accent, or an emoji with
 * a skin tone. Upper and lower case exist for ASCII only (sc_view_upper).
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_string.h"
#include "sc_view.h"

SC_HEADER_BEGIN

/* Stands for text that is not valid UTF-8. */
#define SC_UTF8_REPLACEMENT UINT32_C(0xFFFD)

/* Read one character from n > 0 bytes. Returns how many bytes it has. Broken
 * text gives U+FFFD and sets *broken, if that is not NULL. */
static inline size_t _sc_utf8_decode(const char *text, size_t n, uint32_t *codepoint, int *broken) {
    const unsigned char *s = (const unsigned char*)text;
    unsigned char lowest = 0x80, highest = 0xBF;
    size_t        more;
    uint32_t      c = s[0];
    if (c < 0x80) { *codepoint = c; return 1; }
    /* The limits for the second byte rule out characters that are encoded with
     * more bytes than needed, UTF-16 surrogates, and numbers over 0x10FFFF. */
    if      (c >= 0xC2 && c <= 0xDF) { more = 1; c &= 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) {
        more = 2;
        if (c == 0xE0) lowest  = 0xA0;
        if (c == 0xED) highest = 0x9F;
        c &= 0x0F;
    } else if (c >= 0xF0 && c <= 0xF4) {
        more = 3;
        if (c == 0xF0) lowest  = 0x90;
        if (c == 0xF4) highest = 0x8F;
        c &= 0x07;
    } else {
        *codepoint = SC_UTF8_REPLACEMENT;
        if (broken) *broken = 1;
        return 1;
    }
    for (size_t i = 1; i <= more; i++) {
        if (i >= n || s[i] < lowest || s[i] > highest) {
            *codepoint = SC_UTF8_REPLACEMENT;
            if (broken) *broken = 1;
            return i;
        }
        c = (c << 6) | (s[i] & 0x3Fu);
        lowest  = 0x80;
        highest = 0xBF;
    }
    *codepoint = c;
    return more + 1;
}

/* Take the first character off *rest. 1, or 0 at the end of the text. */
static inline int sc_utf8_next(sc_view_t *rest, uint32_t *codepoint) {
    if (rest->length == 0) return 0;
    size_t n = _sc_utf8_decode(rest->data, rest->length, codepoint, NULL);
    rest->data   += n;
    rest->length -= n;
    return 1;
}

/* Write a character as 1 to 4 bytes, without a null terminator, and return how
 * many. A number that is not a character becomes U+FFFD. */
static inline size_t sc_utf8_encode(uint32_t codepoint, char out[4]) {
    uint32_t c = codepoint;
    if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) c = SC_UTF8_REPLACEMENT;
    if (c < 0x80) {
        out[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        out[0] = (char)(unsigned char)(0xC0 | (c >> 6));
        out[1] = (char)(unsigned char)(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = (char)(unsigned char)(0xE0 | (c >> 12));
        out[1] = (char)(unsigned char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(unsigned char)(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = (char)(unsigned char)(0xF0 | (c >> 18));
    out[1] = (char)(unsigned char)(0x80 | ((c >> 12) & 0x3F));
    out[2] = (char)(unsigned char)(0x80 | ((c >> 6) & 0x3F));
    out[3] = (char)(unsigned char)(0x80 | (c & 0x3F));
    return 4;
}

/* 1 if all of the text is valid. Check what comes from outside with this. */
static inline int sc_utf8_valid(sc_view_t text) {
    int      broken = 0;
    uint32_t c;
    for (size_t i = 0; i < text.length && !broken; )
        i += _sc_utf8_decode(text.data + i, text.length - i, &c, &broken);
    return !broken;
}

/* The number of characters. */
static inline size_t sc_utf8_count(sc_view_t text) {
    size_t   count = 0;
    uint32_t c;
    while (sc_utf8_next(&text, &c)) count++;
    return count;
}

/* Up to `count` characters from number `start`, cut to what there is. */
static inline sc_view_t sc_utf8_slice(sc_view_t text, size_t start, size_t count) {
    uint32_t c;
    while (start > 0 && sc_utf8_next(&text, &c)) start--;
    sc_view_t rest = text;
    while (count > 0 && sc_utf8_next(&rest, &c)) count--;
    return sc_view_slice(text, 0, text.length - rest.length);
}

/* As much from the start as fits into max_bytes, without cutting a character
 * in half. For buffers and database columns of a fixed size. */
static inline sc_view_t sc_utf8_cut(sc_view_t text, size_t max_bytes) {
    uint32_t c;
    size_t   end = max_bytes;
    if (text.length <= max_bytes) return text;
    /* The character that crosses the limit starts at most 3 bytes before it. */
    while (end > 0 && max_bytes - end < 3 && ((unsigned char)text.data[end] & 0xC0) == 0x80) end--;
    if (end < max_bytes && end + _sc_utf8_decode(text.data + end, text.length - end, &c, NULL) <= max_bytes)
        end = max_bytes;
    return sc_view_slice(text, 0, end);
}

/* A copy that is valid: each broken part becomes U+FFFD. NULL if memory runs
 * out. */
static inline SC_String *sc_utf8_repair(sc_view_t text) {
    size_t    length = 0;
    uint32_t  c;
    char      bytes[4];
    sc_view_t rest = text;
    while (sc_utf8_next(&rest, &c))
        if (sc_size_add(length, sc_utf8_encode(c, bytes), &length) != 0) return NULL;
    if (length > UINT32_MAX) return NULL;
    SC_String *s = sc_string_new(NULL, (uint32_t)length);
    if (!s) return NULL;
    size_t at = 0;
    for (rest = text; sc_utf8_next(&rest, &c); ) {
        size_t n = sc_utf8_encode(c, bytes);
        memcpy(s->data + at, bytes, n);
        at += n;
    }
    return s;
}

/* ======================================================================
 * UTF-16, for the Windows functions whose names end in W
 * ====================================================================== */

/* A null-terminated copy. *units, if not NULL, gets its length. Release it
 * with FREE. NULL if memory runs out. */
static inline uint16_t *sc_utf8_to_utf16(sc_view_t text, size_t *units) {
    size_t    length = 0, bytes;
    uint32_t  c;
    sc_view_t rest = text;
    while (sc_utf8_next(&rest, &c)) length += c >= 0x10000 ? 2 : 1;   /* at most text.length */
    if (sc_size_mul(length + 1, sizeof(uint16_t), &bytes) != 0) return NULL;
    uint16_t *out = (uint16_t*)SC_CTX_ALLOC(bytes);
    if (!out) return NULL;
    size_t at = 0;
    for (rest = text; sc_utf8_next(&rest, &c); ) {
        if (c >= 0x10000) {
            c -= 0x10000;
            out[at++] = (uint16_t)(0xD800 | (c >> 10));
            out[at++] = (uint16_t)(0xDC00 | (c & 0x3FF));
        } else {
            out[at++] = (uint16_t)c;
        }
    }
    out[at] = 0;
    if (units) *units = at;
    return out;
}

static inline uint32_t _sc_utf16_next(const uint16_t *text, size_t units, size_t *at) {
    uint32_t c = text[(*at)++];
    if (c < 0xD800 || c > 0xDFFF) return c;
    if (c <= 0xDBFF && *at < units && text[*at] >= 0xDC00 && text[*at] <= 0xDFFF)
        return 0x10000 + ((c - 0xD800) << 10) + (text[(*at)++] - 0xDC00u);
    return SC_UTF8_REPLACEMENT;
}

/* NULL if memory runs out. Halves of a surrogate pair become U+FFFD. */
static inline SC_String *sc_utf8_from_utf16(const uint16_t *text, size_t units) {
    char   bytes[4];
    size_t length = 0, to = 0;
    for (size_t at = 0; at < units; )
        if (sc_size_add(length, sc_utf8_encode(_sc_utf16_next(text, units, &at), bytes), &length) != 0)
            return NULL;
    if (length > UINT32_MAX) return NULL;
    SC_String *s = sc_string_new(NULL, (uint32_t)length);
    if (!s) return NULL;
    for (size_t at = 0; at < units; ) {
        size_t n = sc_utf8_encode(_sc_utf16_next(text, units, &at), bytes);
        memcpy(s->data + to, bytes, n);
        to += n;
    }
    return s;
}

SC_HEADER_END

#define SC_UTF8_VERSION_MAJOR 1
#define SC_UTF8_VERSION_MINOR 2
#define SC_UTF8_VERSION_PATCH 0

#endif /* SC_UTF8_H */
