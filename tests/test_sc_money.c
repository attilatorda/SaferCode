#include "sc_test.h"
#include "sc_money.h"

static char text[SC_MONEY_TEXT];
#define ASSERT_MONEY(expected, m) ASSERT_STR(expected, sc_money_text((m), text))

static sc_money_t eur(int64_t cents) { return sc_money_minor(cents, SC_EUR); }

TEST(money_text) {
    ASSERT_MONEY("19.99 EUR", eur(1999));
    ASSERT_MONEY("-0.05 EUR", eur(-5));
    ASSERT_MONEY("0.00 EUR", eur(0));
    ASSERT_MONEY("500 JPY", sc_money_minor(500, SC_JPY));
    ASSERT_MONEY("1.234 KWD", sc_money_minor(1234, SC_KWD));
    ASSERT_MONEY("92233720368547758.07 EUR", eur(INT64_MAX));
    ASSERT_MONEY("-92233720368547758.08 EUR", eur(INT64_MIN));
    ASSERT_MONEY("-9.223372036854775808 ETH", sc_money_minor(INT64_MIN, SC_CURRENCY("ETH", 18)));
    ASSERT_MONEY("invalid", sc_money_minor(1, SC_CURRENCY("BAD", 19)));
    PASS();
}
TEST(money_parse) {
    static const struct { const char *text; int64_t cents; } good[] = {
        { "19.99", 1999 }, { "-5", -500 }, { "+0.5", 50 }, { "007.10", 710 }, { "0", 0 }, { "-0.00", 0 },
        { "92233720368547758.07", INT64_MAX }, { "-92233720368547758.08", INT64_MIN },
    };
    static const char *const bad[] = {
        "", "-", "+-1", ".5", "1.", "1.999", "1,50", " 1", "1 ", "1e3", "0x10", "1.2.3", "EUR",
        "92233720368547758.08", "-92233720368547758.09", "184467440737095516.16", "99999999999999999999999999",
    };
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++) {
        sc_money_t m = sc_money_parse(sc_view(good[i].text), SC_EUR);
        ASSERT(sc_money_ok(m));
        ASSERT(sc_money_to_minor(m) == good[i].cents);
    }
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        ASSERT(!sc_money_ok(sc_money_parse(sc_view(bad[i]), SC_EUR)));
    ASSERT(!sc_money_ok(sc_money_parse(sc_view("1.5"), SC_JPY)));
    ASSERT(!sc_money_ok(sc_money_parse(sc_view("1"), SC_CURRENCY("BAD", 20))));
    ASSERT(!sc_money_ok(sc_money_parse(sc_view("20"), SC_CURRENCY("ETH", 18))));
    PASS();
}
TEST(money_add_and_subtract) {
    ASSERT_MONEY("3.00 EUR", sc_money_add(eur(100), eur(200)));
    ASSERT_MONEY("-1.00 EUR", sc_money_sub(eur(100), eur(200)));
    ASSERT_MONEY("-1.00 EUR", sc_money_neg(eur(100)));
    ASSERT(sc_money_ok(sc_money_add(eur(INT64_MAX - 1), eur(1))) && sc_money_ok(sc_money_sub(eur(INT64_MIN + 1), eur(1))));
    ASSERT(sc_money_ok(sc_money_add(eur(INT64_MIN), eur(INT64_MAX))) && sc_money_ok(sc_money_sub(eur(-1), eur(INT64_MIN))));
    ASSERT(!sc_money_ok(sc_money_add(eur(INT64_MAX), eur(1))));
    ASSERT(!sc_money_ok(sc_money_add(eur(INT64_MIN), eur(-1))));
    ASSERT(!sc_money_ok(sc_money_sub(eur(INT64_MIN), eur(1))));
    ASSERT(!sc_money_ok(sc_money_sub(eur(0), eur(INT64_MIN))));
    ASSERT(!sc_money_ok(sc_money_neg(eur(INT64_MIN))));
    /* different currencies, and errors that stay */
    sc_money_t wrong = sc_money_add(eur(1), sc_money_minor(1, SC_USD));
    ASSERT(!sc_money_ok(wrong));
    ASSERT(!sc_money_ok(sc_money_add(wrong, eur(1))) && !sc_money_ok(sc_money_sub(eur(1), wrong)));
    ASSERT(!sc_money_ok(sc_money_add(wrong, wrong)) && !sc_money_ok(sc_money_neg(wrong)));
    ASSERT(!sc_money_ok(sc_money_mul(wrong, 1)) && !sc_money_ok(sc_money_convert(wrong, SC_EUR, 1, 1, SC_ROUND_DOWN)));
    ASSERT_INT(0, sc_money_to_minor(wrong));
    ASSERT(!sc_money_ok(sc_money_add(eur(1), sc_money_minor(1, SC_CURRENCY("EUR", 3)))));
    PASS();
}
TEST(money_rounding) {
    /* 0.05, 0.15, 0.25, 0.26 and 0.24 to one decimal, in each direction */
    static const int64_t in[] = { 5, 15, 25, 26, 24, 20 };
    static const int64_t out[][6] = {
        { 0, 2, 2, 3, 2, 2 },   /* HALF_EVEN */
        { 1, 2, 3, 3, 2, 2 },   /* HALF_UP */
        { 0, 1, 2, 2, 2, 2 },   /* DOWN */
        { 1, 2, 3, 3, 3, 2 },   /* UP */
        { 0, 1, 2, 2, 2, 2 },   /* FLOOR */
        { 1, 2, 3, 3, 3, 2 },   /* CEILING */
    };
    for (int r = SC_ROUND_HALF_EVEN; r <= SC_ROUND_CEILING; r++) {
        int mirrored = r == SC_ROUND_FLOOR ? SC_ROUND_CEILING : r == SC_ROUND_CEILING ? SC_ROUND_FLOOR : r;
        for (int i = 0; i < 6; i++) {
            ASSERT_INT(out[r][i], sc_money_to_minor(sc_money_ratio(eur(in[i]), 1, 10, (sc_rounding_t)r)));
            ASSERT_INT(-out[mirrored][i], sc_money_to_minor(sc_money_ratio(eur(-in[i]), 1, 10, (sc_rounding_t)r)));
        }
    }
    PASS();
}
TEST(money_ratio) {
    ASSERT_MONEY("16.19 EUR", sc_money_ratio(eur(5997), 27, 100, SC_ROUND_HALF_UP));
    ASSERT_MONEY("-16.19 EUR", sc_money_ratio(eur(5997), 27, -100, SC_ROUND_HALF_UP));
    ASSERT_MONEY("59.97 EUR", sc_money_mul(eur(1999), 3));
    ASSERT_MONEY("0.00 EUR", sc_money_mul(eur(1999), 0));
    /* the product needs 126 bits, the result does not */
    ASSERT(sc_money_to_minor(sc_money_ratio(eur(INT64_MAX), INT64_MAX, INT64_MAX, SC_ROUND_UP)) == INT64_MAX);
    ASSERT(sc_money_to_minor(sc_money_ratio(eur(INT64_MIN), INT64_MIN, INT64_MIN, SC_ROUND_UP)) == INT64_MIN);
    ASSERT(sc_money_to_minor(sc_money_ratio(eur(INT64_MIN), 1, 1, SC_ROUND_UP)) == INT64_MIN);
    ASSERT(!sc_money_ok(sc_money_ratio(eur(INT64_MIN), -1, 1, SC_ROUND_UP)));
    ASSERT(!sc_money_ok(sc_money_ratio(eur(INT64_MAX), 2, 1, SC_ROUND_UP)));
    ASSERT(!sc_money_ok(sc_money_ratio(eur(INT64_MAX), INT64_MAX, 1, SC_ROUND_UP)));
    ASSERT(!sc_money_ok(sc_money_ratio(eur(1), 1, 0, SC_ROUND_UP)));
    ASSERT(!sc_money_ok(sc_money_ratio(eur(0), 1, 0, SC_ROUND_UP)));
    PASS();
}
TEST(money_convert) {
    ASSERT_MONEY("10.84 USD", sc_money_convert(eur(1000), SC_USD, 10837, 10000, SC_ROUND_HALF_EVEN));
    ASSERT_MONEY("1631 JPY", sc_money_convert(eur(1000), SC_JPY, 16312, 100, SC_ROUND_HALF_EVEN));
    ASSERT_MONEY("10.00 EUR", sc_money_convert(sc_money_minor(1631, SC_JPY), SC_EUR, 100, 16312, SC_ROUND_HALF_EVEN));
    ASSERT_MONEY("-3.330 KWD", sc_money_convert(eur(-1000), SC_KWD, 333, 1000, SC_ROUND_HALF_EVEN));
    ASSERT(!sc_money_ok(sc_money_convert(eur(1000), SC_USD, 0, 1, SC_ROUND_DOWN)));
    ASSERT(!sc_money_ok(sc_money_convert(eur(1000), SC_USD, 1, -1, SC_ROUND_DOWN)));
    ASSERT(!sc_money_ok(sc_money_convert(eur(1000), SC_CURRENCY("BAD", 19), 1, 1, SC_ROUND_DOWN)));
    ASSERT(!sc_money_ok(sc_money_convert(eur(1000), SC_CURRENCY("ETH", 18), INT64_MAX, 1, SC_ROUND_DOWN)));
    ASSERT(!sc_money_ok(sc_money_convert(eur(INT64_MAX), SC_KWD, 1, 1, SC_ROUND_DOWN)));
    PASS();
}
TEST(money_split) {
    sc_money_t p[7];
    ASSERT_INT(0, sc_money_split(eur(1000), p, 3));
    ASSERT_INT(334, p[0].minor); ASSERT_INT(333, p[1].minor); ASSERT_INT(333, p[2].minor);
    ASSERT_INT(0, sc_money_split(eur(-1000), p, 3));
    ASSERT_INT(-334, p[0].minor); ASSERT_INT(-333, p[2].minor);
    const uint32_t weights[] = { 0, 70, 30, 0, 1 };
    ASSERT_INT(0, sc_money_split_by(eur(99), weights, p, 5));
    ASSERT_INT(0, p[0].minor); ASSERT_INT(69, p[1].minor); ASSERT_INT(30, p[2].minor);
    ASSERT_INT(0, p[3].minor); ASSERT_INT(0, p[4].minor);
    /* the parts always add up */
    for (int64_t amount = -50; amount <= 50; amount++) {
        for (size_t n = 1; n <= 7; n++) {
            sc_money_t sum = eur(0);
            ASSERT_INT(0, sc_money_split(eur(amount), p, n));
            for (size_t i = 0; i < n; i++) sum = sc_money_add(sum, p[i]);
            ASSERT_INT(amount, sc_money_to_minor(sum));
        }
    }
    ASSERT_INT(0, sc_money_split(eur(INT64_MIN), p, 1));
    ASSERT(p[0].minor == INT64_MIN);
    ASSERT_INT(-1, sc_money_split(eur(1), p, 0));
    ASSERT_INT(-1, sc_money_split_by(eur(1), weights, p, 1));
    ASSERT(!sc_money_ok(p[0]));
    ASSERT_INT(-1, sc_money_split(sc_money_add(eur(INT64_MAX), eur(1)), p, 2));
    ASSERT(!sc_money_ok(p[1]));
    PASS();
}
TEST(money_compare) {
    ASSERT(sc_money_cmp(eur(1), eur(2)) < 0 && sc_money_cmp(eur(2), eur(1)) > 0 && sc_money_cmp(eur(1), eur(1)) == 0);
    sc_test_catch_panics();
    ASSERT_INT(0, sc_money_cmp(eur(100), sc_money_minor(100, SC_USD)));
    ASSERT_STR("sc_money_cmp: 1.00 EUR and 1.00 USD cannot be compared", sc_test_last_panic());
    (void)sc_money_cmp(sc_money_neg(eur(INT64_MIN)), eur(1));
    ASSERT_INT(2, sc_test_panics());
    PASS();
}

void money_suite(void);
void money_suite(void) {
    RUN_TEST(money_text);
    RUN_TEST(money_parse);
    RUN_TEST(money_add_and_subtract);
    RUN_TEST(money_rounding);
    RUN_TEST(money_ratio);
    RUN_TEST(money_convert);
    RUN_TEST(money_split);
    RUN_TEST(money_compare);
}
