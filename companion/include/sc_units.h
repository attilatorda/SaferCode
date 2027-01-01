#ifndef SC_UNITS_H
#define SC_UNITS_H

/*
 * sc_units.h
 * Numbers with a unit: adding meters to seconds does not compile.
 *
 * @sc_version 2.0.0
 *
 *   SC_UNIT_DEFINE(meters, double);                       // at file level
 *   SC_UNIT_DEFINE(kilometers, double);
 *   SC_UNIT_DEFINE(seconds, double);
 *   SC_UNIT_DEFINE(meters_per_second, double);
 *   SC_UNIT_CONVERT(kilometers, meters, 1000.0);
 *   SC_UNIT_QUOTIENT(meters, seconds, meters_per_second);
 *
 *   meters  way  = meters_add(kilometers_to_meters(kilometers_of(1.5)), meters_of(20));
 *   seconds time = seconds_of(95);
 *   meters_per_second speed = meters_div_seconds(way, time);
 *   printf("%.1f m/s\n", speed.value);
 *
 * Each unit is a struct with one number, so it costs nothing at run time. `.value` is
 * the number. Reading it leaves the protection of the type; sc_checker finds
 * a.value + b.value with two different units.
 *
 * Use an integer type only if you know that the numbers stay small enough: overflow
 * is not checked, and dividing cuts off the rest.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

/* The type `unit`, and these functions:
 *   unit   unit_of(number)
 *   unit   unit_add(unit, unit)       unit unit_sub(unit, unit)
 *   unit   unit_scale(unit, number)
 *   number unit_ratio(unit, unit)     how often the second fits into the first
 *   int    unit_cmp(unit, unit)       below 0, 0 or above 0
 */
#define SC_UNIT_DEFINE(unit, number) \
    typedef struct { number value; } unit; \
    _SC_GENERATED unit   unit##_of(number value)              { unit r; r.value = value; return r; } \
    _SC_GENERATED unit   unit##_add(unit a, unit b)           { return unit##_of(a.value + b.value); } \
    _SC_GENERATED unit   unit##_sub(unit a, unit b)           { return unit##_of(a.value - b.value); } \
    _SC_GENERATED unit   unit##_scale(unit a, number factor)  { return unit##_of(a.value * factor); } \
    _SC_GENERATED number unit##_ratio(unit a, unit b)         { return a.value / b.value; } \
    _SC_GENERATED int    unit##_cmp(unit a, unit b)           { return (a.value > b.value) - (a.value < b.value); } \
    typedef int unit##_needs_a_semicolon

/* One `from` is `factor` times `to`: SC_UNIT_CONVERT(kilometers, meters, 1000.0) defines
 * kilometers_to_meters() and meters_to_kilometers(). With a number to add:
 * SC_UNIT_CONVERT(celsius, kelvin, 1.0, 273.15). */
#define SC_UNIT_CONVERT(from, to, ...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_UNIT_CONVERT_1, _SC_UNIT_CONVERT_2, __VA_ARGS__)(from, to, __VA_ARGS__))
#define _SC_UNIT_CONVERT_1(from, to, factor) _SC_UNIT_CONVERT_2(from, to, factor, 0)
#define _SC_UNIT_CONVERT_2(from, to, factor, offset) \
    _SC_GENERATED to   from##_to_##to(from a) { return to##_of(a.value * (factor) + (offset)); } \
    _SC_GENERATED from to##_to_##from(to a)   { return from##_of((a.value - (offset)) / (factor)); } \
    typedef int from##_to_##to##_needs_a_semicolon

/* top / bottom = result: SC_UNIT_QUOTIENT(meters, seconds, meters_per_second) defines
 * meters_div_seconds() and meters_per_second_mul_seconds(). */
#define SC_UNIT_QUOTIENT(top, bottom, result) \
    _SC_GENERATED result top##_div_##bottom(top a, bottom b)      { return result##_of(a.value / b.value); } \
    _SC_GENERATED top    result##_mul_##bottom(result a, bottom b) { return top##_of(a.value * b.value); } \
    typedef int top##_div_##bottom##_needs_a_semicolon

#define SC_UNITS_VERSION_MAJOR 2
#define SC_UNITS_VERSION_MINOR 0
#define SC_UNITS_VERSION_PATCH 0

#endif /* SC_UNITS_H */
