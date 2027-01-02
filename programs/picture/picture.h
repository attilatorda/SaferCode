#ifndef PICTURE_H
#define PICTURE_H

/* picture.h: the format and the size of a PNG, GIF, BMP, JPEG or WebP picture. */

#include <stddef.h>
#include <stdint.h>

#include "sc_optional.h"

typedef struct {
    const char *format;
    uint32_t    width, height;
} picture_t;

SC_OPTIONAL_DEFINE(picture_t);

/* Looks only at the first bytes, as far as needed. No value if it is something else, or if
 * the size is missing. */
SC_OPTIONAL(picture_t) picture_read(const void *data, size_t size);

#endif
