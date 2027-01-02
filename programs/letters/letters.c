#include "letters.h"

#include "sc_arena.h"
#include "sc_map.h"
#include "sc_string_builder.h"
#include "sc_vec.h"

/* ======================================================================
 * The table
 * ====================================================================== */
typedef struct { sc_view_t text; size_t line; } csv_t;
enum { ROW = 1, END = 0, NO_MEMORY = -1, NO_QUOTE = -2 };

/* One field, and the separator after it. "A field in ""quotes"", with a comma" */
static int read_field(csv_t *csv, sc_view_t *field, int *last) {
    size_t    i    = 0;
    sc_view_t text = csv->text;
    int       rc   = ROW;
    if (sc_view_starts_with(text, SC_VIEW("\""))) {
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        for (i = 1; ; i++) {
            if (i >= text.length) { rc = NO_QUOTE; break; }
            if (text.data[i] == '"') {
                i++;
                if (i >= text.length || text.data[i] != '"') break;     /* the closing one */
            }
            if (text.data[i] == '\n') csv->line++;
            sc_sb_append_char(&sb, text.data[i]);
        }
        SC_String *s = sc_sb_finish(&sb);
        if (!s) rc = NO_MEMORY;
        *field = sc_view_of(s);
    } else {
        while (i < text.length && text.data[i] != ',' && text.data[i] != '\n') i++;
        *field = sc_view_trim(sc_view_slice(text, 0, i));
    }
    while (i < text.length && text.data[i] != ',' && text.data[i] != '\n') i++;
    *last     = i >= text.length || text.data[i] == '\n';
    csv->text = sc_view_from(text, i + 1);
    return rc;
}

/* The next row that is not empty, as a new vector. */
static int read_row(csv_t *csv, sc_view_t **fields) {
    *fields = NULL;
    while (csv->text.length > 0) {
        int last = 0, rc;
        csv->line++;
        do {
            sc_view_t field;
            rc = read_field(csv, &field, &last);
            if (rc == ROW && SC_VEC_PUSH(*fields, field) != 0) rc = NO_MEMORY;
        } while (rc == ROW && !last);
        if (rc != ROW || SC_VEC_LEN(*fields) > 1 || SC_VEC_LAST(*fields).length > 0) return rc;
        SC_VEC_CLEAR(*fields);
    }
    return END;
}

/* ======================================================================
 * The letter
 * ====================================================================== */
SC_STRMAP_DEFINE(columns, size_t);                  /* name of a column -> its number */

/* Fills in the values. Without values, it only looks for unknown names. */
static int fill_in(sc_view_t letter, const columns_t *columns, sc_view_t *values,
                   sc_string_builder_t *sb, letters_error_t *error) {
    while (letter.length > 0) {
        size_t start = sc_view_find(letter, SC_VIEW("{{"));
        size_t end   = sc_view_find(sc_view_from(letter, start), SC_VIEW("}}"));
        if (end == SC_VIEW_NOT_FOUND) { sc_sb_append_view(sb, letter); break; }
        sc_sb_append_view(sb, sc_view_slice(letter, 0, start));
        sc_view_t name   = sc_view_trim(sc_view_slice(letter, start + 2, end - 2));
        size_t   *column = columns_get(columns, name);
        if (!column) {
            error->what = "the table has no column with this name";
            error->name = name;
            return -1;
        }
        /* A short row has no value for the last columns. */
        if (*column < SC_VEC_LEN(values)) sc_sb_append_view(sb, values[*column]);
        letter = sc_view_from(letter, start + end + 2);
    }
    return 0;
}

static int read_columns(csv_t *csv, columns_t *columns, letters_error_t *error) {
    sc_view_t *names;
    int        rc = read_row(csv, &names);
    if (rc != ROW) {
        error->what = rc == END ? "the table is empty" : rc == NO_QUOTE ? "a quote is missing" : "not enough memory";
        return -1;
    }
    for (size_t i = 0; i < SC_VEC_LEN(names); i++)
        if (columns_put(columns, names[i], i) != 0) { error->what = "not enough memory"; return -1; }
    return 0;
}

int letters_make(sc_view_t letter, sc_view_t table, letters_write_t write, void *user,
                 letters_error_t *error) {
    sc_arena_t all, one;        /* for the whole work, and for a single letter */
    columns_t  columns;
    csv_t      csv   = { table, 0 };
    int        count = 0;
    *error = (letters_error_t){ NULL, SC_VIEW(""), 0 };
    if (sc_view_starts_with(table, SC_VIEW("\xEF\xBB\xBF"))) csv.text = sc_view_from(table, 3);
    if (sc_arena_init(&all, 1024) != 0) { error->what = "not enough memory"; return -1; }
    if (sc_arena_init(&one, 4096) != 0) { sc_arena_destroy(&all); error->what = "not enough memory"; return -1; }

    SC_WITH_ARENA(&all) {
        sc_string_builder_t nowhere;
        columns_init(&columns);
        if (read_columns(&csv, &columns, error) != 0) break;
        sc_sb_init(&nowhere, 0);
        (void)fill_in(letter, &columns, NULL, &nowhere, error);
    }
    while (!error->what) {
        int more = 0;
        SC_WITH_ARENA(&one) {
            sc_view_t          *values;
            sc_string_builder_t sb;
            int                 rc = read_row(&csv, &values);
            if (rc == NO_QUOTE)  error->what = "a quote is missing";
            if (rc == NO_MEMORY) error->what = "not enough memory";
            if (rc != ROW) break;
            sc_sb_init(&sb, letter.length);
            (void)fill_in(letter, &columns, values, &sb, error);
            SC_String *text = sc_sb_finish(&sb);
            if (!text)                                 error->what = "not enough memory";
            else if (write(user, sc_view_of(text)) != 0) error->what = "the letter cannot be written";
            else                                       { count++; more = 1; }
        }
        /* A million letters need no more memory than the longest one. */
        sc_arena_reset(&one);
        if (!more) break;
    }
    if (error->what) error->line = csv.line;
    sc_arena_destroy(&one);
    sc_arena_destroy(&all);
    return error->what ? -1 : count;
}
