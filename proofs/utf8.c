/* sc_utf8.h: Unicode, also when the text is broken. */
#include "contracts.h"
#include "sc_utf8.h"

static _Bool is_character(uint32_t c) { return c < 0xD800 || (c > 0xDFFF && c <= 0x10FFFF); }

/* The definition in the Unicode standard, written in another way than in the header: the
 * number of bytes of the character at the start, or 0 if there is no valid one. */
static size_t announced(unsigned char first) {
    return first < 0x80 ? 1 : first >> 5 == 6 ? 2 : first >> 4 == 14 ? 3 : first >> 3 == 30 ? 4 : 0;
}
static uint32_t first_bits(unsigned char first, size_t length) {
    return length == 1 ? first : length == 2 ? first & 31 : length == 3 ? first & 15 : first & 7;
}
static const uint32_t smallest[5] = { 0, 0, 0x80, 0x800, 0x10000 };

static size_t well_formed(const unsigned char *s, size_t n, uint32_t *character) {
    size_t length = announced(s[0]);
    uint32_t c = first_bits(s[0], length);
    if (length == 0 || length > n) return 0;
    for (size_t i = 1; i < 4; i++) {
        if (i >= length) break;
        if (s[i] >> 6 != 2) return 0;
        c = c * 64 + (s[i] & 63);
    }
    if ((length > 1 && c < smallest[length]) || !is_character(c)) return 0;
    *character = c;
    return length;
}

/* Could the first k bytes be the beginning of a longer character? The bits that are missing can
 * be anything from all 0 to all 1, which gives a range of numbers. */
static _Bool can_begin(const unsigned char *s, size_t k) {
    size_t length = announced(s[0]);
    uint32_t low = first_bits(s[0], length);
    if (k >= length) return 0;
    for (size_t i = 1; i < 3; i++) {
        if (i >= k) break;
        if (s[i] >> 6 != 2) return 0;
        low = low * 64 + (s[i] & 63);
    }
    low <<= 6 * (length - k);
    uint32_t high = low | ((1u << 6 * (length - k)) - 1);
    return high >= smallest[length] && low <= 0x10FFFF && !(low >= 0xD800 && high <= 0xDFFF);
}

/* If there is no valid character: how many bytes become one U+FFFD. The Unicode standard
 * (chapter 3.9) recommends as many as could begin a character, and at least one. */
static size_t broken_part(const unsigned char *s, size_t n) {
    return n >= 3 && can_begin(s, 3) ? 3 : n >= 2 && can_begin(s, 2) ? 2 : 1;
}

/* Every character survives being written and read, and what is written is valid. Other
 * numbers become U+FFFD. All 2^32 numbers.
 *
 * unwind: 5
 * bug: sc_utf8.h: if (c < 0x800) { => if (c <= 0x800) {
 * bug: sc_utf8.h: c > 0x10FFFF || (c >= 0xD800 => c > 0x10FFFF || (c > 0xD800
 * bug: sc_utf8.h: if (c == 0xF4) highest = 0x8F; => if (c == 0xF4) highest = 0x8E;
 */
PROOF(utf8_round_trip) {
    uint32_t c = ANY(uint32_t), back = 0, specified = 0;
    char bytes[4];
    int broken = 0;
    size_t n = sc_utf8_encode(c, bytes);
    uint32_t expected = is_character(c) ? c : SC_UTF8_REPLACEMENT;
    PROVE(well_formed((const unsigned char*)bytes, n, &specified) == n && specified == expected);
    PROVE(_sc_utf8_decode(bytes, n, &back, &broken) == n && back == expected && !broken);
    END_OF_PROOF;
}

/* Reading accepts exactly what the Unicode standard allows. Broken text gives U+FFFD and
 * skips as many bytes as the standard recommends: at least one, and never one that could start
 * a character. It reads nothing behind the end. All bytes, any length.
 *
 * unwind: 5
 * solver: cadical
 * bug: sc_utf8.h: if (c == 0xE0) lowest  = 0xA0; =>
 * bug: sc_utf8.h: if (c == 0xED) highest = 0x9F; =>
 * bug: sc_utf8.h: if (i >= n || s[i] < lowest => if (i > n || s[i] < lowest
 * bug: sc_utf8.h: c >= 0xC2 && c <= 0xDF => c >= 0xC0 && c <= 0xDF
 * bug: sc_utf8.h: return i; => return 1;
 */
PROOF(utf8_decode) {
    size_t n, k = ANY(size_t);
    char *text = any_block(ANY_SIZE, &n);
    ASSUME(n > 0);
    uint32_t c = 0, specified = 0;
    int broken = 0;
    size_t length = well_formed((const unsigned char*)text, n, &specified);
    size_t used = _sc_utf8_decode(text, n, &c, &broken);
    PROVE(used >= 1 && used <= 4 && used <= n);
    PROVE(broken == (length == 0));
    PROVE(used == (length > 0 ? length : broken_part((const unsigned char*)text, n)));
    PROVE(c == (length > 0 ? specified : SC_UTF8_REPLACEMENT));
    ASSUME(k >= 1 && k < used);
    PROVE(((unsigned char)text[k] & 0xC0) == 0x80);
    free(text);
    END_OF_PROOF;
}

