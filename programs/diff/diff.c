#include "diff.h"

#include "sc_access.h"
#include "sc_raii.h"
#include "sc_vec.h"

static int split(sc_view_t text, sc_view_t **lines) {
    sc_view_t line;
    while (sc_view_line(&text, &line))
        if (SC_VEC_PUSH(*lines, line) != 0) return -1;
    return 0;
}

static int add(diff_line_t **lines, diff_kind_t kind, sc_view_t line) {
    diff_line_t d = { kind, line };
    return SC_VEC_PUSH(*lines, d);
}

/* In row a and column b: how many lines the rest of the first text from its line a, and the
 * rest of the second text from its line b, have in common. */
typedef struct { uint32_t *cells; size_t rows, columns; } table_t;

static uint32_t *cell(const table_t *t, size_t a, size_t b) {
    return &t->cells[SC_INDEX(a, t->rows) * t->columns + SC_INDEX(b, t->columns)];
}

/* Compares the lines from *x to x_end with those from *y to y_end. */
static int compare(const sc_view_t *x, size_t x_count, const sc_view_t *y, size_t y_count,
                   diff_line_t **lines) {
    size_t  a = 0, b = 0, size;
    table_t t = { NULL, x_count + 1, y_count + 1 };
    if (sc_size_mul(t.rows, t.columns, &size) != 0) return -1;
    t.cells = NEW_ZERO_ARRAY(uint32_t, size);
    if (!t.cells) return -1;

    for (a = x_count; a-- > 0; ) {
        for (b = y_count; b-- > 0; ) {
            uint32_t down = *cell(&t, a + 1, b), right = *cell(&t, a, b + 1);
            *cell(&t, a, b) = sc_view_equal(GETS(x, a, x_count), GETS(y, b, y_count))
                                  ? *cell(&t, a + 1, b + 1) + 1 : down > right ? down : right;
        }
    }
    int rc = 0;
    for (a = 0, b = 0; rc == 0 && (a < x_count || b < y_count); ) {
        if (a < x_count && b < y_count && sc_view_equal(x[a], y[b])) {
            rc = add(lines, DIFF_SAME, x[a]);
            a++;
            b++;
        } else if (b == y_count || (a < x_count && *cell(&t, a + 1, b) >= *cell(&t, a, b + 1))) {
            rc = add(lines, DIFF_REMOVED, x[a++]);
        } else {
            rc = add(lines, DIFF_ADDED, y[b++]);
        }
    }
    FREE(t.cells);
    return rc;
}

int diff_lines(sc_view_t before, sc_view_t after, diff_line_t **lines) {
    sc_view_t *x = NULL, *y = NULL;
    int        rc = -1;
    *lines = NULL;
    SC_SCOPE {
        if (split(before, &x) != 0 || split(after, &y) != 0) SC_LEAVE;
        /* Most texts are nearly the same. This saves most of the work. */
        size_t x_end = SC_VEC_LEN(x), y_end = SC_VEC_LEN(y), start = 0;
        while (start < x_end && start < y_end && sc_view_equal(x[start], y[start])) start++;
        while (x_end > start && y_end > start && sc_view_equal(x[x_end - 1], y[y_end - 1])) {
            x_end--;
            y_end--;
        }
        rc = 0;
        for (size_t i = 0; rc == 0 && i < start; i++) rc = add(lines, DIFF_SAME, x[i]);
        if (rc == 0 && (x_end > start || y_end > start))
            rc = compare(x + start, x_end - start, y + start, y_end - start, lines);
        for (size_t i = x_end; rc == 0 && i < SC_VEC_LEN(x); i++) rc = add(lines, DIFF_SAME, x[i]);
    } SC_FINALLY {
        SC_VEC_FREE(x);
        SC_VEC_FREE(y);
        if (rc != 0) SC_VEC_FREE(*lines);
    }
    return rc;
}
