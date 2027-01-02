#include "testing.h"

#include "diff.c"

#include "sc_string_builder.h"

/* The lines "a", "b" and "c" are written as "a\nb\nc". The result has a space, a minus or a
 * plus in front of each line. */
static void check(const char *before, const char *after, const char *expected) {
    SC_WITH_STACK(4096) {
        diff_line_t        *lines;
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        CHECK_INT(diff_lines(sc_view(before), sc_view(after), &lines), 0);
        SC_VEC_FOREACH(const diff_line_t, d, lines)
            sc_sb_append_printf(&sb, "%c" SC_VIEW_FMT, d->kind, SC_VIEW_ARG(d->line));
        CHECK_TEXT(sc_view_of(sc_sb_finish(&sb)), expected);
    }
}

static void test_diff(void) {
    check("", "", "");
    check("a\nb", "a\nb", " a b");
    check("", "a\nb\n", "+a+b");
    check("a\nb", "", "-a-b");
    check("a\nb\nc", "a\nc", " a-b c");
    check("a\nc", "a\nb\nc", " a+b c");
    check("a\nb\nc", "a\nx\nc", " a-b+x c");
    check("a\nb\nc\nd", "b\nd\ne", "-a b-c d+e");
    check("a\na\na", "a\na", " a a-a");
    check("x\ny", "y\nx", "-x y+x");
}

static void test_line_ends(void) {
    check("a\r\nb\r\n", "a\nb", " a b");            /* only the kind of line end is different */
    check("a\n\nb", "a\nb", " a- b");
}

/* The lines without "+" are the first text, and those without "-" the second one. And
 * there is no shorter way: compared with trying everything. */
static uint32_t most_common(const char *x, const char *y) {
    if (!*x || !*y) return 0;
    if (*x == *y) return most_common(x + 1, y + 1) + 1;
    uint32_t a = most_common(x + 1, y), b = most_common(x, y + 1);
    return a > b ? a : b;
}

static void test_random_texts(void) {
    for (int round = 0; round < 500; round++) {
        char     letters[2][9] = { "", "" }, texts[2][17] = { "", "" }, found[2][9] = { "", "" };
        size_t   length[2] = { 0, 0 };
        uint32_t same = 0;
        for (int t = 0; t < 2; t++) {
            uint32_t count = test_random(9);
            for (uint32_t i = 0; i < count; i++) {
                letters[t][i]       = (char)('a' + test_random(3));
                texts[t][2 * i]     = letters[t][i];
                texts[t][2 * i + 1] = '\n';
            }
        }
        diff_line_t *lines;
        CHECK_INT(diff_lines(sc_view(texts[0]), sc_view(texts[1]), &lines), 0);
        SC_VEC_FOREACH(const diff_line_t, d, lines) {
            if (d->kind != DIFF_ADDED)   WRITES(found[0], length[0]++, 9, d->line.data[0]);
            if (d->kind != DIFF_REMOVED) WRITES(found[1], length[1]++, 9, d->line.data[0]);
            same += d->kind == DIFF_SAME;
        }
        CHECK_TEXT(sc_view(found[0]), letters[0]);
        CHECK_TEXT(sc_view(found[1]), letters[1]);
        CHECK_INT(same, most_common(letters[0], letters[1]));
        SC_VEC_FREE(lines);
    }
}

static int compare_two(void) {
    diff_line_t *lines;
    int rc = diff_lines(SC_VIEW("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\n"), SC_VIEW("a\nb\nx\nd\nf\ng\nh\ni\nj\nk\nl\n"), &lines);
    if (rc == 0) CHECK_INT(SC_VEC_LEN(lines), 13);
    else         CHECK(lines == NULL);
    SC_VEC_FREE(lines);
    return rc;
}

int main(void) {
    RUN(test_diff);
    RUN(test_line_ends);
    RUN(test_random_texts);
    RUN_OUT_OF_MEMORY(compare_two);
    return TEST_RESULT();
}
