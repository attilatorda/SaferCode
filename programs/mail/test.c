#include "testing.h"

#include "mail.c"

static sc_arena_t arena;

/* Parses in an arena, which the test destroys at its end. */
static mail_t parse(const char *text) {
    mail_t mail = { 0 };
    int    rc = MAIL_NO_MEMORY;
    if (sc_arena_init(&arena, 1024) == 0)
        SC_WITH_ARENA(&arena) { rc = mail_parse(&mail, sc_view(text)); }
    CHECK_INT(rc, MAIL_OK);
    return mail;
}

static void test_simple(void) {
    mail_t m = parse("From: Ada <ada@example.org>\n"
                     "To: bob@example.org\n"
                     "Subject: Hello\n"
                     "\n"
                     "How are you?\n\nAda\n");
    CHECK_INT(SC_VEC_LEN(m.headers), 3);
    CHECK_TEXT(SC_VEC_AT(m.from, 0).name, "Ada");
    CHECK_TEXT(SC_VEC_AT(m.from, 0).address, "ada@example.org");
    CHECK_TEXT(SC_VEC_AT(m.to, 0).name, "");
    CHECK_TEXT(SC_VEC_AT(m.to, 0).address, "bob@example.org");
    CHECK_INT(SC_VEC_LEN(m.cc), 0);
    CHECK_TEXT(m.subject, "Hello");
    CHECK_TEXT(m.date, "");
    CHECK_INT(SC_VEC_LEN(m.parts), 1);
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).type, "text/plain");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).content, "How are you?\n\nAda\n");
    sc_arena_destroy(&arena);
}

static void test_headers(void) {
    mail_t m = parse("SUBJECT: one\r\n two\r\n\tthree\r\n"
                     "this line has no colon and is ignored\r\n"
                     "X-Empty:\r\n"
                     "X-Time: 10:30\r\n\r\nbody");
    CHECK_TEXT(m.subject, "one two three");
    CHECK_INT(SC_VEC_LEN(m.headers), 3);
    CHECK(mail_header(&m, SC_VIEW("x-empty")).has_value);
    CHECK(!mail_header(&m, SC_VIEW("X-Missing")).has_value);
    CHECK_TEXT(SC_VALUE_OR(mail_text, mail_header(&m, SC_VIEW("x-time")), SC_VIEW("?")), "10:30");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).content, "body");
    sc_arena_destroy(&arena);
}

static void test_people(void) {
    mail_t m = parse("From: \"Doe, Jane\" <jane@example.org>\n"
                     "To: ada@example.org (Ada), \"a \\\"b\\\" c\" <d@example.org>,,\n"
                     " Friends: x@example.org, Y <y@example.org>;\n"
                     "Cc: =?utf-8?Q?M=C3=BCller=2C_Eva?= <eva@example.org>\n\n");
    CHECK_INT(SC_VEC_LEN(m.from), 1);
    CHECK_TEXT(SC_VEC_AT(m.from, 0).name, "Doe, Jane");
    CHECK_INT(SC_VEC_LEN(m.to), 4);
    CHECK_TEXT(SC_VEC_AT(m.to, 0).name, "Ada");
    CHECK_TEXT(SC_VEC_AT(m.to, 0).address, "ada@example.org");
    CHECK_TEXT(SC_VEC_AT(m.to, 1).name, "a \"b\" c");
    CHECK_TEXT(SC_VEC_AT(m.to, 2).address, "x@example.org");
    CHECK_TEXT(SC_VEC_AT(m.to, 3).name, "Y");
    CHECK_INT(SC_VEC_LEN(m.cc), 1);
    CHECK_TEXT(SC_VEC_AT(m.cc, 0).name, "M\xC3\xBCller, Eva");
    sc_arena_destroy(&arena);
}

static void check_header(const char *raw, const char *expected) {
    sc_view_t out = SC_VIEW("");
    if (sc_arena_init(&arena, 1024) == 0)
        SC_WITH_ARENA(&arena) { CHECK_INT(decode_header(sc_view(raw), &out), 0); }
    CHECK_TEXT(out, expected);
    sc_arena_destroy(&arena);
}

static void test_encoded_words(void) {
    check_header("plain", "plain");
    check_header("=?utf-8?Q?caf=C3=A9?= at 5", "caf\xC3\xA9 at 5");
    check_header("=?UTF-8?b?Y2Fmw6k=?=", "caf\xC3\xA9");
    check_header("=?iso-8859-1?q?caf=E9_5?=", "caf\xC3\xA9 5");
    check_header("=?windows-1252?Q?5_=80?=", "5 \xE2\x82\xAC");
    check_header("=?utf-8?Q?one?= \t =?utf-8?Q?_two?= three", "one two three");
    check_header("=?utf-8?Q?a?= and =?utf-8?Q?b?=", "a and b");
    check_header("=?utf-8?Q?" "?=", "");
    /* not encoded words */
    check_header("=?utf-8?Q?no end", "=?utf-8?Q?no end");
    check_header("is 1=?2 or ?= 3", "is 1=?2 or ?= 3");
    check_header("=?=?utf-8?Q?a?=", "=?a");
    /* nobody can add a header by encoding the end of a line */
    check_header("=?utf-8?Q?a=0D=0ABcc:_x?=", "a  Bcc: x");
    /* broken UTF-8 is replaced */
    check_header("=?utf-8?Q?=FF?=", "\xEF\xBF\xBD");
}

