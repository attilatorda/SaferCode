/* sc_money.h: amounts are exact, for every amount. */
#include "proof.h"
#include "sc_view.h"

/* Ghost code: it follows what a loop in the header does, without changing it. The variables
 * of the loop hide the ones with the same name here; the other loops use these. */
static uint64_t high, low, rest, quotient, divisor;
static uint64_t ghost_high, ghost_low, ghost_rest, ghost_quotient;
static uint128_t ghost_multiple;       /* ghost_quotient * divisor, by the school method */
static _Bool ghost_entered;

/* The product of two numbers that have two "digits" of 32 bits each. */
static uint64_t factor_1, factor_2;
static _Bool only_the_product;
static uint128_t school_product(uint64_t a, uint64_t b) {
    uint64_t a0 = a & 0xFFFFFFFFu, a1 = a >> 32, b0 = b & 0xFFFFFFFFu, b1 = b >> 32;
    return (uint128_t)(a0 * b0) + ((uint128_t)(a1 * b0) << 32) + ((uint128_t)(a0 * b1) << 32)
         + ((uint128_t)(a1 * b1) << 64);
}

static void ghost_enter(uint64_t h, uint64_t l, uint64_t r) {
    if (only_the_product) {
        PROVE(((uint128_t)h << 64 | l) == school_product(factor_1, factor_2));
        END_OF_PROOF;
        ASSUME(0);
    }
    ghost_high = h; ghost_low = l; ghost_rest = r;
    ghost_quotient = 0; ghost_multiple = 0;
    ghost_entered = 1;
}
#define for(...) ghost_enter(high, low, rest); for (__VA_ARGS__, \
    ghost_quotient = ghost_quotient << 1 | (quotient & 1), ghost_rest = rest, \
    ghost_multiple = (ghost_multiple << 1) + ((quotient & 1) ? divisor : 0))
#include "sc_money.h"
#undef for

/* LOOP _sc_money_muldiv
 * invariant: 0 <= i && i <= 64 && high == ghost_high && __CPROVER_loop_entry(low) == ghost_low
 *   && rest < divisor && rest == ghost_rest && quotient == ghost_quotient
 *   && low == (i == 64 ? 0 : ghost_low << i)
 *   && ghost_multiple <= (((unsigned __int128)high << 64 | ghost_low) >> (64 - i))
 *   && (((unsigned __int128)high << 64 | ghost_low) >> (64 - i)) - ghost_multiple == rest
 * assigns: i, rest, quotient, low, ghost_quotient, ghost_rest, ghost_multiple
 * decreases: 64 - i
 */

/* Whether `quotient` has to be rounded away from zero. */
static _Bool rounds_up(uint64_t whole, uint64_t part, uint64_t of, int negative, sc_rounding_t rounding) {
    uint128_t twice = (uint128_t)part * 2;
    if (part == 0) return 0;
    switch (rounding) {
        case SC_ROUND_HALF_EVEN: return twice > of || (twice == of && whole % 2 == 1);
        case SC_ROUND_HALF_UP:   return twice >= of;
        case SC_ROUND_DOWN:      return 0;
        case SC_ROUND_UP:        return 1;
        case SC_ROUND_FLOOR:     return negative;
        case SC_ROUND_CEILING:   return !negative;
    }
    return 0;
}

/* Every percentage, tax and exchange rate goes through a * b / divisor. The division of the
 * 128-bit product is exact, quotient * divisor + rest is the product and rest < divisor, and
 * all six ways of rounding are right. All numbers.
 *
 * solver: bitwuzla
 * loops: _sc_money_muldiv
 * bug: sc_money.h: if (carry || rest >= divisor) => if (rest >= divisor)
 * bug: sc_money.h: (rest == missing && (quotient & 1)) => rest == missing
 * bug: sc_money.h: if (up && quotient == UINT64_MAX) return -1; =>
 * bug: sc_money.h: if (high >= divisor) return -1; => if (high > divisor) return -1;
 */
