# Money and units

A companion library for values that are easy to mix up. It lives in
[`companion/include`](https://github.com/attilatorda/SaferCode/tree/main/companion/include):
copy the headers next to the others, or link to `SaferCode::types` in CMake. An
installed SaferCode includes them.

## Money

`0.1 + 0.2` is not `0.3` in floating point. `sc_money.h` counts whole cents:

```c
#include "sc_money.h"
#include <stdio.h>

int main(void) {
    sc_money_t price = sc_money_parse(SC_VIEW("19.99"), SC_EUR);
    sc_money_t net   = sc_money_mul(price, 3);
    sc_money_t vat   = sc_money_ratio(net, 27, 100, SC_ROUND_HALF_UP);      /* 27% */
    sc_money_t total = sc_money_add(net, vat);

    char text[SC_MONEY_TEXT];
    if (!sc_money_ok(total)) return 1;
    puts(sc_money_text(total, text));                                       /* 76.16 EUR */
    return 0;
}
```

**Ask once, at the end.** Text that is not an amount, an overflow, or two different
currencies give an invalid amount. Everything that you calculate with it is invalid,
too, so one `sc_money_ok()` at the end is enough.

**Nothing is rounded behind your back.** `sc_money_ratio` and `sc_money_convert` ask
how, and round once, from the exact result:

| | 2.5 | -2.5 | |
|---|---:|---:|---|
| `SC_ROUND_HALF_EVEN` | 2 | -2 | to the nearest, without a drift over many amounts |
| `SC_ROUND_HALF_UP` | 3 | -3 | to the nearest, as on most bills |
| `SC_ROUND_DOWN` | 2 | -2 | toward zero |
| `SC_ROUND_UP` | 3 | -3 | away from zero |
| `SC_ROUND_FLOOR` | 2 | -3 | toward minus infinity |
| `SC_ROUND_CEILING` | 3 | -2 | toward plus infinity |

**No cent gets lost.** Do not divide money, split it:

```c
sc_money_t parts[3];
sc_money_split(sc_money_minor(1000, SC_EUR), parts, 3);              /* 3.34, 3.33, 3.33 */

const uint32_t shares[] = { 70, 30 };
sc_money_split_by(sc_money_minor(1000, SC_EUR), shares, parts, 2);   /* 7.00, 3.00 */
```

| | |
|---|---|
| Create | `sc_money_minor(1999, SC_EUR)`, `sc_money_parse(text, SC_EUR)` |
| Calculate | `sc_money_add`, `_sub`, `_neg`, `_mul` |
| Percentages, fractions | `sc_money_ratio(m, 775, 10000, rounding)` is 7.75% |
| Another currency | `sc_money_convert(m, SC_USD, 10837, 10000, rounding)` at a rate of 1.0837 |
| Compare | `sc_money_cmp(a, b)`; panics if the currencies differ |
| Any other currency | `SC_CURRENCY("SEK", 2)`: three letters and the number of decimals |

An amount has 64 bits: with two decimals, up to 92 quadrillion.

## Units

`sc_units.h` gives numbers a type, so that adding meters to seconds does not compile:

```c
#include "sc_units.h"
#include <stdio.h>

SC_UNIT_DEFINE(meters, double);
SC_UNIT_DEFINE(kilometers, double);
SC_UNIT_DEFINE(seconds, double);
SC_UNIT_DEFINE(meters_per_second, double);
SC_UNIT_CONVERT(kilometers, meters, 1000.0);
SC_UNIT_QUOTIENT(meters, seconds, meters_per_second);

int main(void) {
    meters  way  = meters_add(kilometers_to_meters(kilometers_of(1.5)), meters_of(20));
    seconds time = seconds_of(95);
    meters_per_second speed = meters_div_seconds(way, time);
    printf("%.1f m/s\n", speed.value);
    return 0;
}
```

Each unit is a struct with one number and costs nothing at run time. You only write
down the conversions that make sense in your program.

| You write | You get |
|---|---|
| `SC_UNIT_DEFINE(meters, double)` | `meters_of`, `_add`, `_sub`, `_scale`, `_ratio`, `_cmp` |
| `SC_UNIT_CONVERT(kilometers, meters, 1000.0)` | `kilometers_to_meters`, `meters_to_kilometers` |
| `SC_UNIT_CONVERT(celsius, kelvin, 1.0, 273.15)` | the same, with a number to add |
| `SC_UNIT_QUOTIENT(meters, seconds, meters_per_second)` | `meters_div_seconds`, `meters_per_second_mul_seconds` |

C has no operators for structs, so this takes more typing than in C++. It pays off
where a mix-up is expensive: in the interfaces between parts of a program. Inside a
calculation you can use `.value`; [`sc_checker`](Checker) reports `a.value + b.value`
if the units differ.
