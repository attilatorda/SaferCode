#ifndef PACK_H
#define PACK_H

/* pack.h: makes data smaller with Huffman codes, and gets it back.
 *
 * Bytes that are frequent get short codes, and rare ones get long codes. */

#include "sc_string.h"
#include "sc_view.h"

enum {
    PACK_OK = 0, PACK_NO_MEMORY = -1,       /* also if it is more than 4 GB */
    PACK_DAMAGED = -2                       /* or not packed at all */
};

/* *out is a new string, or NULL. */
int pack(sc_view_t data, SC_String **out);
int unpack(sc_view_t packed, SC_String **out);

#endif
