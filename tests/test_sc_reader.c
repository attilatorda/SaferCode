#include "sc_test.h"
#include "sc_reader.h"
#include "sc_string_builder.h"

TEST(reader_reads_what_the_builder_wrote) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    sc_sb_append_u8(&sb, 0xFE);
    sc_sb_append_u16(&sb, 0xBEEF);
    sc_sb_append_u32(&sb, 0xDEADBEEFu);
    sc_sb_append_u64(&sb, UINT64_C(0x0123456789ABCDEF));
    sc_sb_append_u32(&sb, 5);
    sc_sb_append_cstr(&sb, "hello");
    SC_String *s = sc_sb_finish(&sb);
    ASSERT(s != NULL);
    ASSERT_INT(24, s->length);
    ASSERT_INT(0xEF, (unsigned char)s->data[1]);      /* little-endian */

    sc_reader_t r = sc_reader_make(s->data, s->length);
    ASSERT_INT(0xFE, sc_reader_u8(&r));
    ASSERT_INT(0xBEEF, sc_reader_u16(&r));
    ASSERT(sc_reader_u32(&r) == 0xDEADBEEFu);
    ASSERT(sc_reader_u64(&r) == UINT64_C(0x0123456789ABCDEF));
    uint32_t len = sc_reader_u32(&r);
    ASSERT(!sc_reader_done(&r));
    const char *text = (const char*)sc_reader_take(&r, len);
    ASSERT(sc_reader_done(&r));
    ASSERT(memcmp(text, "hello", 5) == 0);
    sc_string_free(s);
    PASS();
}
TEST(reader_stops_at_the_end) {
    static const unsigned char data[6] = { 1, 2, 3, 4, 5, 6 };
    sc_reader_t r = sc_reader_make(data, sizeof data);
    ASSERT(sc_reader_u32(&r) == 0x04030201u);
    ASSERT_INT(0, sc_reader_u32(&r));                 /* only 2 bytes left */
    ASSERT(!sc_reader_ok(&r) && !sc_reader_done(&r));
    ASSERT_INT(0, sc_reader_u8(&r));                  /* stays failed */
    ASSERT(sc_reader_take(&r, 0) == NULL);

    r = sc_reader_make(data, sizeof data);
    ASSERT(sc_reader_take(&r, SIZE_MAX) == NULL);
    ASSERT(!sc_reader_ok(&r));
    r = sc_reader_make(data, sizeof data);
    ASSERT_INT(0, sc_reader_uint(&r, 9));
    ASSERT(!sc_reader_ok(&r));
    PASS();
}
TEST(reader_copy_and_nested_records) {
    static const unsigned char data[7] = { 3, 'a', 'b', 'c', 9, 'x', 'y' };
    char out[8];
    sc_reader_t r = sc_reader_make(data, sizeof data);
    sc_reader_t sub = sc_reader_sub(&r, sc_reader_u8(&r));
    ASSERT_INT(3, sub.left);
    ASSERT_INT(0, sc_reader_copy(&sub, out, 3));
    ASSERT(memcmp(out, "abc", 3) == 0);
    ASSERT(sc_reader_done(&sub));
    sub = sc_reader_sub(&r, sc_reader_u8(&r));        /* claims 9 bytes, has 2 */
    ASSERT(!sc_reader_ok(&sub) && !sc_reader_ok(&r));
    memset(out, 'q', sizeof out);
    ASSERT_INT(-1, sc_reader_copy(&sub, out, sizeof out));
    ASSERT(out[0] == 0 && out[7] == 0);
    PASS();
}
TEST(reader_empty_and_null) {
    sc_reader_t r = sc_reader_make(NULL, 0);
    ASSERT(sc_reader_done(&r));
    ASSERT(sc_reader_take(&r, 0) != NULL);
    ASSERT_INT(0, sc_reader_copy(&r, NULL, 0));
    r = sc_reader_make(NULL, 10);
    ASSERT(!sc_reader_ok(&r));
    ASSERT_INT(0, sc_reader_u8(&r));
    PASS();
}
void reader_suite(void) {
    RUN_TEST(reader_reads_what_the_builder_wrote);
    RUN_TEST(reader_stops_at_the_end);
    RUN_TEST(reader_copy_and_nested_records);
    RUN_TEST(reader_empty_and_null);
}
