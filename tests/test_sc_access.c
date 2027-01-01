#include "sc_test.h"
#include "sc_access.h"

TEST(access_valid_indexes) {
    int a[4] = { 10, 11, 12, 13 };
    const char *text = "abc";
    ASSERT_INT(4, SC_COUNT(a));
    for (int i = 0; i < 4; i++) { ASSERT_INT(10 + i, GETS(a, i, 4)); ASSERT_INT(10 + i, SC_AT(a, i)); }
    WRITES(a, 2, 4, 99);      ASSERT_INT(99, a[2]);
    SC_AT(a, 3) += 1;         ASSERT_INT(14, a[3]);
    ASSERT_INT('c', GETS(text, 2u, strlen(text)));
    ASSERT_INT(5, WRITES(a, 0, 4, 5));
    PASS();
}
TEST(access_wraps_around) {
    int ring[3] = { 0, 1, 2 };
    for (int i = -7; i < 8; i++) ASSERT_INT(((i % 3) + 3) % 3, GETM(ring, i, 3));
    WRITEM(ring, 4, 3, 50);   ASSERT_INT(50, ring[1]);
    WRITEM(ring, -1, 3, 60);  ASSERT_INT(60, ring[2]);
    PASS();
}
TEST(access_evaluates_once) {
    int a[3] = { 1, 2, 3 }, i = 0;
    ASSERT_INT(1, GETS(a, i++, 3)); ASSERT_INT(1, i);
    ASSERT_INT(2, GETM(a, i++, 3)); ASSERT_INT(2, i);
    PASS();
}
TEST(access_wrong_index_ends_the_program) {
    static const struct { const char *child, *message; } c[] = {
        { "gets",   "index 3 is out of bounds (length 3)" }, { "writes", "index -1 is out of bounds (length 3)" },
        { "at",     "index 3 is out of bounds (length 3)" }, { "getm",   "index 1 is out of bounds (length 0)" },
    };
    char out[512];
    for (size_t k = 0; k < sizeof c / sizeof c[0]; k++) {
        ASSERT(sc_test_run_child(c[k].child, out, sizeof out) != 0);
        ASSERT_CONTAINS(out, c[k].message);
        ASSERT_CONTAINS(out, "test_children.c:");
        ASSERT(!strstr(out, "survived"));
    }
    PASS();
}
void access_suite(void) {
    RUN_TEST(access_valid_indexes);
    RUN_TEST(access_wraps_around);
    RUN_TEST(access_evaluates_once);
    RUN_TEST(access_wrong_index_ends_the_program);
}
