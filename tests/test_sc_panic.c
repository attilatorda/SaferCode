#include "sc_test.h"
#include "sc_panic.h"

static int hook_calls;
static void count_hook(const char *msg) { (void)msg; hook_calls++; }

TEST(panic_has_a_default_handler) {
    ASSERT(sc_get_panic_handler() != NULL);
    PASS();
}
TEST(panic_calls_the_custom_handler) {
    sc_test_catch_panics();
    sc_panic("plain");
    ASSERT_STR("plain", sc_test_last_panic());
    SC_PANIC("macro");
    ASSERT_STR("macro", sc_test_last_panic());
    sc_panicf("%s %d", "formatted", 42);
    ASSERT_STR("formatted 42", sc_test_last_panic());
    sc_panic(NULL);
    ASSERT_STR("unknown error", sc_test_last_panic());
    ASSERT_INT(4, sc_test_panics());
    PASS();
}
TEST(panic_null_restores_the_default) {
    sc_panic_handler_t original = sc_get_panic_handler();
    sc_test_catch_panics();
    ASSERT(sc_get_panic_handler() != original);
    sc_set_panic_handler(NULL);
    ASSERT(sc_get_panic_handler() == original);
    PASS();
}
TEST(panic_handler_is_shared_between_files) {
    sc_test_catch_panics();
    helper_panic("from the other file");
    ASSERT_STR("from the other file", sc_test_last_panic());
    PASS();
}
TEST(panic_custom_handler_bypasses_the_hook) {
    hook_calls = 0;
    sc_set_panic_log_hook(count_hook);
    ASSERT(sc_get_panic_log_hook() == count_hook);
    sc_test_catch_panics();
    sc_panic("x");
    sc_set_panic_log_hook(NULL);
    ASSERT(sc_get_panic_log_hook() == NULL);
    ASSERT_INT(0, hook_calls);
    PASS();
}
TEST(panic_long_messages_are_cut_safely) {
    char text[2000];
    memset(text, 'a', sizeof text - 1);
    text[sizeof text - 1] = '\0';
    sc_test_catch_panics();
    sc_panicf("%s", text);
    ASSERT_INT(511, strlen(sc_test_last_panic()));
    PASS();
}

static char out[2048];
TEST(child_process_harness_works) {
    ASSERT_INT(0, sc_test_run_child("ok", out, sizeof out));
    ASSERT_CONTAINS(out, "child ran");
    PASS();
}
TEST(panic_default_prints_and_aborts) {
    ASSERT(sc_test_run_child("default_panic", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "[SC PANIC] the sky is falling");
    PASS();
}
TEST(panic_default_uses_the_log_hook) {
    ASSERT(sc_test_run_child("log_hook", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "hook saw: via hook");
    ASSERT(strstr(out, "[SC PANIC]") == NULL);
    PASS();
}
TEST(panic_inside_the_hook_does_not_recurse) {
    ASSERT(sc_test_run_child("recursive_panic", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "[SC PANIC] panic inside the hook");
    PASS();
}
TEST(check_is_active_in_every_build) {
    int evaluated = 0;
    SC_CHECK(++evaluated == 1, "fine");
    ASSERT_INT(1, evaluated);
    ASSERT(sc_test_run_child("failed_check", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "the impossible happened (one + 1 == 3) at ");
    ASSERT_CONTAINS(out, "test_children.c:");
    ASSERT(strstr(out, "survived") == NULL);
    PASS();
}
void panic_suite(void) {
    RUN_TEST(check_is_active_in_every_build);
    RUN_TEST(panic_has_a_default_handler);
    RUN_TEST(panic_calls_the_custom_handler);
    RUN_TEST(panic_null_restores_the_default);
    RUN_TEST(panic_handler_is_shared_between_files);
    RUN_TEST(panic_custom_handler_bypasses_the_hook);
    RUN_TEST(panic_long_messages_are_cut_safely);
    RUN_TEST(child_process_harness_works);
    RUN_TEST(panic_default_prints_and_aborts);
    RUN_TEST(panic_default_uses_the_log_hook);
    RUN_TEST(panic_inside_the_hook_does_not_recurse);
}
