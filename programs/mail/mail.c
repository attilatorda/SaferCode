#include "mail.h"

#include "sc_access.h"
#include "sc_string_builder.h"
#include "sc_utf8.h"
#include "sc_vec.h"

/* A mail in a mail in a mail: a limit, so that nobody can use up the stack. */
enum { MAX_DEPTH = 20 };

/* ======================================================================
 * Small helpers
 * ====================================================================== */

/* The finished text as a view, or -1 if memory ran out on the way. */
static int finish(sc_string_builder_t *sb, sc_view_t *out) {
    SC_String *s = sc_sb_finish(sb);
    *out = sc_view_of(s);
    return s ? 0 : -1;
}

static int lower(sc_view_t text, sc_view_t *out) {
    SC_String *s = sc_view_lower(text);
    *out = sc_view_of(s);
    return s ? 0 : -1;
}

/* Cuts `text` at the first `at`. Without one, *after is empty. */
static void cut(sc_view_t text, sc_view_t at, sc_view_t *before, sc_view_t *after) {
    if (!sc_view_split(&text, at, before)) *before = SC_VIEW("");
    *after = text.data ? text : SC_VIEW("");
}

/* ======================================================================
 * Decoding
 * ====================================================================== */
static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* "caf=C3=A9" is "café". In headers, a space is written as "_". */
static void decode_quoted(sc_string_builder_t *sb, sc_view_t text, int in_header) {
    for (size_t i = 0; i < text.length; i++) {
        char c = text.data[i];
        if (c == '=' && i + 2 < text.length) {
            int high = hex_digit(text.data[i + 1]), low = hex_digit(text.data[i + 2]);
            if (high >= 0 && low >= 0) {
                sc_sb_append_u8(sb, (uint8_t)(high * 16 + low));
                i += 2;
                continue;
            }
        }
        sc_sb_append_char(sb, in_header && c == '_' ? ' ' : c);
    }
}

/* The same for a body. A "=" at the end of a line means that the line goes on. */
static void decode_quoted_lines(sc_string_builder_t *sb, sc_view_t text) {
    sc_view_t line;
    while (sc_view_line(&text, &line)) {
        line = sc_view_trim_end(line);
        int goes_on = sc_view_ends_with(line, SC_VIEW("="));
        decode_quoted(sb, sc_view_slice(line, 0, line.length - (goes_on ? 1 : 0)), 0);
        if (!goes_on && text.data) sc_sb_append_char(sb, '\n');
    }
}

/* Skips everything that is not base64, such as the ends of lines. */
static void decode_base64(sc_string_builder_t *sb, sc_view_t text) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const sc_view_t   alphabet = sc_view(digits);
    uint32_t          bits     = 0;
    int               count    = 0;
    for (size_t i = 0; i < text.length && text.data[i] != '='; i++) {
        size_t value = sc_view_find(alphabet, sc_view_slice(text, i, 1));
        if (value == SC_VIEW_NOT_FOUND) continue;
        bits   = (bits << 6 | (uint32_t)value) & 0xFFFFFF;
        count += 6;
        if (count >= 8) {
            count -= 8;
            sc_sb_append_u8(sb, (uint8_t)(bits >> count & 0xFF));
        }
    }
}

/* Western texts from before UTF-8 have one byte for each character: its number, except for
 * these 32. Everything else is taken as UTF-8, and what is wrong in it is replaced. */
static void append_as_utf8(sc_string_builder_t *sb, sc_view_t text, sc_view_t charset) {
    static const uint16_t windows[32] = {
        0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
        0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178
    };
    uint32_t c;
    if (sc_view_equal_nocase(charset, SC_VIEW("iso-8859-1")) ||
        sc_view_equal_nocase(charset, SC_VIEW("windows-1252"))) {
        for (size_t i = 0; i < text.length; i++) {
            c = (unsigned char)text.data[i];
            sc_sb_append_codepoint(sb, c >= 0x80 && c < 0xA0 ? SC_AT(windows, c - 0x80) : c);
        }
    } else {
        while (sc_utf8_next(&text, &c)) sc_sb_append_codepoint(sb, c);
    }
}

/* Takes an encoded word such as "=?utf-8?Q?caf=C3=A9?=" off the front of *text. Returns 1,
 * 0 if there is none, or -1 if memory ran out. */
