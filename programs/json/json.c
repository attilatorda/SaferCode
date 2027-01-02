#include "json.h"

#include "sc_raii.h"
#include "sc_utf8.h"
#include "sc_vec.h"

enum { MAX_DEPTH = 500 };        /* [[[[... must not use up the stack */

typedef struct {
    sc_view_t   text;
    size_t      at;
    int         depth;
    const char *wrong;           /* the first problem */
} parser_t;

static int parse_value(parser_t *p, json_value_t *value);

/* ======================================================================
 * Characters
 * ====================================================================== */
static int fail(parser_t *p, const char *what) {
    if (!p->wrong) p->wrong = what;
    return -1;
}

/* The next character, or 0 at the end. A zero in the text is a mistake, too. */
static char peek(const parser_t *p) {
    return p->at < p->text.length ? p->text.data[p->at] : '\0';
}
static int take(parser_t *p, char c) {
    if (c == '\0' || peek(p) != c) return 0;
    p->at++;
    return 1;
}
static void skip_space(parser_t *p) {
    while (peek(p) == ' ' || peek(p) == '\n' || peek(p) == '\r' || peek(p) == '\t') p->at++;
}

/* ======================================================================
 * Numbers and texts
 * ====================================================================== */
static size_t skip_digits(parser_t *p) {
    size_t start = p->at;
    while (peek(p) >= '0' && peek(p) <= '9') p->at++;
    return p->at - start;
}

static int parse_number(parser_t *p, json_value_t *value) {
    size_t start = p->at;
    (void)take(p, '-');
    if (!take(p, '0') && skip_digits(p) == 0) return fail(p, "a value is expected");
    if (peek(p) >= '0' && peek(p) <= '9') return fail(p, "a number does not start with 0");
    if (take(p, '.') && skip_digits(p) == 0) return fail(p, "a digit is expected after the point");
    if (take(p, 'e') || take(p, 'E')) {
        if (!take(p, '+')) (void)take(p, '-');
        if (skip_digits(p) == 0) return fail(p, "a digit is expected in the exponent");
    }
    value->type      = JSON_NUMBER;
    value->as.number = sc_view_slice(p->text, start, p->at - start);
    return 0;
}

/* The four digits of \u20AC */
static int parse_hex(parser_t *p, uint32_t *code) {
    *code = 0;
    for (int i = 0; i < 4; i++) {
        char     c     = peek(p);
        uint32_t digit = c >= '0' && c <= '9' ? (uint32_t)(c - '0')
                       : c >= 'a' && c <= 'f' ? (uint32_t)(c - 'a') + 10
                       : c >= 'A' && c <= 'F' ? (uint32_t)(c - 'A') + 10 : 16;
        if (digit == 16) return fail(p, "four hexadecimal digits are expected after \\u");
        *code = *code * 16 + digit;
        p->at++;
    }
    return 0;
}

static int parse_escape(parser_t *p, sc_string_builder_t *sb) {
    static const char names[] = "\"\\/bfnrt", meanings[] = "\"\\/\b\f\n\r\t";
    uint32_t code, second;
    char     c     = peek(p);
    size_t   which = sc_view_find(sc_view(names), sc_view_n(&c, 1));
    if (which != SC_VIEW_NOT_FOUND) {
        p->at++;
        sc_sb_append_char(sb, meanings[which]);
        return 0;
    }
    if (!take(p, 'u')) return fail(p, "unknown escape sequence");
    if (parse_hex(p, &code) != 0) return -1;
    if (code >= 0xD800 && code < 0xDC00) {             /* the first half of a character */
        if (!take(p, '\\') || !take(p, 'u')) return fail(p, "the second half of a character is missing");
        if (parse_hex(p, &second) != 0) return -1;
        if (second < 0xDC00 || second > 0xDFFF) return fail(p, "the second half of a character is missing");
        code = 0x10000 + ((code - 0xD800) << 10) + (second - 0xDC00);
    } else if (code >= 0xDC00 && code <= 0xDFFF) {
        return fail(p, "the first half of a character is missing");
    }
    sc_sb_append_codepoint(sb, code);
    return 0;
}

