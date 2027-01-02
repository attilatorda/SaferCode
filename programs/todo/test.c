#include "testing.h"

#include "todo.c"

static const char path[] = "test_todo.txt";

static void test_no_file(void) {
    todo_t list;
    (void)remove(path);
    CHECK_INT(todo_load(&list, path), TODO_OK);
    CHECK_INT(SC_VEC_LEN(list.items), 0);
    CHECK_INT(todo_load(&list, "."), TODO_FILE_ERROR);      /* a folder */
}

static void test_change(void) {
    todo_t list = { 0 };
    CHECK_INT(todo_add(&list, SC_VIEW(" Buy milk ")), TODO_OK);
    CHECK_INT(todo_add(&list, SC_VIEW("Call Ada")), TODO_OK);
    CHECK_INT(todo_add(&list, SC_VIEW("Sleep")), TODO_OK);
    CHECK_INT(todo_add(&list, SC_VIEW("  ")), TODO_NO_TEXT);
    CHECK_INT(todo_add(&list, SC_VIEW("two\nlines")), TODO_NO_TEXT);
    CHECK_INT(SC_VEC_LEN(list.items), 3);
    SC_VEC_AT(list.items, 1).done = 1;
    CHECK_INT(todo_save(&list, path), TODO_OK);
    CHECK_FILE(path, "[ ] Buy milk\n[x] Call Ada\n[ ] Sleep\n");

    todo_remove(&list, 0);
    CHECK_INT(todo_save(&list, path), TODO_OK);
    CHECK_FILE(path, "[x] Call Ada\n[ ] Sleep\n");
    todo_free(&list);
    CHECK_INT(SC_VEC_LEN(list.items), 0);
}

static void test_edited_by_hand(void) {
    static const char text[] = "milk\r\n\r\n  [X] bread\r\n[ ]\r\n[x]butter";
    todo_t list;
    CHECK_INT(test_write(path, text), 0);
    CHECK_INT(todo_load(&list, path), TODO_OK);
    CHECK_INT(SC_VEC_LEN(list.items), 3);
    CHECK_INT(SC_VEC_AT(list.items, 0).done, 0);
    CHECK_TEXT(sc_view_of(SC_VEC_AT(list.items, 1).text), "bread");
    CHECK_INT(todo_save(&list, path), TODO_OK);
    CHECK_FILE(path, "[ ] milk\n[x] bread\n[x] butter\n");
    todo_free(&list);
}

/* The list outlives the scope of the code that adds to it. */
static void test_scope(void) {
    todo_t list = { 0 };
    SC_WITH_STACK(256) { CHECK_INT(todo_add(&list, SC_VIEW("Buy milk")), TODO_OK); }
    CHECK_TEXT(sc_view_of(SC_VEC_AT(list.items, 0).text), "Buy milk");
    todo_free(&list);
}

/* If memory runs out, the file is as it was before, or completely new. */
static int load_add_save(void) {
    static const char before[] = "[ ] one\n[x] two\n", after[] = "[ ] one\n[x] two\n[ ] three\n";
    todo_t list;
    CHECK_INT(test_write(path, before), 0);
    int rc = todo_load(&list, path);
    if (rc != TODO_OK) CHECK(list.items == NULL);           /* nothing to free */
    if (rc == TODO_OK) rc = todo_add(&list, SC_VIEW("three"));
    if (rc == TODO_OK) rc = todo_save(&list, path);
    todo_free(&list);
    CHECK_FILE(path, rc == TODO_OK ? after : before);
    return rc == TODO_OK ? 0 : -1;
}

int main(void) {
    RUN(test_no_file);
    RUN(test_change);
    RUN(test_edited_by_hand);
    RUN(test_scope);
    RUN_OUT_OF_MEMORY(load_add_save);
    return TEST_RESULT();
}
