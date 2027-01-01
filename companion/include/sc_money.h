#ifndef SC_MONEY_H
#define SC_MONEY_H

/*
 * sc_money.h
 * Exact amounts of money: whole cents, no rounding errors, no silent overflow.
 *
 * @sc_version 2.0.0
 *
 *   sc_money_t price = sc_money_minor(1999, SC_EUR);              // 19.99 EUR
 *   sc_money_t net   = sc_money_mul(price, 3);
 *   sc_money_t vat   = sc_money_ratio(net, 27, 100, SC_ROUND_HALF_UP);
 *   sc_money_t total = sc_money_add(net, vat);
 *
 *   char text[SC_MONEY_TEXT];
 *   if (sc_money_ok(total)) puts(sc_money_text(total, text));     // 76.16 EUR
 *
 * An overflow, two different currencies or a text that is no amount give an invalid
 * amount, and everything that is calculated with it is invalid, too. So it is enough
 * to ask sc_money_ok() once at the end. Comparing invalid amounts or different
 * currencies panics, because there is no right answer.
 *
 * Nothing is rounded unless you say how. To divide money, use sc_money_split(): the
 * parts always add up to the whole.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_panic.h"
#include "sc_view.h"

SC_HEADER_BEGIN

typedef struct {
    char    code[4];
    uint8_t decimals;                /* 2: one hundredth is the smallest coin. At most 18 */
} sc_currency_t;

/* Any currency, or anything else with a fixed number of decimals. Three letters. */
#define SC_CURRENCY(code, decimals) ((sc_currency_t){ code, decimals })
#define SC_EUR SC_CURRENCY("EUR", 2)
#define SC_USD SC_CURRENCY("USD", 2)
#define SC_GBP SC_CURRENCY("GBP", 2)
#define SC_CHF SC_CURRENCY("CHF", 2)
#define SC_HUF SC_CURRENCY("HUF", 2)
#define SC_JPY SC_CURRENCY("JPY", 0)
#define SC_KWD SC_CURRENCY("KWD", 3)

/* Use the functions instead of the members. */
typedef struct {
    int64_t       minor;             /* in the smallest coin */
    sc_currency_t currency;
} sc_money_t;

typedef enum {
    SC_ROUND_HALF_EVEN,              /* to the nearest; 0.5 to the even number. Banks */
    SC_ROUND_HALF_UP,                /* to the nearest; 0.5 away from zero. Shops and taxes */
    SC_ROUND_DOWN,                   /* toward zero */
    SC_ROUND_UP,                     /* away from zero */
    SC_ROUND_FLOOR,                  /* toward minus infinity */
    SC_ROUND_CEILING                 /* toward plus infinity */
} sc_rounding_t;

#define _SC_MONEY_MAX_DECIMALS 18

/* ======================================================================
 * Creating and reading
 * ====================================================================== */
static inline int sc_money_ok(sc_money_t m) { return m.currency.decimals <= _SC_MONEY_MAX_DECIMALS; }

static inline sc_money_t _sc_money_invalid(void) {
    sc_money_t m;
    memset(&m, 0, sizeof m);
    m.currency.decimals = 0xFF;
    return m;
}

/* An amount in the smallest coin: sc_money_minor(1999, SC_EUR) is 19.99 EUR. */
static inline sc_money_t sc_money_minor(int64_t minor, sc_currency_t currency) {
    sc_money_t m = _sc_money_invalid();
    if (currency.decimals > _SC_MONEY_MAX_DECIMALS) return m;
    m.minor    = minor;
    m.currency = currency;
    m.currency.code[3] = '\0';
    return m;
}

/* The amount in the smallest coin. 0 if it is invalid. */
static inline int64_t sc_money_to_minor(sc_money_t m) { return m.minor; }

static inline int _sc_money_same(sc_money_t a, sc_money_t b) {
    return sc_money_ok(a) && a.currency.decimals == b.currency.decimals
        && memcmp(a.currency.code, b.currency.code, sizeof a.currency.code) == 0;
}

static inline uint64_t _sc_money_power(unsigned decimals) {
    uint64_t power = 1;
    while (decimals-- > 0) power *= 10;
    return power;
}

static inline uint64_t _sc_money_size(int64_t n) { return n < 0 ? 0 - (uint64_t)n : (uint64_t)n; }

/* A sign and a size. Invalid if it does not fit. */
static inline sc_money_t _sc_money_signed(int negative, uint64_t size, sc_currency_t currency) {
    if (size > (uint64_t)INT64_MAX + (negative != 0)) return _sc_money_invalid();
    return sc_money_minor(!negative ? (int64_t)size : size == 0 ? 0 : -(int64_t)(size - 1) - 1, currency);
}

