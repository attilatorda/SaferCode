#include "testing.h"

#include "words.c"

#include "sc_string_builder.h"

/* The words with their numbers, such as "the 2, cat 1". */
static void check(const char *text, const char *expected) {
    SC_WITH_STACK(4096) {
        word_counts_t       counts;
        word_t             *list = NULL;
        sc_string_builder_t sb;
        word_counts_init(&counts);          /* on the stack, like everything in here */
        sc_sb_init(&sb, 0);
        CHECK_INT(words_count(&counts, sc_view(text)), 0);
        CHECK_INT(words_sorted(&counts, &list), 0);
        for (size_t i = 0; i < SC_VEC_LEN(list); i++)
            sc_sb_append_printf(&sb, "%s" SC_VIEW_FMT " %zu", i ? ", " : "",
                                SC_VIEW_ARG(list[i].word), list[i].count);
        CHECK_TEXT(sc_view_of(sc_sb_finish(&sb)), expected);
    }
}

static void test_words(void) {
    check("", "");
    check(" ... -- ' ", "");
    check("The cat and the dog.", "the 2, and 1, cat 1, dog 1");
    check("b a b c a b", "b 3, a 2, c 1");
    check("2027 is not 2026", "2026 1, 2027 1, is 1, not 1");
}

static void test_marks(void) {
    check("Don't! 'Quoted', well-known- -x", "don't 1, quoted 1, well-known 1, x 1");
    check("\xE2\x80\x9Cit\xE2\x80\x99s\xE2\x80\x9D it\xE2\x80\x99", "it 1, it\xE2\x80\x99s 1");
    check("a--b a'-b", "a 2, b 2");
}

static void test_utf8(void) {
    check("\xC3\x81rv\xC3\xADz Stra\xC3\x9F" "e stra\xC3\x9F" "e", "stra\xC3\x9F" "e 2, \xC3\x81rv\xC3\xADz 1");
    check("2\xC3\x97" "3", "2 1, 3 1");                                  /* the sign for "times" */
    check("a\xF0\x9F\x98\x80" "b", "a 1, b 1");                          /* an emoji */
    check("a\xFF" "b\xC3", "a 1, b 1");                                  /* not UTF-8 */
}

static void test_long_word(void) {
    char text[3000];
    memset(text, 'A', sizeof text);
    word_counts_t counts = { 0 };
    CHECK_INT(words_count(&counts, sc_view_n(text, sizeof text)), 0);
    CHECK_INT(counts.count, 1);
    memset(text, 'a', sizeof text);
    size_t *count = word_counts_get(&counts, sc_view_n(text, sizeof text));
    CHECK(count != NULL && *count == 1);
    word_counts_free(&counts);
}

static int count_and_sort(void) {
    word_counts_t counts = { 0 };
    word_t       *list   = NULL;
    int           rc     = words_count(&counts, SC_VIEW("one two three four five six seven eight "
                                                        "nine ten eleven twelve one two one"));
    if (rc == 0) rc = words_sorted(&counts, &list);
    if (rc == 0) {
        CHECK_INT(SC_VEC_LEN(list), 12);
        CHECK_TEXT(SC_VEC_AT(list, 0).word, "one");
        CHECK_INT(SC_VEC_AT(list, 1).count, 2);
    }
    SC_VEC_FREE(list);
    word_counts_free(&counts);
    return rc;
}

int main(void) {
    RUN(test_words);
    RUN(test_marks);
    RUN(test_utf8);
    RUN(test_long_word);
    RUN_OUT_OF_MEMORY(count_and_sort);
    return TEST_RESULT();
}
