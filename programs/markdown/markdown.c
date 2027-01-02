#include "markdown.h"

#include "sc_access.h"

/*
 * There is no malloc in this file, and not a single check for an error. Views point into the
 * text, and the string builder remembers if something went wrong: see markdown_to_html().
 */

static void escape(sc_string_builder_t *sb, sc_view_t text) {
    for (size_t i = 0; i < text.length; i++) {
        switch (text.data[i]) {
        case '<':  sc_sb_append_cstr(sb, "&lt;"); break;
        case '>':  sc_sb_append_cstr(sb, "&gt;"); break;
        case '&':  sc_sb_append_cstr(sb, "&amp;"); break;
        case '"':  sc_sb_append_cstr(sb, "&quot;"); break;
        case '\r': break;
        default:   sc_sb_append_char(sb, text.data[i]); break;
        }
    }
}

/* ======================================================================
 * Inside of a line
 * ====================================================================== */
/* Calls itself for the text between two marks. That text does not contain the same mark
 * again, so it goes only a few levels deep. */
static void inline_marks(sc_string_builder_t *sb, sc_view_t text);

static int is_safe_link(sc_view_t url) {
    size_t colon = sc_view_find(url, SC_VIEW(":"));
    for (size_t i = 0; i < url.length; i++)
        if ((unsigned char)url.data[i] <= ' ') return 0;
    return colon == SC_VIEW_NOT_FOUND ||
           sc_view_contains(sc_view_slice(url, 0, colon), SC_VIEW("/")) ||
           sc_view_equal_nocase(sc_view_slice(url, 0, colon), SC_VIEW("https")) ||
           sc_view_equal_nocase(sc_view_slice(url, 0, colon), SC_VIEW("http")) ||
           sc_view_equal_nocase(sc_view_slice(url, 0, colon), SC_VIEW("mailto"));
}

/* <tag>the text between two marks</tag>. Returns how much of `text` that was, or 0 if the
 * second mark is missing. A mark next to a space is a star or a sign for "times". */
static size_t between(sc_string_builder_t *sb, sc_view_t text, sc_view_t mark, const char *tag) {
    sc_view_t inside = sc_view_from(text, mark.length);
    size_t    end    = sc_view_find(inside, mark);
    if (mark.length == 1 && mark.data[0] == '*')          /* *a **b** c* */
        while (end != SC_VIEW_NOT_FOUND && sc_view_starts_with(sc_view_from(inside, end), SC_VIEW("**"))) {
            size_t more = sc_view_find(sc_view_from(inside, end + 2), mark);
            end = more == SC_VIEW_NOT_FOUND ? more : end + 2 + more;
        }
    if (end == SC_VIEW_NOT_FOUND || end == 0) return 0;
    inside = sc_view_slice(inside, 0, end);
    if (mark.data[0] == '*' && sc_view_trim(inside).length != end) return 0;
    sc_sb_append_printf(sb, "<%s>", tag);
    if (mark.data[0] == '*') inline_marks(sb, inside);
    else                     escape(sb, inside);
    sc_sb_append_printf(sb, "</%s>", tag);
    return end + 2 * mark.length;
}

/* [text](url) */
static size_t write_link(sc_string_builder_t *sb, sc_view_t text) {
    size_t    middle = sc_view_find(text, SC_VIEW("]("));
    sc_view_t rest   = sc_view_from(text, middle == SC_VIEW_NOT_FOUND ? middle : middle + 2);
    size_t    end    = sc_view_find(rest, SC_VIEW(")"));
    sc_view_t url    = sc_view_slice(rest, 0, end);
    if (middle == SC_VIEW_NOT_FOUND || end == SC_VIEW_NOT_FOUND || !is_safe_link(url)) return 0;
    sc_sb_append_cstr(sb, "<a href=\"");
    escape(sb, url);
    sc_sb_append_cstr(sb, "\">");
    inline_marks(sb, sc_view_slice(text, 1, middle - 1));
    sc_sb_append_cstr(sb, "</a>");
    return middle + 2 + end + 1;
}

static void inline_marks(sc_string_builder_t *sb, sc_view_t text) {
    /* A "[" after the last complete "](...)" is no link. To look for its end each time would
     * take very long in a text with many of them. */
    size_t    close     = sc_view_rfind(text, SC_VIEW(")"));
    size_t    last_link = sc_view_rfind(sc_view_slice(text, 0, close == SC_VIEW_NOT_FOUND ? 0 : close), SC_VIEW("]("));
    sc_view_t rest      = text;
    while (rest.length > 0) {
        size_t at = (size_t)(rest.data - text.data), used = 0;
        switch (rest.data[0]) {
        case '\\':
            if (rest.length > 1 && sc_view_contains(SC_VIEW("\\`*[]()#>-"), sc_view_slice(rest, 1, 1))) {
                escape(sb, sc_view_slice(rest, 1, 1));
                used = 2;
            }
            break;
        case '`':
            used = between(sb, rest, SC_VIEW("`"), "code");
            break;
        case '*':
            if (sc_view_starts_with(rest, SC_VIEW("**"))) {
                used = between(sb, rest, SC_VIEW("**"), "strong");
                /* Not one star after the other: each would look for its end in the whole text.
                 * With 100000 of them, that takes minutes. */
                if (used == 0) { sc_sb_append_cstr(sb, "**"); used = 2; }
            } else {
                used = between(sb, rest, SC_VIEW("*"), "em");
            }
            break;
        case '[':
            if (last_link != SC_VIEW_NOT_FOUND && at < last_link) used = write_link(sb, rest);
            break;
        default:
            break;
        }
        if (used == 0) {                                     /* just this character */
            escape(sb, sc_view_slice(rest, 0, 1));
            used = 1;
        }
        rest = sc_view_from(rest, used);
    }
}

