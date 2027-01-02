#include "testing.h"

#include "json.c"

/* Reads the text and writes it on one line, or says what is wrong with it. */
static void check(const char *text, const char *expected) {
    SC_WITH_STACK(2048) {
        json_value_t        value;
        json_error_t        error;
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        if (json_parse(&value, sc_view(text), &error) == 0) json_write(&sb, &value, 0);
        else sc_sb_append_printf(&sb, "%zu:%zu: %s", error.line, error.column, error.what);
        CHECK_TEXT(sc_view_of(sc_sb_finish(&sb)), expected);
    }
}

static void test_values(void) {
    check("null", "null");
    check(" true ", "true");
    check("[false]", "[false]");
    check("0", "0");
    check("-12.50e+3", "-12.50e+3");
    check("123456789012345678901234567890", "123456789012345678901234567890");
    check("\"\"", "\"\"");
    check("[ ]", "[]");
    check("{ }", "{}");
    check("[1, [2,\n3], {\"b\": 1, \"a\": []}]", "[1,[2,3],{\"b\":1,\"a\":[]}]");
}

static void test_texts(void) {
    check("\"\\\"\\\\\\/\\b\\f\\n\\r\\t\"", "\"\\\"\\\\/\\u0008\\u000c\\n\\u000d\\t\"");
    check("\"\\u00e9 \\u20AC \\ud83d\\ude00\"", "\"\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80\"");
    check("\"\\u0000\"", "\"\\u0000\"");
    check("\"caf\xC3\xA9\"", "\"caf\xC3\xA9\"");
}

static void test_mistakes(void) {
    check("", "1:1: a value is expected");
    check("nul", "1:1: a value is expected");
    check("01", "1:2: a number does not start with 0");
    check("-", "1:2: a value is expected");
    check("1.", "1:3: a digit is expected after the point");
    check("1e", "1:3: a digit is expected in the exponent");
    check(".5", "1:1: a value is expected");
    check("1 2", "1:3: nothing is expected after the value");
    check("[1,]", "1:4: a value is expected");
    check("[1 2]", "1:4: ',' or ']' is expected");
    check("[1", "1:3: ',' or ']' is expected");
    check("{\"a\":1,}", "1:8: a text in quotes is expected");
    check("{\"a\" 1}", "1:6: ':' is expected");
    check("{\"a\":1 \"b\":2}", "1:8: ',' or '}' is expected");
    check("{\"a\":1,\n \"a\":2}", "2:5: this name was there before");
    check("\"abc", "1:5: the closing quote is missing");
    check("\"a\nb\"", "1:3: control characters must be escaped");
    check("\"\\x\"", "1:3: unknown escape sequence");
    check("\"\\u12g4\"", "1:6: four hexadecimal digits are expected after \\u");
    check("\"\\ud83d\"", "1:8: the second half of a character is missing");
    check("\"\\ud83d\\u0041\"", "1:14: the second half of a character is missing");
    check("\"\\ude00\"", "1:8: the first half of a character is missing");
    /* the column counts characters, not bytes */
    check("[\"\xC3\xA9\xC3\xA9\" x", "1:7: ',' or ']' is expected");
    check("\"\xC3\"", "0:0: this is not UTF-8");
}

static void test_depth(void) {
    char text[2 * MAX_DEPTH + 2];
    memset(text, '[', MAX_DEPTH);
    memset(text + MAX_DEPTH, ']', MAX_DEPTH);
    sc_arena_t arena;
    json_value_t value;
    json_error_t error;
    CHECK_INT(sc_arena_init(&arena, 1024), 0);
    SC_WITH_ARENA(&arena) {
        CHECK_INT(json_parse(&value, sc_view_n(text, 2 * MAX_DEPTH), &error), 0);
        text[MAX_DEPTH] = '[';
        CHECK_INT(json_parse(&value, sc_view_n(text, 2 * MAX_DEPTH), &error), -1);
        CHECK_TEXT(sc_view(error.what), "too many levels");
    }
    sc_arena_destroy(&arena);
}

