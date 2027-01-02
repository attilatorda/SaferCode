#include "picture.h"

#include <string.h>

#include "sc_reader.h"

/*
 * None of these functions checks the size of the data. A reader never goes past the end: it
 * returns zeros from there on, and sc_reader_ok() says so at the very end.
 */

/* sc_reader_t reads little-endian numbers. PNG and JPEG have the largest byte first. */
static uint32_t big_u16(sc_reader_t *r) {
    uint32_t high = sc_reader_u8(r);
    return high << 8 | sc_reader_u8(r);
}
static uint32_t big_u32(sc_reader_t *r) {
    uint32_t high = big_u16(r);
    return high << 16 | big_u16(r);
}

static int starts_with(sc_reader_t *r, const char *bytes, size_t size) {
    const void *p = sc_reader_take(r, size);
    return p != NULL && memcmp(p, bytes, size) == 0;
}

static int read_png(sc_reader_t *r, picture_t *p) {
    if (!starts_with(r, "\x89PNG\r\n\x1A\n\0\0\0\x0DIHDR", 16)) return 0;
    p->width  = big_u32(r);
    p->height = big_u32(r);
    return 1;
}

static int read_gif(sc_reader_t *r, picture_t *p) {
    sc_reader_t again = *r;                     /* a reader is a small struct: copy it to go back */
    if (!starts_with(r, "GIF87a", 6) && !starts_with(&again, "GIF89a", 6)) return 0;
    p->width  = sc_reader_u16(r);
    p->height = sc_reader_u16(r);
    return 1;
}

static int read_bmp(sc_reader_t *r, picture_t *p) {
    if (!starts_with(r, "BM", 2)) return 0;
    (void)sc_reader_take(r, 12);
    if (sc_reader_u32(r) == 12) {               /* the oldest kind, from OS/2 */
        p->width  = sc_reader_u16(r);
        p->height = sc_reader_u16(r);
    } else {
        p->width  = sc_reader_u32(r);
        p->height = sc_reader_u32(r);
        if (p->height > INT32_MAX) p->height = 0 - p->height;     /* negative: from top to bottom */
    }
    return 1;
}

/* A JPEG is a list of segments. The size is in the one that starts the picture. */
static int read_jpeg(sc_reader_t *r, picture_t *p) {
    if (!starts_with(r, "\xFF\xD8", 2)) return 0;
    while (sc_reader_ok(r)) {
        if (sc_reader_u8(r) != 0xFF) return 0;
        uint8_t kind = sc_reader_u8(r);
        while (kind == 0xFF) kind = sc_reader_u8(r);              /* any number of them */
        if (kind == 0x01 || (kind >= 0xD0 && kind <= 0xD7)) continue;      /* nothing in it */
        if (kind == 0xD9 || kind == 0xDA) return 0;               /* the end, or the pixels */

        uint32_t length = big_u16(r);
        if (length < 2) return 0;
        sc_reader_t segment = sc_reader_sub(r, length - 2);
        if (kind >= 0xC0 && kind <= 0xCF && kind != 0xC4 && kind != 0xC8 && kind != 0xCC) {
            (void)sc_reader_u8(&segment);                         /* bits for each color */
            p->height = big_u16(&segment);
            p->width  = big_u16(&segment);
            *r = segment;
            return 1;
        }
    }
    return 0;
}

static int read_webp(sc_reader_t *r, picture_t *p) {
    if (!starts_with(r, "RIFF", 4)) return 0;
    (void)sc_reader_u32(r);
    if (!starts_with(r, "WEBP", 4)) return 0;
    const char *kind = sc_reader_take(r, 4);
    (void)sc_reader_u32(r);
    if (!kind) return 0;
    if (memcmp(kind, "VP8X", 4) == 0) {
        (void)sc_reader_u32(r);
        p->width  = (uint32_t)sc_reader_uint(r, 3) + 1;
        p->height = (uint32_t)sc_reader_uint(r, 3) + 1;
    } else if (memcmp(kind, "VP8L", 4) == 0) {
        if (sc_reader_u8(r) != 0x2F) return 0;
        uint32_t bits = sc_reader_u32(r);                         /* 14 bits for each */
        p->width  = (bits & 0x3FFF) + 1;
        p->height = (bits >> 14 & 0x3FFF) + 1;
    } else if (memcmp(kind, "VP8 ", 4) == 0) {
        (void)sc_reader_take(r, 3);
        if (!starts_with(r, "\x9D\x01\x2A", 3)) return 0;
        p->width  = sc_reader_u16(r) & 0x3FFFu;
        p->height = sc_reader_u16(r) & 0x3FFFu;
    } else {
        return 0;
    }
    return 1;
}

SC_OPTIONAL(picture_t) picture_read(const void *data, size_t size) {
    static const struct { const char *name; int (*read)(sc_reader_t *r, picture_t *p); } formats[] = {
        { "PNG", read_png }, { "GIF", read_gif }, { "BMP", read_bmp },
        { "JPEG", read_jpeg }, { "WebP", read_webp }
    };
    for (size_t i = 0; i < sizeof formats / sizeof formats[0]; i++) {
        sc_reader_t r = sc_reader_make(data, size);
        picture_t   p = { formats[i].name, 0, 0 };
        if (formats[i].read(&r, &p) && sc_reader_ok(&r) && p.width > 0 && p.height > 0)
            return SC_SOME(picture_t, p);
    }
    return SC_NONE(picture_t);
}
