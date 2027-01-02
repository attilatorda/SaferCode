#include "pack.h"

#include "sc_access.h"
#include "sc_pool.h"
#include "sc_reader.h"
#include "sc_string_builder.h"
#include "sc_vec.h"

/*
 * A packed file:
 *   "HUF1"            4 bytes
 *   size              8 bytes, of the data
 *   check             4 bytes, calculated from the data
 *   number of codes   2 bytes
 *   for each code     the byte that it stands for, and its length in bits
 *   the codes         one after the other
 *
 * The codes themselves are not in there. Both sides give them out in the same order: the
 * short ones first, and those of the same length by the number of the byte.
 */
enum { BYTES = 256, LONGEST = 48 };          /* 4 GB cannot need a code of more than 46 bits */

typedef struct { uint8_t length[BYTES]; } lengths_t;          /* 0: the byte does not occur */

static uint32_t check_sum(sc_view_t data) {                   /* FNV-1a */
    uint32_t sum = UINT32_C(2166136261);
    for (size_t i = 0; i < data.length; i++) sum = (sum ^ (unsigned char)data.data[i]) * UINT32_C(16777619);
    return sum;
}

/* ======================================================================
 * The tree
 * ====================================================================== */
typedef struct node { uint64_t count; struct node *left, *right; int byte; } node_t;

static node_t *new_node(sc_pool_t *pool, uint64_t count, node_t *left, node_t *right, int byte) {
    node_t *n = sc_pool_alloc(pool);
    if (n) *n = (node_t){ count, left, right, byte };
    return n;
}

/* Takes the rarest one out of the list. */
static node_t *take_rarest(node_t **nodes) {
    size_t rarest = 0;
    for (size_t i = 1; i < SC_VEC_LEN(nodes); i++)
        if (nodes[i]->count < nodes[rarest]->count) rarest = i;
    node_t *n = SC_VEC_AT(nodes, rarest);
    SC_VEC_REMOVE_SWAP(nodes, rarest);
    return n;
}

/* There are at most 256 different bytes, so it is at most 255 levels deep. */
static void measure(const node_t *n, int depth, lengths_t *out) {
    if (n->left) {
        measure(n->left, depth + 1, out);
        measure(n->right, depth + 1, out);
    } else {
        SC_AT(out->length, n->byte) = (uint8_t)(depth ? depth : 1);      /* the only byte there is */
    }
}

/* Joins the two rarest nodes again and again. What is joined late is near the root, and has
 * a short code. */
static int find_lengths(sc_view_t data, lengths_t *out) {
    uint64_t  counts[BYTES] = { 0 };
    node_t  **nodes = NULL, *n = NULL;
    sc_pool_t pool;
    int       rc = PACK_OK;
    memset(out, 0, sizeof *out);
    SC_POOL_INIT(&pool, node_t, 64);
    for (size_t i = 0; i < data.length; i++) counts[(unsigned char)data.data[i]]++;
    for (int byte = 0; rc == PACK_OK && byte < BYTES; byte++) {
        if (counts[byte] == 0) continue;
        n = new_node(&pool, counts[byte], NULL, NULL, byte);
        if (!n || SC_VEC_PUSH(nodes, n) != 0) rc = PACK_NO_MEMORY;
    }
    while (rc == PACK_OK && SC_VEC_LEN(nodes) > 1) {
        node_t *a = take_rarest(nodes), *b = take_rarest(nodes);
        n = new_node(&pool, a->count + b->count, a, b, 0);
        if (!n || SC_VEC_PUSH(nodes, n) != 0) rc = PACK_NO_MEMORY;
    }
    if (rc == PACK_OK && SC_VEC_LEN(nodes) == 1) measure(nodes[0], 0, out);
    SC_VEC_FREE(nodes);
    sc_pool_destroy(&pool);             /* all nodes at once: nobody has to walk the tree */
    return rc;
}

/* ======================================================================
 * Packing
 * ====================================================================== */

/* The codes in their order. Returns how many there are. */
static unsigned sort_codes(const lengths_t *lengths, uint8_t bytes[BYTES]) {
    unsigned count = 0;
    for (unsigned length = 1; length <= LONGEST; length++)
        for (unsigned byte = 0; byte < BYTES; byte++)
            if (lengths->length[byte] == length) bytes[count++] = (uint8_t)byte;
    return count;
}

