#include "sc_test.h"
#include "sc_arena.h"
#include "sc_log.h"
#include "sc_memfile.h"
#include "sc_reftracker.h"
#include "sc_string_builder.h"
#include "sc_version.h"

/* Every header must be usable with SC_REQUIRE_VERSION. */
SC_REQUIRE_VERSION(SC, 0, 10, 0);
SC_REQUIRE_VERSION(SC_ALLOC, 0, 11, 0);
SC_REQUIRE_VERSION(SC_ARENA, 0, 11, 0);
SC_REQUIRE_VERSION(SC_LOG, 0, 10, 0);
SC_REQUIRE_VERSION(SC_MEMFILE, 0, 10, 0);
SC_REQUIRE_VERSION(SC_PANIC, 0, 10, 0);
SC_REQUIRE_VERSION(SC_PLATFORM, 0, 10, 0);
SC_REQUIRE_VERSION(SC_RAII, 0, 10, 0);
SC_REQUIRE_VERSION(SC_REFTRACKER, 0, 10, 0);
SC_REQUIRE_VERSION(SC_SENTINEL, 0, 10, 0);
SC_REQUIRE_VERSION(SC_STRING, 0, 10, 0);
SC_REQUIRE_VERSION(SC_STRING_BUILDER, 0, 10, 0);
SC_REQUIRE_VERSION(SC_SYNC, 0, 10, 0);

TEST(version_matches_the_build) {
    ASSERT_INT(SC_EXPECTED_MAJOR, SC_VERSION_MAJOR);
    ASSERT_INT(SC_EXPECTED_MINOR, SC_VERSION_MINOR);
    ASSERT_INT(SC_EXPECTED_PATCH, SC_VERSION_PATCH);
    char text[32];
    (void)snprintf(text, sizeof text, "%d.%d.%d", SC_EXPECTED_MAJOR, SC_EXPECTED_MINOR, SC_EXPECTED_PATCH);
    ASSERT_STR(text, SC_VERSION_STRING);
    PASS();
}
TEST(version_numbers_sort) {
    ASSERT_INT(1002003, SC_MAKE_VERSION(1, 2, 3));
    volatile uint32_t v0_9 = SC_MAKE_VERSION(0, 9, 99), v0_10 = SC_MAKE_VERSION(0, 10, 0);
    volatile uint32_t v0_999 = SC_MAKE_VERSION(0, 999, 999), v1 = SC_MAKE_VERSION(1, 0, 0);
    ASSERT(v0_10 > v0_9);
    ASSERT(v1 > v0_999);
    PASS();
}
void version_suite(void) {
    RUN_TEST(version_matches_the_build);
    RUN_TEST(version_numbers_sort);
}
