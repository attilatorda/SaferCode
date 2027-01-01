#include "sc_test.h"
#include "sc_log.h"
#include "sc_test_net.h"

static char text[8192];
static char address[64];
static const char *local(int port, const char *path) {
    (void)snprintf(address, sizeof address, "127.0.0.1:%d%s", port, path);
    return address;
}

TEST(log_file_format_and_levels) {
    const char *path = "log_file.tmp";
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    sc_log_message(SC_LOG_DEBUG, "hidden");
    sc_log_message(SC_LOG_INFO, "value=%d", 7);
    sc_log_message(SC_LOG_ERROR, "last");
    sc_log_close();
    ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
    ASSERT(strstr(text, "hidden") == NULL);
    ASSERT_INT('[', text[0]);
    ASSERT_CONTAINS(text, "] [INFO] value=7\n");
    ASSERT_CONTAINS(text, "] [ERROR] last\n");
    remove(path);
    PASS();
}
TEST(log_long_messages_are_complete) {
    const char *path = "log_long.tmp";
    static char big[5001];
    remove(path);
    memset(big, 'x', sizeof big - 1);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    /* sizes around the 1024-byte buffer, then a big one */
    size_t total = 0;
    for (int n = 980; n <= 1010; n++) { sc_log_message(SC_LOG_INFO, "%.*s", n, big); }
    sc_log_message(SC_LOG_INFO, "%s", big);
    sc_log_close();
    FILE *f = fopen(path, "rb");
    ASSERT(f != NULL);
    int lines = 0, c;
    while ((c = fgetc(f)) != EOF) { total += c == 'x'; lines += c == '\n'; }
    (void)fclose(f);
    remove(path);
    ASSERT_INT(32, lines);
    ASSERT_INT(5000 + (980 + 1010) * 31 / 2, total);
    PASS();
}
TEST(log_state_is_shared_between_files) {
    const char *path = "log_shared.tmp";
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    helper_log("from the other file");
    sc_log_close();
    ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "from the other file");
    remove(path);
    PASS();
}
TEST(log_console_and_reuse_after_close) {
    ASSERT_INT(0, sc_log_init(SC_LOG_CONSOLE, SC_LOG_DEBUG, NULL));
    sc_log_message(SC_LOG_DEBUG, "console message");
    sc_log_close();
    sc_log_close();
    sc_log_message(SC_LOG_INFO, "console again");
    sc_log_message((sc_log_level_t)77, "unknown level");
    ASSERT_STR("UNKNOWN", sc_log_level_name((sc_log_level_t)-1));
    PASS();
}
TEST(log_rejects_bad_parameters) {
    static char too_long[600];
    memset(too_long, 'a', sizeof too_long - 1);
    ASSERT_INT(-1, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, NULL));
    ASSERT_INT(-1, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, ""));
    ASSERT_INT(-1, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, too_long));
    ASSERT_INT(-1, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, "no_such_dir/x.log"));
    ASSERT_INT(-1, sc_log_init((sc_log_target_t)42, SC_LOG_INFO, "x"));
    static const char *const bad[] = { "host", "host:", ":80", "host:0", "host:65536", "host:8a",
                                       "host:123456", "bad host:80", "host:80\r\n" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        ASSERT_INT(-1, sc_log_init(SC_LOG_NETWORK, SC_LOG_INFO, bad[i]));
        ASSERT_INT(-1, sc_log_init(SC_LOG_HTTP, SC_LOG_INFO, bad[i]));
        ASSERT_INT(-1, sc_log_set_fallback(SC_LOG_NETWORK, bad[i]));
    }
    ASSERT_INT(-1, sc_log_init(SC_LOG_HTTP, SC_LOG_INFO, "host:80/a\r\nX-Evil: 1"));
    PASS();
}
TEST(log_failed_init_keeps_the_old_target) {
    const char *path = "log_keep.tmp";
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    ASSERT_INT(-1, sc_log_change(SC_LOG_FILE, SC_LOG_INFO, "no_such_dir/x.log"));
    sc_log_message(SC_LOG_INFO, "still here");
    sc_log_close();
    ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "still here");
    remove(path);
    PASS();
}
TEST(log_address_parsing) {
    char host[32], port[6];
    ASSERT_INT(0, _sc_log_split_address("[::1]:8080", 10, host, sizeof host, port));
    ASSERT_STR("::1", host);
    ASSERT_STR("8080", port);
    ASSERT_INT(0, _sc_log_split_address("example.org:80", 14, host, sizeof host, port));
    ASSERT_STR("example.org", host);
    ASSERT_INT(-1, _sc_log_split_address("a-name-longer-than-the-buffer-allows:80", 39, host, sizeof host, port));
    PASS();
}
TEST(log_network_delivers) {
    sc_test_server_t server;
    ASSERT_INT(0, sc_test_server_start(&server, NULL));
    ASSERT_INT(0, sc_log_init(SC_LOG_NETWORK, SC_LOG_INFO, local(server.port, "")));
    sc_log_message(SC_LOG_INFO, "first");
    sc_log_message(SC_LOG_INFO, "second");
    sc_log_close();
    sc_test_server_finish(&server);
    ASSERT_CONTAINS(server.received, "[INFO] first\n");
    ASSERT_CONTAINS(server.received, "[INFO] second\n");
    PASS();
}
TEST(log_unreachable_network_uses_the_file_fallback) {
    const char *path = "log_fallback.tmp";
    remove(path);
    int port = sc_test_closed_port();
    ASSERT_INT(0, sc_log_init(SC_LOG_NETWORK, SC_LOG_DEBUG, local(port, "")));
    ASSERT_INT(0, sc_log_set_fallback(SC_LOG_FILE, path));
    sc_log_message(SC_LOG_ERROR, "one");
    sc_log_message(SC_LOG_ERROR, "two");
    sc_log_clear_fallback();
    sc_log_message(SC_LOG_ERROR, "three");
    sc_log_close();
    ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "one");
    ASSERT_CONTAINS(text, "two");
    ASSERT(strstr(text, "three") == NULL);
    remove(path);
    PASS();
}
/* A network fallback never had a connection of its own before. */
TEST(log_network_fallback_connects) {
    sc_test_server_t server;
    int closed = sc_test_closed_port();
    ASSERT_INT(0, sc_test_server_start(&server, NULL));
    ASSERT_INT(0, sc_log_init(SC_LOG_NETWORK, SC_LOG_INFO, local(closed, "")));
    ASSERT_INT(0, sc_log_set_fallback(SC_LOG_NETWORK, local(server.port, "")));
    sc_log_message(SC_LOG_WARN, "rescued");
    sc_log_close();
    sc_test_server_finish(&server);
    ASSERT_CONTAINS(server.received, "[WARN] rescued\n");
    PASS();
}
TEST(log_http_posts_the_message) {
    sc_test_server_t server;
    const char *path = "log_http_ok.tmp";
    remove(path);
    ASSERT_INT(0, sc_test_server_start(&server, "HTTP/1.1 204 No Content\r\n\r\n"));
    ASSERT_INT(0, sc_log_init(SC_LOG_HTTP, SC_LOG_INFO, local(server.port, "/logs/app")));
    ASSERT_INT(0, sc_log_set_fallback(SC_LOG_FILE, path));
    sc_log_message(SC_LOG_INFO, "over http");
    sc_log_close();
    sc_test_server_finish(&server);
    ASSERT_CONTAINS(server.received, "POST /logs/app HTTP/1.1\r\n");
    ASSERT_CONTAINS(server.received, "Host: 127.0.0.1:");
    ASSERT_CONTAINS(server.received, "[INFO] over http\n");
    ASSERT_INT(0, sc_test_read_file(path, text, sizeof text));   /* fallback unused */
    remove(path);
    PASS();
}
TEST(log_http_errors_use_the_fallback) {
    static const char *const replies[] = { "HTTP/1.1 500 Internal Server Error\r\n\r\n", "nonsense", "" };
    const char *path = "log_http_bad.tmp";
    for (size_t i = 0; i < sizeof replies / sizeof replies[0]; i++) {
        sc_test_server_t server;
        remove(path);
        ASSERT_INT(0, sc_test_server_start(&server, replies[i]));
        ASSERT_INT(0, sc_log_init(SC_LOG_HTTP, SC_LOG_INFO, local(server.port, "")));
        ASSERT_INT(0, sc_log_set_fallback(SC_LOG_FILE, path));
        sc_log_message(SC_LOG_INFO, "refused");
        sc_log_close();
        sc_test_server_finish(&server);
        ASSERT_CONTAINS(server.received, "POST / HTTP/1.1\r\n");
        ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
        ASSERT_CONTAINS(text, "refused");
    }
    remove(path);
    PASS();
}
static void write_lines(void *name) {
    for (int i = 0; i < 200; i++) sc_log_message(SC_LOG_INFO, "<%s>", (const char*)name);
}
TEST(log_threads_do_not_mix_lines) {
    const char *path = "log_threads.tmp";
    static char names[4][2] = { "a", "b", "c", "d" };
    _sc_os_thread_t t[4];
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    for (int i = 0; i < 4; i++) ASSERT_INT(0, _sc_thread_start(&t[i], write_lines, names[i]));
    for (int i = 0; i < 4; i++) _sc_thread_join(t[i]);
    sc_log_close();
    FILE *f = fopen(path, "r");
    ASSERT(f != NULL);
    int lines = 0, good = 0;
    while (fgets(text, sizeof text, f)) {
        size_t n = strlen(text);
        lines++;
        good += n > 12 && text[0] == '[' && strcmp(text + n - 2, ">\n") == 0 && text[n - 4] == '<';
    }
    (void)fclose(f);
    remove(path);
    ASSERT_INT(800, lines);
    ASSERT_INT(800, good);
    PASS();
}
TEST(log_out_of_memory_cuts_the_message) {
    const char *path = "log_oom.tmp";
    static char big[3000];
    memset(big, 'y', sizeof big - 1);
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    sc_test_fail_alloc(0);
    sc_log_message(SC_LOG_INFO, "%s", big);
    sc_log_close();
    long n = sc_test_read_file(path, text, sizeof text);
    ASSERT_INT(1023, n);
    ASSERT_INT('\n', text[n - 1]);
    remove(path);
    PASS();
}
TEST(log_old_names_still_work) {
    log_target_t target = LOG_CONSOLE;
    log_level_t  level  = LOG_INFO;
    ASSERT_INT(0, log_init(target, level, NULL));
    ASSERT_INT(0, log_set_fallback(LOG_CONSOLE, NULL));
    log_message(LOG_WARN, "old name");
    ASSERT_INT(0, log_change(LOG_CONSOLE, LOG_ERROR, NULL));
    log_clear_fallback();
    log_close();
    PASS();
}
void log_suite(void) {
    RUN_TEST(log_file_format_and_levels);
    RUN_TEST(log_long_messages_are_complete);
    RUN_TEST(log_state_is_shared_between_files);
    RUN_TEST(log_console_and_reuse_after_close);
    RUN_TEST(log_rejects_bad_parameters);
    RUN_TEST(log_failed_init_keeps_the_old_target);
    RUN_TEST(log_address_parsing);
    RUN_TEST(log_network_delivers);
    RUN_TEST(log_unreachable_network_uses_the_file_fallback);
    RUN_TEST(log_network_fallback_connects);
    RUN_TEST(log_http_posts_the_message);
    RUN_TEST(log_http_errors_use_the_fallback);
    RUN_TEST(log_threads_do_not_mix_lines);
    RUN_TEST(log_out_of_memory_cuts_the_message);
    RUN_TEST(log_old_names_still_work);
}
