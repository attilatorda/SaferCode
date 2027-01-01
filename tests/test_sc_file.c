#include "sc_test.h"
#include "sc_file.h"
#include "sc_sync.h"

static char text[256];
static const char *content(const char *path) {
    return sc_test_read_file(path, text, sizeof text) < 0 ? "(no file)" : text;
}

TEST(file_exists_and_size) {
    const char *path = "file_size.tmp";
    uint64_t size = 99;
    remove(path);
    ASSERT(!sc_file_exists(path) && !sc_file_exists(NULL));
    ASSERT_INT(SC_FILE_ERROR, sc_file_size(path, &size));
    ASSERT_INT(0, sc_test_write_file(path, "12345"));
    ASSERT(sc_file_exists(path) && sc_file_exists("."));
    ASSERT_INT(SC_FILE_OK, sc_file_size(path, &size));
    ASSERT_INT(5, size);
    ASSERT_INT(SC_FILE_ERROR, sc_file_size(".", &size));
    ASSERT_INT(SC_FILE_ERROR, sc_file_size(path, NULL));
    remove(path);
    PASS();
}
TEST(file_save_is_all_or_nothing) {
    const char *path = "file_save.tmp";
    remove(path);
    ASSERT_INT(SC_FILE_OK, sc_file_save(path, "first", 5));
    ASSERT_STR("first", content(path));
    ASSERT_INT(SC_FILE_OK, sc_file_save(path, "2nd", 3));
    ASSERT_STR("2nd", content(path));
    ASSERT_STR("(no file)", content("file_save.tmp.sc-tmp"));
    sc_test_fail_alloc(0);
    ASSERT_INT(SC_FILE_ERROR, sc_file_save(path, "lost", 4));
    sc_test_fail_alloc(-1);
    ASSERT_STR("2nd", content(path));
    ASSERT_INT(SC_FILE_OK, sc_file_save(path, NULL, 0));
    ASSERT_STR("", content(path));
    ASSERT_INT(SC_FILE_ERROR, sc_file_save(path, NULL, 1));
    ASSERT_INT(SC_FILE_ERROR, sc_file_save("", "x", 1));
    ASSERT_INT(SC_FILE_ERROR, sc_file_save("no-such-dir/x.tmp", "x", 1));
    remove(path);
    PASS();
}
TEST(file_replace) {
    ASSERT_INT(0, sc_test_write_file("file_a.tmp", "new"));
    ASSERT_INT(0, sc_test_write_file("file_b.tmp", "old"));
    ASSERT_INT(SC_FILE_OK, sc_file_replace("file_a.tmp", "file_b.tmp"));
    ASSERT_STR("new", content("file_b.tmp"));
    ASSERT(!sc_file_exists("file_a.tmp"));
    ASSERT_INT(SC_FILE_ERROR, sc_file_replace("file_a.tmp", "file_b.tmp"));
    ASSERT_INT(SC_FILE_ERROR, sc_file_replace(NULL, "file_b.tmp"));
    ASSERT_STR("new", content("file_b.tmp"));
    ASSERT_INT(SC_FILE_OK, sc_file_replace("file_b.tmp", "file_c.tmp"));   /* no target yet */
    ASSERT_STR("new", content("file_c.tmp"));
    remove("file_c.tmp");
    PASS();
}
static void close_later(void *arg) {
    _sc_sleep_ms(150);
    fclose((FILE*)arg);
}
TEST(file_replace_waits_for_a_busy_target) {
    _sc_os_thread_t t;
    ASSERT_INT(0, sc_test_write_file("file_busy.tmp", "old"));
    FILE *f = fopen("file_busy.tmp", "rb");           /* blocks a rename on Windows */
    ASSERT(f != NULL);
    ASSERT_INT(0, _sc_thread_start(&t, close_later, f));
    int saved = sc_file_save("file_busy.tmp", "new", 3);
    _sc_thread_join(t);
    ASSERT_INT(SC_FILE_OK, saved);
    ASSERT_STR("new", content("file_busy.tmp"));
    remove("file_busy.tmp");
    PASS();
}
TEST(file_failed_save_leaves_nothing_behind) {
    ASSERT_INT(SC_FILE_ERROR, sc_file_save(".", "x", 1));
    ASSERT(!sc_file_exists("..sc-tmp"));
    PASS();
}
TEST(file_truncate_and_sync) {
    const char *path = "file_truncate.tmp";
    uint64_t size;
    ASSERT_INT(0, sc_test_write_file(path, "0123456789"));
    ASSERT_INT(SC_FILE_OK, sc_file_truncate(path, 4));
    ASSERT_STR("0123", content(path));
    ASSERT_INT(SC_FILE_OK, sc_file_truncate(path, 100));
    ASSERT_INT(SC_FILE_OK, sc_file_size(path, &size));
    ASSERT_INT(100, size);
    ASSERT_INT(SC_FILE_ERROR, sc_file_truncate(path, UINT64_MAX));
    ASSERT_INT(SC_FILE_ERROR, sc_file_truncate("no-such-file.tmp", 0));
    ASSERT(!sc_file_exists("no-such-file.tmp"));

    FILE *f = fopen(path, "wb");
    ASSERT(f != NULL);
    int written = fputs("synced", f) >= 0, synced = sc_file_sync(f);
    const char *seen = content(path);                 /* before fclose */
    fclose(f);
    ASSERT(written);
    ASSERT_INT(SC_FILE_OK, synced);
    ASSERT_STR("synced", seen);
    ASSERT_INT(SC_FILE_ERROR, sc_file_sync(NULL));
    ASSERT_INT(SC_FILE_OK, sc_file_sync_dir(path));
    ASSERT_INT(SC_FILE_OK, sc_file_sync_dir("/x"));
    ASSERT_INT(SC_FILE_ERROR, sc_file_sync_dir(NULL));
    remove(path);
    PASS();
}
TEST(file_lock_within_a_process) {
    sc_file_lock_t a, b;
    ASSERT_INT(SC_FILE_OK, sc_file_lock(&a, "file_lock.tmp"));
    ASSERT_INT(SC_FILE_LOCKED, sc_file_lock(&b, "file_lock.tmp"));
    sc_file_unlock(&b);                               /* not held: harmless */
    ASSERT_INT(SC_FILE_LOCKED, sc_file_lock(&b, "file_lock.tmp"));
    sc_file_unlock(&a);
    sc_file_unlock(&a);
    ASSERT_INT(SC_FILE_OK, sc_file_lock(&b, "file_lock.tmp"));
    sc_file_unlock(&b);
    ASSERT_INT(SC_FILE_ERROR, sc_file_lock(&a, "no-such-dir/x.lock"));
    ASSERT_INT(SC_FILE_ERROR, sc_file_lock(&a, NULL));
    sc_file_unlock(&a);
    remove("file_lock.tmp");
    PASS();
}
TEST(file_lock_between_processes) {
    static char out[512];
    sc_file_lock_t lock;
    ASSERT_INT(SC_FILE_OK, sc_file_lock(&lock, "file_lock2.tmp"));
    ASSERT_INT(0, sc_test_run_child("take_lock", out, sizeof out));
    ASSERT_CONTAINS(out, "locked");
    sc_file_unlock(&lock);
    /* The child dies without unlocking; the system releases its lock. */
    ASSERT(sc_test_run_child("take_lock", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "got it");
    ASSERT_INT(SC_FILE_OK, sc_file_lock(&lock, "file_lock2.tmp"));
    sc_file_unlock(&lock);
    remove("file_lock2.tmp");
    PASS();
}
void file_suite(void) {
    RUN_TEST(file_exists_and_size);
    RUN_TEST(file_save_is_all_or_nothing);
    RUN_TEST(file_replace);
    RUN_TEST(file_replace_waits_for_a_busy_target);
    RUN_TEST(file_failed_save_leaves_nothing_behind);
    RUN_TEST(file_truncate_and_sync);
    RUN_TEST(file_lock_within_a_process);
    RUN_TEST(file_lock_between_processes);
}
