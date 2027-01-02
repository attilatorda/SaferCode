#include "testing.h"

#include "markdown.c"

static void check(const char *text, const char *expected) {
    SC_WITH_STACK(2048) {
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        markdown_to_html(&sb, sc_view(text));
        CHECK_TEXT(sc_view_of(sc_sb_finish(&sb)), expected);
    }
}

static void test_blocks(void) {
    check("", "");
    check("\n\n", "");
    check("one\ntwo\n\nthree", "<p>one\ntwo</p>\n<p>three</p>\n");
    check("# One\n###### Six\n####### Seven\n#None", "<h1>One</h1>\n<h6>Six</h6>\n<p>####### Seven\n#None</p>\n");
    check("text\n---\ntext", "<p>text</p>\n<hr>\n<p>text</p>\n");
    check("> a\n> b\n\nc", "<blockquote>a\nb</blockquote>\n<p>c</p>\n");
    check("```\n<b> **x**\n```\ny", "<pre><code>&lt;b&gt; **x**\n</code></pre>\n<p>y</p>\n");
    check("```\nno end", "<pre><code>no end\n</code></pre>\n");
    check("one\r\ntwo\r\n", "<p>one\ntwo</p>\n");
}

static void test_lists(void) {
    check("- a\n- b\n  more\n\ntext", "<ul>\n<li>a</li>\n<li>b\n  more</li>\n</ul>\n<p>text</p>\n");
    check("* a\n1. b\n2. c", "<ul>\n<li>a</li>\n</ul>\n<ol>\n<li>b</li>\n<li>c</li>\n</ol>\n");
    check("2027. was a year\n3.5 is not", "<ol>\n<li>was a year\n3.5 is not</li>\n</ol>\n");
    check("-a", "<p>-a</p>\n");
}

static void test_marks(void) {
    check("**bold** and *italic*", "<p><strong>bold</strong> and <em>italic</em></p>\n");
    check("**a *b* c** *a **b** c*", "<p><strong>a <em>b</em> c</strong> <em>a <strong>b</strong> c</em></p>\n");
    check("**over\ntwo lines**", "<p><strong>over\ntwo lines</strong></p>\n");
    check("`a < **b**`", "<p><code>a &lt; **b**</code></p>\n");
    check("2 * 3 * 4 ** 5", "<p>2 * 3 * 4 ** 5</p>\n");
    check("*a **b `c", "<p>*a **b `c</p>\n");
    check("****", "<p>****</p>\n");
    check("**a b* c", "<p>**a b* c</p>\n");
    check("\\*a\\* \\x \\", "<p>*a* \\x \\</p>\n");
    check("a & b < \"c\"", "<p>a &amp; b &lt; &quot;c&quot;</p>\n");
}

static void test_links(void) {
    check("[a *b*](https://x.org/?a=1&b=2)!", "<p><a href=\"https://x.org/?a=1&amp;b=2\">a <em>b</em></a>!</p>\n");
    check("[a](/b) [c](d:e/f)", "<p><a href=\"/b\">a</a> [c](d:e/f)</p>\n");
    check("[a](page#x:y) [m](mailto:a@b.org)", "<p>[a](page#x:y) <a href=\"mailto:a@b.org\">m</a></p>\n");
    check("[a] (b) [c](d", "<p>[a] (b) [c](d</p>\n");
    /* nobody can hide a program in a text */
    check("[a](javascript:alert(1))", "<p>[a](javascript:alert(1))</p>\n");
    check("[a]( JavaScript:x)", "<p>[a]( JavaScript:x)</p>\n");
    check("[a](/\"onclick=\"x)", "<p><a href=\"/&quot;onclick=&quot;x\">a</a></p>\n");
    check("<script>x</script>", "<p>&lt;script&gt;x&lt;/script&gt;</p>\n");
}

/* For any text, each tag is closed again, in the right order. */
static int is_balanced(sc_view_t html) {
    char stack[64][12];
    int  depth = 0;
    for (size_t at; (at = sc_view_find(html, SC_VIEW("<"))) != SC_VIEW_NOT_FOUND; ) {
        html = sc_view_from(html, at + 1);
        size_t    end  = sc_view_find(html, SC_VIEW(">"));
        sc_view_t name = sc_view_slice(html, 0, end);
        if (end == SC_VIEW_NOT_FOUND) return 0;
        html = sc_view_from(html, end);
        if (sc_view_equal(name, SC_VIEW("hr"))) continue;
        if (sc_view_starts_with(name, SC_VIEW("a "))) name = SC_VIEW("a");
        if (sc_view_starts_with(name, SC_VIEW("/"))) {
            if (depth == 0 || !sc_view_equal(sc_view_from(name, 1), sc_view(stack[--depth]))) return 0;
        } else {
            if (depth == 64 || name.length > 11) return 0;
            memset(stack[depth], 0, sizeof stack[depth]);
            memcpy(stack[depth++], name.data, name.length);
        }
    }
    return depth == 0;
}

static void test_random_texts(void) {
    static const char likely[] = "**``[](a)\n\n- #>1. \\ab<\"";
    for (int round = 0; round < 20000; round++) {
        char text[41] = "";
        for (size_t i = 0; i < 40; i++) text[i] = likely[test_random(sizeof likely - 1)];
        SC_WITH_STACK(4096) {
            sc_string_builder_t sb;
            sc_sb_init(&sb, 0);
            markdown_to_html(&sb, sc_view(text));
            int balanced = is_balanced(sc_view_of(sc_sb_finish(&sb)));
            CHECK(balanced);
            if (!balanced) printf("%s\n", text);
        }
    }
}

/* Texts that somebody made to keep the program busy. This takes no time. */
static void test_difficult_texts(void) {
    static const char *const parts[] = { "[", "*a ", "**a ", "`", "[](", "*a**", "a)[", "*a **" };
    for (size_t i = 0; i < SC_COUNT(parts); i++) {
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        for (int n = 0; n < 100000; n++) sc_sb_append_cstr(&sb, parts[i]);
        SC_String *text = sc_sb_finish(&sb);
        sc_sb_init(&sb, 0);
        markdown_to_html(&sb, sc_view_of(text));
        SC_String *html = sc_sb_finish(&sb);
        CHECK(text != NULL && html != NULL);
        sc_string_free(text);
        sc_string_free(html);
    }
}

static int convert(void) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    markdown_to_html(&sb, SC_VIEW("# A heading that is not very short\n\n- one\n- two\n- **three**\n\n"
                                  "And some text at the end, with [a link](https://example.org/).\n"));
    SC_String *html = sc_sb_finish(&sb);
    if (html) CHECK(sc_view_ends_with(sc_view_of(html), SC_VIEW("a link</a>.</p>\n")));
    int rc = html ? 0 : -1;
    sc_string_free(html);
    return rc;
}

int main(void) {
    RUN(test_blocks);
    RUN(test_lists);
    RUN(test_marks);
    RUN(test_links);
    RUN(test_random_texts);
    RUN(test_difficult_texts);
    RUN_OUT_OF_MEMORY(convert);
    return TEST_RESULT();
}
