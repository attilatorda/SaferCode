/* sc_view.h: text without copies. */
#include "contracts.h"
#include "sc_view.h"

/* Any text of at most `max` bytes. Its memory ends where the text ends. */
static sc_view_t any_text(size_t max) {
    size_t n;
    char *p = any_block(max, &n);
    return sc_view_n(p, n);
}
static void free_text(sc_view_t v) { free((void*)v.data); }

#define ANY_SHORT_VIEW(name, max) \
    ANY_SHORT_TEXT(name##_text, max); \
    sc_view_t name = sc_view_n(name##_text, name##_text_length)

/* A slice is always a part of the text, whatever numbers are passed. Any text, all numbers.
 *
 * bug: sc_view.h: if (start > v.length) start = v.length; =>
 * bug: sc_view.h: if (length > v.length - start) length = v.length - start; => if (start + length > v.length) length = v.length - start;
 */
PROOF(view_slice) {
    sc_view_t v = any_text(ANY_SIZE);
    size_t start = ANY(size_t), length = ANY(size_t);
    sc_view_t s = sc_view_slice(v, start, length);
    PROVE(s.length <= length && s.length <= v.length);
    PROVE((size_t)(s.data - v.data) + s.length <= v.length);
    PROVE(start > v.length ? s.length == 0 : s.data == v.data + start);
    PROVE(start > v.length || s.length == (length < v.length - start ? length : v.length - start));
    free_text(v);
    END_OF_PROOF;
}

/* LOOP sc_view_to_u64
 * invariant: i <= v.length
 * assigns: i, n
 * decreases: v.length - i
 */

/* Reading a number ends, stays inside of the text and sets the result only on success. Any
 * text, any length.
 *
 * loops: sc_view_to_u64
 * bug: sc_view.h: uint64_t n = 0;
 *   if (!out || v.length == 0) return -1;
 *   for (size_t i = 0; i < v.length; i++) => uint64_t n = 0;
 *   if (!out || v.length == 0) return -1;
 *   for (size_t i = 0; i <= v.length; i++)
 */
PROOF(view_number_any_length) {
    sc_view_t v = any_text(ANY_SIZE);
    uint64_t before = ANY(uint64_t), out = before;
    int rc = sc_view_to_u64(v, &out);
    PROVE(rc == 0 || (rc == -1 && out == before));
    PROVE(rc == -1 || v.length > 0);
    free_text(v);
    END_OF_PROOF;
}

/* How many digits the text starts with, and the value of the first i of them. */
static size_t    digits;
static uint128_t value_of[22];

/* LOOP value of sc_view_to_u64
 * invariant: i <= v.length && i <= digits && n == value_of[i] && value_of[i] <= 18446744073709551615ull
 * assigns: i, n
 * decreases: v.length - i
 */

/* A text is accepted exactly if it is a number that fits into 64 bits, and the result is its
 * value. All texts up to 21 characters; the largest number has 20.
 *
 * unwind: 23
 * solver: bitwuzla
 * loops: value
 * bug: sc_view.h: n > (UINT64_MAX - digit) / 10 => n > UINT64_MAX / 10
 * bug: sc_view.h: if (digit > 9 || n => if (digit > 10 || n
 */
PROOF(view_to_u64) {
    ANY_SHORT_VIEW(v, 21);
    uint64_t out = 0;
    digits = 0;
    value_of[0] = 0;
    for (size_t i = 0; i < 21; i++) {
        if (i < v.length && digits == i && v.data[i] >= '0' && v.data[i] <= '9') digits++;
        value_of[i + 1] = digits == i + 1 ? value_of[i] * 10 + (uint128_t)(v.data[i] - '0') : value_of[i];
    }
    _Bool good = v.length > 0 && digits == v.length && value_of[v.length] <= UINT64_MAX;
    PROVE(sc_view_to_u64(v, &out) == (good ? 0 : -1));
    PROVE(!good || out == value_of[v.length]);
    END_OF_PROOF;
}

/* What the proof above says about sc_view_to_u64(). */
static _Bool    digits_ok;
static uint64_t digits_value;
static sc_view_t digits_text;
int model_to_u64(sc_view_t v, uint64_t *out) {
    digits_text = v;
    if (v.length == 0 || !digits_ok) return -1;
    *out = digits_value;
    return 0;
}

/* The sign is right, and all numbers from INT64_MIN to INT64_MAX fit, but no others. Any text.
 *
 * uses: contract-of-to-u64
 * bug: sc_view.h: (negative ? 1 : 0) => 1
 * bug: sc_view.h: if (v.length > 1 && (v.data[0] == '-' => if (v.length > 0 && (v.data[1] == '-'
 * bug: sc_view.h: n == 0 ? 0 : -(int64_t)(n - 1) - 1 => -(int64_t)n
 */
PROOF(view_to_i64) {
    sc_view_t v = any_text(ANY_SIZE);
    int64_t before = ANY(int64_t), out = before;
    digits_ok    = ANY(_Bool);
    digits_value = ANY(uint64_t);
    /* A text that starts with a sign is not a number for sc_view_to_u64(). */
    _Bool sign = v.length > 0 && (v.data[0] == '-' || v.data[0] == '+'), negative = sign && v.data[0] == '-';
    if (sign && v.length == 1) digits_ok = 0;
    int rc = sc_view_to_i64(v, &out);
    __int128 value = negative ? -(__int128)digits_value : (__int128)digits_value;
    PROVE(rc == (v.length > 0 && digits_ok && value >= INT64_MIN && value <= INT64_MAX ? 0 : -1));
    PROVE(out == (rc == 0 ? value : before));
    PROVE(v.length == 0 || digits_text.data == v.data + (sign && v.length > 1));
    free_text(v);
    END_OF_PROOF;
}

/* Searching, for texts of any length. The proof picks any place and supposes that the search
 * text is there. Then the search must not go past it. */
static sc_view_t searched, wanted;
static size_t    any_place, any_offset;
static _Bool     supposed;
static _Bool is_wanted(const char *p) { return supposed && p == searched.data + any_place; }

/* The definition of memchr: the first place with this byte, so it is not at any place before. */
void *model_memchr(const void *block, int byte, size_t n) {
    const char *p = (const char*)block;
    PROVE(n == 0 || __CPROVER_r_ok(p, n));
    size_t at = ANY(size_t), before = any_place - (size_t)(p - searched.data);
    _Bool found = ANY(_Bool);
    ASSUME(!found || (at < n && p[at] == (char)byte));
    if (any_place >= (size_t)(p - searched.data) && before < (found ? at : n)) ASSUME(p[before] != (char)byte);
    return found ? (void*)(p + at) : NULL;
}
/* The definition of memcmp: 0 if all bytes are the same, or else there is a difference. */
int model_memcmp(const void *block_a, const void *block_b, size_t n) {
    const char *a = (const char*)block_a, *b = (const char*)block_b;
    PROVE(n == 0 || (__CPROVER_r_ok(a, n) && __CPROVER_r_ok(b, n)));
    size_t difference = ANY(size_t);
    if (ANY(_Bool)) {
        ASSUME(difference < n && a[difference] != b[difference]);
        ASSUME(!is_wanted(a));                    /* there all bytes are the same */
        return 1;
    }
    ASSUME(any_offset >= n || a[any_offset] == b[any_offset]);
    return 0;
}

/* LOOP sc_view_find
 * invariant: at <= v.length && (!supposed || at <= any_place)
 * assigns: at
 * decreases: v.length - at
 */
/* LOOP sc_view_rfind
 * invariant: at <= v.length - what.length + 1 && (!supposed || at > any_place)
 * assigns: at
 * decreases: at
 */

/* sc_view_find() gives the first place, sc_view_rfind() the last one, and NOT_FOUND only if
 * there is none. Any text, any search text, any length.
 *
 * uses: definition-of-memchr
 * loops: sc_view_find sc_view_rfind
 * solver: cadical
 * bug: sc_view.h: v.length - at - what.length + 1) => v.length - at - what.length)
 * bug: sc_view.h: for (size_t at = v.length - what.length + 1; at-- > 0; ) => for (size_t at = v.length - what.length; at-- > 0; )
 * bug: sc_view.h: what.length <= v.length - at; at++) => what.length <= v.length - at; at += 2)
 */
PROOF(view_find) {
    sc_view_t v = any_text(ANY_SIZE), what = any_text(ANY_SIZE);
    searched   = v;
    wanted     = what;
    supposed   = ANY(_Bool);
    any_place  = ANY(size_t);
    any_offset = ANY(size_t);
    ASSUME(any_place <= v.length);
    if (supposed) {
        ASSUME(what.length <= v.length - any_place);
        ASSUME(what.length == 0 || v.data[any_place] == what.data[0]);
    }
    size_t first = sc_view_find(v, what), last = sc_view_rfind(v, what);
    if (first != SC_VIEW_NOT_FOUND) {
        PROVE(first <= v.length && what.length <= v.length - first);
        PROVE(any_offset >= what.length || v.data[first + any_offset] == what.data[any_offset]);
    }
    if (last != SC_VIEW_NOT_FOUND) {
        PROVE(last <= v.length && what.length <= v.length - last);
        PROVE(any_offset >= what.length || v.data[last + any_offset] == what.data[any_offset]);
    }
    if (supposed) {
        PROVE(first != SC_VIEW_NOT_FOUND && first <= any_place);
        PROVE(last != SC_VIEW_NOT_FOUND && last >= any_place);
    }
    free_text(v);
    free_text(what);
    END_OF_PROOF;
}

/* What the proof above says about sc_view_find(). */
size_t model_find(sc_view_t v, sc_view_t what) {
    size_t at = ANY(size_t);
    if (what.length == 0) return 0;
    if (what.length > v.length || ANY(_Bool)) return SC_VIEW_NOT_FOUND;
    ASSUME(at <= v.length - what.length);
    ASSUME(any_offset >= what.length || v.data[at + any_offset] == what.data[any_offset]);
    return at;
}

static size_t any_index;      /* stands for every position */

/* White space, as isspace() defines it in the "C" locale. */
static _Bool white(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

/* LOOP sc_view_trim_start
 * invariant: n <= v.length
 *   && (any_index >= n || v.data[any_index] == ' ' || (v.data[any_index] >= 9 && v.data[any_index] <= 13))
 * assigns: n
 * decreases: v.length - n
 */
/* LOOP sc_view_trim_end
 * invariant: v.length <= __CPROVER_loop_entry(v.length)
 *   && (any_index < v.length || any_index >= __CPROVER_loop_entry(v.length)
 *       || v.data[any_index] == ' ' || (v.data[any_index] >= 9 && v.data[any_index] <= 13))
 * assigns: v.length
 * decreases: v.length
 */

/* Trimming removes only white space, and all of it at both ends. Any text, any length.
 *
 * loops: sc_view_trim_start sc_view_trim_end
 * bug: sc_view.h: while (n < v.length && _sc_is_space(v.data[n])) n++; => while (n <= v.length && _sc_is_space(v.data[n])) n++;
 * bug: sc_view.h: while (v.length > 0 && _sc_is_space => while (v.length > 1 && _sc_is_space
 * bug: sc_view.h: c >= '\t' && c <= '\r' => c >= '\t' && c < '\r'
 */
PROOF(view_trim) {
    sc_view_t v = any_text(ANY_SIZE);
    any_index = ANY(size_t);
    sc_view_t t = sc_view_trim_start(v);
    size_t start = (size_t)(t.data - v.data);
    PROVE(start + t.length == v.length);
    PROVE(t.length == 0 || !white(t.data[0]));
    PROVE(any_index >= start || white(v.data[any_index]));
    t = sc_view_trim_end(v);
    PROVE(t.data == v.data && t.length <= v.length);
    PROVE(t.length == 0 || !white(t.data[t.length - 1]));
    PROVE(any_index < t.length || any_index >= v.length || white(v.data[any_index]));
    free_text(v);
    END_OF_PROOF;
}

/* Splitting loses nothing: the part, the separator and the rest are next to each other. Each
 * call makes the rest shorter, so that the loop ends. Any text, any separator.
 *
 * uses: contract-of-find
 * bug: sc_view.h: *rest = sc_view_from(*rest, at + separator.length); => *rest = sc_view_from(*rest, at + 1);
 * bug: sc_view.h: { rest->data = NULL; rest->length = 0; } => { rest->length = 0; }
 */
PROOF(view_split) {
    sc_view_t v = any_text(ANY_SIZE), separator = any_text(ANY_SIZE), rest = v, part;
    any_offset = ANY(size_t);
    PROVE(sc_view_split(&rest, separator, &part) == 1);
    PROVE(part.data == v.data && part.length <= v.length);
    if (rest.data) {
        PROVE(any_offset >= separator.length || v.data[part.length + any_offset] == separator.data[any_offset]);
        PROVE(rest.data == v.data + part.length + separator.length);
        PROVE(rest.length == v.length - part.length - separator.length && rest.length < v.length);
    } else {
        PROVE(part.length == v.length && rest.length == 0);
        PROVE(sc_view_split(&rest, separator, &part) == 0);
    }
    free_text(v);
    free_text(separator);
    END_OF_PROOF;
}

/* The order of texts is a real order: equal means equal, turning it round changes the sign,
 * and a < b < c gives a < c. So sorting works. All texts up to 3 bytes.
 *
 * unwind: 5
 * bug: sc_view.h: return cmp != 0 ? cmp : (a.length > b.length) - (a.length < b.length); => return cmp != 0 ? cmp : (a.length > b.length);
 * bug: sc_view.h: size_t common = a.length < b.length ? a.length : b.length; => size_t common = a.length;
 */
PROOF(view_compare) {
    ANY_SHORT_VIEW(a, 3);
    ANY_SHORT_VIEW(b, 3);
    ANY_SHORT_VIEW(c, 3);
    int ab = sc_view_compare(a, b), ba = sc_view_compare(b, a), bc = sc_view_compare(b, c), ac = sc_view_compare(a, c);
    PROVE((ab == 0) == sc_view_equal(a, b));
    PROVE((ab < 0) == (ba > 0) && (ab > 0) == (ba < 0));
    PROVE(!(ab <= 0 && bc <= 0) || ac <= 0);
    END_OF_PROOF;
}

/* Is `what` at this place? */
static _Bool is_at(sc_view_t v, sc_view_t what, size_t at) {
    if (at > v.length || what.length > v.length - at) return 0;
    for (size_t i = 0; i < what.length; i++)
        if (v.data[at + i] != what.data[i]) return 0;
    return 1;
}
/* The same answer as sc_view_find(), but found in a simpler way. */
size_t simple_find(sc_view_t v, sc_view_t what) {
    for (size_t at = 0; at <= v.length; at++)
        if (is_at(v, what, at)) return at;
    return SC_VIEW_NOT_FOUND;
}

/* sc_view_replace() fills exactly the memory that it asked for, and the result is the text with
 * the new part in each place. All texts up to 3 bytes, `from` and `to` up to 2 bytes.
 *
 * unwind: 6
 * uses: contract-of-alloc simple-find
 * solver: bitwuzla
 * bug: sc_view.h: v.length - count * from.length => v.length - from.length
 * bug: sc_view.h: memcpy(out, to.data, to.length); out += to.length; => memcpy(out, to.data, to.length); out += 1;
 */
PROOF(view_replace) {
    ANY_SHORT_VIEW(v, 3);
    ANY_SHORT_VIEW(from, 2);
    ANY_SHORT_VIEW(to, 2);
    char   expected[6];
    size_t n = 0;
    for (size_t at = 0; at < v.length; ) {
        if (from.length > 0 && is_at(v, from, at)) {
            for (size_t i = 0; i < to.length; i++) expected[n++] = to.data[i];
            at += from.length;
        } else {
            expected[n++] = v.data[at++];
        }
    }
    SC_String *s = sc_view_replace(v, from, to);
    if (s) {
        size_t k = ANY(size_t);
        PROVE(s->length == n);
        ASSUME(k < n);
        PROVE(s->data[k] == expected[k]);
    }
    sc_string_free(s);
    END_OF_PROOF;
}
