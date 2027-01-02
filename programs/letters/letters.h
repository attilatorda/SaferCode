#ifndef LETTERS_H
#define LETTERS_H

/* letters.h: writes a letter to everybody in a table.
 *
 * The letter contains names such as {{name}}, and the table is a CSV file whose first line
 * has the names of its columns. */

#include "sc_view.h"

typedef struct { const char *what; sc_view_t name; size_t line; } letters_error_t;

/* Gets one finished letter after the other. Not 0 ends the work. */
typedef int (*letters_write_t)(void *user, sc_view_t letter);

/* The number of letters, or -1 and sets *error. `line` is a line of the table. If a name in
 * the letter is not in the table, nothing is written at all. */
int letters_make(sc_view_t letter, sc_view_t table, letters_write_t write, void *user,
                 letters_error_t *error);

#endif