PROOF(money_division) {
    uint64_t a = ANY(uint64_t), b = ANY(uint64_t), d = ANY(uint64_t), before = ANY(uint64_t), result = before;
    int negative = ANY(_Bool), rounding = ANY(int);
    ASSUME(rounding >= SC_ROUND_HALF_EVEN && rounding <= SC_ROUND_CEILING);
    ghost_entered = only_the_product = 0;
    int rc = _sc_money_muldiv(a, b, d, negative, (sc_rounding_t)rounding, &result);
    PROVE(rc == 0 || rc == -1);
    PROVE(rc != 0 || ghost_entered);
    if (ghost_entered) {
        uint128_t product = (uint128_t)ghost_high << 64 | ghost_low;
        _Bool up = rounds_up(ghost_quotient, ghost_rest, d, negative, (sc_rounding_t)rounding);
        PROVE(ghost_rest < d);
        PROVE(ghost_multiple <= product && product - ghost_multiple == ghost_rest);
        PROVE((rc == -1) == (up && ghost_quotient == UINT64_MAX));
        PROVE(rc == -1 || result == ghost_quotient + up);
    }
    PROVE(rc == 0 || result == before);
    END_OF_PROOF;
}

/* The product that is divided has all 128 bits, and the calculation stops before the division
 * only if the result cannot fit. All numbers.
 *
 * solver: bitwuzla
 * bug: sc_money.h: uint64_t sum = (middle & 0xFFFFFFFFu) + other; => uint64_t sum = middle + other;
 * bug: sc_money.h: (middle >> 32) + (sum >> 32) => (middle >> 32)
 * bug: sc_money.h: if (high >= divisor) return -1; => if (high + 1 >= divisor) return -1;
 */
PROOF(money_product) {
    uint64_t d = ANY(uint64_t), result;
    factor_1 = ANY(uint64_t);
    factor_2 = ANY(uint64_t);
    only_the_product = 1;
    PROVE(_sc_money_muldiv(factor_1, factor_2, d, 0, SC_ROUND_DOWN, &result) == -1);
    PROVE((uint64_t)(school_product(factor_1, factor_2) >> 64) >= d);
}

/* ====================================================================== */

/* What the two proofs above say about a * b / divisor. */
static uint64_t seen_a, seen_b, seen_divisor;
static int      seen_negative, seen_rounding, model_rc;
static uint64_t model_result;
int model_muldiv(uint64_t a, uint64_t b, uint64_t d, int negative, sc_rounding_t rounding, uint64_t *result) {
    seen_a = a; seen_b = b; seen_divisor = d; seen_negative = negative; seen_rounding = (int)rounding;
    if (d == 0 || ANY(_Bool)) return model_rc = -1;
    *result = model_result = ANY(uint64_t);
    return model_rc = 0;
}

static sc_currency_t any_currency(void) {
    sc_currency_t c;
    for (int i = 0; i < 4; i++) c.code[i] = ANY(char);
    c.decimals = ANY(uint8_t);
    return c;
}
static sc_money_t any_money(void) { return sc_money_minor(ANY(int64_t), any_currency()); }
static __int128 exact(sc_money_t m) { return sc_money_to_minor(m); }
static _Bool fits(__int128 n) { return n >= INT64_MIN && n <= INT64_MAX; }

/* Adding, subtracting and changing the sign is exact. If the result does not fit, or if the
 * currencies differ, it is invalid, and everything calculated from it stays invalid. All
 * amounts, all currencies.
 *
 * unwind: 5
 * bug: sc_money.h: b.minor > 0 ? a.minor > INT64_MAX - b.minor => b.minor > 0 ? a.minor >= INT64_MAX - b.minor
 * bug: sc_money.h: a.minor > INT64_MAX + b.minor => a.minor > INT64_MAX
 * bug: sc_money.h: if (!sc_money_ok(m) || m.minor == INT64_MIN) => if (!sc_money_ok(m))
 * bug: sc_money.h: && a.currency.decimals == b.currency.decimals =>
 */
