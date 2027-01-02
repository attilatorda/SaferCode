#include "testing.h"

#include "kv.c"

static const char path[] = "test.kv";

static void check_value(const kv_t *kv, const char *key, const char *expected) {
    SC_OPTIONAL(kv_value) value = kv_get(kv, sc_view(key));
    CHECK_TEXT(SC_VALUE_OR(kv_value, value, SC_VIEW("(none)")), expected);
}

static void test_set_and_get(void) {
    kv_t kv;
    (void)remove(path);
    CHECK_INT(kv_open(&kv, path), KV_OK);
    check_value(&kv, "a", "(none)");
    CHECK_INT(kv_set(&kv, SC_VIEW("a"), SC_VIEW("one")), KV_OK);
    CHECK_INT(kv_set(&kv, SC_VIEW("b"), SC_VIEW("")), KV_OK);
    CHECK_INT(kv_set(&kv, SC_VIEW(""), SC_VIEW("no name")), KV_OK);
    CHECK_INT(kv_set(&kv, SC_VIEW("a"), SC_VIEW("two")), KV_OK);
    CHECK_INT(kv_set(&kv, SC_VIEW("gone"), SC_VIEW("x")), KV_OK);
    CHECK_INT(kv_remove(&kv, SC_VIEW("gone")), KV_OK);
    CHECK_INT(kv_remove(&kv, SC_VIEW("gone")), KV_NOT_FOUND);
    CHECK_INT(kv_set(&kv, SC_VIEW("bytes\0\n"), SC_VIEW("\0\xFF")), KV_OK);
    for (int again = 0; again < 2; again++) {
        CHECK_INT(kv.index.count, 4);
        check_value(&kv, "a", "two");
        check_value(&kv, "b", "");
        check_value(&kv, "", "no name");
        check_value(&kv, "gone", "(none)");
        CHECK(sc_view_equal(SC_UNWRAP(kv_value, kv_get(&kv, SC_VIEW("bytes\0\n"))), SC_VIEW("\0\xFF")));
        kv_close(&kv);
        CHECK_INT(kv_open(&kv, path), KV_OK);
    }
    kv_close(&kv);
    CHECK_INT(kv_open(&kv, "no such folder/x"), KV_FILE_ERROR);
}

/* A key and a value that are inside of the file's own memory, which moves when it grows. */
static void test_own_memory(void) {
    kv_t kv;
    char name[20];
    (void)remove(path);
    CHECK_INT(kv_open(&kv, path), KV_OK);
    CHECK_INT(kv_set(&kv, SC_VIEW("0"), SC_VIEW("1")), KV_OK);
    for (int i = 1; i < 100; i++) {
        (void)snprintf(name, sizeof name, "%d", i - 1);
        sc_view_t last = SC_UNWRAP(kv_value, kv_get(&kv, sc_view(name)));
        (void)snprintf(name, sizeof name, "%d", i + 1);
        CHECK_INT(kv_set(&kv, last, sc_view(name)), KV_OK);
    }
    CHECK_INT(kv.index.count, 100);
    check_value(&kv, "99", "100");
    kv_close(&kv);
}

static void test_compact(void) {
    kv_t kv;
    (void)remove(path);
    CHECK_INT(kv_open(&kv, path), KV_OK);
    for (int i = 0; i < 20; i++) CHECK_INT(kv_set(&kv, SC_VIEW("a"), i % 2 ? SC_VIEW("odd") : SC_VIEW("even")), KV_OK);
    CHECK_INT(kv_set(&kv, SC_VIEW("b"), SC_VIEW("2")), KV_OK);
    CHECK_INT(kv_compact(&kv, path), KV_OK);
    CHECK_INT(sc_memfile_size(&kv.file), (HEADER + 4) + (HEADER + 2));
    check_value(&kv, "a", "odd");
    CHECK_INT(kv_set(&kv, SC_VIEW("c"), SC_VIEW("3")), KV_OK);
    kv_close(&kv);
    CHECK_INT(kv_open(&kv, path), KV_OK);
    check_value(&kv, "b", "2");
    check_value(&kv, "c", "3");
    kv_close(&kv);
}

