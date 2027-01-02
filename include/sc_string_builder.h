#ifndef SC_STRING_BUILDER_H
#define SC_STRING_BUILDER_H

/*
 * sc_string_builder.h
 * Growable text buffer that produces an SC_String.
 *
 * @sc_version 2.0.1
 *
 *   sc_string_builder_t sb;
 *   sc_sb_init(&sb, 0);
 *   sc_sb_append_cstr(&sb, "Hello, ");
 *   sc_sb_append_printf(&sb, "%s!", name);
 *   SC_String *s = sc_sb_finish(&sb);      // NULL if anything above failed
 *   sc_string_free(s);
 *
 * Errors are sticky: after a failed append every later append fails too and
 * sc_sb_finish() returns NULL, so checking the final result is enough. You
 * never get a string with a piece missing.
 *
 * The text is allocated in the scope that is active during sc_sb_init() (see
 * sc_alloc.h), or in the arena given to sc_sb_init_arena(). sc_string_free() is
 * correct for the result in every case.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sc_arena.h"
#include "sc_utf8.h"
#include "sc_view.h"
#include "sc_raii.h"
#include "sc_string.h"

SC_HEADER_BEGIN

/* The text is written straight into an SC_String, so finishing needs no copy. */
typedef struct {
    char       *buf;      /* the data[] of that string, or NULL if there is none */
    size_t      len;
    size_t      cap;
    sc_allocator_t *allocator;   /* NULL means the heap */
    int         failed;
} sc_string_builder_t;

/* ======================================================================
 * Internal
 * ====================================================================== */

/* The SC_String around the text, or NULL. */
static inline SC_String *_sc_sb_string(const sc_string_builder_t *sb) {
    return sb->buf ? (SC_String*)(void*)(sb->buf - offsetof(SC_String, data)) : NULL;
}

/* Move to a buffer of new_cap bytes, or of the most that an SC_String can hold. */
static inline int _sc_sb_resize(sc_string_builder_t *sb, size_t new_cap) {
    size_t total;
    if (new_cap > UINT32_MAX) new_cap = UINT32_MAX;
    if (sc_size_add(new_cap, sizeof(SC_String), &total) != 0) goto fail;

    SC_String *bigger = (SC_String*)_sc_realloc_at(sb->allocator, _sc_sb_string(sb), total,
                                                   __FILE__, __LINE__);
    if (!bigger) goto fail;
    sb->buf = bigger->data;
    sb->cap = new_cap;
    return 0;

fail:
    sb->failed = 1;
    return -1;
}

/* Not inlined, so that appending to a buffer with enough room stays fast. */
_SC_COLD_FUNCTION int _sc_sb_grow(sc_string_builder_t *sb, size_t extra) {
    size_t needed;
    if (sb->failed) return -1;
    if (sc_size_add(sb->len, extra, &needed) != 0 || needed > UINT32_MAX) {
        sb->failed = 1;
        return -1;
    }
    return _sc_sb_resize(sb, _sc_grow_capacity(sb->cap, needed, 64));
}
/* Make room for `extra` more bytes. */
static inline int _sc_sb_reserve(sc_string_builder_t *sb, size_t extra) {
    if (!sb->failed && sb->buf && extra <= sb->cap - sb->len) return 0;
    return _sc_sb_grow(sb, extra);
}

/* ======================================================================
 * Lifecycle
 * ====================================================================== */

/* Use the current scope. An initial_cap of 0 selects 64 bytes. */
static inline void sc_sb_init(sc_string_builder_t *sb, size_t initial_cap) {
    if (!sb) return;
    memset(sb, 0, sizeof *sb);
    sb->allocator = sc_ctx_current();
    (void)_sc_sb_resize(sb, initial_cap ? initial_cap : 64);
}

/* Use an arena, which must outlive the builder and its strings. */
static inline void sc_sb_init_arena(sc_string_builder_t *sb, sc_arena_t *arena,
                                    size_t initial_cap) {
    if (!sb) return;
    memset(sb, 0, sizeof *sb);
    sb->failed = arena == NULL;
    if (!arena) return;
    sb->allocator = &arena->allocator;
    (void)_sc_sb_resize(sb, initial_cap ? initial_cap : 64);
}

/* 1 while every operation so far has succeeded. */
static inline int sc_sb_ok(const sc_string_builder_t *sb) {
    return sb != NULL && !sb->failed;
}

/* Drop the text and any error but keep the buffer. */
static inline void sc_sb_reset(sc_string_builder_t *sb) {
    if (!sb) return;
    sb->len    = 0;
    sb->failed = 0;
}

/* Release the buffer. The builder can be used again afterwards. */
static inline void sc_sb_free(sc_string_builder_t *sb) {
    if (!sb) return;
    SC_CTX_FREE(_sc_sb_string(sb));
    sb->buf    = NULL;
    sb->len    = 0;
    sb->cap    = 0;
    sb->failed = 0;
}

/* ======================================================================
 * Appending: 0 on success, -1 on failure
 *
 * The data may be a part of the builder's own text. Only sc_sb_append_printf()
 * cannot do that.
 * ====================================================================== */