static int decode_word(sc_string_builder_t *sb, sc_view_t *text) {
    sc_string_builder_t bytes;
    sc_view_t charset, encoding, data, rest;
    cut(sc_view_from(*text, 2), SC_VIEW("?"), &charset, &rest);
    cut(rest, SC_VIEW("?"), &encoding, &rest);
    if (encoding.length != 1) return 0;
    size_t end = sc_view_find(rest, SC_VIEW("?="));
    if (end == SC_VIEW_NOT_FOUND) return 0;
    data  = sc_view_slice(rest, 0, end);
    *text = sc_view_from(rest, end + 2);

    sc_sb_init(&bytes, end);
    if (sc_view_equal_nocase(encoding, SC_VIEW("B"))) decode_base64(&bytes, data);
    else                                              decode_quoted(&bytes, data, 1);
    if (finish(&bytes, &data) != 0) return -1;
    append_as_utf8(sb, data, charset);
    return 1;
}

/* "=?utf-8?Q?caf=C3=A9?= at 5" is "café at 5". Control characters become spaces, so that a
 * decoded header is always one line. */
static int decode_header(sc_view_t text, sc_view_t *out) {
    sc_string_builder_t sb;
    int after_word = 0;
    /* Words that start after the last "?=" have no end. Looking for it again and again
     * would take very long in a header that somebody made for this purpose. */
    size_t    last  = sc_view_rfind(text, SC_VIEW("?="));
    sc_view_t words = sc_view_slice(text, 0, last == SC_VIEW_NOT_FOUND ? 0 : last + 2);
    sc_view_t plain_end = sc_view_from(text, words.length);

    sc_sb_init(&sb, text.length);
    while (words.length > 0) {
        size_t    start = sc_view_find(words, SC_VIEW("=?"));
        sc_view_t plain = sc_view_slice(words, 0, start);
        words = sc_view_from(words, start);
        /* The space between two encoded words does not count. */
        if (!after_word || sc_view_trim(plain).length > 0) append_as_utf8(&sb, plain, SC_VIEW("utf-8"));
        if (words.length == 0) break;
        after_word = decode_word(&sb, &words);
        if (after_word < 0) { sc_sb_free(&sb); return -1; }
        if (after_word == 0) {                                       /* just these characters */
            sc_sb_append_cstr(&sb, "=?");
            words = sc_view_from(words, 2);
        }
    }
    append_as_utf8(&sb, plain_end, SC_VIEW("utf-8"));

    SC_String *s = sc_sb_finish(&sb);
    for (uint32_t i = 0; s && i < s->length; i++)
        if ((unsigned char)s->data[i] < ' ' || s->data[i] == 127) s->data[i] = ' ';
    *out = sc_view_trim(sc_view_of(s));
    return s ? 0 : -1;
}

/* ======================================================================
 * Headers
 * ====================================================================== */

/* Reads the headers up to the empty line. A header may go on in the next lines, if they
 * start with a space. The values are on one line then, but not decoded yet. */
static int read_headers(sc_view_t *text, mail_header_t **headers) {
    sc_view_t line;
    while (sc_view_line(text, &line) && line.length > 0) {
        mail_header_t       h;
        sc_string_builder_t sb;
        if (!sc_view_contains(line, SC_VIEW(":"))) continue;
        cut(line, SC_VIEW(":"), &h.name, &h.value);
        h.name = sc_view_trim(h.name);
        sc_sb_init(&sb, line.length);
        sc_sb_append_view(&sb, sc_view_trim(h.value));
        while (text->length > 0 && (text->data[0] == ' ' || text->data[0] == '\t')) {
            (void)sc_view_line(text, &line);
            sc_sb_append_char(&sb, ' ');
            sc_sb_append_view(&sb, sc_view_trim(line));
        }
        if (finish(&sb, &h.value) != 0 || SC_VEC_PUSH(*headers, h) != 0) return -1;
    }
    return 0;
}

static sc_view_t find_header(const mail_header_t *headers, sc_view_t name) {
    SC_VEC_FOREACH(const mail_header_t, h, headers)
        if (sc_view_equal_nocase(h->name, name)) return h->value;
    return SC_VIEW("");
}

/* From 'text/plain; charset="utf-8"; format=flowed' with the name "charset" it gets
 * 'utf-8'. */