static int parse_text(parser_t *p, sc_view_t *out) {
    sc_string_builder_t sb;
    if (!take(p, '"')) return fail(p, "a text in quotes is expected");
    sc_sb_init(&sb, 0);
    while (!take(p, '"')) {
        size_t start = p->at;
        if (p->at == p->text.length) fail(p, "the closing quote is missing");
        else if ((unsigned char)peek(p) < ' ') fail(p, "control characters must be escaped");
        else if (take(p, '\\')) (void)parse_escape(p, &sb);
        else {
            while (p->at < p->text.length && peek(p) != '"' && peek(p) != '\\' &&
                   (unsigned char)peek(p) >= ' ') p->at++;
            sc_sb_append_view(&sb, sc_view_slice(p->text, start, p->at - start));
        }
        if (p->wrong) { sc_sb_free(&sb); return -1; }
    }
    SC_String *s = sc_sb_finish(&sb);
    *out = sc_view_of(s);
    return s ? 0 : fail(p, "not enough memory");
}

/* ======================================================================
 * Lists and objects
 * ====================================================================== */
static int parse_list(parser_t *p, json_value_t *value) {
    value->type    = JSON_LIST;
    value->as.list = NULL;
    skip_space(p);
    if (take(p, ']')) return 0;
    do {
        json_value_t item;
        if (parse_value(p, &item) != 0) return -1;
        if (SC_VEC_PUSH(value->as.list, item) != 0) return fail(p, "not enough memory");
    } while (take(p, ','));
    return take(p, ']') ? 0 : fail(p, "',' or ']' is expected");
}

static int parse_object(parser_t *p, json_value_t *value) {
    value->type = JSON_OBJECT;
    json_object_init(&value->as.object);
    skip_space(p);
    if (take(p, '}')) return 0;
    do {
        sc_view_t     name;
        json_value_t *member = NEW(json_value_t);
        if (!member) return fail(p, "not enough memory");
        skip_space(p);
        if (parse_text(p, &name) != 0) return -1;
        if (json_object_has(&value->as.object, name)) return fail(p, "this name was there before");
        skip_space(p);
        if (!take(p, ':')) return fail(p, "':' is expected");
        if (parse_value(p, member) != 0) return -1;
        if (json_object_put(&value->as.object, name, member) != 0) return fail(p, "not enough memory");
    } while (take(p, ','));
    return take(p, '}') ? 0 : fail(p, "',' or '}' is expected");
}

static int parse_word(parser_t *p, sc_view_t word, json_type_t type, json_value_t *value) {
    if (!sc_view_starts_with(sc_view_from(p->text, p->at), word)) return fail(p, "a value is expected");
    p->at += word.length;
    value->type = type;
    return 0;
}

static int parse_value(parser_t *p, json_value_t *value) {
    int rc;
    if (++p->depth > MAX_DEPTH) return fail(p, "too many levels");
    skip_space(p);
    if      (peek(p) == 'n') rc = parse_word(p, SC_VIEW("null"), JSON_NULL, value);
    else if (peek(p) == 't') rc = parse_word(p, SC_VIEW("true"), JSON_TRUE, value);
    else if (peek(p) == 'f') rc = parse_word(p, SC_VIEW("false"), JSON_FALSE, value);
    else if (peek(p) == '"') { value->type = JSON_TEXT; rc = parse_text(p, &value->as.text); }
    else if (take(p, '[')) rc = parse_list(p, value);
    else if (take(p, '{')) rc = parse_object(p, value);
    else                     rc = parse_number(p, value);
    if (rc == 0) skip_space(p);
    p->depth--;
    return rc;
}

