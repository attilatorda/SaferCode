#include "sc_test.h"
#include "sc_signal.h"

SC_SIGNAL_DEFINE(clicked, int x, int y);
SC_SIGNAL_DEFINE(closed);
SC_SIGNAL_DEFINE_N(tiny, 2, const char *what);
SC_SIGNAL_DEFINE_N(single, 1);

static char calls[200];
static clicked_t on_click;
static int       self_id, other_id;

static void add(void *user, int x, int y)  { *(int*)user += x * 10 + y; }
static void name(void *user, int x, int y) { (void)x; (void)y; strcat(calls, user); }
static void leave(void *user, int x, int y) {
    (void)x; (void)y;
    strcat(calls, user);
    clicked_disconnect(&on_click, self_id);
    clicked_disconnect(&on_click, other_id);
}
static void join(void *user, int x, int y) {
    (void)x; (void)y;
    strcat(calls, user);
    (void)clicked_connect(&on_click, name, "n");
}
static void again(void *user, int x, int y) {
    strcat(calls, user);
    if (x > 0) SC_SIGNAL_EMIT(&on_click, x - 1, y);
}

static void reset(void) { memset(&on_click, 0, sizeof on_click); calls[0] = '\0'; }

TEST(signal_connect_and_emit) {
    int a = 0, b = 0;
    reset();
    SC_SIGNAL_EMIT(&on_click, 1, 2);
    int first = clicked_connect(&on_click, add, &a), second = clicked_connect(&on_click, add, &b);
    ASSERT(first > 0 && second > 0 && first != second);
    SC_SIGNAL_EMIT(&on_click, 1, 2);
    ASSERT_INT(0, clicked_disconnect(&on_click, first));
    ASSERT_INT(-1, clicked_disconnect(&on_click, first));
    ASSERT_INT(-1, clicked_connect(&on_click, NULL, NULL));
    SC_SIGNAL_EMIT(&on_click, 3, 4);
    ASSERT_INT(12, a);
    ASSERT_INT(46, b);
    ASSERT_INT(1, clicked_count(&on_click));
    ASSERT_INT(1, clicked_disconnect_user(&on_click, &b));
    ASSERT_INT(0, clicked_count(&on_click));
    PASS();
}
TEST(signal_limits) {
    int n = 0;
    reset();
    for (int i = 0; i < SC_SIGNAL_SLOTS; i++) ASSERT(clicked_connect(&on_click, add, &n) > 0);
    ASSERT_INT(-1, clicked_connect(&on_click, add, &n));
    ASSERT_INT(0, clicked_disconnect(&on_click, 3));
    int id = clicked_connect(&on_click, add, &n);
    ASSERT_INT(SC_SIGNAL_SLOTS + 1, id);                 /* numbers are not used twice */
    PASS();
}
TEST(signal_disconnect_while_emitting) {
    reset();
    (void)clicked_connect(&on_click, name, "1");
    self_id  = clicked_connect(&on_click, leave, "2");
    other_id = clicked_connect(&on_click, name, "3");
    (void)clicked_connect(&on_click, name, "4");
    SC_SIGNAL_EMIT(&on_click, 0, 0);
    ASSERT_STR("124", calls);                            /* 3 is not called any more */
    SC_SIGNAL_EMIT(&on_click, 0, 0);
    ASSERT_STR("12414", calls);
    ASSERT_INT(2, clicked_count(&on_click));
    PASS();
}
TEST(signal_connect_while_emitting) {
    reset();
    (void)clicked_connect(&on_click, join, "j");
    SC_SIGNAL_EMIT(&on_click, 0, 0);
    ASSERT_STR("j", calls);
    SC_SIGNAL_EMIT(&on_click, 0, 0);
    ASSERT_STR("jjn", calls);
    PASS();
}
TEST(signal_emit_while_emitting) {
    reset();
    (void)clicked_connect(&on_click, again, "a");
    self_id  = clicked_connect(&on_click, leave, "l");
    other_id = clicked_connect(&on_click, name, "x");
    (void)clicked_connect(&on_click, name, "e");
    SC_SIGNAL_EMIT(&on_click, 2, 0);
    ASSERT_STR("aaaleee", calls);
    ASSERT_INT(0, on_click.emitting);
    ASSERT_INT(2, on_click.count);
    PASS();
}
static void count_closed(void *user)              { ++*(int*)user; }
static void copy(void *user, const char *what)    { strcpy(user, what); }
TEST(signal_other_arguments) {
    closed_t on_close = { 0 };
    tiny_t   on_tiny  = { 0 };
    single_t only     = { 0 };
    int n = 0;
    char text[8] = "";
    ASSERT(closed_connect(&on_close, count_closed, &n) > 0);
    SC_SIGNAL_EMIT(&on_close);
    ASSERT_INT(1, n);
    ASSERT(tiny_connect(&on_tiny, copy, text) > 0);
    ASSERT(tiny_connect(&on_tiny, copy, text) > 0);
    ASSERT_INT(-1, tiny_connect(&on_tiny, copy, text));
    SC_SIGNAL_EMIT(&on_tiny, "hi");
    ASSERT_STR("hi", text);
    ASSERT(single_connect(&only, count_closed, &n) > 0);
    ASSERT_INT(-1, single_connect(&only, count_closed, &n));
    PASS();
}

void signal_suite(void);
void signal_suite(void) {
    RUN_TEST(signal_connect_and_emit);
    RUN_TEST(signal_limits);
    RUN_TEST(signal_disconnect_while_emitting);
    RUN_TEST(signal_connect_while_emitting);
    RUN_TEST(signal_emit_while_emitting);
    RUN_TEST(signal_other_arguments);
}