static void test_bodies(void) {
    mail_t m = parse("Content-Type: TEXT/Plain; format=flowed; charset=\"utf-8\"\r\n"
                     "Content-Transfer-Encoding: quoted-printable\r\n\r\n"
                     "caf=C3=A9 is a long =\r\nline  \r\n1 =3D 1 =zz\r\n");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).type, "text/plain");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).content, "caf\xC3\xA9 is a long line\n1 = 1 =zz\n");
    sc_arena_destroy(&arena);

    m = parse("Content-Transfer-Encoding: base64\n\nSGVsbG8s\nIHdvcmxkIQ==\n");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).content, "Hello, world!");
    sc_arena_destroy(&arena);

    m = parse("Content-Type: text/plain; charset=ISO-8859-1\n\n\xA3 5\n");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).content, "\xC2\xA3 5\n");
    sc_arena_destroy(&arena);
}

static const char with_parts[] =
    "From root Thu Jan  1 00:00:00 2026\n"
    "From: a@example.org\n"
    "Content-Type: multipart/mixed;\n boundary=\"out er\"\n\n"
    "This text is for programs that do not know MIME.\n"
    "--out er\n"
    "Content-Type: multipart/alternative; boundary=out\n\n"
    "--out\n\nplain text\n"
    "--out\nContent-Type: text/html\n\n<p>html</p>\n"
    "--out--\n\n"
    "--out er\n"
    "Content-Type: application/pdf; name=\"ignored.pdf\"\n"
    "Content-Disposition: attachment; filename=\"=?utf-8?Q?caf=C3=A9?= \\\"1\\\".pdf\"\n"
    "Content-Transfer-Encoding: base64\n\n"
    "AAEC/w==\n"
    "--out er--\n"
    "This text, too.\n";

static void test_parts(void) {
    mail_t m = parse(with_parts);
    CHECK_INT(SC_VEC_LEN(m.parts), 3);
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).type, "text/plain");
    CHECK_TEXT(SC_VEC_AT(m.parts, 0).content, "plain text");
    CHECK_TEXT(SC_VEC_AT(m.parts, 1).type, "text/html");
    CHECK_TEXT(SC_VEC_AT(m.parts, 1).content, "<p>html</p>");
    const mail_part_t *file = &SC_VEC_AT(m.parts, 2);
    CHECK_TEXT(file->file_name, "caf\xC3\xA9 \"1\".pdf");
    CHECK_INT(file->content.length, 4);
    CHECK(memcmp(file->content.data, "\0\1\2\377", 4) == 0);
    sc_arena_destroy(&arena);
}

static void test_broken_parts(void) {
    /* the last boundary is missing: the mail was cut off */
    mail_t m = parse("Content-Type: multipart/mixed; boundary=b\n\n--b\n\none\n--b\n\ntwo");
    CHECK_INT(SC_VEC_LEN(m.parts), 2);
    CHECK_TEXT(SC_VEC_AT(m.parts, 1).content, "two");
    sc_arena_destroy(&arena);

    m = parse("Content-Type: multipart/mixed\n\nno boundary");
    CHECK_INT(SC_VEC_LEN(m.parts), 1);
    sc_arena_destroy(&arena);

    m = parse("Content-Type: multipart/mixed; boundary=b\n\n--b");
    CHECK_INT(SC_VEC_LEN(m.parts), 0);
    sc_arena_destroy(&arena);

    mail_t none;
    SC_WITH_STACK(1024) {
        CHECK_INT(mail_parse(&none, SC_VIEW("")), MAIL_NOT_A_MAIL);
        CHECK_INT(mail_parse(&none, SC_VIEW("only some words\n\nFrom: x\n")), MAIL_NOT_A_MAIL);
    }
}

/* A thousand parts inside of each other. */
static void test_deep(void) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (int i = 0; i < 1000; i++)
        sc_sb_append_cstr(&sb, "Content-Type: multipart/mixed; boundary=b\n\n--b\n");
    sc_sb_append_char(&sb, '\0');
    SC_String *text = sc_sb_finish(&sb);
    CHECK(text != NULL);
    mail_t m = parse(text->data);
    CHECK(SC_VEC_LEN(m.parts) <= 1);
    sc_arena_destroy(&arena);
    sc_string_free(text);
}

/* Changes some characters. The result does not matter, but it must not crash, and the
 * address sanitizer must not find anything. */
static void test_damaged(void) {
    static const char likely[] = "=?\"\\<>(),;:\n\r -b";
    char text[sizeof with_parts];
    for (int round = 0; round < 5000; round++) {
        mail_t mail;
        memcpy(text, with_parts, sizeof text);
        for (int i = 0; i < 8; i++)
            text[test_random(sizeof text)] = likely[test_random(sizeof likely)];
        SC_WITH_STACK(4096) { (void)mail_parse(&mail, sc_view_n(text, test_random(sizeof text))); }
    }
}

static int parse_everything(void) {
    sc_arena_t small;
    mail_t     mail = { 0 };
    int        rc = -1;
    if (sc_arena_init(&small, 16) != 0) return -1;
    SC_WITH_ARENA(&small) { rc = mail_parse(&mail, sc_view(with_parts)); }
    if (rc == 0) CHECK_INT(SC_VEC_LEN(mail.parts), 3);
    sc_arena_destroy(&small);
    return rc;
}

int main(void) {
    RUN(test_simple);
    RUN(test_headers);
    RUN(test_people);
    RUN(test_encoded_words);
    RUN(test_bodies);
    RUN(test_parts);
    RUN(test_broken_parts);
    RUN(test_deep);
    RUN(test_damaged);
    RUN_OUT_OF_MEMORY(parse_everything);
    return TEST_RESULT();
}
