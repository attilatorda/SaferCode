#include "sc_test.h"
#include "sc_memfile.h"
#ifdef _WIN32
#  include <sys/stat.h>
#endif

static char text[256];
static const char *content(const char *path) {
    return sc_test_read_file(path, text, sizeof text) < 0 ? "(no file)" : text;
}
static int read_only(const char *path, int on) {
#ifdef _WIN32
    return _chmod(path, on ? _S_IREAD : _S_IREAD | _S_IWRITE);
#else
    return chmod(path, on ? 0444 : 0644);
#endif
}

TEST(memfile_volatile_discards_changes) {
    const char *path = "mf_volatile.tmp";
    sc_memfile_t mf;
    ASSERT_INT(0, sc_test_write_file(path, "orig"));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, SC_MEMFILE_MEMORY_VOLATILE));
    ASSERT_INT(4, sc_memfile_size(&mf));
    ASSERT_INT(4, sc_memfile_write("NEWW", 1, 4, &mf));
    ASSERT(memcmp(sc_memfile_data(&mf), "NEWW", 4) == 0);
    ASSERT_INT(0, sc_memfile_flush(&mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_STR("orig", content(path));
    remove(path);
    PASS();
}
TEST(memfile_writeback_saves_on_flush_and_close) {
    const char *path = "mf_writeback.tmp";
    sc_memfile_t mf;
    ASSERT_INT(0, sc_test_write_file(path, "orig"));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, SC_MEMFILE_MEMORY_WRITEBACK));
    ASSERT_INT(4, sc_memfile_write("one!", 1, 4, &mf));
    ASSERT_STR("orig", content(path));
    ASSERT_INT(0, sc_memfile_flush(&mf));
    ASSERT_STR("one!", content(path));
    ASSERT_INT(4, sc_memfile_write("two!", 1, 4, &mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_STR("one!two!", content(path));
    ASSERT_STR("(no file)", content("mf_writeback.tmp.sc-tmp"));
    remove(path);
    PASS();
}
TEST(memfile_writeback_creates_a_new_file) {
    const char *path = "mf_new.tmp";
    sc_memfile_t mf;
    remove(path);
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, SC_MEMFILE_MEMORY_WRITEBACK));
    ASSERT_INT(0, sc_memfile_size(&mf));
    ASSERT_INT(1, sc_memfile_write("hi", 2, 1, &mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_STR("hi", content(path));
    remove(path);
    PASS();
}
TEST(memfile_failed_save_keeps_the_data) {
    sc_memfile_t mf;
    ASSERT_INT(SC_MEMFILE_OPEN_OK,
               sc_memfile_open(&mf, "no_such_dir/file", NULL, SC_MEMFILE_MEMORY_WRITEBACK));
    ASSERT_INT(4, sc_memfile_write("data", 1, 4, &mf));
    ASSERT_INT(-1, sc_memfile_close(&mf));
    ASSERT_INT(4, sc_memfile_size(&mf));   /* still open, nothing lost */
    ASSERT(memcmp(sc_memfile_data(&mf), "data", 4) == 0);
    sc_memfile_discard(&mf);
    ASSERT_INT(0, sc_memfile_close(&mf));
    PASS();
}
TEST(memfile_writethru_writes_immediately) {
    const char *path = "mf_writethru.tmp";
    sc_memfile_t mf;
    ASSERT_INT(0, sc_test_write_file(path, "0123456789"));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, SC_MEMFILE_MEMORY_WRITETHRU));
    ASSERT_INT(0, sc_memfile_seek(&mf, 3, SEEK_SET));
    ASSERT_INT(3, sc_memfile_write("abc", 1, 3, &mf));
    ASSERT_STR("012abc6789", content(path));
    ASSERT_INT(6, sc_memfile_tell(&mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    remove(path);
    PASS();
}
TEST(memfile_classic_round_trip) {
    const char *path = "mf_classic.tmp";
    char buf[16] = { 0 };
    sc_memfile_t mf;
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, "wb+", SC_MEMFILE_CLASSIC));
    ASSERT_INT(SC_MEMFILE_CLASSIC, sc_memfile_mode(&mf));
    ASSERT_INT(5, sc_memfile_write("hello", 1, 5, &mf));
    ASSERT_INT(5, sc_memfile_tell(&mf));
    ASSERT_INT(5, sc_memfile_size(&mf));
    ASSERT(sc_memfile_data(&mf) == NULL);
    ASSERT_INT(0, sc_memfile_seek(&mf, 0, SEEK_SET));
    ASSERT_INT(5, sc_memfile_read(buf, 1, 5, &mf));
    ASSERT_STR("hello", buf);
    ASSERT_INT(0, sc_memfile_close(&mf));
    remove(path);
    PASS();
}
TEST(memfile_classic_creates_only_missing_files) {
    const char *path = "mf_create.tmp";
    sc_memfile_t mf;
    remove(path);
    ASSERT_INT(SC_MEMFILE_OPEN_NOT_FOUND, sc_memfile_open(&mf, path, "rb", SC_MEMFILE_CLASSIC));
    ASSERT_STR("(no file)", content(path));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, SC_MEMFILE_CLASSIC));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_STR("", content(path));
    remove(path);
    PASS();
}
/* A failed open used to fall back to a mode that empties the file. */
TEST(memfile_failed_open_never_destroys_the_file) {
    const char *path = "mf_readonly.tmp";
    static const sc_memfile_mode_t modes[] = { SC_MEMFILE_CLASSIC, SC_MEMFILE_MEMORY_WRITETHRU };
    ASSERT_INT(0, sc_test_write_file(path, "important"));
    ASSERT_INT(0, read_only(path, 1));
    for (int i = 0; i < 2; i++) {
        sc_memfile_t mf;
        sc_memfile_open_result_t rc = sc_memfile_open(&mf, path, NULL, modes[i]);
        if (rc == SC_MEMFILE_OPEN_OK) sc_memfile_discard(&mf);   /* root may write anything */
        else ASSERT_INT(SC_MEMFILE_OPEN_IO_ERROR, rc);
        ASSERT_STR("important", content(path));
    }
    ASSERT_INT(0, read_only(path, 0));
    remove(path);
    PASS();
}
TEST(memfile_directory_is_not_an_empty_file) {
    sc_memfile_t mf;
    for (int m = SC_MEMFILE_MEMORY_VOLATILE; m <= SC_MEMFILE_MAPPED; m++)
        ASSERT_INT(SC_MEMFILE_OPEN_IO_ERROR, sc_memfile_open(&mf, ".", NULL, (sc_memfile_mode_t)m));
    PASS();
}
TEST(memfile_seek_and_sparse_write) {
    const char *path = "mf_seek.tmp";
    char buf[32];
    sc_memfile_t mf;
    remove(path);
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, SC_MEMFILE_MEMORY_VOLATILE));
    ASSERT_INT(2, sc_memfile_write("ab", 1, 2, &mf));
    ASSERT_INT(0, sc_memfile_seek(&mf, 3, SEEK_END));
    ASSERT_INT(0, sc_memfile_read(buf, 1, 1, &mf));
    ASSERT_INT(1, sc_memfile_write("z", 1, 1, &mf));
    ASSERT_INT(6, sc_memfile_size(&mf));
    ASSERT(memcmp(sc_memfile_data(&mf), "ab\0\0\0z", 6) == 0);
    ASSERT_INT(0, sc_memfile_seek(&mf, -2, SEEK_CUR));
    ASSERT_INT(4, sc_memfile_tell(&mf));
    ASSERT_INT(-1, sc_memfile_seek(&mf, -5, SEEK_CUR));
    ASSERT_INT(4, sc_memfile_tell(&mf));
    ASSERT_INT(-1, sc_memfile_seek(&mf, INT64_MIN, SEEK_SET));
    ASSERT_INT(-1, sc_memfile_seek(&mf, 0, 99));
    ASSERT_INT(0, sc_memfile_seek(&mf, 0, SEEK_SET));
    ASSERT_INT(1, sc_memfile_read(buf, 4, 5, &mf));   /* one whole item, then a partial one */
    ASSERT_INT(6, sc_memfile_tell(&mf));
    sc_memfile_discard(&mf);
    PASS();
}
/* This used to read the old data after it was freed. */
TEST(memfile_writes_its_own_data) {
    sc_memfile_t mf;
    sc_memfile_create(&mf);
    ASSERT_INT(4, sc_memfile_write("abcd", 1, 4, &mf));
    for (size_t size = 4; size < 4096; size *= 2)
        ASSERT_INT(size, sc_memfile_write(sc_memfile_data(&mf), 1, size, &mf));
    ASSERT_INT(4096, sc_memfile_size(&mf));
    for (size_t i = 0; i < 4096; i++) ASSERT_INT("abcd"[i % 4], sc_memfile_data(&mf)[i]);
    ASSERT_INT(0, sc_memfile_seek(&mf, 1, SEEK_SET));            /* onto itself */
    ASSERT_INT(4, sc_memfile_write(sc_memfile_data(&mf), 1, 4, &mf));
    ASSERT(memcmp(sc_memfile_data(&mf), "aabcdbcd", 8) == 0);
    sc_memfile_discard(&mf);
    PASS();
}
TEST(memfile_size_overflow) {
    char buf[8] = { 0 };
    sc_memfile_t mf;
    remove("mf_overflow.tmp");
    ASSERT_INT(SC_MEMFILE_OPEN_OK,
               sc_memfile_open(&mf, "mf_overflow.tmp", NULL, SC_MEMFILE_MEMORY_VOLATILE));
    ASSERT_INT(8, sc_memfile_write("12345678", 1, 8, &mf));
    volatile size_t huge = SIZE_MAX / 2 + 2, everything = SIZE_MAX;
    ASSERT_INT(0, sc_memfile_write(buf, huge, 2, &mf));     /* wraps to 2 */
    ASSERT_INT(8, sc_memfile_size(&mf));
    ASSERT_INT(0, sc_memfile_seek(&mf, 0, SEEK_SET));
    ASSERT_INT(8, sc_memfile_read(buf, 1, everything, &mf));
    sc_memfile_discard(&mf);
    PASS();
}
TEST(memfile_invalid_arguments) {
    sc_memfile_t mf;
    ASSERT_INT(SC_MEMFILE_OPEN_INVALID_ARGUMENT, sc_memfile_open(NULL, "x", NULL, SC_MEMFILE_CLASSIC));
    ASSERT_INT(SC_MEMFILE_OPEN_INVALID_ARGUMENT, sc_memfile_open(&mf, NULL, NULL, SC_MEMFILE_CLASSIC));
    ASSERT_INT(SC_MEMFILE_OPEN_INVALID_ARGUMENT, sc_memfile_open(&mf, "", NULL, SC_MEMFILE_CLASSIC));
    ASSERT_INT(SC_MEMFILE_OPEN_INVALID_MODE, sc_memfile_open(&mf, "x", NULL, (sc_memfile_mode_t)9));
    /* a file that never opened is safe to use */
    char c = 0;
    ASSERT_INT(0, sc_memfile_read(&c, 1, 1, &mf) + sc_memfile_write(&c, 1, 1, &mf));
    ASSERT_INT(-1, sc_memfile_seek(&mf, 0, SEEK_SET));
    ASSERT_INT(-1, sc_memfile_tell(&mf));
    ASSERT_INT(-1, sc_memfile_flush(&mf));
    ASSERT_INT(0, sc_memfile_size(&mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_INT(-1, sc_memfile_close(NULL));
    ASSERT(sc_memfile_data(NULL) == NULL && sc_memfile_size(NULL) == 0);
    ASSERT_INT(SC_MEMFILE_CLASSIC, sc_memfile_mode(NULL));
    sc_memfile_discard(NULL);
    PASS();
}
TEST(memfile_survives_any_failed_allocation) {
    const char *path = "mf_oom.tmp";
    ASSERT_INT(0, sc_test_write_file(path, "0123456789"));
    for (int i = 0; ; i++) {
        sc_memfile_t mf;
        sc_test_fail_alloc(i);
        int opened = sc_memfile_open(&mf, path, NULL, SC_MEMFILE_MEMORY_WRITEBACK) == SC_MEMFILE_OPEN_OK;
        int wrote  = opened && sc_memfile_seek(&mf, 0, SEEK_END) == 0 &&
                     sc_memfile_write(text, 1, 200, &mf) == 200;
        int closed = opened && sc_memfile_close(&mf) == 0;
        int failed = sc_test_alloc_failed();
        sc_test_fail_alloc(-1);
        if (opened && !closed) sc_memfile_discard(&mf);
        ASSERT(failed || (opened && wrote && closed));
        if (!failed) break;
        ASSERT_INT(0, strncmp(content(path), "0123456789", 10));
        ASSERT(i < 50);
    }
    remove(path);
    PASS();
}
TEST(memfile_load_needs_an_existing_file) {
    const char *path = "mf_load.tmp";
    sc_memfile_t mf;
    remove(path);
    ASSERT_INT(SC_MEMFILE_OPEN_NOT_FOUND, sc_memfile_load(&mf, path));
    ASSERT(!sc_memfile_is_open(&mf));
    ASSERT_INT(SC_MEMFILE_OPEN_NOT_FOUND, sc_memfile_map(&mf, path));
    ASSERT_INT(SC_MEMFILE_OPEN_NOT_FOUND, sc_memfile_open(&mf, path, "rb", SC_MEMFILE_CLASSIC));
    ASSERT_STR("(no file)", content(path));
    ASSERT_INT(0, sc_test_write_file(path, "here"));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_load(&mf, path));
    ASSERT(sc_memfile_is_open(&mf));
    ASSERT_INT(4, sc_memfile_size(&mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT(!sc_memfile_is_open(&mf) && !sc_memfile_is_open(NULL));
    ASSERT_INT(SC_MEMFILE_OPEN_INVALID_ARGUMENT, sc_memfile_load(&mf, ""));
    ASSERT_INT(SC_MEMFILE_OPEN_INVALID_ARGUMENT, sc_memfile_load(NULL, path));
    remove(path);
    PASS();
}
TEST(memfile_create_and_save_as) {
    const char *path = "mf_save_as.tmp";
    sc_memfile_t mf;
    remove(path);
    sc_memfile_create(&mf);
    ASSERT(sc_memfile_is_open(&mf));
    ASSERT_INT(0, sc_memfile_save_as(&mf, path));           /* an empty file */
    ASSERT_STR("", content(path));
    ASSERT_INT(5, sc_memfile_printf(&mf, "a=%d\n", 42));
    ASSERT_INT(0, sc_memfile_save_as(&mf, path));
    ASSERT_STR("a=42\n", content(path));
    ASSERT_INT(4, sc_memfile_printf(&mf, "b=7\n"));          /* still open */
    ASSERT_STR("a=42\n", content(path));
    ASSERT_INT(0, sc_memfile_save_as(&mf, path));
    ASSERT_STR("a=42\nb=7\n", content(path));
    ASSERT_INT(-1, sc_memfile_save_as(&mf, "no-such-dir/x.tmp"));
    ASSERT_INT(-1, sc_memfile_save_as(&mf, NULL));
    ASSERT_INT(0, sc_memfile_flush(&mf));
    ASSERT_INT(0, sc_memfile_sync(&mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_INT(-1, sc_memfile_save_as(&mf, path));
    ASSERT_STR("a=42\nb=7\n", content(path));
    remove(path);
    PASS();
}
TEST(memfile_mapped_is_read_only) {
    const char *path = "mf_mapped.tmp";
    char buf[8] = { 0 };
    sc_memfile_t mf;
    ASSERT_INT(0, sc_test_write_file(path, "mapped"));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_map(&mf, path));
    ASSERT_INT(SC_MEMFILE_MAPPED, sc_memfile_mode(&mf));
    ASSERT_INT(6, sc_memfile_size(&mf));
    ASSERT(memcmp(sc_memfile_data(&mf), "mapped", 6) == 0);
    ASSERT_INT(0, sc_memfile_seek(&mf, 2, SEEK_SET));
    ASSERT_INT(4, sc_memfile_read(buf, 1, 6, &mf));
    ASSERT_STR("pped", buf);
    ASSERT_INT(0, sc_memfile_write("x", 1, 1, &mf));
    ASSERT_INT(-1, sc_memfile_truncate(&mf, 1));
    ASSERT_INT(-1, sc_memfile_printf(&mf, "x"));
    ASSERT_INT(0, sc_memfile_reserve(&mf, 100));

    /* Replacing the file leaves the mapping alone. */
    ASSERT_INT(0, sc_file_save(path, "new", 3));
    ASSERT_STR("new", content(path));
    ASSERT(memcmp(sc_memfile_data(&mf), "mapped", 6) == 0);
    ASSERT_INT(0, sc_memfile_save_as(&mf, path));
    ASSERT_STR("mapped", content(path));
    ASSERT_INT(0, sc_memfile_close(&mf));

    ASSERT_INT(0, sc_test_write_file(path, ""));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_map(&mf, path));
    ASSERT_INT(0, sc_memfile_size(&mf));
    ASSERT_INT(0, sc_memfile_read(buf, 1, 1, &mf));
    sc_memfile_discard(&mf);
    remove(path);
    PASS();
}
TEST(memfile_truncate_in_every_mode) {
    const char *path = "mf_truncate.tmp";
    static const sc_memfile_mode_t modes[] = {
        SC_MEMFILE_CLASSIC, SC_MEMFILE_MEMORY_WRITEBACK, SC_MEMFILE_MEMORY_WRITETHRU };
    for (int i = 0; i < 3; i++) {
        sc_memfile_t mf;
        char buf[16] = { 0 };
        uint64_t size;
        ASSERT_INT(0, sc_test_write_file(path, "0123456789"));
        ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, NULL, modes[i]));
        ASSERT_INT(2, sc_memfile_read(buf, 1, 2, &mf));
        ASSERT_INT(0, sc_memfile_truncate(&mf, 4));
        ASSERT_INT(4, sc_memfile_size(&mf));
        ASSERT_INT(2, sc_memfile_tell(&mf));
        ASSERT_INT(2, sc_memfile_read(buf, 1, 10, &mf));
        ASSERT(memcmp(buf, "23", 2) == 0);
        ASSERT_INT(0, sc_memfile_truncate(&mf, 6));
        ASSERT_INT(6, sc_memfile_size(&mf));
        ASSERT_INT(0, sc_memfile_seek(&mf, 0, SEEK_SET));
        ASSERT_INT(6, sc_memfile_read(buf, 1, 10, &mf));
        ASSERT(memcmp(buf, "0123\0\0", 6) == 0);
        ASSERT_INT(0, sc_memfile_sync(&mf));
        ASSERT_INT(0, sc_memfile_close(&mf));
        ASSERT_INT(0, sc_file_size(path, &size));
        ASSERT_INT(6, size);
    }
    remove(path);
    PASS();
}
TEST(memfile_gets_and_printf_in_every_mode) {
    const char *path = "mf_lines.tmp";
    for (int i = 0; i < 2; i++) {
        sc_memfile_t mf;
        char line[8];
        remove(path);
        ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, "wb+",
                       i ? SC_MEMFILE_CLASSIC : SC_MEMFILE_MEMORY_VOLATILE));
        ASSERT_INT(17, sc_memfile_printf(&mf, "one\n\n%s", "long line, x"));
        ASSERT_INT(0, sc_memfile_printf(&mf, "%s", ""));
        ASSERT_INT(0, sc_memfile_seek(&mf, 0, SEEK_SET));
        ASSERT_STR("one\n", sc_memfile_gets(line, sizeof line, &mf));
        ASSERT_STR("\n", sc_memfile_gets(line, sizeof line, &mf));
        ASSERT_STR("long li", sc_memfile_gets(line, sizeof line, &mf));
        ASSERT_STR("ne, x", sc_memfile_gets(line, sizeof line, &mf));
        ASSERT(sc_memfile_gets(line, sizeof line, &mf) == NULL);
        ASSERT(sc_memfile_gets(NULL, 8, &mf) == NULL);
        sc_memfile_discard(&mf);
    }
    remove(path);
    PASS();
}
TEST(memfile_sync_an_append_only_file) {
    const char *path = "mf_append.tmp";
    sc_memfile_t mf;
    remove(path);
    for (int i = 0; i < 2; i++) {
        ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, path, i ? "ab" : "wb", SC_MEMFILE_CLASSIC));
        ASSERT_INT(4, sc_memfile_write(i ? "two;" : "one;", 1, 4, &mf));
        int synced = sc_memfile_sync(&mf);
        const char *seen = content(path);
        ASSERT_INT(0, sc_memfile_close(&mf));
        ASSERT_INT(0, synced);
        ASSERT_STR(i ? "one;two;" : "one;", seen);
    }
    ASSERT_INT(-1, sc_memfile_sync(&mf));
    remove(path);
    PASS();
}
TEST(memfile_reserve_prevents_running_out) {
    sc_memfile_t mf;
    char block[100];
    memset(block, 'x', sizeof block);
    sc_memfile_create(&mf);
    ASSERT_INT(0, sc_memfile_reserve(&mf, 1000));
    sc_test_fail_alloc(0);
    for (int i = 0; i < 10; i++) ASSERT_INT(100, sc_memfile_write(block, 1, 100, &mf));
    ASSERT(!sc_test_alloc_failed());
    sc_test_fail_alloc(-1);
    ASSERT_INT(1000, sc_memfile_size(&mf));
    sc_memfile_discard(&mf);
    PASS();
}
#ifndef _WIN32
TEST(memfile_save_keeps_links_and_permissions) {
    struct stat st;
    sc_memfile_t mf;
    remove("mf_link.tmp");
    ASSERT_INT(0, sc_test_write_file("mf_target.tmp", "old"));
    ASSERT_INT(0, chmod("mf_target.tmp", 0600));
    ASSERT_INT(0, symlink("mf_target.tmp", "mf_link.tmp"));
    ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&mf, "mf_link.tmp", NULL, SC_MEMFILE_MEMORY_WRITEBACK));
    ASSERT_INT(3, sc_memfile_write("new", 1, 3, &mf));
    ASSERT_INT(0, sc_memfile_close(&mf));
    ASSERT_STR("new", content("mf_target.tmp"));
    ASSERT_INT(0, lstat("mf_link.tmp", &st));
    ASSERT(S_ISLNK(st.st_mode));
    ASSERT_INT(0, stat("mf_target.tmp", &st));
    ASSERT_INT(0600, st.st_mode & 0777);
    remove("mf_link.tmp");
    remove("mf_target.tmp");
    PASS();
}
#endif
void memfile_suite(void) {
    RUN_TEST(memfile_volatile_discards_changes);
    RUN_TEST(memfile_writeback_saves_on_flush_and_close);
    RUN_TEST(memfile_writeback_creates_a_new_file);
    RUN_TEST(memfile_failed_save_keeps_the_data);
    RUN_TEST(memfile_writethru_writes_immediately);
    RUN_TEST(memfile_classic_round_trip);
    RUN_TEST(memfile_classic_creates_only_missing_files);
    RUN_TEST(memfile_failed_open_never_destroys_the_file);
    RUN_TEST(memfile_directory_is_not_an_empty_file);
    RUN_TEST(memfile_seek_and_sparse_write);
    RUN_TEST(memfile_writes_its_own_data);
    RUN_TEST(memfile_size_overflow);
    RUN_TEST(memfile_invalid_arguments);
    RUN_TEST(memfile_survives_any_failed_allocation);
    RUN_TEST(memfile_load_needs_an_existing_file);
    RUN_TEST(memfile_create_and_save_as);
    RUN_TEST(memfile_mapped_is_read_only);
    RUN_TEST(memfile_truncate_in_every_mode);
    RUN_TEST(memfile_gets_and_printf_in_every_mode);
    RUN_TEST(memfile_sync_an_append_only_file);
    RUN_TEST(memfile_reserve_prevents_running_out);
#ifndef _WIN32
    RUN_TEST(memfile_save_keeps_links_and_permissions);
#endif
}