int pack(sc_view_t data, SC_String **out) {
    lengths_t           lengths;
    uint8_t             bytes[BYTES];
    uint64_t            codes[BYTES] = { 0 }, code = 0, bits = 0;
    unsigned            previous = 0, waiting = 0;
    sc_string_builder_t sb;
    *out = NULL;
    if (data.length > UINT32_MAX || find_lengths(data, &lengths) != PACK_OK) return PACK_NO_MEMORY;

    unsigned count = sort_codes(&lengths, bytes);
    sc_sb_init(&sb, 0);
    sc_sb_append_cstr(&sb, "HUF1");
    sc_sb_append_u64(&sb, data.length);
    sc_sb_append_u32(&sb, check_sum(data));
    sc_sb_append_u16(&sb, (uint16_t)count);
    for (unsigned i = 0; i < count; i++) {
        unsigned length = lengths.length[bytes[i]];
        sc_sb_append_u8(&sb, bytes[i]);
        sc_sb_append_u8(&sb, (uint8_t)length);
        if (i > 0) code = (code + 1) << (length - previous);
        codes[bytes[i]] = code;
        previous = length;
    }
    for (size_t i = 0; i < data.length; i++) {
        unsigned char byte = (unsigned char)data.data[i];
        bits     = bits << lengths.length[byte] | codes[byte];
        waiting += lengths.length[byte];
        for (; waiting >= 8; waiting -= 8) sc_sb_append_u8(&sb, (uint8_t)(bits >> (waiting - 8) & 0xFF));
    }
    if (waiting > 0) sc_sb_append_u8(&sb, (uint8_t)(bits << (8 - waiting) & 0xFF));
    *out = sc_sb_finish(&sb);
    return *out ? PACK_OK : PACK_NO_MEMORY;
}

/* ======================================================================
 * Unpacking. The data may be damaged, or made by somebody who wants to do harm.
 * ====================================================================== */
typedef struct {
    unsigned count[LONGEST + 1];             /* of the codes with each length */
    uint8_t  bytes[BYTES];
} codes_t;

static int read_codes(sc_reader_t *r, codes_t *codes) {
    lengths_t lengths = { { 0 } };
    int64_t   free_codes = 1;
    unsigned  count = sc_reader_u16(r);
    memset(codes, 0, sizeof *codes);
    for (unsigned i = 0; i < count; i++) {          /* ends at the first byte that is there twice */
        uint8_t byte = sc_reader_u8(r), length = sc_reader_u8(r);
        if (length < 1 || length > LONGEST || lengths.length[byte] != 0) return PACK_DAMAGED;
        lengths.length[byte] = length;
        codes->count[length]++;
    }
    /* There are two codes of one bit, and each one that is used leaves two fewer of two bits,
     * and so on. Nobody can use more than there are. */
    for (unsigned length = 1; length <= LONGEST; length++) {
        free_codes = 2 * free_codes - codes->count[length];
        if (free_codes < 0) return PACK_DAMAGED;
    }
    (void)sort_codes(&lengths, codes->bytes);
    return PACK_OK;
}

typedef struct { sc_reader_t *from; unsigned bits, left; } bits_t;

static unsigned next_bit(bits_t *b) {
    if (b->left == 0) { b->bits = sc_reader_u8(b->from); b->left = 8; }
    return b->bits >> --b->left & 1;
}

/* Reads bits until they are a code. The codes of one length are consecutive numbers that
 * start with `first`. Returns the byte, or -1. */
static int next_byte(const codes_t *codes, bits_t *bits) {
    uint64_t code = 0, first = 0;
    unsigned index = 0;
    for (unsigned length = 1; length <= LONGEST; length++) {
        unsigned count = codes->count[length];
        code = code << 1 | next_bit(bits);
        if (code - first < count) return SC_AT(codes->bytes, index + (unsigned)(code - first));
        index += count;
        first  = (first + count) << 1;
    }
    return -1;
}

int unpack(sc_view_t packed, SC_String **out) {
    sc_reader_t         r     = sc_reader_make(packed.data, packed.length);
    const char         *magic = sc_reader_take(&r, 4);
    uint64_t            size  = sc_reader_u64(&r);
    uint32_t            check = sc_reader_u32(&r);
    bits_t              bits  = { &r, 0, 0 };
    codes_t             codes;
    sc_string_builder_t sb;
    *out = NULL;
    if (!magic || memcmp(magic, "HUF1", 4) != 0 || read_codes(&r, &codes) != PACK_OK) return PACK_DAMAGED;
    /* Each byte has at least one bit. Without this line, 20 bytes could ask for gigabytes. */
    if (!sc_reader_ok(&r) || size / 8 > packed.length) return PACK_DAMAGED;

    sc_sb_init(&sb, (size_t)size);
    for (uint64_t i = 0; i < size; i++) {
        int byte = next_byte(&codes, &bits);
        if (byte < 0 || !sc_reader_ok(&r)) { sc_sb_free(&sb); return PACK_DAMAGED; }
        if (sc_sb_append_u8(&sb, (uint8_t)byte) != 0) break;
    }
    *out = sc_sb_finish(&sb);
    if (!*out) return PACK_NO_MEMORY;
    if (sc_reader_done(&r) && check_sum(sc_view_of(*out)) == check) return PACK_OK;
    sc_string_free(*out);
    *out = NULL;
    return PACK_DAMAGED;
}
