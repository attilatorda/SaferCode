#include "todo.h"

#include "sc_file.h"
#include "sc_memfile.h"
#include "sc_string_builder.h"
#include "sc_vec.h"

int todo_add(todo_t *list, sc_view_t text) {
    int rc = TODO_NO_MEMORY;
    text = sc_view_trim(text);
    if (text.length == 0 || sc_view_contains(text, SC_VIEW("\n"))) return TODO_NO_TEXT;
    SC_WITH_HEAP() {                     /* the list stays when the caller's scope ends */
        todo_item_t item = { 0, sc_string_from_view(text) };
        if (!item.text) break;
        if (SC_VEC_PUSH(list->items, item) == 0) rc = TODO_OK;
        else                                     sc_string_free(item.text);
    }
    return rc;
}

void todo_remove(todo_t *list, size_t index) {
    sc_string_free(SC_VEC_AT(list->items, index).text);
    SC_VEC_REMOVE(list->items, index);
}

void todo_free(todo_t *list) {
    SC_VEC_FOREACH(todo_item_t, item, list->items) sc_string_free(item->text);
    SC_VEC_FREE(list->items);
}

/* The file may have been edited by hand: a line without [ ] is something to do, too. */
static int read_lines(todo_t *list, sc_view_t text) {
    sc_view_t line;
    while (sc_view_line(&text, &line)) {
        line = sc_view_trim(line);
        int done   = sc_view_starts_with(line, SC_VIEW("[x]")) || sc_view_starts_with(line, SC_VIEW("[X]"));
        int marked = done || sc_view_starts_with(line, SC_VIEW("[ ]"));
        int rc     = todo_add(list, sc_view_from(line, marked ? 3 : 0));
        if (rc == TODO_NO_TEXT) continue;
        if (rc != TODO_OK) return rc;
        SC_VEC_LAST(list->items).done = done;
    }
    return TODO_OK;
}

int todo_load(todo_t *list, const char *path) {
    sc_memfile_t file;
    *list = (todo_t){ 0 };
    switch (sc_memfile_load(&file, path)) {
    case SC_MEMFILE_OPEN_OK:            break;
    case SC_MEMFILE_OPEN_NOT_FOUND:     return TODO_OK;
    case SC_MEMFILE_OPEN_OUT_OF_MEMORY: return TODO_NO_MEMORY;
    default:                            return TODO_FILE_ERROR;
    }
    int rc = read_lines(list, sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file)));
    (void)sc_memfile_close(&file);
    if (rc != TODO_OK) todo_free(list);
    return rc;
}

/* sc_file_save() writes a new file and then puts it in place of the old one. If the
 * computer is switched off in between, the old list is still there. */
int todo_save(const todo_t *list, const char *path) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    SC_VEC_FOREACH(const todo_item_t, item, list->items) {
        sc_sb_append_cstr(&sb, item->done ? "[x] " : "[ ] ");
        sc_sb_append_string(&sb, item->text);
        sc_sb_append_char(&sb, '\n');
    }
    SC_String *text = sc_sb_finish(&sb);
    if (!text) return TODO_NO_MEMORY;
    int rc = sc_file_save(path, text->data, text->length);
    sc_string_free(text);
    return rc == SC_FILE_OK ? TODO_OK : TODO_FILE_ERROR;
}