/* What the proof above says about _sc_utf8_decode(). */
size_t model_decode(const char *text, size_t n, uint32_t *character, int *broken) {
    size_t length = well_formed((const unsigned char*)text, n, character);
    if (length > 0) return length;
    *character = SC_UTF8_REPLACEMENT;
    if (broken) *broken = 1;
    return broken_part((const unsigned char*)text, n);
}
/* The same without looking at the text. */
size_t model_decode_length(const char *text, size_t n, uint32_t *character, int *broken) {
    PROVE(n > 0 && __CPROVER_r_ok(text, n));
    *character = ANY(uint32_t);
    if (broken && ANY(_Bool)) *broken = 1;
    size_t length = ANY(size_t);
    ASSUME(length >= 1 && length <= 4 && length <= n);
    return length;
}

/* LOOP sc_utf8_valid
 * invariant: i <= text.length
 * assigns: i, c, broken
 * decreases: text.length - i
 */

/* sc_utf8_valid() ends and stays inside of the text. Any bytes, any length.
 *
 * uses: length-of-decode
 * loops: sc_utf8_valid
 * bug: sc_utf8.h: text.length - i, &c, &broken => text.length, &c, &broken
 */
PROOF(utf8_valid_any_length) {
    size_t n;
    char *text = any_block(ANY_SIZE, &n);
    int valid = sc_utf8_valid(sc_view_n(text, n));
    PROVE(valid == 0 || valid == 1);
    free(text);
    END_OF_PROOF;
}

/* sc_utf8_valid() says yes exactly if the text consists of valid characters, and
 * sc_utf8_count() counts them. All texts up to 6 bytes.
 *
 * unwind: 8
 * uses: contract-of-decode
 * bug: sc_utf8.h: i < text.length && !broken => i + 1 < text.length && !broken
 * bug: sc_utf8.h: rest->length -= n; => rest->length -= n > 1 ? 1 : n;
 */
PROOF(utf8_valid) {
    ANY_SHORT_TEXT(text, 6);
    size_t n = text_length, at = 0, count = 0;
    _Bool valid = 1;
    while (at < n && valid) {
        uint32_t c;
        size_t length = well_formed((const unsigned char*)text + at, n - at, &c);
        valid = length > 0;
        at   += length;
        count++;
    }
    PROVE(sc_utf8_valid(sc_view_n(text, n)) == valid);
    PROVE(!valid || sc_utf8_count(sc_view_n(text, n)) == count);
    END_OF_PROOF;
}

/* sc_utf8_cut() gives as much as fits into the limit, and never half a character: the cut is at
 * the last border between two characters that is not behind the limit. Also if the text is broken;
 * then each broken part counts as a character, as for sc_utf8_next(). A valid text stays valid.
 * All texts up to 7 bytes, any limit.
 *
 * unwind: 9
 * uses: contract-of-decode
 * bug: sc_utf8.h: max_bytes - end < 3 => max_bytes - end < 2
 * bug: sc_utf8.h: &c, NULL) <= max_bytes) => &c, NULL) < max_bytes)
 * bug: sc_utf8.h: if (text.length <= max_bytes) return text; => if (text.length < max_bytes) return text;
 */
PROOF(utf8_cut) {
    ANY_SHORT_TEXT(text, 7);
    size_t n = text_length, limit = ANY(size_t), border = 0;
    sc_view_t all = sc_view_n(text, n), rest = all, cut = sc_utf8_cut(all, limit);
    for (uint32_t c; sc_utf8_next(&rest, &c); )
        if (n - rest.length <= limit) border = n - rest.length;
    PROVE(cut.length == border && (cut.data == text || border == 0));
    PROVE(!sc_utf8_valid(all) || sc_utf8_valid(cut));
    END_OF_PROOF;
}

/* Every character survives the way to UTF-16 and back, and the memory is exactly as large as
 * needed. All characters; all texts of two characters.
 *
 * unwind: 10
 * uses: contract-of-alloc
 * solver: bitwuzla
 * bug: sc_utf8.h: length += c >= 0x10000 ? 2 : 1 => length += 1
 * bug: sc_utf8.h: 0x10000 + ((c - 0xD800) << 10) => 0x10000 + ((c - 0xD800) << 9)
 */
PROOF(utf16_round_trip) {
    uint32_t first = ANY(uint32_t), second = ANY(uint32_t), c;
    char bytes[8];
    ASSUME(is_character(first) && is_character(second));
    size_t n = sc_utf8_encode(first, bytes);
    n += sc_utf8_encode(second, bytes + n);
    size_t units = 0;
    uint16_t *wide = sc_utf8_to_utf16(sc_view_n(bytes, n), &units);
    if (wide) {
        PROVE(units == (first > 0xFFFF ? 2u : 1u) + (second > 0xFFFF ? 2u : 1u));
        PROVE(wide[units] == 0);
        SC_String *back = sc_utf8_from_utf16(wide, units);
        if (back) {
            sc_view_t rest = sc_view_of(back);
            PROVE(sc_utf8_next(&rest, &c) && c == first);
            PROVE(sc_utf8_next(&rest, &c) && c == second);
            PROVE(rest.length == 0);
        }
        FREE(back);
    }
    FREE(wide);
    END_OF_PROOF;
}
