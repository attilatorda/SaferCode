#include "sc_test.h"
#define SC_LOG_SYSLOG_PATH "syslog.tmp"
#include "sc_log.h"
#include "sc_test_net.h"
#include "sc_thread.h"

/* These belong to <syslog.h>. */
#if defined(LOG_DEBUG) || defined(LOG_INFO) || defined(LOG_ERR)
#  error "sc_log.h must not define names that begin with LOG_"
#endif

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
        ASSERT_INT(replies[i][0] == '\0', _sc_log_unreachable(&_sc_logger.main));
        sc_log_close();
        sc_test_server_finish(&server);
        ASSERT_CONTAINS(server.received, "POST / HTTP/1.1\r\n");
        ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
        ASSERT_CONTAINS(text, "refused");
    }
    remove(path);
    PASS();
}
/* Every message used to wait for a server that is not there. */
TEST(log_http_does_not_try_again_at_once) {
    const char *path = "log_http_rest.tmp";
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_HTTP, SC_LOG_INFO, local(sc_test_closed_port(), "")));
    ASSERT_INT(0, sc_log_set_fallback(SC_LOG_FILE, path));
    ASSERT(!_sc_log_unreachable(&_sc_logger.main));
    sc_log_message(SC_LOG_INFO, "first");
    ASSERT(_sc_log_unreachable(&_sc_logger.main));
    uint64_t start = _sc_clock_ms();
    for (int i = 0; i < 100; i++) sc_log_message(SC_LOG_INFO, "number %d", i);
    ASSERT(_sc_clock_ms() - start < 100 * SC_LOG_TIMEOUT_MS / 2);
    _sc_logger.main.failed_at -= SC_LOG_RETRY_SECONDS;
    ASSERT(!_sc_log_unreachable(&_sc_logger.main));              /* later it tries again */
    sc_log_close();
    ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "first"); ASSERT_CONTAINS(text, "number 1");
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
    ASSERT_INT(29 + 1023 + 1, n);
    ASSERT_INT('\n', text[n - 1]);
    remove(path);
    PASS();
}

/* ---- JSON ---- */
TEST(log_json_lines) {
    const char *path = "log_json.tmp";
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_DEBUG, path));
    sc_log_set_format(SC_LOG_JSON);
    sc_log_message(SC_LOG_WARN, "a \"quote\", a \\, a\nb\tc\r\x01\x7f");
    sc_log_message(SC_LOG_INFO, "Z\xC3\xBCrich \xFF!");
    sc_log_set_format(SC_LOG_TEXT);
    sc_log_message(SC_LOG_INFO, "plain");
    sc_log_close();
    ASSERT(sc_test_read_file(path, text, sizeof text) > 0);
    ASSERT_INT(0, strncmp(text, "{\"time\":\"20", 11));
    ASSERT_INT('T', text[19]);
    ASSERT_CONTAINS(text, "Z\",\"level\":\"WARN\",\"message\":\"a \\\"quote\\\", a \\\\, a\\nb\\tc\\r\\u0001\\u007f\"}\n{");
    ASSERT_CONTAINS(text, "\"level\":\"INFO\",\"message\":\"Z\xC3\xBCrich \xEF\xBF\xBD!\"}\n[");
    ASSERT_CONTAINS(text, "] [INFO] plain\n");
    remove(path);
    PASS();
}
TEST(log_json_long_and_out_of_memory) {
    const char *path = "log_json2.tmp";
    static char big[901];
    memset(big, 1, sizeof big - 1);                    /* six bytes each */
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_DEBUG, path));
    sc_log_set_format(SC_LOG_JSON);
    sc_log_message(SC_LOG_INFO, "%s", big);
    sc_test_fail_alloc(0);
    sc_log_message(SC_LOG_INFO, "%s", big);
    ASSERT(sc_test_alloc_failed());
    sc_log_close();
    size_t n = (size_t)sc_test_read_file(path, text, sizeof text);
    const char *second = strchr(text, '\n');
    ASSERT(second != NULL);
    ASSERT((size_t)(second - text) > 900 * 6);
    size_t rest = n - (size_t)(second + 1 - text);
    ASSERT(rest > 900 && rest <= 1024);                /* cut, but still JSON */
    ASSERT_STR("\\u0001\"}\n", text + n - 9);
    remove(path);
    PASS();
}

