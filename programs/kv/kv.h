#ifndef KV_H
#define KV_H

/* kv.h: a small database: keys and values in one file.
 *
 * Every change is added to the end of the file. When kv_set() returns, the change is on the
 * disk. If the power fails while it is written, the last record is incomplete; it is ignored
 * then, and everything before it is still there.
 */

#include "sc_map.h"
#include "sc_memfile.h"
#include "sc_optional.h"
#include "sc_view.h"

typedef struct { size_t at, length; } kv_place_t;       /* of a value in the file */
SC_STRMAP_DEFINE(kv_index, kv_place_t);

typedef struct {
    sc_memfile_t file;
    size_t       size;         /* of the complete records */
    kv_index_t   index;
} kv_t;

enum {
    KV_OK = 0, KV_NO_MEMORY = -1, KV_FILE_ERROR = -2, KV_DAMAGED = -3, KV_NOT_FOUND = -4
};
const char *kv_message(int rc);

/* A file that does not exist is created. Only one program at a time may have it open: see
 * sc_file_lock(). If this fails, nothing is open. */
int  kv_open(kv_t *kv, const char *path);
void kv_close(kv_t *kv);

/* The value is valid until the next change. Any bytes are allowed in keys and values. */
SC_OPTIONAL_DEFINE_AS(kv_value, sc_view_t);
SC_OPTIONAL(kv_value) kv_get(const kv_t *kv, sc_view_t key);

int kv_set(kv_t *kv, sc_view_t key, sc_view_t value);
int kv_remove(kv_t *kv, sc_view_t key);

/* Writes the file anew, without old values. Closes and opens it again; if this fails, it
 * may be closed, but the file is either the old or the new one. */
int kv_compact(kv_t *kv, const char *path);

#endif