/* ======================================================================
 * Blocks
 * ====================================================================== */
typedef enum { NOTHING, PARAGRAPH, BULLETS, NUMBERS, QUOTE } block_t;

typedef struct {
    sc_string_builder_t *sb;
    block_t              block;       /* the one that is open */
    sc_view_t            text;        /* of it, or of its last item; not written yet */
} writer_t;

static void write_text(writer_t *w) {
    inline_marks(w->sb, sc_view_trim(w->text));
    w->text = SC_VIEW("");
}

static void end_block(writer_t *w) {
    static const char *const closing[] = {
        "", "</p>\n", "</li>\n</ul>\n", "</li>\n</ol>\n", "</blockquote>\n"
    };
    write_text(w);
    sc_sb_append_cstr(w->sb, SC_AT(closing, w->block));
    w->block = NOTHING;
}

static void begin(writer_t *w, block_t block, sc_view_t text) {
    static const char *const opening[] = { "", "<p>", "<ul>\n<li>", "<ol>\n<li>", "<blockquote>" };
    if (w->block == block) {                            /* the next item, or line of a quote */
        write_text(w);
        sc_sb_append_cstr(w->sb, block == QUOTE ? "\n" : "</li>\n<li>");
    } else {
        end_block(w);
        sc_sb_append_cstr(w->sb, SC_AT(opening, block));
    }
    w->block = block;
    w->text  = text;
}

/* "12. text": the length of the number with the point and the space, or 0. */
static size_t number_length(sc_view_t line) {
    size_t n = 0;
    while (n < line.length && n < 9 && line.data[n] >= '0' && line.data[n] <= '9') n++;
    return n > 0 && sc_view_starts_with(sc_view_from(line, n), SC_VIEW(". ")) ? n + 2 : 0;
}

static size_t heading_level(sc_view_t line) {
    size_t n = 0;
    while (n < line.length && line.data[n] == '#') n++;
    return n >= 1 && n <= 6 && sc_view_starts_with(sc_view_from(line, n), SC_VIEW(" ")) ? n : 0;
}

static void write_line(writer_t *w, sc_view_t line) {
    size_t level = heading_level(line), number = number_length(line);
    if (line.length == 0 || level > 0 || sc_view_equal(line, SC_VIEW("---"))) end_block(w);
    if (line.length == 0) return;
    if (level > 0) {
        sc_sb_append_printf(w->sb, "<h%zu>", level);
        inline_marks(w->sb, sc_view_trim(sc_view_from(line, level)));
        sc_sb_append_printf(w->sb, "</h%zu>\n", level);
    } else if (sc_view_equal(line, SC_VIEW("---"))) {
        sc_sb_append_cstr(w->sb, "<hr>\n");
    } else if (sc_view_starts_with(line, SC_VIEW("- ")) || sc_view_starts_with(line, SC_VIEW("* "))) {
        begin(w, BULLETS, sc_view_from(line, 2));
    } else if (number > 0) {
        begin(w, NUMBERS, sc_view_from(line, number));
    } else if (sc_view_starts_with(line, SC_VIEW(">"))) {
        begin(w, QUOTE, sc_view_from(line, 1));
    } else if (w->block == NOTHING) {
        begin(w, PARAGRAPH, line);
    } else {
        /* One more line of the same block. It comes right after the others in the text, so
         * the view just gets longer. */
        w->text.length = (size_t)(line.data + line.length - w->text.data);
    }
}

void markdown_to_html(sc_string_builder_t *sb, sc_view_t text) {
    writer_t  w = { sb, NOTHING, SC_VIEW("") };
    sc_view_t line;
    int       in_code = 0;
    while (sc_view_line(&text, &line)) {
        if (sc_view_starts_with(line, SC_VIEW("```"))) {
            end_block(&w);
            sc_sb_append_cstr(sb, in_code ? "</code></pre>\n" : "<pre><code>");
            in_code = !in_code;
        } else if (in_code) {
            escape(sb, line);
            sc_sb_append_char(sb, '\n');
        } else {
            write_line(&w, sc_view_trim(line));
        }
    }
    end_block(&w);
    if (in_code) sc_sb_append_cstr(sb, "</code></pre>\n");
}