/* ---- rotation ---- */
static int exists(const char *path) { FILE *f = fopen(path, "rb"); if (f) (void)fclose(f); return f != NULL; }
TEST(log_rotation) {
    static const char *const files[] = { "log_rot.tmp", "log_rot.tmp.1", "log_rot.tmp.2", "log_rot.tmp.3" };
    for (int i = 0; i < 4; i++) remove(files[i]);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, files[0]));
    sc_log_set_rotation(100, 2);                       /* a line has 35 bytes: two fit */
    for (int i = 0; i < 9; i++) sc_log_message(SC_LOG_INFO, "%d", i);
    ASSERT(sc_test_read_file(files[0], text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "[INFO] 8\n");
    ASSERT(sc_test_read_file(files[1], text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "[INFO] 5\n");
    ASSERT(strstr(text, "[INFO] 2\n") == NULL);
    ASSERT(sc_test_read_file(files[2], text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "[INFO] 0\n");
    /* a line that is too long gets a file of its own */
    sc_log_message(SC_LOG_INFO, "%0120d", 1);
    sc_log_message(SC_LOG_INFO, "after");
    ASSERT(!exists(files[3]));
    sc_log_close();
    /* the size of an existing file counts */
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, files[0]));
    sc_log_set_rotation(50, 0);
    sc_log_message(SC_LOG_INFO, "fresh start");
    sc_log_close();
    ASSERT(sc_test_read_file(files[0], text, sizeof text) > 0);
    ASSERT(strstr(text, "after") == NULL);
    ASSERT_CONTAINS(text, "fresh start");
    for (int i = 0; i < 4; i++) remove(files[i]);
    PASS();
}

/* ---- syslog ---- */
TEST(log_syslog_over_udp) {
    _sc_socket_t s;
    int port = 0, year = 0;
    static char big[10001];
    ASSERT_INT(0, sc_test_udp_open(&s, &port));
    ASSERT_INT(0, sc_log_init(SC_LOG_SYSLOG, SC_LOG_DEBUG, local(port, "")));
    sc_log_set_name("my app\x01");
    sc_log_set_format(SC_LOG_JSON);                    /* no effect here */
    sc_log_message(SC_LOG_ERROR, "disk %d%% full", 99);
    ASSERT(sc_test_udp_receive(s, text, sizeof text) > 0);
    ASSERT_INT(1, sscanf(text, "<11>1 %d-", &year));
    ASSERT(year >= 2026);
    ASSERT(strstr(text, " - my_app_") == NULL);        /* it knows the host name */
    ASSERT_CONTAINS(text, " my_app_ ");
    ASSERT_STR(" - - disk 99% full", strstr(text, " - - "));
    static const char *const priority[] = { "<15>", "<14>", "<12>", "<11>" };
    for (int level = 0; level < 4; level++) {
        sc_log_message((sc_log_level_t)level, "x");
        ASSERT(sc_test_udp_receive(s, text, sizeof text) > 0);
        ASSERT_INT(0, strncmp(text, priority[level], 4));
    }
    memset(big, 'y', sizeof big - 1);
    sc_log_message(SC_LOG_INFO, "%s", big);            /* cut to what a packet can hold */
    static char packet[12000];
    int n = sc_test_udp_receive(s, packet, sizeof packet);
    ASSERT(n > 8000 && n < 8512);
    sc_log_close();
    sc_test_udp_close(s);
    ASSERT_INT(-1, sc_log_init(SC_LOG_SYSLOG, SC_LOG_INFO, "no port"));
    ASSERT_INT(-1, sc_log_init(SC_LOG_SYSLOG, SC_LOG_INFO, ""));
    PASS();
}
TEST(log_syslog_of_this_computer) {
#ifdef _WIN32
    ASSERT_INT(-1, sc_log_init(SC_LOG_SYSLOG, SC_LOG_INFO, NULL));
#else
    struct sockaddr_un addr;
    remove("syslog.tmp");
    remove("syslog_fallback.tmp");
    ASSERT_INT(0, sc_log_init(SC_LOG_SYSLOG, SC_LOG_INFO, NULL));
    ASSERT_INT(0, sc_log_set_fallback(SC_LOG_FILE, "syslog_fallback.tmp"));
    sc_log_message(SC_LOG_INFO, "nobody listens");
    sc_log_close();
    ASSERT(sc_test_read_file("syslog_fallback.tmp", text, sizeof text) > 0);
    ASSERT_CONTAINS(text, "nobody listens");
    remove("syslog_fallback.tmp");

    int s = socket(AF_UNIX, SOCK_DGRAM, 0);
    ASSERT(s >= 0);
    _sc_socket_configure(s);
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, "syslog.tmp", 11);
    ASSERT_INT(0, bind(s, (struct sockaddr*)&addr, sizeof addr));
    ASSERT_INT(0, sc_log_init(SC_LOG_SYSLOG, SC_LOG_INFO, NULL));
    sc_log_set_name("app");
    sc_log_message(SC_LOG_WARN, "hello");
    ASSERT(sc_test_udp_receive(s, text, sizeof text) > 0);
    sc_log_close();
    (void)close(s);
    remove("syslog.tmp");
    /* <12>Jan  1 12:00:00 app[123]: hello */
    ASSERT_INT(0, strncmp(text, "<12>", 4));
    ASSERT_INT(':', text[13]);
    ASSERT_INT(0, strncmp(text + 19, " app[", 5));
    ASSERT_STR("]: hello", strstr(text, "]:"));
