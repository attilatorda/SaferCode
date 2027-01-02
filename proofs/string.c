/* sc_string.h and sc_string_builder.h: text that grows. */
#include "contracts.h"
#include "sc_string_builder.h"
#include "sc_reader.h"

/* A string of any length up to `max`. */
static SC_String *any_string(size_t max) {
    size_t length = ANY(size_t);
    ASSUME(length <= max);
    SC_String *s = (SC_String*)malloc(sizeof(SC_String) + length);
    ASSUME(s != NULL);
    s->length = (uint32_t)length;
    return s;
}

/* sc_string_append() adds the bytes behind the old ones, also if they are a part of the string
 * itself, which may move. If memory runs out, the string stays as it was. Any string up to
 * 1,000,000 bytes, any data of any length.
 *
 * uses: contract-of-alloc
 * solver: bitwuzla
 * bug: sc_string.h: if (len > UINT32_MAX - old || => if (
 * bug: sc_string.h: inside == SIZE_MAX ? data : bigger->data + inside, len); => data, len);
 */
PROOF(string_append) {
    SC_String *s = any_string(1000000);
    size_t old = s->length, length = ANY(size_t), from = ANY(size_t), k = ANY(size_t), other_length;
    char *other = any_block(ANY_SIZE, &other_length), *data = other, kept = 0, added = 0;
    if (ANY(_Bool)) {
        ASSUME(from < old && length <= old - from);
        data = s->data + from;
    } else {
        ASSUME(length <= other_length);
    }
    if (k < old)    kept  = s->data[k];
    if (k < length) added = data[k];
    int rc = sc_string_append(&s, data, length);
    PROVE(rc == 0 || rc == -1);
    PROVE(s->length == (rc == 0 ? old + length : old));
    PROVE(k >= old || s->data[k] == kept);
    PROVE(rc == -1 || k >= length || s->data[old + k] == added);
    free(s);
    free(other);
    END_OF_PROOF;
}

/* A string builder in any state: any length, any capacity, perhaps no buffer, perhaps failed. */
static sc_string_builder_t any_builder(void) {
    sc_string_builder_t sb = { NULL, 0, 0, NULL, 0 };
    sb.failed = ANY(_Bool);
    if (ANY(_Bool)) {
        SC_String *s = any_string(1000000);
        sb.buf = s->data;
        sb.cap = s->length;
        sb.len = ANY(size_t);
        ASSUME(sb.len <= sb.cap);
    }
    return sb;
}

/* Appending to a string builder keeps the text and adds the new bytes, also if they are a part
 * of its own text. An error is remembered, and then nothing is written. Any builder with up to
 * 1,000,000 bytes, any data of any length.
 *
 * uses: contract-of-alloc contract-of-grow
 * solver: bitwuzla
 * bug: sc_string_builder.h: if (inside < sb->len) data = sb->buf + inside; =>
 * bug: sc_string_builder.h: if (sb->failed || !sb->buf || len > sb->cap - sb->len) { => if (sb->failed || !sb->buf || len > sb->cap) {
 * bug: sc_string_builder.h: if (new_cap > UINT32_MAX) new_cap = UINT32_MAX; => if (new_cap > UINT32_MAX) return 0;
 */
PROOF(builder_append) {
    sc_string_builder_t sb = any_builder();
    size_t old = sb.len, length = ANY(size_t), from = ANY(size_t), k = ANY(size_t), other_length;
    char *other = any_block(ANY_SIZE, &other_length), *data = other, kept = 0, added = 0;
    _Bool failed = sb.failed;
    if (ANY(_Bool)) {
        ASSUME(from < old && length <= old - from);
        data = sb.buf + from;
    } else {
        ASSUME(length <= other_length);
    }
    if (k < old)    kept  = sb.buf[k];
    if (k < length) added = data[k];
    int rc = sc_sb_append(&sb, data, length);
    PROVE(rc == (sc_sb_ok(&sb) ? 0 : -1) && (rc == -1 || !failed));
    PROVE(sb.len == (rc == 0 ? old + length : old) && sb.len <= sb.cap);
    PROVE(k >= old || sb.buf[k] == kept);
    PROVE(rc == -1 || k >= length || sb.buf[old + k] == added);
    sc_sb_free(&sb);
    free(other);
    END_OF_PROOF;
}

/* sc_sb_finish() gives a string with exactly the text, without copying it, or NULL if there was
 * an error. The builder is then empty, and no memory is lost. Any builder with up to
 * 1,000,000 bytes.
 *
 * uses: contract-of-alloc contract-of-grow
 * solver: bitwuzla
 * bug: sc_string_builder.h: result->length = (uint32_t)sb->len; => result->length = (uint32_t)sb->cap;
 * bug: sc_string_builder.h: if (_sc_sb_reserve(sb, 0) != 0) { sc_sb_free(sb); => if (_sc_sb_reserve(sb, 0) != 0) {
 */
PROOF(builder_finish) {
    sc_string_builder_t sb = any_builder();
    size_t length = sb.len, k = ANY(size_t);
    char byte = k < length ? sb.buf[k] : 0;
    _Bool failed = sb.failed;
    SC_String *s = sc_sb_finish(&sb);
    PROVE(!failed || s == NULL);
    PROVE(!s || (s->length == length && (k >= length || s->data[k] == byte)));
    PROVE(sb.buf == NULL && sb.len == 0 && sc_sb_ok(&sb));
    sc_string_free(s);
    END_OF_PROOF;
}

/* What the builder writes as binary data, the reader reads: every number, in every width.
 *
 * unwind: 10
 * uses: contract-of-alloc
 * solver: bitwuzla
 * bug: sc_string_builder.h: (char)(unsigned char)(v >> (8 * i) & 0xFF) => (char)(unsigned char)(v >> (7 * i) & 0xFF)
 */
PROOF(binary_round_trip) {
    sc_string_builder_t sb;
    uint8_t a = ANY(uint8_t); uint16_t b = ANY(uint16_t); uint32_t c = ANY(uint32_t); uint64_t d = ANY(uint64_t);
    sc_sb_init(&sb, 0);
    (void)sc_sb_append_u8(&sb, a);
    (void)sc_sb_append_u16(&sb, b);
    (void)sc_sb_append_u32(&sb, c);
    (void)sc_sb_append_u64(&sb, d);
    if (sc_sb_ok(&sb)) {
        sc_reader_t r = sc_reader_make(sb.buf, sb.len);
        PROVE(sc_reader_u8(&r) == a);
        PROVE(sc_reader_u16(&r) == b);
        PROVE(sc_reader_u32(&r) == c);
        PROVE(sc_reader_u64(&r) == d);
        PROVE(sc_reader_done(&r));
    }
    sc_sb_free(&sb);
    END_OF_PROOF;
}
