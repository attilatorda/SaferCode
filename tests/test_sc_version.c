/*
 * Tests for sc_version.h
 * Build:  cc -I../../include -o test_sc_version \
 *             test_sc_version.c
 */
#include "greatest.h"
#include "sc_version.h"

TEST version_macros_exist(void) {
    /* CMake passes the version it parsed for the build and the package. */
    ASSERT_EQ(SC_EXPECTED_MAJOR, SC_VERSION_MAJOR);
    ASSERT_EQ(SC_EXPECTED_MINOR, SC_VERSION_MINOR);
    ASSERT_EQ(SC_EXPECTED_PATCH, SC_VERSION_PATCH);
    ASSERT_EQ(SC_MAKE_VERSION(SC_EXPECTED_MAJOR, SC_EXPECTED_MINOR, SC_EXPECTED_PATCH), SC_VERSION);
    PASS();
}

SUITE(sc_version_suite) {
    RUN_TEST(version_macros_exist);
}