#endif
    PASS();
}

/* ---- the background thread ---- */
static size_t count_lines(const char *path, const char *part) {
    static char line[2048];
    size_t n = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) n += strstr(line, part) != NULL;
    (void)fclose(f);
    return n;
}
static int log_many(void *arg) {
    for (int i = 0; i < 500; i++) sc_log_message(SC_LOG_INFO, "thread %d message %03d.", *(int*)arg, i);
    return 0;
}
TEST(log_async_keeps_everything_in_order) {
    const char *path = "log_async.tmp";
    sc_thread_t t[3];
    int id[3] = { 0, 1, 2 }, next[3] = { 0, 0, 0 }, wrong = 0;
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    ASSERT_INT(-1, sc_log_start_async(0, SC_LOG_WAIT));
    ASSERT_INT(0, sc_log_start_async(8, SC_LOG_WAIT));
    ASSERT_INT(-1, sc_log_start_async(8, SC_LOG_WAIT));
    for (int i = 0; i < 3; i++) ASSERT_INT(0, sc_thread_start(&t[i], log_many, &id[i]));
    for (int i = 0; i < 3; i++) ASSERT_INT(0, sc_thread_join(&t[i], NULL));
    sc_log_message(SC_LOG_INFO, "%01500d", 1);
    sc_log_flush();
    ASSERT_INT(1501, count_lines(path, "[INFO]"));
    sc_log_close();
    FILE *f = fopen(path, "rb");
    ASSERT(f != NULL);
    for (char line[2048]; fgets(line, sizeof line, f); ) {
        int who, n;
        const char *at = strstr(line, "thread ");
        if (!at) continue;
        if (sscanf(at, "thread %d message %d.", &who, &n) != 2 || n != next[who]++) wrong++;
    }
    (void)fclose(f);
    ASSERT_INT(0, wrong);
    remove(path);
    PASS();
}
TEST(log_async_drops_and_tells) {
    const char *path = "log_drop.tmp";
    remove(path);
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    ASSERT_INT(0, sc_log_start_async(4, SC_LOG_DROP));
    _sc_mutex_lock(&_sc_logger.queue_lock);            /* the writer pretends to be busy */
    _sc_logger.waiting += 4;
    _sc_mutex_unlock(&_sc_logger.queue_lock);
    for (int i = 0; i < 3; i++) sc_log_message(SC_LOG_INFO, "lost");
    _sc_mutex_lock(&_sc_logger.queue_lock);
    _sc_logger.waiting -= 4;
    _sc_mutex_unlock(&_sc_logger.queue_lock);
    sc_log_message(SC_LOG_INFO, "kept");
    sc_log_close();
    ASSERT_INT(0, count_lines(path, "lost"));
    ASSERT_INT(1, count_lines(path, "kept"));
    ASSERT(count_lines(path, "[WARN]") >= 1);
    ASSERT_INT(count_lines(path, "[WARN]"), count_lines(path, "log messages were dropped"));
    remove(path);
    PASS();
}
TEST(log_async_out_of_memory) {
    const char *path = "log_async2.tmp";
    remove(path);
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_log_start_async(4, SC_LOG_WAIT));
    ASSERT_INT(0, sc_log_init(SC_LOG_FILE, SC_LOG_INFO, path));
    ASSERT_INT(0, sc_log_start_async(4, SC_LOG_WAIT));
    sc_log_message(SC_LOG_INFO, "first");
    sc_log_flush();
    sc_test_fail_alloc(0);
    sc_log_message(SC_LOG_INFO, "second");             /* written directly */
    ASSERT(sc_test_alloc_failed());
    ASSERT_INT(1, count_lines(path, "second"));
    sc_log_stop_async();
    sc_log_stop_async();
    sc_log_message(SC_LOG_INFO, "third");
    ASSERT_INT(3, count_lines(path, "[INFO]"));
    sc_log_close();
    remove(path);
    PASS();
}
TEST(log_to_standard_error) {
    remove("log_stdout.tmp");
    ASSERT_INT(0, sc_test_run_child("log_stderr", text, sizeof text));
    ASSERT_CONTAINS(text, "[ERROR] a problem");
    ASSERT(strstr(text, "a result") == NULL);
    ASSERT_INT(1, count_lines("log_stdout.tmp", "a result"));
    ASSERT_INT(0, count_lines("log_stdout.tmp", "a problem"));
    remove("log_stdout.tmp");
    PASS();
}
TEST(log_async_is_written_at_exit) {
    remove("log_exit.tmp");
    ASSERT_INT(0, sc_test_run_child("log_async_exit", text, sizeof text));
    ASSERT_INT(50, count_lines("log_exit.tmp", "on the way out"));
    remove("log_exit.tmp");
    PASS();
}
void log_suite(void) {
    RUN_TEST(log_file_format_and_levels);
    RUN_TEST(log_long_messages_are_complete);
    RUN_TEST(log_state_is_shared_between_files);
    RUN_TEST(log_console_and_reuse_after_close);
    RUN_TEST(log_to_standard_error);
    RUN_TEST(log_rejects_bad_parameters);
    RUN_TEST(log_failed_init_keeps_the_old_target);
    RUN_TEST(log_address_parsing);
    RUN_TEST(log_network_delivers);
    RUN_TEST(log_unreachable_network_uses_the_file_fallback);
    RUN_TEST(log_network_fallback_connects);
    RUN_TEST(log_http_posts_the_message);
    RUN_TEST(log_http_errors_use_the_fallback);
    RUN_TEST(log_http_does_not_try_again_at_once);
    RUN_TEST(log_threads_do_not_mix_lines);
    RUN_TEST(log_out_of_memory_cuts_the_message);
    RUN_TEST(log_json_lines);
    RUN_TEST(log_json_long_and_out_of_memory);
    RUN_TEST(log_rotation);
    RUN_TEST(log_syslog_over_udp);
    RUN_TEST(log_syslog_of_this_computer);
    RUN_TEST(log_async_keeps_everything_in_order);
    RUN_TEST(log_async_drops_and_tells);
    RUN_TEST(log_async_out_of_memory);
    RUN_TEST(log_async_is_written_at_exit);
}
