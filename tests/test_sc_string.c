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
TEST(string_concat) {
    SC_String *a = sc_string_from_cstr("left"), *b = sc_string_from_cstr("right");
    SC_String *ab = sc_string_concat(a, b), *an = sc_string_concat(a, NULL), *nn = sc_string_concat(NULL, NULL);
    ASSERT(ab && an && nn);
    ASSERT_INT(9, ab->length);
    ASSERT(memcmp(ab->data, "leftright", 9) == 0);
    ASSERT(sc_string_equal(a, an));
    ASSERT_INT(0, nn->length);
    sc_string_free(a); sc_string_free(b); sc_string_free(ab); sc_string_free(an); sc_string_free(nn);

    char *path = sc_cstr_concat("data.db", ".lock"), *empty = sc_cstr_concat(NULL, NULL);
    ASSERT_STR("data.db.lock", path);
    ASSERT_STR("", empty);
    FREE(path); FREE(empty);
    PASS();
}
TEST(string_append) {
    SC_String *s = NULL;
    ASSERT_INT(0, sc_string_append(&s, "abc", 3));
    ASSERT_INT(0, sc_string_append(&s, "", 0));
    ASSERT_INT(0, sc_string_append(&s, NULL, 0));
    ASSERT_INT(0, sc_string_append(&s, s->data + 1, 2));      /* part of itself */
    ASSERT_INT(5, s->length);
    ASSERT(memcmp(s->data, "abcbc", 5) == 0);
    ASSERT_INT(-1, sc_string_append(&s, NULL, 4));
    ASSERT_INT(-1, sc_string_append(&s, "x", UINT32_MAX));
    ASSERT_INT(-1, sc_string_append(NULL, "x", 1));
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_string_append(&s, "more", 4));
    sc_test_fail_alloc(-1);
    ASSERT_INT(5, s->length);
    sc_string_free(s);

    char *c = NULL;
    ASSERT_INT(0, sc_cstr_append(&c, "ab"));
    for (int i = 0; i < 10; i++) ASSERT_INT(0, sc_cstr_append(&c, c));    /* doubles */
    ASSERT_INT(2048, strlen(c));
    ASSERT_INT(0, sc_cstr_append(&c, c + 2047));
    ASSERT_STR("abb", c + 2046);
    ASSERT_INT(-1, sc_cstr_append(&c, NULL));
    FREE(c);
    PASS();
}
void string_suite(void) {
    RUN_TEST(string_create_clone_compare);
    RUN_TEST(string_compare_huge_lengths);
    RUN_TEST(string_null_and_empty);
    RUN_TEST(string_embedded_zero_bytes);
    RUN_TEST(string_to_cstr_never_overruns);
    RUN_TEST(string_out_of_memory);
    RUN_TEST(string_concat);
    RUN_TEST(string_append);
}
