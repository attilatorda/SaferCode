#ifndef SC_READER_H
#define SC_READER_H

/*
 * sc_reader.h
 * Bounds-checked reading of binary data, such as a file format or a packet.
 *
 * @sc_version 0.13.0
 *
 *   sc_reader_t r = sc_reader_make(data, size);
 *   uint32_t    len  = sc_reader_u32(&r);
 *   const char *name = sc_reader_take(&r, len);    // points into data
 *   if (!sc_reader_ok(&r)) return -1;              // one check at the end
 *
 * Reading past the end never touches memory outside the data. It returns 0 or
 * NULL, and so does everything after it, so a wrong length in the input cannot
 * do harm and a single check is enough. Check before you use a pointer.
 *
 * Integers are little-endian. To write this format, use the sc_sb_append_u32()
 * family of sc_string_builder.h.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const uint8_t *pos;
    size_t         left;      /* bytes after pos */
    int            failed;
} sc_reader_t;

/* The data must outlive the reader; it is not copied. */
static inline sc_reader_t sc_reader_make(const void *data, size_t size) {
    sc_reader_t r;
    r.pos    = data ? (const uint8_t*)data : (const uint8_t*)"";
    r.left   = data ? size : 0;
    r.failed = !data && size > 0;
    return r;
}

/* 1 while nothing has been read past the end. */
static inline int sc_reader_ok(const sc_reader_t *r) { return !r->failed; }

/* 1 if everything was read and nothing went wrong. */
static inline int sc_reader_done(const sc_reader_t *r) { return !r->failed && r->left == 0; }

/* The next n bytes, in place, or NULL. */
static inline const void *sc_reader_take(sc_reader_t *r, size_t n) {
    if (r->failed || n > r->left) { r->failed = 1; return NULL; }
    const void *p = r->pos;
    r->pos  += n;
    r->left -= n;
    return p;
}

/* Copy the next n bytes to out. On failure it returns -1 and clears out. */
static inline int sc_reader_copy(sc_reader_t *r, void *out, size_t n) {
    const void *p = sc_reader_take(r, n);
    if (n == 0) return p ? 0 : -1;
    if (p) memcpy(out, p, n);
    else   memset(out, 0, n);
    return p ? 0 : -1;
}

/* A reader for just the next n bytes, for records that carry their length. */
static inline sc_reader_t sc_reader_sub(sc_reader_t *r, size_t n) {
    const void *p = sc_reader_take(r, n);
    sc_reader_t sub = sc_reader_make(p, p ? n : 0);
    sub.failed = p == NULL;
    return sub;
}

/* An unsigned integer of `width` bytes, 1 to 8. */
static inline uint64_t sc_reader_uint(sc_reader_t *r, unsigned width) {
    uint64_t v = 0;
    const uint8_t *p = width <= 8 ? (const uint8_t*)sc_reader_take(r, width) : NULL;
    if (!p) { r->failed = 1; return 0; }
    for (unsigned i = 0; i < width; i++) v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static inline uint8_t  sc_reader_u8(sc_reader_t *r)  { return (uint8_t)sc_reader_uint(r, 1); }
static inline uint16_t sc_reader_u16(sc_reader_t *r) { return (uint16_t)sc_reader_uint(r, 2); }
static inline uint32_t sc_reader_u32(sc_reader_t *r) { return (uint32_t)sc_reader_uint(r, 4); }
static inline uint64_t sc_reader_u64(sc_reader_t *r) { return sc_reader_uint(r, 8); }

#define SC_READER_VERSION_MAJOR 0
#define SC_READER_VERSION_MINOR 13
#define SC_READER_VERSION_PATCH 0

#endif /* SC_READER_H */