/* "19.99", "-5" or "+0.5". Invalid if there is anything else in the text, if it has
 * more decimals than the currency, or if it is too large. */
static inline sc_money_t sc_money_parse(sc_view_t text, sc_currency_t currency) {
    size_t   i = 0;
    int      negative = 0, digits = 0, point = -1;
    uint64_t size = 0;
    if (currency.decimals > _SC_MONEY_MAX_DECIMALS) return _sc_money_invalid();
    if (i < text.length && (text.data[i] == '-' || text.data[i] == '+')) negative = text.data[i++] == '-';
    for (; i < text.length; i++) {
        char c = text.data[i];
        if (c == '.' && point < 0 && digits > 0) { point = 0; continue; }
        if (c < '0' || c > '9' || (point >= 0 && ++point > currency.decimals)) return _sc_money_invalid();
        if (size > (UINT64_MAX - 9) / 10) return _sc_money_invalid();
        size = size * 10 + (uint64_t)(c - '0');
        digits++;
    }
    if (digits == 0 || point == 0) return _sc_money_invalid();
    for (int n = point < 0 ? 0 : point; n < currency.decimals; n++) {
        if (size > UINT64_MAX / 10) return _sc_money_invalid();
        size *= 10;
    }
    return _sc_money_signed(negative, size, currency);
}

/* Enough for every amount. */
#define SC_MONEY_TEXT 32

/* Write "19.99 EUR" and return `out`. Invalid amounts give "invalid". */
static inline const char *sc_money_text(sc_money_t m, char out[SC_MONEY_TEXT]) {
    if (!sc_money_ok(m)) return strcpy(out, "invalid");
    char     digits[20];                       /* from the last one to the first */
    int      count = 0, length = 0, decimals = m.currency.decimals;
    uint64_t size = _sc_money_size(m.minor);
    for (; size > 0 || count <= decimals; size /= 10) digits[count++] = (char)('0' + size % 10);
    if (m.minor < 0) out[length++] = '-';
    while (count > 0) {
        out[length++] = digits[--count];
        if (count > 0 && count == decimals) out[length++] = '.';
    }
    out[length++] = ' ';
    for (int i = 0; i < 3 && m.currency.code[i]; i++) out[length++] = m.currency.code[i];
    out[length] = '\0';
    return out;
}

/* ======================================================================
 * Calculating
 * ====================================================================== */
static inline sc_money_t sc_money_add(sc_money_t a, sc_money_t b) {
    if (!_sc_money_same(a, b) || (b.minor > 0 ? a.minor > INT64_MAX - b.minor : a.minor < INT64_MIN - b.minor))
        return _sc_money_invalid();
    a.minor += b.minor;
    return a;
}

static inline sc_money_t sc_money_sub(sc_money_t a, sc_money_t b) {
    if (!_sc_money_same(a, b) || (b.minor < 0 ? a.minor > INT64_MAX + b.minor : a.minor < INT64_MIN + b.minor))
        return _sc_money_invalid();
    a.minor -= b.minor;
    return a;
}

static inline sc_money_t sc_money_neg(sc_money_t m) {
    if (!sc_money_ok(m) || m.minor == INT64_MIN) return _sc_money_invalid();
    m.minor = -m.minor;
    return m;
}

/* a * b / divisor, rounded. The product may have 128 bits. Returns -1 if the result
 * has more than 64. */
static inline int _sc_money_muldiv(uint64_t a, uint64_t b, uint64_t divisor, int negative,
                                   sc_rounding_t rounding, uint64_t *result) {
    uint64_t a_low = a & 0xFFFFFFFFu, a_high = a >> 32, b_low = b & 0xFFFFFFFFu, b_high = b >> 32;
    uint64_t low = a_low * b_low, middle = a_high * b_low + (low >> 32), other = a_low * b_high;
    uint64_t sum = (middle & 0xFFFFFFFFu) + other;
    uint64_t high = a_high * b_high + (middle >> 32) + (sum >> 32);
    low = (sum << 32) | (low & 0xFFFFFFFFu);

    if (high >= divisor) return -1;                     /* also if the divisor is 0 */
    uint64_t rest = high, quotient = 0;
    for (int i = 0; i < 64; i++) {                      /* long division, bit by bit */
        uint64_t carry = rest >> 63;
        rest = (rest << 1) | (low >> 63);
        low <<= 1;
        quotient <<= 1;
        if (carry || rest >= divisor) { rest -= divisor; quotient |= 1; }
    }
    int up = 0;
    if (rest > 0) {
        uint64_t missing = divisor - rest;
        switch (rounding) {
            case SC_ROUND_HALF_EVEN: up = rest > missing || (rest == missing && (quotient & 1)); break;
            case SC_ROUND_HALF_UP:   up = rest >= missing; break;
            case SC_ROUND_DOWN:      break;
            case SC_ROUND_UP:        up = 1; break;
            case SC_ROUND_FLOOR:     up = negative; break;
            case SC_ROUND_CEILING:   up = !negative; break;
        }
    }
    if (up && quotient == UINT64_MAX) return -1;
    *result = quotient + (uint64_t)up;
    return 0;
}