/* Makes a file with three records and returns its content. */
static SC_String *three_records(size_t ends[3]) {
    static const char *const values[] = { "1", "22", "333" };
    kv_t kv;
    (void)remove(path);
    CHECK_INT(kv_open(&kv, path), KV_OK);
    for (int i = 0; i < 3; i++) {
        CHECK_INT(kv_set(&kv, SC_VIEW("key"), sc_view(values[i])), KV_OK);
        ends[i] = kv.size;
    }
    SC_String *all = sc_string_from_view(content(&kv));
    kv_close(&kv);
    CHECK(all != NULL);
    return all;
}

/* The power failed after any number of bytes. All complete records are there, and the next
 * change works. */
static void test_power_failure(void) {
    size_t     ends[3];
    SC_String *all = three_records(ends);
    for (size_t size = 0; size <= all->length; size++) {
        kv_t kv;
        const char *expected = size >= ends[2] ? "333" : size >= ends[1] ? "22" : size >= ends[0] ? "1" : "(none)";
        CHECK_INT(sc_file_save(path, all->data, size), SC_FILE_OK);
        CHECK_INT(kv_open(&kv, path), KV_OK);
        check_value(&kv, "key", expected);
        CHECK_INT(kv_set(&kv, SC_VIEW("new"), SC_VIEW("value")), KV_OK);
        kv_close(&kv);
        CHECK_INT(kv_open(&kv, path), KV_OK);
        check_value(&kv, "key", expected);
        check_value(&kv, "new", "value");
        kv_close(&kv);
    }
    sc_string_free(all);
}

/* One byte is wrong. In the last record, this looks like a power failure. Anywhere else it
 * is an error, and never a wrong value. */
static void test_damaged(void) {
    size_t     ends[3];
    SC_String *all = three_records(ends);
    for (size_t at = 0; at < all->length; at++) {
        kv_t kv;
        all->data[at] ^= 0x10;
        CHECK_INT(sc_file_save(path, all->data, all->length), SC_FILE_OK);
        all->data[at] ^= 0x10;
        int rc = kv_open(&kv, path);
        if (at < ends[1]) CHECK_INT(rc, KV_DAMAGED);
        if (rc == KV_OK) check_value(&kv, "key", "22");
        kv_close(&kv);
    }
    sc_string_free(all);

    kv_t kv;
    CHECK_INT(test_write(path, "This is not a database, but a text."), 0);
    CHECK_INT(kv_open(&kv, path), KV_DAMAGED);
    CHECK_FILE(path, "This is not a database, but a text.");
}

/* If memory runs out, each change is made completely or not at all. */
static int change(void) {
    kv_t kv;
    (void)remove(path);
    int rc = kv_open(&kv, path), done = 0;
    if (rc == KV_OK && (rc = kv_set(&kv, SC_VIEW("a"), SC_VIEW("1"))) == KV_OK) done = 1;
    if (rc == KV_OK && (rc = kv_set(&kv, SC_VIEW("a"), SC_VIEW("2"))) == KV_OK) done = 2;
    if (rc == KV_OK && (rc = kv_remove(&kv, SC_VIEW("a"))) == KV_OK) done = 3;
    if (rc == KV_OK && (rc = kv_set(&kv, SC_VIEW("b"), SC_VIEW("1"))) == KV_OK) done = 4;
    if (rc == KV_OK) rc = kv_compact(&kv, path);
    kv_close(&kv);
    if (rc == KV_OK) return 0;

    sc_atomic_set(&test_until_failure, -1);             /* look at it with enough memory */
    CHECK_INT(kv_open(&kv, path), KV_OK);
    check_value(&kv, "a", done == 1 ? "1" : done == 2 ? "2" : "(none)");
    check_value(&kv, "b", done == 4 ? "1" : "(none)");
    kv_close(&kv);
    return -1;
}

int main(void) {
    RUN(test_set_and_get);
    RUN(test_own_memory);
    RUN(test_compact);
    RUN(test_power_failure);
    RUN(test_damaged);
    RUN_OUT_OF_MEMORY(change);
    return TEST_RESULT();
}