PROOF(money_add) {
    sc_money_t a = any_money(), b = any_money(), sum = sc_money_add(a, b), difference = sc_money_sub(a, b),
               negated = sc_money_neg(a);
    _Bool same = sc_money_ok(a) && sc_money_ok(b) && a.currency.decimals == b.currency.decimals
              && a.currency.code[0] == b.currency.code[0] && a.currency.code[1] == b.currency.code[1]
              && a.currency.code[2] == b.currency.code[2];
    PROVE(sc_money_ok(sum) == (same && fits(exact(a) + exact(b))));
    PROVE(sc_money_ok(difference) == (same && fits(exact(a) - exact(b))));
    PROVE(sc_money_ok(negated) == (sc_money_ok(a) && fits(-exact(a))));
    PROVE(!sc_money_ok(sum) || exact(sum) == exact(a) + exact(b));
    PROVE(!sc_money_ok(difference) || exact(difference) == exact(a) - exact(b));
    PROVE(!sc_money_ok(negated) || exact(negated) == -exact(a));
    PROVE(!sc_money_ok(sum) || _sc_money_same(sum, a));
    END_OF_PROOF;
}

/* sc_money_ratio() passes on the right sizes, the right sign and the rounding, and the
 * result gets its sign back or is invalid if it does not fit. All amounts and ratios.
 *
 * uses: contract-of-muldiv
 * unwind: 5
 * bug: sc_money.h: (m.minor < 0) ^ (numerator < 0) ^ (denominator < 0) => (m.minor < 0) ^ (numerator < 0)
 * bug: sc_money.h: if (size > (uint64_t)INT64_MAX + (negative != 0)) => if (size > (uint64_t)INT64_MAX + 1)
 * bug: sc_money.h: return n < 0 ? 0 - (uint64_t)n : (uint64_t)n; => return (uint64_t)(n < 0 ? -n : n);
 */
PROOF(money_ratio) {
    sc_money_t m = any_money();
    int64_t top = ANY(int64_t), bottom = ANY(int64_t);
    int rounding = ANY(int);
    ASSUME(rounding >= SC_ROUND_HALF_EVEN && rounding <= SC_ROUND_CEILING);
    model_rc = -1;
    sc_money_t result = sc_money_ratio(m, top, bottom, (sc_rounding_t)rounding);
    _Bool negative = exact(m) < 0;
    if (top < 0)    negative = !negative;
    if (bottom < 0) negative = !negative;
    if (sc_money_ok(m)) {
        PROVE(seen_a == (exact(m) < 0 ? -exact(m) : exact(m)));
        PROVE(seen_b == (top < 0 ? -(__int128)top : top));
        PROVE(seen_divisor == (bottom < 0 ? -(__int128)bottom : bottom));
        PROVE(seen_negative == negative && seen_rounding == rounding);
    }
    __int128 expected = negative ? -(__int128)model_result : (__int128)model_result;
    PROVE(sc_money_ok(result) == (sc_money_ok(m) && model_rc == 0 && fits(expected)));
    PROVE(!sc_money_ok(result) || exact(result) == expected);
    END_OF_PROOF;
}

/* a * b / divisor, rounded down, as the first two proofs say: share * d + rest == a * b. */
int model_share(uint64_t a, uint64_t b, uint64_t d, int negative, sc_rounding_t rounding, uint64_t *result) {
    (void)negative;
    PROVE(rounding == SC_ROUND_DOWN && b == 1 && d >= 1 && d <= 4);
    static uint64_t last_a, last_d, share;                 /* the same question has the same answer */
    if (a != last_a || d != last_d) {
        share = ANY(uint64_t);
        ASSUME(share <= a && (uint128_t)share * d <= a && a - share * d < d);
        last_a = a;
        last_d = d;
    }
    *result = share;
    return 0;
}

