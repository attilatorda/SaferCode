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
/* All of them use the same temporary file. They used to write into it at once. */
enum { SAVERS = 3, SAVES = 8, CONTENT = 200000 };
typedef struct { char *data; int failed; } saver_t;
static void save_often(void *arg) {
    saver_t *s = (saver_t*)arg;
    for (int i = 0; i < SAVES; i++) s->failed += sc_file_save("file_many.tmp", s->data, CONTENT) != SC_FILE_OK;
}
TEST(file_save_from_many_threads) {
    _sc_os_thread_t t[SAVERS];
    saver_t savers[SAVERS];
    int started = 0, failed = 0;
    for (int i = 0; i < SAVERS; i++) {
        savers[i].failed = 0;
        savers[i].data   = (char*)malloc(CONTENT);
        ASSERT(savers[i].data);
        memset(savers[i].data, 'a' + i, CONTENT);
    }
    for (int i = 0; i < SAVERS; i++) started += _sc_thread_start(&t[i], save_often, &savers[i]) == 0;
    ASSERT_INT(SAVERS, started);
    for (int i = 0; i < SAVERS; i++) { _sc_thread_join(t[i]); failed += savers[i].failed; }
    ASSERT_INT(0, failed);

    char *found = (char*)malloc(CONTENT + 1);
    FILE *f = fopen("file_many.tmp", "rb");
    ASSERT(found && f);
    ASSERT_INT(CONTENT, fread(found, 1, CONTENT + 1, f));
    fclose(f);
    ASSERT(found[0] >= 'a' && found[0] < 'a' + SAVERS);
    ASSERT(memcmp(found, savers[found[0] - 'a'].data, CONTENT) == 0);     /* all from one of them */
    ASSERT(!sc_file_exists("file_many.tmp.sc-tmp") && !sc_file_exists("file_many.tmp.sc-lock"));
    for (int i = 0; i < SAVERS; i++) free(savers[i].data);
    free(found);
    remove("file_many.tmp");
    PASS();
}
#ifndef _WIN32
/* If a program dies while it saves a read-only file, the next save has to work. */
TEST(file_save_after_a_crash) {
    const char *path = "file_crash.tmp", *temp = "file_crash.tmp.sc-tmp";
    struct stat st;
    remove(path); remove(temp);
    ASSERT_INT(0, sc_test_write_file(path, "old"));
    ASSERT_INT(0, sc_test_write_file(temp, "half of a longer te"));
    ASSERT_INT(0, chmod(path, 0400)); ASSERT_INT(0, chmod(temp, 0400));
    ASSERT_INT(SC_FILE_OK, sc_file_save(path, "new", 3));
    ASSERT_STR("new", content(path));
    ASSERT_INT(0, stat(path, &st)); ASSERT_INT(0400, st.st_mode & 0777);
    ASSERT(!sc_file_exists(temp));
    remove(path);
    PASS();
}
static int is_link(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
}
/* Also if the file that a link leads to does not exist yet. */
TEST(file_save_keeps_symbolic_links) {
    remove("file_end.tmp"); remove("file_link1.tmp"); remove("file_link2.tmp"); remove("file_loop.tmp");
    remove("file_dir.tmp/end"); remove("file_dir.tmp/link"); remove("file_dir.tmp");
    ASSERT_INT(0, symlink("file_end.tmp", "file_link1.tmp"));
    ASSERT_INT(0, symlink("file_link1.tmp", "file_link2.tmp"));
    for (int i = 0; i < 2; i++) {                                   /* a new file, an old one */
        ASSERT_INT(SC_FILE_OK, sc_file_save("file_link2.tmp", i ? "two" : "one", 3));
        ASSERT(is_link("file_link1.tmp") && is_link("file_link2.tmp") && !is_link("file_end.tmp"));
        ASSERT_STR(i ? "two" : "one", content("file_end.tmp"));
    }
    ASSERT_INT(0, mkdir("file_dir.tmp", 0700));                     /* a link starts from its folder */
    ASSERT_INT(0, symlink("end", "file_dir.tmp/link"));
    ASSERT_INT(SC_FILE_OK, sc_file_save("file_dir.tmp/link", "dir", 3));
    ASSERT_STR("dir", content("file_dir.tmp/end"));
    ASSERT_INT(0, symlink("file_loop.tmp", "file_loop.tmp"));       /* leads nowhere */
    ASSERT_INT(SC_FILE_ERROR, sc_file_save("file_loop.tmp", "x", 1));
    ASSERT(is_link("file_loop.tmp"));
    remove("file_end.tmp"); remove("file_link1.tmp"); remove("file_link2.tmp"); remove("file_loop.tmp");
    remove("file_dir.tmp/end"); remove("file_dir.tmp/link");
    ASSERT_INT(0, remove("file_dir.tmp"));
    PASS();
}
#endif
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
    RUN_TEST(file_save_from_many_threads);
#ifndef _WIN32
    RUN_TEST(file_save_after_a_crash);
    RUN_TEST(file_save_keeps_symbolic_links);
#endif
    RUN_TEST(file_failed_save_leaves_nothing_behind);
    RUN_TEST(file_truncate_and_sync);
    RUN_TEST(file_lock_within_a_process);
    RUN_TEST(file_lock_between_processes);
}
