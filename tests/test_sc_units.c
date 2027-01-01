#include "sc_test.h"
#include "sc_units.h"

SC_UNIT_DEFINE(meters, double);
SC_UNIT_DEFINE(kilometers, double);
SC_UNIT_DEFINE(seconds, double);
SC_UNIT_DEFINE(meters_per_second, double);
SC_UNIT_DEFINE(celsius, double);
SC_UNIT_DEFINE(kelvin, double);
SC_UNIT_DEFINE(ticks, int);
SC_UNIT_CONVERT(kilometers, meters, 1000.0);
SC_UNIT_CONVERT(celsius, kelvin, 1.0, 273.15);
SC_UNIT_QUOTIENT(meters, seconds, meters_per_second);

static int near(double a, double b) { return a - b < 1e-9 && b - a < 1e-9; }

TEST(units_arithmetic) {
    meters a = meters_of(3), b = meters_of(1.5);
    ASSERT(near(4.5, meters_add(a, b).value));
    ASSERT(near(1.5, meters_sub(a, b).value));
    ASSERT(near(6.0, meters_scale(a, 2).value));
    ASSERT(near(2.0, meters_ratio(a, b)));
    ASSERT(meters_cmp(a, b) > 0 && meters_cmp(b, a) < 0 && meters_cmp(a, a) == 0);
    ASSERT_INT(7, ticks_add(ticks_of(3), ticks_of(4)).value);
    ASSERT_INT(sizeof(double), sizeof(meters));
    PASS();
}
TEST(units_conversion) {
    ASSERT(near(1500, kilometers_to_meters(kilometers_of(1.5)).value));
    ASSERT(near(1.5, meters_to_kilometers(meters_of(1500)).value));
    ASSERT(near(293.15, celsius_to_kelvin(celsius_of(20)).value));
    ASSERT(near(20, kelvin_to_celsius(kelvin_of(293.15)).value));
    PASS();
}
TEST(units_quotient) {
    meters_per_second v = meters_div_seconds(meters_of(100), seconds_of(8));
    ASSERT(near(12.5, v.value));
    ASSERT(near(100, meters_per_second_mul_seconds(v, seconds_of(8)).value));
    PASS();
}

void units_suite(void);
void units_suite(void) {
    RUN_TEST(units_arithmetic);
    RUN_TEST(units_conversion);
    RUN_TEST(units_quotient);
}
