#include "testing.h"

#include "home.c"

/* Does all lines and returns the answers. NULL if memory ran out. */
static SC_String *run_lines(sc_view_t lines) {
    sc_string_builder_t out;
    sc_view_t           line;
    home_t             *home = home_new();
    int                 rc   = home ? HOME_OK : HOME_NO_MEMORY;
    sc_sb_init(&out, 0);
    while (rc != HOME_NO_MEMORY && sc_view_line(&lines, &line)) rc = home_do(home, line, &out);
    home_free(home);
    if (rc == HOME_NO_MEMORY) { sc_sb_free(&out); return NULL; }
    return sc_sb_finish(&out);
}

static void check(const char *lines, const char *expected) {
    SC_String *out = run_lines(sc_view(lines));
    CHECK_TEXT(sc_view_of(out), expected);
    sc_string_free(out);
}

static void test_lamp(void) {
    check("lamp desk 40\nshow", "desk     off      0 W       0 Wh  lamp, 100 %\n");
    check("lamp desk 40\non desk\non desk\nwait 60\ndim desk 25\nwait 120\nshow",
          "desk is on\n"
          "desk     on      10 W      60 Wh  lamp, 25 %\n");
    check("lamp desk 40\noff desk\non desk\noff desk", "desk is on\ndesk is off\n");
}

static void test_heater(void) {
    /* 16 minutes for 4 degrees; then it only holds the temperature */
    check("heater bath 1200\non bath\nwait 15\nshow\nwait 1\nshow",
          "bath is on\n"
          "bath     on    1200 W     300 Wh  heater, room 19.8, wanted 20.0\n"
          "bath     on       0 W     320 Wh  heater, room 20.0, wanted 20.0\n");
    check("heater bath 1200\nwarm bath 17\non bath\nwait 4\noff bath\nwait 1000\nshow",
          "bath is on\nbath is off\n"
          "bath     off      0 W      80 Wh  heater, room 16.0, wanted 17.0\n");
}

static void test_messages(void) {
    check("lamp a 1\nwarm a 20", "this device cannot do that\n");
    check("heater b 1\ndim b 20", "this device cannot do that\n");
    check("lamp a 1\ndim a 101", "this device cannot do that\n");
}

static void test_timer(void) {
    check("lamp a 60\non a\ntimer a 10\nwait 4\nshow\nwait 10\nshow",
          "a is on\n"
          "a        on      60 W       4 Wh  lamp, 100 %, off in 6 minutes\n"
          "a is off\n"
          "a        off      0 W      10 Wh  lamp, 100 %\n");
    /* a second timer replaces the first one; a removed device has none */
    check("heater b 1\non b\ntimer b 1\ntimer b 3\nwait 2\nwait 1", "b is on\nb is off\n");
    check("lamp a 1\non a\ntimer a 5\nremove a\nwait 9\nshow", "a is on\n");
}

static void test_mistakes(void) {
    check("# nothing\n\n", "");
    check("dance", "there is no such device or command\n");
    check("on kitchen", "there is no such device or command\n");
    check("lamp a 1\nlamp a 2", "this name is already in use\n");
    check("lamp a", "there is no such device or command\n");
    check("lamp a x", "a number from 0 to 10000 is expected\n");
    check("lamp a nan", "a number from 0 to 10000 is expected\n");
    check("lamp a -1", "a number from 0 to 10000 is expected\n");
    check("lamp a 1\ndim a", "a number is missing, or the command is unknown\n");
    check("lamp a 1\ntimer a 0", "at least 1 minute\n");
    check("lamp a 1 2", "this is too long\n");
}

/* Devices are made on the heap, whatever scope the caller has. */
static void test_scope(void) {
    home_t *home = NULL;
    SC_WITH_STACK(4096) {
        sc_string_builder_t out;
        sc_sb_init(&out, 0);
        home = home_new();
        CHECK_INT(home_do(home, SC_VIEW("lamp a 60"), &out), HOME_OK);
    }
    sc_string_builder_t out;
    sc_sb_init(&out, 0);
    CHECK_INT(home_do(home, SC_VIEW("on a"), &out), HOME_OK);
    SC_String *answer = sc_sb_finish(&out);
    CHECK_TEXT(sc_view_of(answer), "a is on\n");
    sc_string_free(answer);
    home_free(home);
}

static int one_evening(void) {
    SC_String *out = run_lines(SC_VIEW("lamp a 60\nheater b 1000\non a\non b\ntimer a 2\nwait 3\n"
                                       "remove a\nlamp c 5\nshow"));
    if (!out) return -1;
    CHECK_TEXT(sc_view_of(out), "a is on\nb is on\na is off\n"
                                "b        on    1000 W      50 Wh  heater, room 16.8, wanted 20.0\n"
                                "c        off      0 W       0 Wh  lamp, 100 %\n");
    sc_string_free(out);
    return 0;
}

int main(void) {
    RUN(test_lamp);
    RUN(test_heater);
    RUN(test_messages);
    RUN(test_timer);
    RUN(test_mistakes);
    RUN(test_scope);
    RUN_OUT_OF_MEMORY(one_evening);
    return TEST_RESULT();
}
