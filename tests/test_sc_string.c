#include "sc_test.h"
#include "sc_string.h"

TEST(string_create_clone_compare) {
    SC_String *a = sc_string_from_cstr("alpha"), *b = sc_string_clone(a);
    SC_String *c = sc_string_from_cstr("beta"), *d = sc_string_from_cstr("alphabet");
    ASSERT(a && b && c && d && a != b);
    ASSERT_INT(5, a->length);
    ASSERT_INT(0, sc_string_compare(a, b));
    ASSERT(sc_string_equal(a, b) && !sc_string_equal(a, c));
    ASSERT(sc_string_compare(a, c) < 0 && sc_string_compare(c, a) > 0);
    ASSERT(sc_string_compare(a, d) < 0 && sc_string_compare(d, a) > 0);   /* prefix first */
    sc_string_free(a); sc_string_free(b); sc_string_free(c); sc_string_free(d);
    PASS();
}
TEST(string_compare_huge_lengths) {
    /* Subtracting lengths as int used to give the wrong sign. The bytes
     * differ only in length, so no data beyond the header is read. */
    SC_String *empty = sc_string_new(NULL, 0), *fake = sc_string_new(NULL, 0);
    ASSERT(empty && fake);
    fake->length = 0xFFFFFFF0u;
    ASSERT(sc_string_compare(empty, fake) < 0);
    ASSERT(sc_string_compare(fake, empty) > 0);
    sc_string_free(empty); sc_string_free(fake);
    PASS();
}
TEST(string_null_and_empty) {
    SC_String *e = sc_string_from_cstr(NULL), *z = sc_string_new(NULL, 8);
    ASSERT(e && e->length == 0);
    ASSERT(z && z->data[0] == 0 && z->data[7] == 0);
    ASSERT(sc_string_clone(NULL) == NULL);
    ASSERT_INT(0, sc_string_compare(NULL, NULL));
    ASSERT(sc_string_compare(NULL, e) < 0 && sc_string_compare(e, NULL) > 0);
    sc_string_free(e); sc_string_free(z); sc_string_free(NULL);
    PASS();
}
TEST(string_embedded_zero_bytes) {
    SC_String *a = sc_string_new("x\0y", 3), *b = sc_string_new("x\0z", 3);
    ASSERT(a && b);
    ASSERT(sc_string_compare(a, b) < 0);
    sc_string_free(a); sc_string_free(b);
    PASS();
}
TEST(string_to_cstr_never_overruns) {
    SC_String *s = sc_string_from_cstr("abcdef");
    char out[5] = "....";
    sc_string_to_cstr(s, out, 4);
    ASSERT_STR("abc", out);
    sc_string_to_cstr(s, out, 1);
    ASSERT_STR("", out);
    out[0] = 'q';
    sc_string_to_cstr(s, out, 0);
    ASSERT_INT('q', out[0]);
    sc_string_to_cstr(NULL, out, sizeof out);
    ASSERT_STR("", out);
    sc_string_to_cstr(s, NULL, 10);
    sc_string_free(s);
    PASS();
}
TEST(string_out_of_memory) {
    sc_test_fail_alloc(0);
    ASSERT(sc_string_from_cstr("x") == NULL);
    PASS();
}
void string_suite(void) {
    RUN_TEST(string_create_clone_compare);
    RUN_TEST(string_compare_huge_lengths);
    RUN_TEST(string_null_and_empty);
    RUN_TEST(string_embedded_zero_bytes);
    RUN_TEST(string_to_cstr_never_overruns);
    RUN_TEST(string_out_of_memory);
}