int json_parse(json_value_t *value, sc_view_t text, json_error_t *error) {
    parser_t p = { text, 0, 0, NULL };
    memset(value, 0, sizeof *value);
    memset(error, 0, sizeof *error);
    if (!sc_utf8_valid(text)) { error->what = "this is not UTF-8"; return -1; }

    if (parse_value(&p, value) == 0 && p.at < text.length) fail(&p, "nothing is expected after the value");
    if (!p.wrong) return 0;

    sc_view_t before = sc_view_slice(text, 0, p.at), line = SC_VIEW("");
    error->what = p.wrong;
    while (sc_view_split(&before, SC_VIEW("\n"), &line)) error->line++;
    error->column = sc_utf8_count(line) + 1;
    return -1;
}

/* ======================================================================
 * Writing
 * ====================================================================== */
static void write_text(sc_string_builder_t *sb, sc_view_t text) {
    sc_sb_append_char(sb, '"');
    for (size_t i = 0; i < text.length; i++) {
        char c = text.data[i];
        if      (c == '"' || c == '\\')   { sc_sb_append_char(sb, '\\'); sc_sb_append_char(sb, c); }
        else if (c == '\n')               sc_sb_append_cstr(sb, "\\n");
        else if (c == '\t')               sc_sb_append_cstr(sb, "\\t");
        else if ((unsigned char)c < ' ')  sc_sb_append_printf(sb, "\\u%04x", (unsigned)c);
        else                              sc_sb_append_char(sb, c);
    }
    sc_sb_append_char(sb, '"');
}

static void new_line(sc_string_builder_t *sb, int indent, int level) {
    if (indent > 0) sc_sb_append_printf(sb, "\n%*s", indent * level, "");
}

/* As deep as the value, which json_parse() has limited. */
static void write_value(sc_string_builder_t *sb, const json_value_t *value, int indent, int level) {
    static const char *const words[] = { "null", "false", "true" };
    size_t count = 0;
    switch (value->type) {
    case JSON_NULL: case JSON_FALSE: case JSON_TRUE:
        sc_sb_append_cstr(sb, words[value->type]);
        break;
    case JSON_NUMBER:
        sc_sb_append_view(sb, value->as.number);
        break;
    case JSON_TEXT:
        write_text(sb, value->as.text);
        break;
    case JSON_LIST:
        sc_sb_append_char(sb, '[');
        for (; count < SC_VEC_LEN(value->as.list); count++) {
            if (count > 0) sc_sb_append_char(sb, ',');
            new_line(sb, indent, level + 1);
            write_value(sb, &value->as.list[count], indent, level + 1);
        }
        if (count > 0) new_line(sb, indent, level);
        sc_sb_append_char(sb, ']');
        break;
    case JSON_OBJECT:
        sc_sb_append_char(sb, '{');
        for (; count < value->as.object.count; count++) {
            if (count > 0) sc_sb_append_char(sb, ',');
            new_line(sb, indent, level + 1);
            write_text(sb, value->as.object.entries[count].key);
            sc_sb_append_cstr(sb, indent > 0 ? ": " : ":");
            write_value(sb, value->as.object.entries[count].value, indent, level + 1);
        }
        if (count > 0) new_line(sb, indent, level);
        sc_sb_append_char(sb, '}');
        break;
    }
}

void json_write(sc_string_builder_t *sb, const json_value_t *value, int indent) {
    write_value(sb, value, indent, 0);
}

/* ======================================================================
 * Searching
 * ====================================================================== */
const json_value_t *json_find(const json_value_t *value, sc_view_t path) {
    sc_view_t step;
    while (value && sc_view_split(&path, SC_VIEW("."), &step)) {
        uint64_t n;
        if (value->type == JSON_OBJECT) {
            json_value_t **member = json_object_get(&value->as.object, step);
            value = member ? *member : NULL;
        } else if (value->type == JSON_LIST && sc_view_to_u64(step, &n) == 0 &&
                   n < SC_VEC_LEN(value->as.list)) {
            value = &value->as.list[(size_t)n];
        } else {
            value = NULL;
        }
    }
    return value;
}
