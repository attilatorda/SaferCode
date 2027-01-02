#include "kv.h"

#include "sc_file.h"
#include "sc_reader.h"
#include "sc_string_builder.h"

/* A record: four numbers of 4 bytes, the key, and the value.
 *
 *   length of the key | length of the value | check of these two | check of key and value
 *
 * The lengths have a check of their own. So it is possible to tell a record that was not
 * written completely from one that is damaged, and nothing is thrown away by mistake. */
enum { HEADER = 16 };
static const uint32_t REMOVED = UINT32_MAX;      /* in place of the length of the value */

/* CRC-32, bit by bit: slow, but short. */
static uint32_t check_sum(uint32_t crc, const void *data, size_t size) {
    const unsigned char *p = data;
    crc = ~crc;
    for (size_t i = 0; i < size; i++) {
        crc ^= p[i];
        for (int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (crc & 1 ? UINT32_C(0xEDB88320) : 0);
    }
    return ~crc;
}

const char *kv_message(int rc) {
    switch (rc) {
    case KV_OK:         return "no error";
    case KV_NO_MEMORY:  return "not enough memory";
    case KV_FILE_ERROR: return "the file cannot be read or written";
    case KV_DAMAGED:    return "the file is damaged, or not of this kind";
    case KV_NOT_FOUND:  return "there is no such key";
    default:            return "unknown error";
    }
}

/* ======================================================================
 * Reading
 * ====================================================================== */
static sc_view_t content(const kv_t *kv) {
    return sc_view_n((const char*)sc_memfile_data(&kv->file), sc_memfile_size(&kv->file));
}

typedef struct { sc_view_t key; kv_place_t value; int removed; size_t end; } record_t;

/* The record at position `at`: 1, or 0 if there is no complete one up to the end of the
 * file, or KV_DAMAGED. */
static int read_record(sc_view_t data, size_t at, record_t *rec) {
    sc_view_t   rest = sc_view_from(data, at);
    sc_reader_t r    = sc_reader_make(rest.data, rest.length);
    uint32_t    key_length = sc_reader_u32(&r), value_length = sc_reader_u32(&r);
    uint32_t    check_lengths = sc_reader_u32(&r), check_data = sc_reader_u32(&r);
    if (!sc_reader_ok(&r)) return 0;
    if (check_sum(0, rest.data, 8) != check_lengths) {
        /* Some file systems make the file longer first, with zeros. */
        for (size_t i = 0; i < rest.length; i++)
            if (rest.data[i] != 0) return KV_DAMAGED;
        return 0;
    }
    rec->removed = value_length == REMOVED;
    if (rec->removed) value_length = 0;
    const char *key = sc_reader_take(&r, key_length), *value = sc_reader_take(&r, value_length);
    if (!sc_reader_ok(&r)) return 0;
    if (check_sum(check_sum(0, key, key_length), value, value_length) != check_data)
        return sc_reader_done(&r) ? 0 : KV_DAMAGED;
    rec->key   = sc_view_n(key, key_length);
    rec->value = (kv_place_t){ at + HEADER + key_length, value_length };
    rec->end   = rec->value.at + value_length;
    return 1;
}

static int read_all(kv_t *kv) {
    record_t rec;
    int      rc;
    while ((rc = read_record(content(kv), kv->size, &rec)) == 1) {
        if (rec.removed) (void)kv_index_remove(&kv->index, rec.key);
        else if (kv_index_put(&kv->index, rec.key, rec.value) != 0) return KV_NO_MEMORY;
        kv->size = rec.end;
    }
    return rc;
}

int kv_open(kv_t *kv, const char *path) {
    *kv = (kv_t){ 0 };
    /* The whole file is in memory, and everything that is written also goes to the disk. */
    sc_memfile_open_result_t opened = sc_memfile_open(&kv->file, path, NULL, SC_MEMFILE_MEMORY_WRITETHRU);
    if (opened != SC_MEMFILE_OPEN_OK)
        return opened == SC_MEMFILE_OPEN_OUT_OF_MEMORY ? KV_NO_MEMORY : KV_FILE_ERROR;
    int rc = read_all(kv);
    if (rc != KV_OK) kv_close(kv);
    return rc;
}

void kv_close(kv_t *kv) {
    kv_index_free(&kv->index);
    sc_memfile_discard(&kv->file);         /* nothing is waiting to be saved */
}

SC_OPTIONAL(kv_value) kv_get(const kv_t *kv, sc_view_t key) {
    const kv_place_t *place = kv_index_get(&kv->index, key);
    if (!place) return SC_NONE(kv_value);
    return SC_SOME(kv_value, sc_view_slice(content(kv), place->at, place->length));
}

/* ======================================================================
 * Writing
 * ====================================================================== */
static void append_record(sc_string_builder_t *sb, sc_view_t key, sc_view_t value, int removed) {
    uint32_t key_length = (uint32_t)key.length, value_length = removed ? REMOVED : (uint32_t)value.length;
    char     lengths[8];
    for (int i = 0; i < 4; i++) {
        lengths[i]     = (char)(key_length >> 8 * i & 0xFF);
        lengths[i + 4] = (char)(value_length >> 8 * i & 0xFF);
    }
    sc_sb_append(sb, lengths, sizeof lengths);
    sc_sb_append_u32(sb, check_sum(0, lengths, sizeof lengths));
    sc_sb_append_u32(sb, check_sum(check_sum(0, key.data, key.length), value.data, value.length));
    sc_sb_append_view(sb, key);
    sc_sb_append_view(sb, value);
}

static int write_record(kv_t *kv, sc_view_t key, sc_view_t value, int removed) {
    sc_string_builder_t sb;
    if (key.length > UINT32_MAX / 2 || value.length > UINT32_MAX / 2) return KV_NO_MEMORY;
    sc_sb_init(&sb, HEADER + key.length + value.length);
    append_record(&sb, key, value, removed);
    SC_String *record = sc_sb_finish(&sb);
    if (!record) return KV_NO_MEMORY;

    /* If there is an incomplete record at the end, the new one takes its place. */
    sc_memfile_t *file = &kv->file;
    int ok = (sc_memfile_size(file) == kv->size || sc_memfile_truncate(file, kv->size) == 0) &&
             sc_memfile_seek(file, 0, SEEK_END) == 0 &&
             sc_memfile_write(record->data, record->length, 1, file) == 1 &&
             sc_memfile_sync(file) == 0;
    if (ok) kv->size += record->length;
    else    (void)sc_memfile_truncate(file, kv->size);
    sc_string_free(record);
    return ok ? KV_OK : KV_FILE_ERROR;
}

int kv_set(kv_t *kv, sc_view_t key, sc_view_t value) {
    size_t before = kv->size;
    int    rc     = write_record(kv, key, value, 0);
    if (rc != KV_OK) return rc;
    /* `key` may be from kv_get(), and the memory of the file may have moved. */
    kv_place_t place  = { before + HEADER + key.length, value.length };
    sc_view_t  stored = sc_view_slice(content(kv), before + HEADER, key.length);
    if (kv_index_put(&kv->index, stored, place) == 0) return KV_OK;
    kv->size = before;
    (void)sc_memfile_truncate(&kv->file, before);
    return KV_NO_MEMORY;
}

int kv_remove(kv_t *kv, sc_view_t key) {
    size_t before = kv->size;
    if (!kv_index_has(&kv->index, key)) return KV_NOT_FOUND;
    int rc = write_record(kv, key, SC_VIEW(""), 1);
    if (rc == KV_OK) (void)kv_index_remove(&kv->index, sc_view_slice(content(kv), before + HEADER, key.length));
    return rc;
}

int kv_compact(kv_t *kv, const char *path) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (uint32_t i = 0; i < kv->index.count; i++) {
        kv_place_t place = kv->index.entries[i].value;
        append_record(&sb, kv->index.entries[i].key, sc_view_slice(content(kv), place.at, place.length), 0);
    }
    SC_String *all = sc_sb_finish(&sb);
    if (!all) return KV_NO_MEMORY;
    kv_close(kv);
    int saved = sc_file_save(path, all->data, all->length);
    sc_string_free(all);
    int rc = kv_open(kv, path);
    return saved == SC_FILE_OK ? rc : KV_FILE_ERROR;
}