static int parameter(sc_view_t value, sc_view_t name, sc_view_t *out) {
    sc_view_t key;
    *out = SC_VIEW("");
    cut(value, SC_VIEW(";"), &key, &value);
    while (value.length > 0) {
        sc_string_builder_t sb;
        size_t i = 0;
        int    quoted = 0;
        cut(value, SC_VIEW("="), &key, &value);
        value = sc_view_trim_start(value);
        sc_sb_init(&sb, 0);
        for (; i < value.length && (quoted || value.data[i] != ';'); i++) {
            char c = value.data[i];
            if (c == '"') { quoted = !quoted; continue; }
            if (c == '\\' && quoted && i + 1 < value.length) c = value.data[++i];
            sc_sb_append_char(&sb, c);
        }
        if (finish(&sb, out) != 0) return -1;
        *out = sc_view_trim(*out);
        if (sc_view_equal_nocase(sc_view_trim(key), name)) return 0;
        value = sc_view_from(value, i + 1);
    }
    *out = SC_VIEW("");
    return 0;
}

/* ======================================================================
 * People: Ada <ada@example.org>, "Doe, Jane" <jane@example.org>, bob@example.org (Bob)
 * ====================================================================== */
static int add_person(mail_person_t **people, sc_view_t name, sc_view_t address) {
    mail_person_t p;
    address = sc_view_trim(address);
    if (address.length == 0) return 0;
    if (decode_header(name, &p.name) != 0 || decode_header(address, &p.address) != 0) return -1;
    return SC_VEC_PUSH(*people, p);
}

static int read_people(sc_view_t text, mail_person_t **people) {
    while (text.length > 0) {
        sc_string_builder_t plain, angle, comment;
        sc_view_t name, address, remark;
        size_t    i = 0;
        int       quoted = 0, in_angle = 0, in_comment = 0, had_angle = 0;
        sc_sb_init(&plain, 0);
        sc_sb_init(&angle, 0);
        sc_sb_init(&comment, 0);
        for (; i < text.length; i++) {
            char c = text.data[i];
            sc_string_builder_t *to = in_comment ? &comment : in_angle ? &angle : &plain;
            if (c == '\\' && i + 1 < text.length)  { sc_sb_append_char(to, text.data[++i]); continue; }
            if (c == '"' && !in_comment)           { quoted = !quoted; continue; }
            if (!quoted && c == '(')               { in_comment++; continue; }
            if (!quoted && c == ')' && in_comment) { in_comment--; continue; }
            if (!quoted && !in_comment) {
                if (c == ',' || c == ';') break;
                if (c == '<') { in_angle = had_angle = 1; continue; }
                if (c == '>') { in_angle = 0; continue; }
                if (c == ':' && !in_angle) { sc_sb_reset(&plain); continue; }   /* name of a group */
            }
            sc_sb_append_char(to, c);
        }
        text = sc_view_from(text, i + 1);

        int failed = finish(&plain, &name);
        failed |= finish(&angle, &address);
        failed |= finish(&comment, &remark);
        if (failed) return -1;
        if (!had_angle) { address = name; name = remark; }
        if (add_person(people, name, address) != 0) return -1;
    }
    return 0;
}

/* ======================================================================
 * Bodies
 * ====================================================================== */
static int read_body(mail_t *mail, const mail_header_t *headers, sc_view_t body, int depth);

static int read_part(mail_t *mail, sc_view_t part, int depth) {
    mail_header_t *headers = NULL;
    if (read_headers(&part, &headers) != 0) return -1;
    return read_body(mail, headers, part, depth);
}

/* The parts are between lines that start with "--" and the boundary. What comes before the
 * first one and after the last one is not shown to anybody. */
static int read_parts(mail_t *mail, sc_view_t rest, sc_view_t boundary, int depth) {
    sc_view_t line, part = SC_VIEW("");
    int       inside = 0, last = 0;
    while (!last && sc_view_line(&rest, &line)) {
        if (!sc_view_starts_with(line, SC_VIEW("--")) ||
            !sc_view_starts_with(sc_view_from(line, 2), boundary)) continue;
        sc_view_t after = sc_view_trim_end(sc_view_from(line, 2 + boundary.length));
        last = sc_view_equal(after, SC_VIEW("--"));
        if (after.length > 0 && !last) continue;    /* a longer boundary that starts the same */

        if (inside) {
            part.length = (size_t)(line.data - part.data);
            /* The end of the line before the boundary belongs to the boundary. */
            if (sc_view_ends_with(part, SC_VIEW("\n"))) part.length--;
            if (sc_view_ends_with(part, SC_VIEW("\r"))) part.length--;
            if (read_part(mail, part, depth) != 0) return -1;
        }
        inside = !last;
        part   = rest;
    }
    return inside && part.data ? read_part(mail, part, depth) : 0;    /* the end is missing */
}

