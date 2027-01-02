#include "testing.h"

#define WEBLOG_PIECE 500            /* so that a small log has many pieces */
#include "weblog.c"

#include "sc_string_builder.h"

static void test_lines(void) {
    weblog_t log;
    CHECK_INT(weblog_read(&log, SC_VIEW(
        "192.0.2.7 - - [02/Jan/2027:10:15:00 +0100] \"GET / HTTP/1.1\" 200 5120\r\n"
        "192.0.2.7 - ada [02/Jan/2027:10:15:01 +0100] \"GET /a?x=1 HTTP/1.1\" 404 -\n"
        "192.0.2.8 - - [02/Jan/2027:10:15:02 +0100] \"GET /a HTTP/1.1\" 500 30 \"http://x/\" \"Browser\"\n"
        "2001:db8::1 - - [02/Jan/2027:10:15:03 +0100] \"POST /b HTTP/2\" 302 0"), 1), 0);
    CHECK_INT(log.requests, 4);
    CHECK_INT(log.bytes, 5150);
    CHECK_INT(log.broken, 0);
    CHECK_INT(log.answers[2], 1);
    CHECK_INT(log.answers[3], 1);
    CHECK_INT(log.answers[4], 1);
    CHECK_INT(log.answers[5], 1);

    weblog_page_t *pages;
    CHECK_INT(weblog_popular(&log, &pages), 0);
    CHECK_INT(SC_VEC_LEN(pages), 3);
    CHECK_TEXT(SC_VEC_AT(pages, 0).path, "/a");
    CHECK_INT(SC_VEC_AT(pages, 0).requests, 2);
    CHECK_TEXT(SC_VEC_AT(pages, 1).path, "/");
    SC_VEC_FREE(pages);
    weblog_free(&log);
}

static void test_broken_lines(void) {
    weblog_t log;
    CHECK_INT(weblog_read(&log, SC_VIEW(
        "\n"
        "hello\n"
        "x - - [t] \"GET / HTTP/1.1\" 200\n"
        "x - - [t] \"GET / HTTP/1.1\" 2x0 1\n"
        "x - - [t] \"GET / HTTP/1.1\" 999 1\n"
        "x - - [t] \"GET\" 200 1\n"
        "x - - [t] \"GET / HTTP/1.1\" 200 -1\n"), 2), 0);
    CHECK_INT(log.requests, 0);
    CHECK_INT(log.broken, 7);
    CHECK_INT(log.pages.count, 0);
    weblog_free(&log);

    CHECK_INT(weblog_read(&log, SC_VIEW(""), 3), 0);
    CHECK_INT(log.requests + log.broken, 0);
    weblog_free(&log);
}

static SC_String *random_log(int lines) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (int i = 0; i < lines; i++) {
        if (test_random(20) == 0) { sc_sb_append_cstr(&sb, "broken\n"); continue; }
        sc_sb_append_printf(&sb, "192.0.2.%u - - [t] \"GET /page%u HTTP/1.1\" %u %u\n",
                            (unsigned)test_random(256), (unsigned)test_random(40),
                            (unsigned)test_random(4) * 100 + 200, (unsigned)test_random(100000));
    }
    return sc_sb_finish(&sb);
}

/* Any number of threads finds the same numbers as a single loop. */
static void test_threads(void) {
    SC_String *text = random_log(3000);
    weblog_t   expected = { 0 };
    CHECK(text != NULL);
    CHECK_INT(read_lines(&expected, sc_view_of(text)), 0);
    CHECK_INT(expected.requests + expected.broken, 3000);
    CHECK_INT(expected.pages.count, 40);
    for (unsigned threads = 1; threads <= 8; threads++) {
        weblog_t log;
        CHECK_INT(weblog_read(&log, sc_view_of(text), threads), 0);
        CHECK_INT(log.requests, expected.requests);
        CHECK_INT(log.bytes, expected.bytes);
        CHECK_INT(log.broken, expected.broken);
        CHECK(memcmp(log.answers, expected.answers, sizeof log.answers) == 0);
        CHECK_INT(log.pages.count, expected.pages.count);
        for (uint32_t i = 0; i < log.pages.count; i++) {
            uint64_t *same = weblog_pages_get(&expected.pages, log.pages.entries[i].key);
            CHECK(same != NULL && *same == log.pages.entries[i].value);
        }
        weblog_free(&log);
    }
    weblog_free(&expected);
    sc_string_free(text);
}

static sc_view_t some_lines;

static int count_with_threads(void) {
    weblog_t log;
    int      rc = weblog_read(&log, some_lines, 3);
    if (rc == 0) CHECK_INT(log.requests + log.broken, 100);
    weblog_free(&log);
    return rc;
}

/* Not with RUN_OUT_OF_MEMORY alone: the log is made before memory gets scarce. */
static void test_out_of_memory_in_a_thread(void) {
    SC_String *text = random_log(100);
    some_lines = sc_view_of(text);
    RUN_OUT_OF_MEMORY(count_with_threads);
    sc_string_free(text);
}

int main(void) {
    RUN(test_lines);
    RUN(test_broken_lines);
    RUN(test_threads);
    RUN(test_out_of_memory_in_a_thread);
    return TEST_RESULT();
}
