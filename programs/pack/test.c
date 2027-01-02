#include "testing.h"

#include "pack.c"

/* Packs, unpacks and compares. Returns the packed size. */
static size_t check_both_ways(sc_view_t data) {
    SC_String *packed, *back;
    CHECK_INT(pack(data, &packed), PACK_OK);
    CHECK_INT(unpack(sc_view_of(packed), &back), PACK_OK);
    CHECK(back != NULL && sc_view_equal(sc_view_of(back), data));
    size_t size = packed ? packed->length : 0;
    sc_string_free(packed);
    sc_string_free(back);
    return size;
}

static void test_simple(void) {
    enum { HEAD = 18 };
    CHECK_INT(check_both_ways(SC_VIEW("")), HEAD);
    CHECK_INT(check_both_ways(SC_VIEW("a")), HEAD + 2 + 1);
    CHECK_INT(check_both_ways(SC_VIEW("aaaaaaaaa")), HEAD + 2 + 2);
    CHECK_INT(check_both_ways(SC_VIEW("abababab")), HEAD + 4 + 1);
    CHECK_INT(check_both_ways(SC_VIEW("aaaabbcd")), HEAD + 8 + 2);      /* 4 * 1 + 2 * 2 + 2 * 3 bits */
}

static void test_random_data(void) {
    for (int round = 0; round < 200; round++) {
        static char data[3000];
        uint32_t    size = test_random(sizeof data), kinds = test_random(256) + 1;
        for (uint32_t i = 0; i < size; i++) data[i] = (char)(test_random(kinds) * test_random(kinds) / kinds);
        (void)check_both_ways(sc_view_n(data, size));
    }
}

/* Each byte is as frequent as all rarer ones together. This gives the longest codes. */
static void test_long_codes(void) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (int byte = 0; byte < 20; byte++)
        for (long i = 0; i < 1L << byte; i++) sc_sb_append_char(&sb, (char)byte);
    SC_String *data = sc_sb_finish(&sb);
    CHECK(data != NULL);
    (void)check_both_ways(sc_view_of(data));
    lengths_t lengths;
    CHECK_INT(find_lengths(sc_view_of(data), &lengths), PACK_OK);
    CHECK_INT(lengths.length[0], 19);
    CHECK_INT(lengths.length[19], 1);
    sc_string_free(data);
}

/* Whatever is changed or missing, it never crashes, and never returns wrong data. */
static void test_damaged(void) {
    const sc_view_t data = SC_VIEW("the quick brown fox jumps over the lazy dog, and the dog sleeps");
    SC_String *packed, *back;
    CHECK_INT(pack(data, &packed), PACK_OK);
    if (!packed) return;
    for (size_t size = 0; size < packed->length; size++)
        CHECK_INT(unpack(sc_view_n(packed->data, size), &back), PACK_DAMAGED);
    for (size_t at = 0; at < packed->length; at++) {
        for (int bit = 0; bit < 8; bit++) {
            packed->data[at] = (char)(packed->data[at] ^ 1 << bit);
            int rc = unpack(sc_view_of(packed), &back);
            if (rc == PACK_OK) CHECK(sc_view_equal(sc_view_of(back), data));       /* an unused bit */
            else               { CHECK_INT(rc, PACK_DAMAGED); CHECK(back == NULL); }
            sc_string_free(back);
            packed->data[at] = (char)(packed->data[at] ^ 1 << bit);
        }
    }
    sc_string_free(packed);
    CHECK_INT(unpack(SC_VIEW("just a text, nothing that was packed"), &back), PACK_DAMAGED);
    /* three codes of one bit, but there are only two; then 2^60 bytes, and 300 codes */
    CHECK_INT(unpack(SC_VIEW("HUF1\1\0\0\0\0\0\0\0\x2C\x29\x0C\xE4\x02\0a\1b\1\0"), &back), PACK_OK);
    sc_string_free(back);
    CHECK_INT(unpack(SC_VIEW("HUF1\1\0\0\0\0\0\0\0\x2C\x29\x0C\xE4\x03\0a\1b\1c\1\0"), &back), PACK_DAMAGED);
    CHECK_INT(unpack(SC_VIEW("HUF1\1\0\0\0\0\0\0\0\x2C\x29\x0C\xE4\x2C\1a\1b\1\0"), &back), PACK_DAMAGED);
    CHECK_INT(unpack(SC_VIEW("HUF1\0\0\0\0\0\0\0\x10\0\0\0\0\x01\0a\x01\0"), &back), PACK_DAMAGED);
}

static int pack_and_unpack(void) {
    const sc_view_t data = SC_VIEW("a text with more than a few different letters: 0123456789 ABCDEFGHIJKLMNOPQ");
    SC_String *packed, *back = NULL;
    int rc = pack(data, &packed);
    if (rc == PACK_OK) rc = unpack(sc_view_of(packed), &back);
    if (rc == PACK_OK) CHECK(sc_view_equal(sc_view_of(back), data));
    else               CHECK_INT(rc, PACK_NO_MEMORY);
    sc_string_free(packed);
    sc_string_free(back);
    return rc == PACK_OK ? 0 : -1;
}

int main(void) {
    RUN(test_simple);
    RUN(test_random_data);
    RUN(test_long_codes);
    RUN(test_damaged);
    RUN_OUT_OF_MEMORY(pack_and_unpack);
    return TEST_RESULT();
}