static int read_body(mail_t *mail, const mail_header_t *headers, sc_view_t body, int depth) {
    sc_view_t type_line   = find_header(headers, SC_VIEW("Content-Type"));
    sc_view_t disposition = find_header(headers, SC_VIEW("Content-Disposition"));
    sc_view_t encoding    = find_header(headers, SC_VIEW("Content-Transfer-Encoding"));
    sc_view_t type, unused, boundary, charset, file_name;

    cut(type_line, SC_VIEW(";"), &type, &unused);
    if (lower(sc_view_trim(type), &type) != 0) return -1;
    if (type.length == 0) type = SC_VIEW("text/plain");

    if (sc_view_starts_with(type, SC_VIEW("multipart/")) && depth < MAX_DEPTH) {
        if (parameter(type_line, SC_VIEW("boundary"), &boundary) != 0) return -1;
        if (boundary.length > 0) return read_parts(mail, body, boundary, depth + 1);
    }

    if (parameter(type_line, SC_VIEW("charset"), &charset) != 0) return -1;
    if (parameter(disposition, SC_VIEW("filename"), &file_name) != 0) return -1;
    if (file_name.length == 0 && parameter(type_line, SC_VIEW("name"), &file_name) != 0) return -1;

    mail_part_t part = { .type = type, .content = body };
    if (decode_header(file_name, &part.file_name) != 0) return -1;

    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    if      (sc_view_equal_nocase(encoding, SC_VIEW("base64")))           decode_base64(&sb, body);
    else if (sc_view_equal_nocase(encoding, SC_VIEW("quoted-printable"))) decode_quoted_lines(&sb, body);
    else                                                                  sc_sb_append_view(&sb, body);
    if (finish(&sb, &part.content) != 0) return -1;

    if (sc_view_starts_with(type, SC_VIEW("text/"))) {
        SC_String *lines = sc_view_replace(part.content, SC_VIEW("\r\n"), SC_VIEW("\n"));
        if (!lines) return -1;
        sc_sb_init(&sb, lines->length);
        append_as_utf8(&sb, sc_view_of(lines), charset);
        if (finish(&sb, &part.content) != 0) return -1;
    }
    return SC_VEC_PUSH(mail->parts, part);
}

/* ======================================================================
 * The whole mail
 * ====================================================================== */
int mail_parse(mail_t *mail, sc_view_t text) {
    mail_header_t *raw = NULL;
    *mail = (mail_t){ 0 };
    if (sc_view_starts_with(text, SC_VIEW("From "))) {      /* a line that mailboxes add */
        sc_view_t line;
        (void)sc_view_line(&text, &line);
    }
    if (read_headers(&text, &raw) != 0) return MAIL_NO_MEMORY;
    if (SC_VEC_LEN(raw) == 0) return MAIL_NOT_A_MAIL;

    SC_VEC_FOREACH(const mail_header_t, h, raw) {
        mail_header_t decoded = { h->name, h->value };
        if (decode_header(h->value, &decoded.value) != 0) return MAIL_NO_MEMORY;
        if (SC_VEC_PUSH(mail->headers, decoded) != 0) return MAIL_NO_MEMORY;
    }
    /* Names are decoded after the list is split: a decoded name may contain a comma. */
    if (read_people(find_header(raw, SC_VIEW("From")), &mail->from) != 0 ||
        read_people(find_header(raw, SC_VIEW("To")), &mail->to) != 0 ||
        read_people(find_header(raw, SC_VIEW("Cc")), &mail->cc) != 0 ||
        read_body(mail, raw, text, 0) != 0) return MAIL_NO_MEMORY;

    mail->subject = find_header(mail->headers, SC_VIEW("Subject"));
    mail->date    = find_header(mail->headers, SC_VIEW("Date"));
    return MAIL_OK;
}

SC_OPTIONAL(mail_text) mail_header(const mail_t *mail, sc_view_t name) {
    SC_VEC_FOREACH(const mail_header_t, h, mail->headers)
        if (sc_view_equal_nocase(h->name, name)) return SC_SOME(mail_text, h->value);
    return SC_NONE(mail_text);
}