static void test_indent(void) {
    SC_WITH_STACK(2048) {
        json_value_t        value;
        json_error_t        error;
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        CHECK_INT(json_parse(&value, SC_VIEW("{\"a\":[1,{}],\"b\":[]}"), &error), 0);
        json_write(&sb, &value, 2);
        CHECK_TEXT(sc_view_of(sc_sb_finish(&sb)),
                   "{\n  \"a\": [\n    1,\n    {}\n  ],\n  \"b\": []\n}");
    }
}

static void test_find(void) {
    SC_WITH_STACK(2048) {
        json_value_t        value;
        json_error_t        error;
        const json_value_t *found;
        CHECK_INT(json_parse(&value, SC_VIEW("{\"people\":[{\"name\":\"Ada\"},7]}"), &error), 0);
        found = json_find(&value, SC_VIEW("people.0.name"));
        CHECK(found != NULL && found->type == JSON_TEXT);
        if (found) CHECK_TEXT(found->as.text, "Ada");
        found = json_find(&value, SC_VIEW("people.1"));
        CHECK(found != NULL && found->type == JSON_NUMBER);
        CHECK(json_find(&value, SC_VIEW("people.2")) == NULL);
        CHECK(json_find(&value, SC_VIEW("people.-1")) == NULL);
        CHECK(json_find(&value, SC_VIEW("people.1.name")) == NULL);
        CHECK(json_find(&value, SC_VIEW("nobody")) == NULL);
        CHECK(json_find(&value, SC_VIEW("")) == NULL);
    }
}

/* Whatever is accepted can be written and read again, and is then the same. */
static void test_damaged(void) {
    static const char text[] = "{\"a\":[1,-2.5e3,\"\\u20ac\\n\"],\"b\":{\"c\":null},\"d\":true}";
    static const char likely[] = "{}[]\",:\\0e.-u ";
    int accepted = 0;
    for (int round = 0; round < 20000; round++) {
        char changed[sizeof text];
        memcpy(changed, text, sizeof text);
        for (int i = 0; i < 2; i++)
            changed[test_random(sizeof text - 1)] = likely[test_random(sizeof likely - 1)];
        SC_WITH_STACK(4096) {
            json_value_t        value;
            json_error_t        error;
            sc_string_builder_t one, two;
            if (json_parse(&value, sc_view(changed), &error) != 0) break;
            accepted++;
            sc_sb_init(&one, 0);
            json_write(&one, &value, 3);
            sc_view_t first = sc_view_of(sc_sb_finish(&one));
            CHECK_INT(json_parse(&value, first, &error), 0);
            sc_sb_init(&two, 0);
            json_write(&two, &value, 3);
            CHECK(sc_view_equal(first, sc_view_of(sc_sb_finish(&two))));
        }
    }
    CHECK(accepted > 100);
}

static int parse_and_write(void) {
    sc_arena_t arena;
    int        rc = -1;
    if (sc_arena_init(&arena, 16) != 0) return -1;
    SC_WITH_ARENA(&arena) {
        json_value_t        value;
        json_error_t        error;
        sc_string_builder_t sb;
        if (json_parse(&value, SC_VIEW("{\"a\":[1,2,3,{\"b\":\"\\n\"}],\"c\":{}}"), &error) != 0) {
            CHECK_TEXT(sc_view(error.what), "not enough memory");
            break;
        }
        sc_sb_init(&sb, 0);
        json_write(&sb, &value, 0);
        SC_String *s = sc_sb_finish(&sb);
        if (!s) break;
        CHECK_TEXT(sc_view_of(s), "{\"a\":[1,2,3,{\"b\":\"\\n\"}],\"c\":{}}");
        rc = 0;
    }
    sc_arena_destroy(&arena);
    return rc;
}

int main(void) {
    RUN(test_values);
    RUN(test_texts);
    RUN(test_mistakes);
    RUN(test_depth);
    RUN(test_indent);
    RUN(test_find);
    RUN(test_damaged);
    RUN_OUT_OF_MEMORY(parse_and_write);
    return TEST_RESULT();
}
