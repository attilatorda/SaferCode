#include <stdio.h>
#include <string.h>

#include "todo.h"

#include "sc_file.h"
#include "sc_raii.h"
#include "sc_string_builder.h"
#include "sc_thread.h"
#include "sc_vec.h"

static const char list_file[] = "todo.txt", lock_file[] = "todo.txt.lock";

static void show(const todo_t *list) {
    for (size_t i = 0; i < SC_VEC_LEN(list->items); i++) {
        const todo_item_t *item = &list->items[i];
        printf("%3zu [%c] " SC_VIEW_FMT "\n", i + 1, item->done ? 'x' : ' ',
               SC_VIEW_ARG(sc_view_of(item->text)));
    }
    if (SC_VEC_LEN(list->items) == 0) printf("nothing to do\n");
}

/* Two programs that change the list at the same time would lose one of the changes. */
static int lock_list(sc_file_lock_t *lock) {
    for (int tries = 0; tries < 20; tries++) {
        int rc = sc_file_lock(lock, lock_file);
        if (rc != SC_FILE_LOCKED) return rc == SC_FILE_OK ? 0 : -1;
        sc_sleep_ms(100);
    }
    return -1;
}

/* todo add Buy milk */
static int add_words(todo_t *list, int count, char **words) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (int i = 0; i < count; i++) {
        if (i > 0) sc_sb_append_char(&sb, ' ');
        sc_sb_append_cstr(&sb, words[i]);
    }
    SC_String *text = sc_sb_finish(&sb);
    int        rc   = text ? todo_add(list, sc_view_of(text)) : TODO_NO_MEMORY;
    sc_string_free(text);
    return rc;
}

int main(int argc, char **argv) {
    const char    *command = argc > 1 ? argv[1] : "";
    int            adds = strcmp(command, "add") == 0, marks = strcmp(command, "done") == 0;
    int            removes = strcmp(command, "remove") == 0, status = 1, rc;
    uint64_t       number = 0;
    todo_t         list   = { 0 };
    sc_file_lock_t lock   = { 0 };

    if ((argc > 1 && !adds && !marks && !removes) || (adds && argc < 3) ||
        ((marks || removes) && (argc != 3 || sc_view_to_u64(sc_view(argv[2]), &number) != 0))) {
        fprintf(stderr, "todo               show the list, which is in todo.txt\n"
                        "todo add TEXT      add something to it\n"
                        "todo done NUMBER   mark it as done\n"
                        "todo remove NUMBER\n");
        return 2;
    }

    SC_SCOPE {
        if (argc > 1 && lock_list(&lock) != 0) {
            fprintf(stderr, "todo: the list is in use\n");
            SC_LEAVE;
        }
        rc = todo_load(&list, list_file);
        if (rc != TODO_OK) {
            fprintf(stderr, "todo: cannot read %s\n", list_file);
            SC_LEAVE;
        }
        if ((marks || removes) && (number < 1 || number > SC_VEC_LEN(list.items))) {
            fprintf(stderr, "todo: there is no number %s\n", argv[2]);
            SC_LEAVE;
        }
        if (adds)    rc = add_words(&list, argc - 2, argv + 2);
        if (marks)   SC_VEC_AT(list.items, (size_t)number - 1).done = 1;
        if (removes) todo_remove(&list, (size_t)number - 1);
        if (rc == TODO_OK && argc > 1) rc = todo_save(&list, list_file);
        if (rc != TODO_OK) {
            fprintf(stderr, rc == TODO_NO_TEXT ? "todo: that is not one line of text\n"
                                               : "todo: the list was not changed\n");
            SC_LEAVE;
        }
        show(&list);
        status = 0;
    } SC_FINALLY {
        todo_free(&list);
        sc_file_unlock(&lock);
    }
    return status;
}
