#include "sc_test.h"
#include "sc_string_builder.h"
#include "sc_utf8.h"

#define ZURICH "Z\xC3\xBCrich"
#define FFFD   "\xEF\xBF\xBD"

static int view_is(sc_view_t v, const char *expected) { return sc_view_equal(v, sc_view(expected)); }

TEST(utf8_reads_every_length) {
    sc_view_t rest = SC_VIEW("a\xC3\xBC\xE2\x82\xAC\xF0\x9F\x98\x80");
    const uint32_t expected[] = { 'a', 0xFC, 0x20AC, 0x1F600 };
    uint32_t c = 0;
    for (int i = 0; i < 4; i++) { ASSERT_INT(1, sc_utf8_next(&rest, &c)); ASSERT_INT(expected[i], c); }
    ASSERT_INT(0, sc_utf8_next(&rest, &c));
    PASS();
}
TEST(utf8_every_character_survives) {
    for (uint32_t c = 0; c <= 0x10FFFF; c++) {
        char bytes[4];
        uint32_t back = 0;
        size_t n = sc_utf8_encode(c, bytes);
        sc_view_t v = sc_view_n(bytes, n);
        int surrogate = c >= 0xD800 && c <= 0xDFFF;
        if (!sc_utf8_valid(v) || !sc_utf8_next(&v, &back) || v.length != 0 ||
            back != (surrogate ? SC_UTF8_REPLACEMENT : c)) ASSERT_INT(c, back);
    }
    char bytes[4];
    ASSERT_INT(3, sc_utf8_encode(0x110000, bytes));
    ASSERT(memcmp(bytes, FFFD, 3) == 0);
    PASS();
}
/* The number of replacement characters is the one the Unicode standard
 * recommends (section 3.9, "maximal subpart"). */
TEST(utf8_broken_text) {
    static const struct { const char *in, *out; } cases[] = {
        { "\x80", FFFD }, { "\xFF" "a", FFFD "a" }, { "\xC0\xAF", FFFD FFFD },
        { "\xC3", FFFD }, { "\xC3(", FFFD "(" }, { "\xE2\x82", FFFD }, { "\xE2\x82" "a", FFFD "a" },
        { "\xED\xA0\x80", FFFD FFFD FFFD }, { "\xE0\x80\xAF", FFFD FFFD FFFD },
        { "\xF0\x80\x80\xAF", FFFD FFFD FFFD FFFD }, { "\xF4\x91\x92\x93", FFFD FFFD FFFD FFFD },
        { "\xF1\x80\x80\xE1\x80\xC2" "b\x80" "c", FFFD FFFD FFFD "b" FFFD "c" },
        { "\xF5\x80", FFFD FFFD },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        ASSERT(!sc_utf8_valid(sc_view(cases[i].in)));
        SC_String *s = sc_utf8_repair(sc_view(cases[i].in));
        ASSERT(s != NULL);
        if (!view_is(sc_view_of(s), cases[i].out)) ASSERT_INT(-1, i);
        ASSERT(sc_utf8_valid(sc_view_of(s)));
        ASSERT_INT(sc_utf8_count(sc_view(cases[i].in)), sc_utf8_count(sc_view_of(s)));
        sc_string_free(s);
    }
    ASSERT(sc_utf8_valid(SC_VIEW("")));
    sc_test_fail_alloc(0);
    ASSERT(sc_utf8_repair(SC_VIEW("x")) == NULL);
    PASS();
}
TEST(utf8_count_slice_cut) {
    sc_view_t z = SC_VIEW(ZURICH);
    ASSERT_INT(7, z.length);
    ASSERT_INT(6, sc_utf8_count(z));
    ASSERT(view_is(sc_utf8_slice(z, 0, 2), "Z\xC3\xBC"));
    ASSERT(view_is(sc_utf8_slice(z, 1, 1), "\xC3\xBC"));
    ASSERT(view_is(sc_utf8_slice(z, 5, 100), "h"));
    ASSERT(view_is(sc_utf8_slice(z, 6, 1), ""));
    ASSERT(view_is(sc_utf8_slice(z, 99, 1), ""));
    ASSERT(view_is(sc_utf8_cut(z, 0), ""));
    ASSERT(view_is(sc_utf8_cut(z, 1), "Z"));
    ASSERT(view_is(sc_utf8_cut(z, 2), "Z"));
    ASSERT(view_is(sc_utf8_cut(z, 3), "Z\xC3\xBC"));
    ASSERT(view_is(sc_utf8_cut(z, 7), ZURICH));
    for (size_t n = 0; n <= 8; n++)
        ASSERT_INT(n / 4 * 4, sc_utf8_cut(SC_VIEW("\xF0\x9F\x98\x80\xF0\x9F\x98\x81\xF0\x9F\x98\x82"), n).length);
    /* broken text: nothing to keep together */
    ASSERT_INT(5, sc_utf8_cut(SC_VIEW("\x80\x80\x80\x80\x80\x80\x80\x80"), 5).length);
    PASS();
}
TEST(utf8_utf16) {
    size_t units = 0;
    uint16_t *wide = sc_utf8_to_utf16(SC_VIEW("a\xC3\xBC\xF0\x9F\x98\x80\xFF"), &units);
    ASSERT(wide != NULL);
    const uint16_t expected[] = { 'a', 0xFC, 0xD83D, 0xDE00, 0xFFFD, 0 };
    ASSERT_INT(5, units);
    ASSERT(memcmp(wide, expected, sizeof expected) == 0);
    SC_String *s = sc_utf8_from_utf16(wide, units);
    ASSERT(s && view_is(sc_view_of(s), "a\xC3\xBC\xF0\x9F\x98\x80" FFFD));
    sc_string_free(s);
    FREE(wide);
    const uint16_t halves[] = { 0xD83D, 'x', 0xDE00, 0xD83D };
    s = sc_utf8_from_utf16(halves, 4);
    ASSERT(s && view_is(sc_view_of(s), FFFD "x" FFFD FFFD));
    sc_string_free(s);
    wide = sc_utf8_to_utf16(SC_VIEW(""), NULL);
    ASSERT(wide && wide[0] == 0);
    FREE(wide);
    sc_test_fail_alloc(0);
    ASSERT(sc_utf8_to_utf16(SC_VIEW("x"), NULL) == NULL);
    sc_test_fail_alloc(0);
    ASSERT(sc_utf8_from_utf16(halves, 4) == NULL);
    PASS();
}
TEST(utf8_builder) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    ASSERT_INT(0, sc_sb_append_codepoint(&sb, 0x20AC));
    ASSERT_INT(0, sc_sb_append_codepoint(&sb, '5'));
    SC_String *s = sc_sb_finish(&sb);
    ASSERT(s && view_is(sc_view_of(s), "\xE2\x82\xAC" "5"));
    sc_string_free(s);
    PASS();
}

void utf8_suite(void);
void utf8_suite(void) {
    RUN_TEST(utf8_reads_every_length);
    RUN_TEST(utf8_every_character_survives);
    RUN_TEST(utf8_broken_text);
    RUN_TEST(utf8_count_slice_cut);
    RUN_TEST(utf8_utf16);
    RUN_TEST(utf8_builder);
}
