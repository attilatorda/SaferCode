/*
 * The bill of a taxi ride: exact money, and distances that cannot be mixed up.
 */
#include <stdio.h>

#include "sc_money.h"
#include "sc_units.h"

SC_UNIT_DEFINE(meters, double);
SC_UNIT_DEFINE(miles, double);
SC_UNIT_DEFINE(seconds, double);
SC_UNIT_DEFINE(meters_per_second, double);
SC_UNIT_CONVERT(miles, meters, 1609.344);
SC_UNIT_QUOTIENT(meters, seconds, meters_per_second);

/* A base price, and a price for each kilometer that was begun. Passing miles does
 * not compile. */
static sc_money_t fare(meters way) {
    sc_money_t base = sc_money_minor(450, SC_EUR), per_km = sc_money_minor(215, SC_EUR);
    int64_t    km   = (int64_t)(way.value / 1000.0);
    if ((double)km * 1000.0 < way.value) km++;
    return sc_money_add(base, sc_money_mul(per_km, km));
}

int main(void) {
    char       text[SC_MONEY_TEXT];
    miles      on_the_sign = miles_of(7.5);
    meters     way         = miles_to_meters(on_the_sign);
    sc_money_t net         = fare(way);
    sc_money_t tax         = sc_money_ratio(net, 7, 100, SC_ROUND_HALF_UP);
    sc_money_t total       = sc_money_add(net, tax);
    sc_money_t shares[3];

    printf("%.2f miles are %.1f km, at %.0f km/h\n", on_the_sign.value, way.value / 1000.0,
           meters_div_seconds(way, seconds_of(20 * 60)).value * 3.6);
    printf("ride  %s\n", sc_money_text(net, text));
    printf("tax   %s\n", sc_money_text(tax, text));
    printf("total %s\n", sc_money_text(total, text));

    if (sc_money_split(total, shares, 3) != 0) return 1;     /* also if something overflowed */
    for (int i = 0; i < 3; i++) printf("passenger %d pays %s\n", i + 1, sc_money_text(shares[i], text));

    /* Different currencies do not add up, and the error stays visible. */
    sc_money_t wrong = sc_money_add(total, sc_money_minor(500, SC_USD));
    printf("with 5 dollars: %s\n", sc_money_text(wrong, text));
    return sc_money_ok(total) && !sc_money_ok(wrong) ? 0 : 1;
}
