#include "testing.h"

#include "letters.c"

/* Collects the letters, each one between < and >. */
static int collect(void *user, sc_view_t letter) {
    sc_string_builder_t *sb = user;
    sc_sb_append_char(sb, '<');
    sc_sb_append_view(sb, letter);
    return sc_sb_append_char(sb, '>');
}

static void check(const char *letter, const char *table, const char *expected) {
    sc_string_builder_t sb;
    letters_error_t     error;
    sc_sb_init(&sb, 0);
    if (letters_make(sc_view(letter), sc_view(table), collect, &sb, &error) < 0)
        sc_sb_append_printf(&sb, "%zu: %s " SC_VIEW_FMT, error.line, error.what, SC_VIEW_ARG(error.name));
    SC_String *s = sc_sb_finish(&sb);
    CHECK_TEXT(sc_view_of(s), expected);
    sc_string_free(s);
}

static void test_letters(void) {
    check("Dear {{name}},", "name\nAda\nBob\n", "<Dear Ada,><Dear Bob,>");
    check("{{a}}{{ b }}{{a}}", "a,b\n1,2", "<121>");
    check("no names", "a\n1\n", "<no names>");
    check("", "a\n1\n", "<>");
    check("{{a}}", "a\n", "");
    check("{{a", "a\n1\n", "<{{a>");
    check("a }} b { {{a}}", "a\n1\n", "<a }} b { 1>");
    /* a value is never looked at again */
    check("{{a}}", "a,b\n{{b}},2\n", "<{{b}}>");
}

static void test_tables(void) {
    check("{{a}}-{{b}}", "a,b\r\n 1 , 2 \r\n\r\n3\r\n4,5,6\r\n", "<1-2><3-><4-5>");
    check("{{a}}-{{b}}", "a,b\n\"x, y\",\"say \"\"hi\"\"\"\n", "<x, y-say \"hi\">");
    check("{{a}}-{{b}}", "a,b\n\"two\nlines\",2\n\"\",\"", "<two\nlines-2>4: a quote is missing ");
    check("{{a}}", "a\n\"x\"", "<x>");
    check("{{a}}", "a\n\"x\"\"\"", "<x\">");
    check("{{my name}}", "\xEF\xBB\xBFmy name\nAda\n", "<Ada>");
}

static void test_mistakes(void) {
    check("{{a}}", "", "0: the table is empty ");
    check("{{a}}", "\n\n", "2: the table is empty ");
    /* found before the first letter is written */
    check("{{a}} {{x}}", "a\n1\n2\n", "1: the table has no column with this name x");
    check("{{a}}", "a\n1\n\"2\n", "<1>4: a quote is missing ");
}

static int stop_at_second(void *user, sc_view_t letter) {
    (void)letter;
    return ++*(int*)user == 2 ? -1 : 0;
}
static void test_stop(void) {
    letters_error_t error;
    int             calls = 0;
    CHECK_INT(letters_make(SC_VIEW("x"), SC_VIEW("a\n1\n2\n3\n"), stop_at_second, &calls, &error), -1);
    CHECK_INT(calls, 2);
    CHECK_INT(error.line, 3);
}

static int count_only(void *user, sc_view_t letter) {
    *(size_t*)user += letter.length;
    return 0;
}

/* Writes this many letters, and returns how often it asked for memory. */
static int allocations_for(int count) {
    sc_string_builder_t sb;
    letters_error_t     error;
    size_t              written = 0;
    sc_sb_init(&sb, 0);
    sc_sb_append_cstr(&sb, "name\n");
    for (int i = 0; i < count; i++) sc_sb_append_cstr(&sb, "Ada\n");
    SC_String *table  = sc_sb_finish(&sb);
    int        before = sc_atomic_get(&test_allocations);
    CHECK_INT(letters_make(SC_VIEW("Dear {{name}},"), sc_view_of(table), count_only, &written, &error), count);
    CHECK_INT(written, count * 9);
    int after = sc_atomic_get(&test_allocations);
    sc_string_free(table);
    return after - before;
}

static void test_many(void) {
    CHECK_INT(allocations_for(20000), allocations_for(1));
}

static int make_two(void) {
    letters_error_t error;
    size_t          written = 0;
    int count = letters_make(SC_VIEW("{{a}} and {{b}}"), SC_VIEW("a,b\n1,\"2\"\n3,4\n"), count_only, &written, &error);
    if (count < 0) { CHECK_TEXT(sc_view(error.what), "not enough memory"); return -1; }
    CHECK_INT(written, 14);
    return 0;
}

int main(void) {
    RUN(test_letters);
    RUN(test_tables);
    RUN(test_mistakes);
    RUN(test_stop);
    RUN(test_many);
    RUN_OUT_OF_MEMORY(make_two);
    return TEST_RESULT();
}
