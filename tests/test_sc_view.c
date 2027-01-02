#include "sc_test.h"
#include <errno.h>
#include <locale.h>
#include "sc_arena.h"
#include "sc_string_builder.h"
#include "sc_view.h"

#define ASSERT_VIEW(expected, v) \
    do { \
        sc_view_t v_ = (v); \
        char t_[128] = { 0 }; \
        ASSERT(v_.length < sizeof t_); \
        memcpy(t_, v_.data, v_.length); \
        ASSERT_STR(expected, t_); \
        ASSERT_INT(strlen(expected), v_.length); \
    } while (0)

TEST(view_from_every_source) {
    sc_view_t literal = SC_VIEW("abc");
    ASSERT_INT(3, literal.length);
    ASSERT_VIEW("abc", literal);
    ASSERT_VIEW("abc", sc_view("abc"));
    ASSERT_VIEW("", sc_view(NULL));
    ASSERT_VIEW("", sc_view_of(NULL));
    SC_String *s = sc_string_from_cstr("owned");
    ASSERT_VIEW("owned", sc_view_of(s));
    sc_string_free(s);
    char out[32];
    (void)snprintf(out, sizeof out, "<" SC_VIEW_FMT ">", SC_VIEW_ARG(sc_view_slice(literal, 1, 1)));
    ASSERT_STR("<b>", out);
    PASS();
}
TEST(view_slices_never_leave_the_text) {
    sc_view_t v = SC_VIEW("0123456789");
    ASSERT_VIEW("234", sc_view_slice(v, 2, 3));
    ASSERT_VIEW("89", sc_view_slice(v, 8, 100));
    ASSERT_VIEW("", sc_view_slice(v, 10, 1));
    ASSERT_VIEW("", sc_view_slice(v, SIZE_MAX, SIZE_MAX));
    ASSERT_VIEW("789", sc_view_from(v, 7));
    ASSERT_VIEW("", sc_view_from(v, 11));
    sc_view_t zeroed = { NULL, 0 };
    ASSERT_VIEW("", sc_view_slice(zeroed, 1, 1));
    PASS();
}
TEST(view_comparisons) {
    ASSERT(sc_view_equal(SC_VIEW(""), sc_view(NULL)));
    ASSERT(sc_view_equal(SC_VIEW("a"), sc_view("a")));
    ASSERT(!sc_view_equal(SC_VIEW("a"), SC_VIEW("ab")));
    ASSERT(sc_view_compare(SC_VIEW("a"), SC_VIEW("ab")) < 0);
    ASSERT(sc_view_compare(SC_VIEW("b"), SC_VIEW("ab")) > 0);
    ASSERT(sc_view_compare(SC_VIEW("\xff"), SC_VIEW("a")) > 0);
    ASSERT_INT(0, sc_view_compare(SC_VIEW("x"), SC_VIEW("x")));
    ASSERT(sc_view_equal_nocase(SC_VIEW("Content-Length"), SC_VIEW("content-LENGTH")));
    ASSERT(!sc_view_equal_nocase(SC_VIEW("[x"), SC_VIEW("{x")));   /* differ by 32, not letters */
    ASSERT(!sc_view_equal_nocase(SC_VIEW("a"), SC_VIEW("aa")));
    ASSERT(sc_view_starts_with(SC_VIEW("https://x"), SC_VIEW("https://")));
    ASSERT(!sc_view_starts_with(SC_VIEW("http"), SC_VIEW("https")));
    ASSERT(sc_view_ends_with(SC_VIEW("a.txt"), SC_VIEW(".txt")));
    ASSERT(!sc_view_ends_with(SC_VIEW("txt"), SC_VIEW(".txt")));
    ASSERT(sc_view_ends_with(SC_VIEW("x"), SC_VIEW("")));
    PASS();
}
TEST(view_searching) {
    sc_view_t v = SC_VIEW("aabaabaac");
    ASSERT_INT(0, sc_view_find(v, SC_VIEW("aab")));
    ASSERT_INT(6, sc_view_find(v, SC_VIEW("aac")));
    ASSERT_INT(8, sc_view_find(v, SC_VIEW("c")));
    ASSERT_INT(3, sc_view_rfind(v, SC_VIEW("aab")));
    ASSERT_INT(0, sc_view_rfind(v, v));
    ASSERT(sc_view_find(v, SC_VIEW("aad")) == SC_VIEW_NOT_FOUND);
    ASSERT(sc_view_rfind(v, SC_VIEW("d")) == SC_VIEW_NOT_FOUND);
    ASSERT(sc_view_find(SC_VIEW("ab"), SC_VIEW("abc")) == SC_VIEW_NOT_FOUND);
    ASSERT(sc_view_rfind(SC_VIEW("ab"), SC_VIEW("abc")) == SC_VIEW_NOT_FOUND);
    ASSERT(sc_view_find(SC_VIEW(""), SC_VIEW("a")) == SC_VIEW_NOT_FOUND);
    ASSERT_INT(0, sc_view_find(v, SC_VIEW("")));
    ASSERT_INT(9, sc_view_rfind(v, SC_VIEW("")));
    ASSERT_INT(1, sc_view_find(SC_VIEW("a\0b"), SC_VIEW("\0b")));
    ASSERT(sc_view_contains(v, SC_VIEW("baa")) && !sc_view_contains(v, SC_VIEW("bb")));
    PASS();
}
TEST(view_trimming) {
    ASSERT_VIEW("a b", sc_view_trim(SC_VIEW(" \t a b\r\n")));
    ASSERT_VIEW("a ", sc_view_trim_start(SC_VIEW(" a ")));
    ASSERT_VIEW(" a", sc_view_trim_end(SC_VIEW(" a ")));
    ASSERT_VIEW("", sc_view_trim(SC_VIEW(" \n ")));
    ASSERT_VIEW("", sc_view_trim(SC_VIEW("")));
    PASS();
}
/* Joins the parts with | so that a whole split is one string to compare. */
static const char *parts(const char *text, const char *separator) {
    static char out[128];
    sc_view_t rest = sc_view(text), part;
    size_t n = 0;
    out[0] = '\0';
    while (sc_view_split(&rest, sc_view(separator), &part))
        n += (size_t)snprintf(out + n, sizeof out - n, "[" SC_VIEW_FMT "]", SC_VIEW_ARG(part));
    return out;
}
TEST(view_splitting) {
    ASSERT_STR("[a][b][c]", parts("a,b,c", ","));
    ASSERT_STR("[a][][b]", parts("a,,b", ","));
    ASSERT_STR("[][a][]", parts(",a,", ","));
    ASSERT_STR("[abc]", parts("abc", ","));
    ASSERT_STR("[a][b]", parts("a::b", "::"));
    ASSERT_STR("[a:b]", parts("a:b", "::"));
    ASSERT_STR("[abc]", parts("abc", ""));
    ASSERT_STR("[]", parts("", ","));
    sc_view_t v;
    ASSERT_INT(0, sc_view_split(NULL, SC_VIEW(","), &v));
    PASS();
}
TEST(view_lines) {
    sc_view_t rest = SC_VIEW("one\r\n\ntwo\n"), line;
    ASSERT(sc_view_line(&rest, &line)); ASSERT_VIEW("one", line);
    ASSERT(sc_view_line(&rest, &line)); ASSERT_VIEW("", line);
    ASSERT(sc_view_line(&rest, &line)); ASSERT_VIEW("two", line);
    ASSERT(!sc_view_line(&rest, &line));
    rest = SC_VIEW("no newline");
    ASSERT(sc_view_line(&rest, &line)); ASSERT_VIEW("no newline", line);
    ASSERT(!sc_view_line(&rest, &line));
    PASS();
}
/* German and Hungarian write 1,5. Programs must read 1.5 from a file all the same. */
TEST(view_numbers_in_every_language) {
    static const char *const languages[] = { "de-DE", "de_DE.UTF-8", "hu_HU.UTF-8", "fr_FR.UTF-8" };
    static const char *const good[] = { "1.5", "-.5", "+2.", "1.25e3", "-0.001", "0x1.8p1", "7", "1e5" };
    static const char *const bad[]  = { ".", "1.2.3", "1.5,", "1..5", "1.5x", "-.", "1.0e999" };
    double expected[8], d = 0;
    for (int i = 0; i < 8; i++) ASSERT_INT(0, sc_view_to_f64(sc_view(good[i]), &expected[i]));
    ASSERT_INT(-1, sc_view_to_f64(SC_VIEW("1,5"), &d));
    const char *found = NULL;
    for (int i = 0; i < 4 && !found; i++) found = setlocale(LC_NUMERIC, languages[i]);
    if (!found) PASS();                                 /* none is installed */
    int wrong = 0;
    char text[140];
    for (int i = 0; i < 8; i++) wrong += sc_view_to_f64(sc_view(good[i]), &d) != 0 || d < expected[i] || d > expected[i];
    for (int i = 0; i < 7; i++) wrong += sc_view_to_f64(sc_view(bad[i]), &d) != -1;
    wrong += sc_view_to_f64(SC_VIEW("1,5"), &d) != 0 || d < 1.5 || d > 1.5;      /* as strtod() does */
    memset(text, '1', sizeof text);
    text[1] = '.';                                      /* the longest, and one more */
    wrong += sc_view_to_f64(sc_view_n(text, 127), &d) != 0 || d < 1.1 || d > 1.2;
    wrong += sc_view_to_f64(sc_view_n(text, 128), &d) != -1;
    uint32_t x = 1;
    for (int i = 0; i < 20000; i++) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        int n = (int)x / 3, digits = (int)(x % 7), power = (int)(x % 30) - 15;
        (void)snprintf(text, sizeof text, "%d.%0*de%d", n, digits + 1, (int)(x % 10), power);
        int    rc = sc_view_to_f64(sc_view(text), &d);
        double local = d;
        *strchr(text, '.') = ',';
        wrong += rc != 0 || sc_view_to_f64(sc_view(text), &d) != 0 || d < local || d > local;
    }
    (void)setlocale(LC_NUMERIC, "C");
    ASSERT_INT(0, wrong);
    PASS();
}
TEST(view_numbers) {
    uint64_t u = 7; int64_t i = 7; double d = 7;
    ASSERT_INT(0, sc_view_to_u64(SC_VIEW("18446744073709551615"), &u));
    ASSERT(u == UINT64_MAX);
    ASSERT_INT(-1, sc_view_to_u64(SC_VIEW("18446744073709551616"), &u));
    ASSERT_INT(-1, sc_view_to_u64(SC_VIEW("99999999999999999999"), &u));
    ASSERT(u == UINT64_MAX);               /* untouched on failure */
    ASSERT_INT(-1, sc_view_to_u64(SC_VIEW(""), &u));
    ASSERT_INT(-1, sc_view_to_u64(SC_VIEW("-1"), &u));
    ASSERT_INT(0, sc_view_to_i64(SC_VIEW("-9223372036854775808"), &i));
    ASSERT(i == INT64_MIN);
    ASSERT_INT(0, sc_view_to_i64(SC_VIEW("9223372036854775807"), &i));
    ASSERT(i == INT64_MAX);
    ASSERT_INT(-1, sc_view_to_i64(SC_VIEW("9223372036854775808"), &i));
    ASSERT_INT(-1, sc_view_to_i64(SC_VIEW("-9223372036854775809"), &i));
    ASSERT_INT(0, sc_view_to_i64(SC_VIEW("-0"), &i)); ASSERT_INT(0, i);
    ASSERT_INT(0, sc_view_to_i64(SC_VIEW("+42"), &i)); ASSERT_INT(42, i);
    static const char *const bad[] = { "", "-", "+", "--1", " 1", "1 ", "12abc", "0x10", "1.5" };
    for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) ASSERT_INT(-1, sc_view_to_i64(sc_view(bad[k]), &i));
    ASSERT_INT(0, sc_view_to_f64(SC_VIEW("-2.5e3"), &d)); ASSERT(d < -2499.9 && d > -2500.1);
    ASSERT_INT(-1, sc_view_to_f64(SC_VIEW("2.5x"), &d));
    ASSERT_INT(-1, sc_view_to_f64(SC_VIEW(" 1"), &d));
    ASSERT_INT(-1, sc_view_to_f64(SC_VIEW(""), &d));
    /* Too large is an error, too small is 0. */
    d = 7;
    errno = 42;
    ASSERT_INT(-1, sc_view_to_f64(SC_VIEW("1e999"), &d)); ASSERT_INT(-1, sc_view_to_f64(SC_VIEW("-1e999"), &d));
    ASSERT(d > 6.9 && d < 7.1);
    ASSERT_INT(0, sc_view_to_f64(SC_VIEW("1e-999"), &d)); ASSERT(d >= 0 && d < 1e-300);
    ASSERT_INT(0, sc_view_to_f64(SC_VIEW("inf"), &d)); ASSERT(d > 1e308);
    ASSERT_INT(42, errno);
    /* The digit after the view must not be read. */
    ASSERT_INT(0, sc_view_to_f64(sc_view_slice(SC_VIEW("1234"), 0, 2), &d)); ASSERT(d > 11.9 && d < 12.1);
    PASS();
}
TEST(view_new_strings) {
    SC_String *s = sc_view_replace(SC_VIEW("a-b-c"), SC_VIEW("-"), SC_VIEW(" + "));
    ASSERT_VIEW("a + b + c", sc_view_of(s)); sc_string_free(s);
    s = sc_view_replace(SC_VIEW("--x--"), SC_VIEW("--"), SC_VIEW(""));
    ASSERT_VIEW("x", sc_view_of(s)); sc_string_free(s);
    s = sc_view_replace(SC_VIEW("aaa"), SC_VIEW("aa"), SC_VIEW("b"));
    ASSERT_VIEW("ba", sc_view_of(s)); sc_string_free(s);
    s = sc_view_replace(SC_VIEW("same"), SC_VIEW(""), SC_VIEW("x"));
    ASSERT_VIEW("same", sc_view_of(s)); sc_string_free(s);
    s = sc_view_upper(SC_VIEW("abc {z}\xc3\xa9"));
    ASSERT_VIEW("ABC {Z}\xc3\xa9", sc_view_of(s)); sc_string_free(s);
    s = sc_view_lower(SC_VIEW("ABC [Z]"));
    ASSERT_VIEW("abc [z]", sc_view_of(s)); sc_string_free(s);
    char *c = sc_cstr_from_view(sc_view_slice(SC_VIEW("hello"), 1, 3));
    ASSERT_STR("ell", c);
    FREE(c);
    sc_test_fail_alloc(0);
    ASSERT(sc_view_replace(SC_VIEW("a"), SC_VIEW("a"), SC_VIEW("b")) == NULL);
    sc_test_fail_alloc(0);
    ASSERT(sc_view_lower(SC_VIEW("a")) == NULL);
    sc_test_fail_alloc(-1);
    PASS();
}
TEST(view_results_follow_the_scope) {
    long before = sc_test_live_allocs();
    SC_WITH_STACK(1024) {
        sc_string_builder_t sb;
        sc_sb_init(&sb, 32);
        ASSERT_INT(0, sc_sb_append_view(&sb, SC_VIEW("key")));
        ASSERT_INT(0, sc_sb_append_view(&sb, sc_view(NULL)));
        SC_String *s = sc_sb_finish(&sb);
        ASSERT_VIEW("KEY", sc_view_of(sc_view_upper(sc_view_of(s))));
        ASSERT_STR("key", sc_cstr_from_view(sc_view_of(s)));
        ASSERT_INT(before, sc_test_live_allocs());
    }
    PASS();
}
void view_suite(void) {
    RUN_TEST(view_from_every_source);
    RUN_TEST(view_slices_never_leave_the_text);
    RUN_TEST(view_comparisons);
    RUN_TEST(view_searching);
    RUN_TEST(view_trimming);
    RUN_TEST(view_splitting);
    RUN_TEST(view_lines);
    RUN_TEST(view_numbers);
    RUN_TEST(view_numbers_in_every_language);
    RUN_TEST(view_new_strings);
    RUN_TEST(view_results_follow_the_scope);
}
