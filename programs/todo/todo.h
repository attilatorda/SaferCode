#ifndef TODO_H
#define TODO_H

/* todo.h: a list of things to do, kept in a text file:
 *
 *   [ ] Buy milk
 *   [x] Call Ada
 */

#include "sc_string.h"
#include "sc_view.h"

typedef struct { int done; SC_String *text; } todo_item_t;
typedef struct { todo_item_t *items; } todo_t;      /* a vector. { 0 } is an empty list */

enum { TODO_OK = 0, TODO_NO_MEMORY = -1, TODO_FILE_ERROR = -2, TODO_NO_TEXT = -3 };

/* Everything on the list is on the heap, in any scope. */
int  todo_load(todo_t *list, const char *path);     /* no file is the same as an empty one */
                                                    /* after an error, the list is empty */
int  todo_save(const todo_t *list, const char *path);
int  todo_add(todo_t *list, sc_view_t text);        /* one line; spaces around it are removed */
void todo_remove(todo_t *list, size_t index);
void todo_free(todo_t *list);

#endif