static void split_into(size_t count) {
    sc_money_t m = any_money(), parts[4];
    size_t i = ANY(size_t), j = ANY(size_t);
    ASSUME(sc_money_ok(m) && i < count && j < count);
    PROVE(sc_money_split(m, parts, count) == 0);
    __int128 sum = 0;
    for (size_t k = 0; k < count; k++) sum += exact(parts[k]);
    PROVE(sum == exact(m));
    PROVE(sc_money_ok(parts[i]) && _sc_money_same(parts[i], m));
    PROVE(exact(parts[i]) - exact(parts[j]) <= 1);
    PROVE(i >= j || (m.minor < 0 ? parts[i].minor <= parts[j].minor : parts[i].minor >= parts[j].minor));
}

/* No cent is lost: the parts add up to exactly the whole amount, no two parts differ by more than
 * one coin, and the larger ones come first. Every amount, in 1 to 4 equal parts.
 *
 * unwind: 6
 * uses: exact-shares
 * solver: bitwuzla
 * bug: sc_money.h: parts[i].minor += m.minor < 0 ? -1 : 1; => parts[i].minor += 1;
 * bug: sc_money.h: for (size_t i = 0; left > 0 && i < count; i++) { => for (size_t i = 1; left > 0 && i < count; i++) {
 */
PROOF(money_split) {
    switch (ANY(int)) {
        case 1:  split_into(1); break;
        case 2:  split_into(2); break;
        case 3:  split_into(3); break;
        default: split_into(4); break;
    }
    END_OF_PROOF;
}

/* The same for small numbers and any weight. The answers are kept for the proof. */
static uint8_t small_shares[3];
static size_t shares_asked;

int model_small_share(uint64_t a, uint64_t b, uint64_t d, int negative, sc_rounding_t rounding, uint64_t *result) {
    (void)negative;
    PROVE(rounding == SC_ROUND_DOWN && a <= 100 && b <= 7 && d >= 1 && d <= 21 && shares_asked < 3);
    uint8_t share = ANY(uint8_t);
    uint16_t product = (uint16_t)((uint8_t)a * (uint8_t)b);
    ASSUME(share <= 100 && share * (uint8_t)d <= product && product - share * (uint8_t)d < (uint8_t)d);
    small_shares[shares_asked++] = share;
    *result = share;
    return 0;
}

/* The same with weights: the parts add up, and every part is its exact share rounded down, or one
 * coin more. A part without a weight gets nothing. All amounts up to 100 coins, 3 weights up to 7.
 *
 * unwind: 5
 * uses: small-shares
 * solver: bitwuzla
 * bug: sc_money.h: if (weights && weights[i] == 0) continue; =>
 * bug: sc_money.h: total += weights ? weights[i] : 1; => total += weights ? weights[i] : 2;
 * bug: sc_money.h: left -= part; =>
 */
PROOF(money_split_by) {
    sc_money_t m = any_money(), parts[3];
    uint32_t weights[3] = { ANY(uint32_t), ANY(uint32_t), ANY(uint32_t) };
    size_t i = ANY(size_t);
    ASSUME(sc_money_ok(m) && exact(m) >= -100 && exact(m) <= 100 && i < 3);
    ASSUME(weights[0] <= 7 && weights[1] <= 7 && weights[2] <= 7);
    int total = (int)(weights[0] + weights[1] + weights[2]), rc;
    if (ANY(_Bool)) {
        rc = sc_money_split_by(m, weights, parts, 3);
    } else {                                               /* no weights: the same as all equal */
        rc = sc_money_split_by(m, NULL, parts, 3);
        weights[0] = weights[1] = weights[2] = 1;
        total = 3;
    }
    PROVE(rc == (total > 0 ? 0 : -1));
    if (rc == 0) {
        int whole = (int)exact(m), part = (int)exact(parts[i]);
        int more = (whole < 0 ? -part : part) - small_shares[i];        /* than the share rounded down */
        PROVE(exact(parts[0]) + exact(parts[1]) + exact(parts[2]) == whole);
        PROVE(more == 0 || (more == 1 && weights[i] > 0));
    } else {
        PROVE(!sc_money_ok(parts[i]));
    }
    END_OF_PROOF;
}