/* m * numerator / denominator, rounded once at the end. 27% are 27, 100; 7.75% are
 * 775, 10000. */
static inline sc_money_t sc_money_ratio(sc_money_t m, int64_t numerator, int64_t denominator,
                                        sc_rounding_t rounding) {
    uint64_t size;
    int negative = (m.minor < 0) ^ (numerator < 0) ^ (denominator < 0);
    if (!sc_money_ok(m) || _sc_money_muldiv(_sc_money_size(m.minor), _sc_money_size(numerator),
                                            _sc_money_size(denominator), negative, rounding, &size) != 0)
        return _sc_money_invalid();
    return _sc_money_signed(negative, size, m.currency);
}

static inline sc_money_t sc_money_mul(sc_money_t m, int64_t factor) {
    return sc_money_ratio(m, factor, 1, SC_ROUND_DOWN);
}

/* Another currency. If 1 EUR is 1.0837 USD, the rate is 10837, 10000. */
static inline sc_money_t sc_money_convert(sc_money_t m, sc_currency_t to, int64_t rate_numerator,
                                          int64_t rate_denominator, sc_rounding_t rounding) {
    uint64_t size, top, bottom;
    if (!sc_money_ok(m) || to.decimals > _SC_MONEY_MAX_DECIMALS || rate_numerator <= 0 || rate_denominator <= 0)
        return _sc_money_invalid();
    unsigned from = m.currency.decimals;
    uint64_t more = to.decimals > from ? _sc_money_power(to.decimals - from) : 1;
    uint64_t less = from > to.decimals ? _sc_money_power(from - to.decimals) : 1;
    top    = (uint64_t)rate_numerator;
    bottom = (uint64_t)rate_denominator;
    if (top > UINT64_MAX / more || bottom > UINT64_MAX / less) return _sc_money_invalid();
    if (_sc_money_muldiv(_sc_money_size(m.minor), top * more, bottom * less, m.minor < 0, rounding, &size) != 0)
        return _sc_money_invalid();
    return _sc_money_signed(m.minor < 0, size, to);
}

/* ======================================================================
 * Dividing without losing a cent
 * ====================================================================== */

/* Divide by weights: { 70, 30 } gives 70% and 30%. What is left over after rounding
 * down goes to the first parts with a weight, one coin each. Returns 0, or -1 if the
 * amount is invalid or the weights are all 0 or too large; then all parts are invalid. */
static inline int sc_money_split_by(sc_money_t m, const uint32_t *weights, sc_money_t *parts, size_t count) {
    uint64_t total = 0, size = _sc_money_size(m.minor), left = size, part = 0;
    for (size_t i = 0; i < count; i++) {
        parts[i] = _sc_money_invalid();
        total += weights ? weights[i] : 1;              /* 2^32 parts do not fit into memory */
    }
    if (!sc_money_ok(m) || total == 0) return -1;
    for (size_t i = 0; i < count; i++) {
        (void)_sc_money_muldiv(size, weights ? weights[i] : 1, total, 0, SC_ROUND_DOWN, &part);
        left -= part;
        parts[i] = _sc_money_signed(m.minor < 0, part, m.currency);
    }
    for (size_t i = 0; left > 0 && i < count; i++) {
        if (weights && weights[i] == 0) continue;
        parts[i].minor += m.minor < 0 ? -1 : 1;
        left--;
    }
    return 0;
}

/* Divide into equal parts: 10.00 in 3 parts is 3.34, 3.33 and 3.33. */
static inline int sc_money_split(sc_money_t m, sc_money_t *parts, size_t count) {
    return sc_money_split_by(m, NULL, parts, count);
}

/* ======================================================================
 * Comparing
 * ====================================================================== */

/* Below 0 if a < b, 0 if they are equal, above 0 if a > b. */
static inline int sc_money_cmp(sc_money_t a, sc_money_t b) {
    if (!_sc_money_same(a, b)) {
        char x[SC_MONEY_TEXT], y[SC_MONEY_TEXT];
        sc_panicf("sc_money_cmp: %s and %s cannot be compared", sc_money_text(a, x), sc_money_text(b, y));
        return 0;
    }
    return (a.minor > b.minor) - (a.minor < b.minor);
}

SC_HEADER_END

#define SC_MONEY_VERSION_MAJOR 2
#define SC_MONEY_VERSION_MINOR 0
#define SC_MONEY_VERSION_PATCH 0

#endif /* SC_MONEY_H */