static inline int sc_sb_append(sc_string_builder_t *sb, const char *data, size_t len) {
    if (!sb) return -1;
    if (!data && len > 0) { sb->failed = 1; return -1; }
    if (sb->failed || !sb->buf || len > sb->cap - sb->len) {
        size_t inside = (uintptr_t)data - (uintptr_t)sb->buf;
        if (_sc_sb_grow(sb, len) != 0) return -1;
        if (inside < sb->len) data = sb->buf + inside;     /* it has moved with the text */
    }
    if (len > 0) memcpy(sb->buf + sb->len, data, len);
    sb->len += len;
    return 0;
}

static inline int sc_sb_append_cstr(sc_string_builder_t *sb, const char *cstr) {
    if (!cstr) { if (sb) sb->failed = 1; return -1; }
    return sc_sb_append(sb, cstr, strlen(cstr));
}

static inline int sc_sb_append_char(sc_string_builder_t *sb, char ch) {
    return sc_sb_append(sb, &ch, 1);
}

/* A Unicode character as UTF-8. */
static inline int sc_sb_append_codepoint(sc_string_builder_t *sb, uint32_t codepoint) {
    char   bytes[4];
    size_t n = sc_utf8_encode(codepoint, bytes);
    return sc_sb_append(sb, bytes, n);
}

static inline int sc_sb_append_string(sc_string_builder_t *sb, const SC_String *s) {
    if (!s) { if (sb) sb->failed = 1; return -1; }
    return sc_sb_append(sb, s->data, s->length);
}

static inline int sc_sb_append_view(sc_string_builder_t *sb, sc_view_t v) {
    return sc_sb_append(sb, v.data ? v.data : "", v.length);
}

/* Binary data: little-endian integers, to be read with sc_reader.h. */
static inline int _sc_sb_append_uint(sc_string_builder_t *sb, uint64_t v, unsigned width) {
    char bytes[8];
    for (unsigned i = 0; i < width; i++) bytes[i] = (char)(unsigned char)(v >> (8 * i) & 0xFF);
    return sc_sb_append(sb, bytes, width);
}
static inline int sc_sb_append_u8(sc_string_builder_t *sb, uint8_t v)   { return _sc_sb_append_uint(sb, v, 1); }
static inline int sc_sb_append_u16(sc_string_builder_t *sb, uint16_t v) { return _sc_sb_append_uint(sb, v, 2); }
static inline int sc_sb_append_u32(sc_string_builder_t *sb, uint32_t v) { return _sc_sb_append_uint(sb, v, 4); }
static inline int sc_sb_append_u64(sc_string_builder_t *sb, uint64_t v) { return _sc_sb_append_uint(sb, v, 8); }

/* Returns the number of bytes appended, or -1. */
SC_PRINTF_LIKE(2, 3)
static inline int sc_sb_append_printf(sc_string_builder_t *sb, const char *fmt, ...) {
    if (!sb) return -1;
    if (!fmt) { sb->failed = 1; return -1; }
    va_list args, again;
    va_start(args, fmt);
    va_copy(again, args);
    int len = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    if (len < 0) sb->failed = 1;
    /* one spare byte: vsnprintf always writes a terminator */
    if (len < 0 || _sc_sb_reserve(sb, (size_t)len + 1) != 0) {
        va_end(again);
        return -1;
    }
    (void)vsnprintf(sb->buf + sb->len, (size_t)len + 1, fmt, again);
    va_end(again);
    sb->len += (size_t)len;
    return len;
}

/* ======================================================================
 * Finishing
 * ====================================================================== */

/* Hand over the text and leave the builder empty and ready for more.
 * Returns NULL, and discards the text, if any append failed. */
static inline SC_String *sc_sb_finish(sc_string_builder_t *sb) {
    if (!sb) return NULL;
    if (_sc_sb_reserve(sb, 0) != 0) {
        sc_sb_free(sb);
        return NULL;
    }
    SC_String *result = _sc_sb_string(sb);
    result->length = (uint32_t)sb->len;
    sb->buf = NULL;
    sb->len = 0;
    sb->cap = 0;
    return result;
}

static inline void _sc_auto_string_builder(sc_string_builder_t *p) { sc_sb_free(p); }
#define AUTO_STRING_BUILDER AUTO_CLEANUP(_sc_auto_string_builder)

/* Join strings with a separator, which may be NULL. NULL entries count as empty. */
static inline SC_String *sc_string_join(const SC_String **strings, size_t count,
                                        const char *sep) {
    sc_string_builder_t sb;
    if (!strings && count > 0) return NULL;
    sc_sb_init(&sb, 0);
    for (size_t i = 0; i < count; i++) {
        if (i > 0 && sep) (void)sc_sb_append_cstr(&sb, sep);
        if (strings[i])   (void)sc_sb_append_string(&sb, strings[i]);
    }
    return sc_sb_finish(&sb);
}

SC_HEADER_END

#define SC_STRING_BUILDER_VERSION_MAJOR 2
#define SC_STRING_BUILDER_VERSION_MINOR 0
#define SC_STRING_BUILDER_VERSION_PATCH 1

#endif /* SC_STRING_BUILDER_H */
