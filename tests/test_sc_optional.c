#include "sc_test.h"
#include "sc_optional.h"

typedef struct { int x, y; } point_t;
SC_OPTIONAL_DEFINE(int);
SC_OPTIONAL_DEFINE(point_t);
SC_OPTIONAL_DEFINE_AS(text, const char *);

static int calls;
static SC_OPTIONAL(int) find(const int *list, int count, int what) {
    calls++;
    for (int i = 0; i < count; i++) if (list[i] == what) return SC_SOME(int, i);
    return SC_NONE(int);
}
TEST(optional_some_and_none) {
    int list[] = { 5, 6, 7 };
    SC_OPTIONAL(int) at = find(list, 3, 6), missing = find(list, 3, 1);
    ASSERT(at.has_value); ASSERT_INT(1, at.value); ASSERT_INT(1, SC_UNWRAP(int, at));
    ASSERT(!missing.has_value); ASSERT_INT(0, missing.value);
    ASSERT_INT(1, SC_VALUE_OR(int, at, -9)); ASSERT_INT(-9, SC_VALUE_OR(int, missing, -9));
    PASS();
}
TEST(optional_other_types) {
    point_t p = { 3, 4 };
    SC_OPTIONAL(point_t) o = SC_SOME(point_t, p);
    ASSERT_INT(4, SC_UNWRAP(point_t, o).y);
    SC_OPTIONAL(text) name = SC_SOME(text, "Ada"), none = SC_NONE(text);
    ASSERT_STR("Ada", SC_UNWRAP(text, name)); ASSERT_STR("?", SC_VALUE_OR(text, none, "?"));
    PASS();
}
TEST(optional_evaluates_once) {
    int list[] = { 5 };
    calls = 0;
    ASSERT_INT(0, SC_UNWRAP(int, find(list, 1, 5))); ASSERT_INT(1, calls);
    ASSERT_INT(8, SC_VALUE_OR(int, find(list, 1, 4), 8)); ASSERT_INT(2, calls);
    PASS();
}
TEST(optional_unwrap_none_ends_the_program) {
    char out[512];
    ASSERT(sc_test_run_child("unwrap", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "the optional int has no value at ");
    PASS();
}
void optional_suite(void) {
    RUN_TEST(optional_some_and_none);
    RUN_TEST(optional_other_types);
    RUN_TEST(optional_evaluates_once);
    RUN_TEST(optional_unwrap_none_ends_the_program);
}
