#ifndef DIFF_H
#define DIFF_H

/* diff.h: the lines that were added and removed between two texts. */

#include "sc_view.h"

typedef enum { DIFF_SAME = ' ', DIFF_REMOVED = '-', DIFF_ADDED = '+' } diff_kind_t;
typedef struct { diff_kind_t kind; sc_view_t line; } diff_line_t;

/* All lines of both texts, as a new vector that points into them. It has as few changes as
 * possible. 0, or -1 and NULL if memory runs out: it needs 4 bytes for each pair of lines, without
 * those at the beginning and at the end that are the same. */
int diff_lines(sc_view_t before, sc_view_t after, diff_line_t **lines);

#endif
