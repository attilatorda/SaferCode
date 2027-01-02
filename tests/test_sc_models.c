/*
 * Validation against models: thousands of random operations, and after each one the
 * result must be the same as that of a second implementation, which is slow and so
 * simple that it is easy to see that it is right.
 *
 * The operations are the same in every run. To try others:
 *     SC_TEST_SEED=42 ctest --test-dir build -R models
 * A failure prints its seed and its step.
 */
#include "sc_test.h"
#include "sc_arena.h"
#include "sc_map.h"
#include "sc_memfile.h"
#include "sc_money.h"
#include "sc_pool.h"
#include "sc_rc.h"
#include "sc_reader.h"
#include "sc_ringbuf.h"
#include "sc_signal.h"
#include "sc_string.h"
#include "sc_string_builder.h"
#include "sc_utf8.h"
#include "sc_vec.h"
#include "sc_view.h"

/* ---- random numbers -------------------------------------------------------- */
static uint64_t seed, state;
static int      step;
static uint64_t random_bits(void) {                     /* splitmix64 */
    uint64_t x = state += UINT64_C(0x9E3779B97F4A7C15);
    x = (x ^ (x >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94D049BB133111EB);
    return x ^ (x >> 31);
}
static size_t  below(size_t n)       { return n ? (size_t)(random_bits() % n) : 0; }
static int     one_in(size_t n)      { return below(n) == 0; }
/* Small and very large numbers are equally likely. */
static int64_t random_i64(unsigned bits) { int64_t n = (int64_t)(random_bits() >> (64 - 1 - below(bits))); return one_in(2) ? -n : n; }

static const char *differs(int line, const char *what) {
    char text[256];
    (void)snprintf(text, sizeof text, "%s (step %d, SC_TEST_SEED=%llu)", what, step, (unsigned long long)seed);
    return sc_test_failure(__FILE__, line, text);
}
#define SAME(cond) do { if (!(cond)) return differs(__LINE__, #cond); } while (0)
#define STEPS(n)   for (step = 0; step < (n); step++)

/* ---- vectors ------------------------------------------------------------------ */
typedef struct { int n; char rest[300]; } big_t;
static big_t big(int n) { big_t b; b.n = n; memset(b.rest, n & 0x7F, sizeof b.rest); return b; }
TEST(models_vec) {
    static int model[300];
    size_t     count = 0;
    int       *v = NULL;
    big_t     *w = NULL;                                /* the same, with large elements */
    STEPS(20000) {
        size_t at = below(count + 1), from = below(count + 1), n = below(count - from + 1);
        int    value = (int)below(1000000);
        switch (count > 200 ? 4 + below(5) : below(7)) {        /* only smaller from there */
            case 0: case 1:
                SAME(SC_VEC_PUSH(v, value) == 0 && SC_VEC_PUSH(w, big(value)) == 0);
                model[count++] = value;
                break;
            case 2:                                     /* one of its own elements */
                if (from == count) break;
                SAME(SC_VEC_INSERT(v, at, v[from]) == 0 && SC_VEC_INSERT(w, at, w[from]) == 0);
                value = model[from];
                for (size_t i = count++; i > at; i--) model[i] = model[i - 1];
                model[at] = value;
                break;
            case 3:                                     /* a part of itself */
                if (n > 20) n = 20;
                SAME(SC_VEC_APPEND(v, v ? v + from : v, n) == 0 && SC_VEC_APPEND(w, w ? w + from : w, n) == 0);
                for (size_t i = 0; i < n; i++) model[count + i] = model[from + i];
                count += n;
                break;
            case 4: case 7:
                if (at == count) break;
                SC_VEC_REMOVE(v, at);
                SC_VEC_REMOVE(w, at);
                count--;
                for (size_t i = at; i < count; i++) model[i] = model[i + 1];
                break;
            case 5:
                if (at == count) break;
                SC_VEC_REMOVE_SWAP(v, at);
                SC_VEC_REMOVE_SWAP(w, at);
                model[at] = model[--count];
                break;
            case 6:
                if (count == 0) break;
                value = model[--count];
                SAME(SC_VEC_POP(v) == value && SC_VEC_POP(w).n == value);
                break;
            case 8:
                if (!one_in(20)) break;
                SAME(SC_VEC_RESIZE(v, at) == 0 && SC_VEC_RESIZE(w, at) == 0);
                count = at;
                break;
        }
        SAME(SC_VEC_LEN(v) == count && SC_VEC_LEN(w) == count && SC_VEC_CAPACITY(v) >= count);
        if (count > 0) SAME(memcmp(v, model, count * sizeof *v) == 0);
        size_t i = 0;
        SC_VEC_FOREACH(big_t, b, w) { SAME(b->n == model[i] && b->rest[0] == (b->n & 0x7F) && b->rest[299] == b->rest[0]); i++; }
        SAME(i == count);
    }
    SC_VEC_FREE(v);
    SC_VEC_FREE(w);
    PASS();
}

/* ---- maps ----------------------------------------------------------------------- */
SC_STRMAP_DEFINE(counts, int);
TEST(models_map) {
    static struct { int key, value; } model[400];       /* in the order of the map */
    size_t   count = 0;
    counts_t m = { 0 };
    counts_init(&m);
    STEPS(40000) {
        char   name[64];
        int    key = (int)below(400), value = (int)below(1000);
        size_t at = 0;
        /* of very different lengths, and some are the beginning of others */
        (void)snprintf(name, sizeof name, "%0*d", 1 + key % 40, key);
        sc_view_t text = sc_view(name);
        while (at < count && model[at].key != key) at++;
        switch (below(6)) {
            case 0: case 1:
                SAME(counts_put(&m, text, value) == 0);
                if (at == count) { model[at].key = key; count++; }
                model[at].value = value;
                break;
            case 2: {
                int *found = counts_add(&m, text);
                SAME(found && (at == count ? *found == 0 : *found == model[at].value));
                if (at == count) { model[at].key = key; model[at].value = 0; count++; }
                model[at].value = ++*found;
                break;
            }
            case 3: case 4:
                SAME(counts_remove(&m, text) == (at < count));
                if (at < count) model[at] = model[--count];        /* the last one takes its place */
                break;
            case 5:
                if (one_in(2000)) { counts_clear(&m); count = 0; }
                break;
        }
        for (at = 0; at < count && model[at].key != key; at++) {}
        const int *now = counts_get(&m, text);
        SAME(m.count == count && counts_has(&m, text) == (at < count) && (now != NULL) == (at < count));
        if (now) SAME(*now == model[at].value);
        if (step % 64) continue;
        for (size_t i = 0; i < count; i++) {
            (void)snprintf(name, sizeof name, "%0*d", 1 + model[i].key % 40, model[i].key);
            SAME(sc_view_equal(m.entries[i].key, sc_view(name)) && m.entries[i].value == model[i].value);
        }
    }
    counts_free(&m);
    PASS();
}

/* ---- memory ------------------------------------------------------------------------ */
/* Blocks from four places at once, with a pattern in each. Nobody may lose or share a
 * byte, and REALLOC and FREE have to find out where a block came from. */
TEST(models_alloc) {
    struct { unsigned char *at; size_t size; unsigned char first; } block[64];
    _Alignas(16) unsigned char buffer[4000];
    sc_arena_t arena, stack;
    sc_pool_t  pool;
    memset(block, 0, sizeof block);
    ASSERT_INT(0, sc_arena_init(&arena, 300)); ASSERT_INT(0, sc_pool_init(&pool, 48, 8));
    sc_arena_init_hybrid(&stack, buffer, sizeof buffer);
    sc_allocator_t *const scope[] = { sc_heap_allocator(), &arena.allocator, &stack.allocator, &pool.allocator };
    STEPS(60000) {
        size_t i = below(64), size = 1 + (one_in(50) ? below(5000) : below(70)), same = 0, k = 0;
        unsigned char *p = NULL, fill = (unsigned char)below(256);
        int kind = (int)below(3);
        for (k = 0; k < block[i].size; k++) SAME(block[i].at[k] == (unsigned char)(block[i].first + k));
        SC_WITH_ALLOCATOR(scope[below(4)]) {
            if (!block[i].at)   p = kind ? ALLOC(size) : CALLOC(1, size);
            else if (kind == 0) FREE(block[i].at);
            else                p = REALLOC(block[i].at, size);
        }
        if (block[i].at && kind == 0) { block[i].at = NULL; block[i].size = 0; continue; }
        SAME(p && (uintptr_t)p % SC_TEST_ALIGNMENT == 0 && sc_alloc_size(p) == size);
        same = block[i].size < size ? block[i].size : size;
        for (k = 0; k < same; k++) SAME(p[k] == (unsigned char)(block[i].first + k));
        if (!block[i].at && kind == 0) for (k = 0; k < size; k++) SAME(p[k] == 0);
        for (k = 0; k < size; k++) p[k] = (unsigned char)(fill + k);
        block[i].at    = p;
        block[i].size  = size;
        block[i].first = fill;
    }
    ASSERT_INT(0, sc_sentinel_check_all());
    for (int i = 0; i < 64; i++) FREE(block[i].at);
    ASSERT_INT(0, sc_pool_live(&pool));
    sc_pool_destroy(&pool);
    sc_arena_destroy(&stack);
    sc_arena_destroy(&arena);
    PASS();
}

/* Who owns what, counted by hand. */
static int destroyed[8];
static void mark(void *object) { destroyed[*(int*)object] = 1; }
TEST(models_rc) {
    struct { int *object; int strong, weak; sc_weak_t *watcher; } model[8];
    memset(model, 0, sizeof model);
    STEPS(40000) {
        int i = (int)below(8);
        int alive = model[i].strong > 0;
        switch (below(5)) {
            case 0:
                if (alive || model[i].weak) break;
                model[i].object = SC_RC_NEW(int, mark);
                SAME(model[i].object);
                *model[i].object = i;
                destroyed[i]     = 0;
                model[i].strong  = 1;
                break;
            case 1:
                if (alive) { SAME(sc_rc_retain(model[i].object) == model[i].object); model[i].strong++; }
                break;
            case 2:
                if (!alive) break;
                sc_rc_release(model[i].object);
                model[i].strong--;
                SAME(destroyed[i] == (model[i].strong == 0));
                break;
            case 3:
                if (model[i].weak == 0 && alive) {
                    model[i].watcher = sc_rc_weak(model[i].object);
                    SAME(model[i].watcher);
                    model[i].weak = 1;
                } else if (model[i].weak && one_in(3)) {
                    sc_weak_release(model[i].watcher);
                    model[i].weak = 0;
                }
                break;
            case 4:
                if (!model[i].weak) break;
                int *locked = sc_weak_lock(model[i].watcher);
                SAME(locked == (alive ? model[i].object : NULL));
                if (locked) model[i].strong++;
                break;
        }
        if (model[i].strong > 0) SAME(sc_rc_count(model[i].object) == (size_t)model[i].strong && !destroyed[i]);
    }
    for (int i = 0; i < 8; i++) {
        while (model[i].strong-- > 0) sc_rc_release(model[i].object);
        if (model[i].weak) sc_weak_release(model[i].watcher);
    }
    PASS();
}

/* ---- text --------------------------------------------------------------------------- */
static size_t random_text(char *out, size_t most, const char *alphabet) {
    size_t n = below(most + 1), letters = strlen(alphabet);
    for (size_t i = 0; i < n; i++) out[i] = alphabet[below(letters)];
    return n;
}
static int here(const char *text, size_t length, size_t at, const char *what, size_t what_length) {
    for (size_t i = 0; i < what_length; i++) if (at + i >= length || text[at + i] != what[i]) return 0;
    return 1;
}
TEST(models_view) {
    STEPS(60000) {
        char   a[24], b[4], with[4], joined[200];
        size_t la = random_text(a, sizeof a, "ab ,A\n"), lb = random_text(b, sizeof b, "ab ,A"), lw = random_text(with, sizeof with, "xy");
        size_t first = SC_VIEW_NOT_FOUND, last = SC_VIEW_NOT_FOUND, n = 0, count = 0, i;
        sc_view_t va = sc_view_n(a, la), vb = sc_view_n(b, lb), rest = va, part;
        for (i = 0; i <= la; i++) if (here(a, la, i, b, lb)) { if (first == SC_VIEW_NOT_FOUND) first = i; last = i; }
        SAME(sc_view_find(va, vb) == first && sc_view_rfind(va, vb) == last);
        SAME(sc_view_contains(va, vb) == (first != SC_VIEW_NOT_FOUND));
        SAME(sc_view_starts_with(va, vb) == here(a, la, 0, b, lb));
        SAME(sc_view_ends_with(va, vb) == (la >= lb && here(a, la, la - lb, b, lb)));
        SAME(sc_view_equal(va, vb) == (la == lb && here(a, la, 0, b, lb)));
        for (i = 0; i < la && i < lb && a[i] == b[i]; i++) {}
        int order = i < la && i < lb ? (a[i] > b[i] ? 1 : -1) : (la > lb) - (la < lb), got = sc_view_compare(va, vb);
        SAME((got > 0) - (got < 0) == order && sc_view_equal_nocase(va, va));

        /* Split and put together again: the same text, and no separator is left in a part. */
        while (lb > 0 && sc_view_split(&rest, vb, &part)) {
            if (count++) { memcpy(joined + n, b, lb); n += lb; }
            SAME(!sc_view_contains(part, vb));
            if (part.length) memcpy(joined + n, part.data, part.length);
            n += part.length;
        }
        if (lb > 0) SAME(count > 0 && n == la && memcmp(joined, a, la) == 0);

        /* Replace from left to right. */
        for (i = n = 0; i < la; ) {
            if (lb > 0 && here(a, la, i, b, lb)) { memcpy(joined + n, with, lw); n += lw; i += lb; }
            else joined[n++] = a[i++];
        }
        SC_String *s = sc_view_replace(va, vb, sc_view_n(with, lw));
        SAME(s && s->length == n && memcmp(s->data, joined, n) == 0);
        sc_string_free(s);

        for (i = 0; i < la && strchr(" \n", a[i]); i++) {}
        for (n = la; n > i && strchr(" \n", a[n - 1]); n--) {}
        part = sc_view_trim(va);
        SAME(part.length == n - i && here(a, la, i, part.data, part.length));
    }
    PASS();
}

/* Strings that grow, also by parts of themselves. */
TEST(models_string) {
    static char model[3000];
    size_t      length = 0;
    SC_String  *s = NULL;
    char       *c = NULL;
    STEPS(30000) {
        char   more[16];
        size_t n = random_text(more, sizeof more - 1, "abc"), from = below(length + 1);
        more[n] = '\0';
        if (length > 1400) { sc_string_free(s); FREE_PTR(c); s = NULL; length = 0; }
        if (length > 0 && one_in(3)) {
            n = length - from;
            SAME(sc_string_append(&s, s->data + from, n) == 0 && sc_cstr_append(&c, c + from) == 0);
            memcpy(model + length, model + from, n);
        } else {
            SAME(sc_string_append(&s, more, n) == 0 && sc_cstr_append(&c, more) == 0);
            memcpy(model + length, more, n);
        }
        length += n;
        SAME(s->length == length && memcmp(s->data, model, length) == 0);
        SAME(strlen(c) == length && memcmp(c, model, length) == 0);
    }
    sc_string_free(s);
    FREE(c);
    PASS();
}

/* Numbers: what strtoll() says, if the text is a number and nothing else. */
TEST(models_numbers) {
    STEPS(100000) {
        char    text[64];
        int64_t n = random_i64(64), back = 0;
        size_t  length = (size_t)snprintf(text, sizeof text, "%lld", (long long)n);
        SAME(sc_view_to_i64(sc_view(text), &back) == 0 && back == n);
        if (one_in(2)) text[below(length)] = "0123456789+- x."[below(15)];
        if (one_in(4)) { text[length++] = "09 "[below(3)]; text[length] = '\0'; }
        int valid = 1;
        for (size_t i = (text[0] == '-' || text[0] == '+') && length > 1; i < length; i++) valid &= text[i] >= '0' && text[i] <= '9';
        errno = 0;
        long long expected = strtoll(text, NULL, 10);
        valid = valid && errno == 0;
        back = 42;
        SAME(sc_view_to_i64(sc_view(text), &back) == (valid ? 0 : -1) && back == (valid ? expected : 42));

        double d = (double)n / (double)(1 + below(1000000)), d2 = 0;
        (void)snprintf(text, sizeof text, "%.17g", d);
        SAME(sc_view_to_f64(sc_view(text), &d2) == 0 && d2 >= d && d2 <= d);
    }
    PASS();
}

/* ---- UTF-8 ------------------------------------------------------------------------------ */
/* All characters there are, written by hand. From that follows what is valid, and how
 * much of a broken character belongs together: the longest beginning of a valid one. */
static unsigned char *known[4];                         /* bits: this many bytes begin a character */
static uint32_t bytes_to_index(const unsigned char *s, size_t n) {
    uint32_t i = 0;
    while (n-- > 0) i = i << 8 | *s++;
    return i;
}
static size_t encode(uint32_t c, unsigned char out[4]) {
    size_t n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    for (size_t i = n; i-- > 1; c >>= 6) out[i] = (unsigned char)(0x80 + c % 64);
    out[0] = (unsigned char)(n == 1 ? c : n == 2 ? 0xC0 + c : n == 3 ? 0xE0 + c : 0xF0 + c);
    return n;
}
static size_t model_next(const unsigned char *s, size_t n, uint32_t *c) {
    size_t length = 0;
    while (length < 3 && length < n) {
        uint32_t i = bytes_to_index(s, length + 1);
        if (!(known[length][i / 8] >> (i % 8) & 1)) break;
        length++;
    }
    for (size_t k = 1; k <= 4 && k <= n; k++) {         /* a whole one? */
        unsigned char again[4];
        uint32_t x = k == 1 ? s[0] : s[0] & (0x7Fu >> k);
        for (size_t i = 1; i < k; i++) x = x << 6 | (s[i] & 0x3Fu);
        if (x > 0x10FFFF || (x >= 0xD800 && x < 0xE000)) continue;
        if (encode(x, again) == k && memcmp(again, s, k) == 0) { *c = x; return k; }
    }
    *c = 0xFFFD;
    return length > 0 ? length : 1;
}
TEST(models_utf8) {
    for (size_t n = 0; n < 3; n++) ASSERT((known[n] = SC_RAW_CALLOC((size_t)1 << (8 * (n + 1) - 3), 1)) != NULL);
    for (uint32_t c = 0; c <= 0x10FFFF; c++) {
        unsigned char expected[4];
        char          out[4];
        if (c >= 0xD800 && c < 0xE000) { ASSERT_INT(3, sc_utf8_encode(c, out)); ASSERT(memcmp(out, "\xEF\xBF\xBD", 3) == 0); continue; }
        size_t n = encode(c, expected);
        for (size_t k = 0; k < n && k < 3; k++) {
            uint32_t i = bytes_to_index(expected, k + 1);
            known[k][i / 8] |= (unsigned char)(1u << (i % 8));
        }
        step = (int)c;
        SAME(sc_utf8_encode(c, out) == n && memcmp(out, expected, n) == 0);
        sc_view_t one = sc_view_n(out, n);
        uint32_t  back = 0;
        SAME(sc_utf8_next(&one, &back) && back == c && one.length == 0);
    }
    STEPS(60000) {
        /* Characters, pieces of them, and bytes that are often found at the limits. */
        unsigned char text[40];
        size_t length = 0, used = 0, characters = 0, broken = 0, units = 0, expected_units = 0;
        while (length < 30 && !one_in(12)) {
            static const unsigned char limits[] = { 0x7F, 0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF, 0xC0, 0xC1, 0xC2, 0xDF, 0xE0, 0xED, 0xEF, 0xF0, 0xF4, 0xF5, 0xFF };
            static const uint32_t ranges[] = { 0x80, 0x800, 0x10000, 0xD800, 0x110000 };
            if (one_in(3)) { text[length++] = limits[below(sizeof limits)]; continue; }
            uint32_t c = (uint32_t)below(ranges[below(5)]);
            size_t   n = encode(c >= 0xD800 && c < 0xE000 ? 'x' : c, text + length);
            length += one_in(4) ? 1 + below(n) : n;
        }
        sc_view_t all = sc_view_n((const char*)text, length), rest = all;
        size_t    limit = below(length + 2), cut = 0;
        uint32_t  c, expected;
        sc_string_builder_t sb;
        sc_sb_init(&sb, 0);
        while (used < length) {
            size_t n = model_next(text + used, length - used, &expected);
            SAME(sc_utf8_next(&rest, &c) && c == expected && rest.length == length - used - n);
            SAME(sc_view_equal(sc_utf8_slice(all, characters, 1), sc_view_n((const char*)text + used, n)));
            used += n;
            if (used <= limit) cut = used;
            characters++;
            broken += expected == 0xFFFD && !(n == 3 && memcmp(text + used - 3, "\xEF\xBF\xBD", 3) == 0);
            expected_units += expected > 0xFFFF ? 2 : 1;
            SAME(sc_sb_append_codepoint(&sb, expected) == 0);
        }
        SAME(!sc_utf8_next(&rest, &c) && sc_utf8_count(all) == characters && sc_utf8_valid(all) == (broken == 0));
        SAME(sc_utf8_cut(all, limit).length == (limit >= length ? length : cut));
        SC_String *repaired = sc_utf8_repair(all), *expected_text = sc_sb_finish(&sb);
        uint16_t  *wide = sc_utf8_to_utf16(all, &units);
        SC_String *back = wide ? sc_utf8_from_utf16(wide, units) : NULL;
        SAME(repaired && sc_string_equal(repaired, expected_text) && sc_utf8_valid(sc_view_of(repaired)));
        SAME(back && units == expected_units && sc_string_equal(back, expected_text));
        sc_string_free(repaired);
        sc_string_free(expected_text);
        sc_string_free(back);
        FREE(wide);
    }
    for (size_t n = 0; n < 3; n++) { SC_RAW_FREE(known[n]); known[n] = NULL; }
    PASS();
}

/* ---- binary data -------------------------------------------------------------------------- */
/* Write a random record, read it back, and read it again with its end cut off. */
TEST(models_reader) {
    STEPS(20000) {
        struct { int kind; uint64_t value; } field[12];
        size_t count = below(13), i, ends = 0;
        sc_string_builder_t sb;
        sc_sb_init(&sb, 1 + below(20));
        for (i = 0; i < count; i++) {
            field[i].kind  = (int)below(4);
            field[i].value = random_bits() >> (64 - (8 << field[i].kind));
            switch (field[i].kind) {
                case 0: (void)sc_sb_append_u8(&sb, (uint8_t)field[i].value); break;
                case 1: (void)sc_sb_append_u16(&sb, (uint16_t)field[i].value); break;
                case 2: (void)sc_sb_append_u32(&sb, (uint32_t)field[i].value); break;
                case 3: (void)sc_sb_append_u64(&sb, field[i].value); break;
            }
            ends += (size_t)1 << field[i].kind;
        }
        SAME(sc_sb_ok(&sb) && sb.len == ends);
        size_t cut = one_in(2) ? ends : below(ends + 1), at = 0;
        /* A block of exactly this size, so that tools notice if a byte more is read. */
        unsigned char *data = ALLOC(cut ? cut : 1);
        SAME(data);
        memcpy(data, sb.buf, cut);
        sc_reader_t r = sc_reader_make(data, cut);
        for (i = 0; i < count; i++) {
            uint64_t got = field[i].kind == 0 ? sc_reader_u8(&r) : field[i].kind == 1 ? sc_reader_u16(&r)
                         : field[i].kind == 2 ? sc_reader_u32(&r) : sc_reader_u64(&r);
            at += (size_t)1 << field[i].kind;
            SAME(got == (at <= cut ? field[i].value : 0) && sc_reader_ok(&r) == (at <= cut));
        }
        SAME(sc_reader_done(&r) == (cut == ends));
        FREE(data);
        sc_sb_free(&sb);
    }
    PASS();
}

/* The same operations on a file in memory, on one that also writes to the disk, and on
 * an ordinary FILE. The model is an array. */
TEST(models_memfile) {
    enum { FILES = 3, MOST = 600 };
    static const sc_memfile_mode_t mode[FILES] = { SC_MEMFILE_MEMORY_VOLATILE, SC_MEMFILE_MEMORY_WRITETHRU, SC_MEMFILE_CLASSIC };
    static const char *const path[FILES] = { NULL, "model_through.tmp", "model_classic.tmp" };
    sc_memfile_t  f[FILES];
    unsigned char model[MOST + 100];
    size_t        size = 0;
    memset(model, 0, sizeof model);
    sc_memfile_create(&f[0]);
    for (int i = 1; i < FILES; i++) {
        (void)remove(path[i]);
        ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_open(&f[i], path[i], NULL, mode[i]));
    }
    STEPS(4000) {
        size_t at = below(size + 30), n = below(50), have = at < size ? size - at : 0, got = 0, i;
        unsigned char data[64], in[64];
        int kind = (int)below(5);
        for (i = 0; i < sizeof data; i++) data[i] = (unsigned char)(one_in(8) ? '\n' : 'a' + below(26));
        if (at > MOST) at = MOST;
        for (i = 0; i < n && at + i < size && kind == 1; i++) if (model[at + i] == '\n') { got = i + 1; break; }
        for (int k = 0; k < FILES; k++) {
            SAME(sc_memfile_seek(&f[k], (int64_t)at, SEEK_SET) == 0 && sc_memfile_tell(&f[k]) == (int64_t)at);
            memset(in, 0, sizeof in);
            switch (kind) {
                case 0:
                    SAME(sc_memfile_read(in, 1, n, &f[k]) == (n < have ? n : have));
                    SAME(memcmp(in, model + at, n < have ? n : have) == 0);
                    break;
                case 1: {
                    size_t line = got ? got : n < have ? n : have;
                    char  *text = sc_memfile_gets((char*)in, (int)n + 1, &f[k]);
                    if (n > 0) SAME((text != NULL) == (have > 0));
                    if (text) SAME(memcmp(text, model + at, line) == 0 && text[line] == '\0');
                    SAME(sc_memfile_tell(&f[k]) == (int64_t)(at + (text ? line : 0)));
                    break;
                }
                case 2: case 3:
                    SAME(sc_memfile_write(data, 1, n, &f[k]) == n);
                    break;
                case 4:
                    SAME(sc_memfile_truncate(&f[k], at) == 0);
                    break;
            }
        }
        if ((kind == 2 || kind == 3) && n > 0) {
            memcpy(model + at, data, n);                /* a gap is filled with zeros */
            if (at + n > size) size = at + n;
        } else if (kind == 4) {
            if (at < size) memset(model + at, 0, size - at);
            size = at;
        }
        for (int k = 0; k < FILES; k++) SAME(sc_memfile_size(&f[k]) == size);
        SAME(size == 0 || memcmp(sc_memfile_data(&f[0]), model, size) == 0);
    }
    for (int k = 0; k < FILES; k++) ASSERT_INT(0, sc_memfile_close(&f[k]));
    for (int k = 1; k < FILES; k++) {
        ASSERT_INT(SC_MEMFILE_OPEN_OK, sc_memfile_load(&f[k], path[k]));
        SAME(sc_memfile_size(&f[k]) == size && (size == 0 || memcmp(sc_memfile_data(&f[k]), model, size) == 0));
        sc_memfile_discard(&f[k]);
        (void)remove(path[k]);
    }
    PASS();
}

/* ---- queues and signals ------------------------------------------------------------------------ */
TEST(models_queue) {
    int          model[64], count[2] = { 0, 0 }, next[2] = { 0, 0 };
    sc_queue_t   q;
    sc_ringbuf_t rb;
    ASSERT_INT(0, SC_QUEUE_INIT(&q, int, 13)); ASSERT_INT(0, SC_RINGBUF_INIT(&rb, int, 13));
    const int room[2] = { 13, (int)sc_ringbuf_capacity(&rb) };
    ASSERT(room[1] >= 13 && room[1] <= 32);
    memset(model, 0, sizeof model);
    /* Both get the numbers 0, 1, 2 ... and must give them back in this order. */
    STEPS(50000) {
        int which = (int)below(2), item = next[which] + count[which], filling = (step / 200) % 2;
        if (below(3) < (filling ? 2u : 1u)) {
            int result = which ? sc_ringbuf_push(&rb, &item) : sc_queue_try_push(&q, &item);
            SAME(result == (count[which] < room[which] ? 0 : -1));
            count[which] += result == 0;
        } else {
            item = -1;
            int result = which ? sc_ringbuf_pop(&rb, &item) : sc_queue_try_pop(&q, &item);
            SAME(result == (count[which] > 0 ? 0 : -1) && item == (result == 0 ? next[which] : -1));
            next[which]  += result == 0;
            count[which] -= result == 0;
        }
        SAME(sc_queue_count(&q) == (size_t)count[0] && sc_ringbuf_count(&rb) == (size_t)count[1]);
    }
    sc_queue_destroy(&q);
    sc_ringbuf_destroy(&rb);
    PASS();
}

/* Listeners come and go at random, also while the signal is being emitted. */
SC_SIGNAL_DEFINE(model_event, int n);
static model_event_t model_signal;
static int calls[32], call_count, act_at, act_id, act_new;
static void model_listener(void *user, int n) {
    (void)n;
    calls[call_count] = (int)((char*)user - (char*)calls);
    if (call_count++ != act_at) return;
    if (act_id) (void)model_event_disconnect(&model_signal, act_id);
    else        act_new = model_event_connect(&model_signal, model_listener, (char*)calls + 99);
}
TEST(models_signal) {
    struct { int id, tag; } model[8];
    int count = 0;
    memset(&model_signal, 0, sizeof model_signal);
    STEPS(40000) {
        int i = (int)below((size_t)count + 1), tag = (int)below(90);
        switch (below(3)) {
            case 0: {
                int id = model_event_connect(&model_signal, model_listener, (char*)calls + tag);
                SAME(count < 8 ? id > 0 : id == -1);
                if (id > 0) { model[count].id = id; model[count++].tag = tag; }
                break;
            }
            case 1:
                SAME(model_event_disconnect(&model_signal, i < count ? model[i].id : 1000000) == (i < count ? 0 : -1));
                if (i < count) { for (count--; i < count; i++) model[i] = model[i + 1]; }
                break;
            case 2: {
                int expected[8], n = 0, gone = -1;
                act_at     = (int)below(8);
                act_id     = i < count && one_in(2) ? model[i].id : 0;
                act_new    = 0;
                call_count = 0;
                for (int k = 0; k < count; k++) {
                    if (k == gone) continue;
                    if (n == act_at && act_id) gone = i;
                    expected[n++] = model[k].tag;
                }
                SC_SIGNAL_EMIT(&model_signal, step);
                SAME(call_count == n);
                for (int k = 0; k < n; k++) SAME(calls[k] == expected[k]);
                if (gone >= 0) { for (count--; i < count; i++) model[i] = model[i + 1]; }
                else if (act_new > 0) { model[count].id = act_new; model[count++].tag = 99; }
                break;
            }
        }
        SAME(model_event_count(&model_signal) == count);
    }
    PASS();
}

/* ---- money ------------------------------------------------------------------------------------------ */
#if defined __SIZEOF_INT128__ && !defined _MSC_VER      /* Clang on Windows cannot link the division */
__extension__ typedef __int128 wide_t;
enum { BITS = 63 };
#else
typedef int64_t wide_t;
enum { BITS = 30 };
#endif
TEST(models_money) {
    STEPS(100000) {
        int64_t n = random_i64(BITS), top = random_i64(BITS), bottom = random_i64(BITS);
        if (bottom == 0) bottom = 1;
        if (one_in(3)) { top %= 1000; bottom = bottom % 20 ? bottom % 20 : 7; }      /* many exact halves */
        sc_rounding_t rounding = (sc_rounding_t)below(6);
        wide_t product = (wide_t)n * top, quotient = product / bottom, rest = product % bottom;
        int    positive = (product < 0) == (bottom < 0), up = 0;
        wide_t twice = (rest < 0 ? -rest : rest) * 2, whole = bottom < 0 ? -(wide_t)bottom : bottom;
        if (rest != 0) switch (rounding) {
            case SC_ROUND_HALF_EVEN: up = twice > whole || (twice == whole && quotient % 2 != 0); break;
            case SC_ROUND_HALF_UP:   up = twice >= whole; break;
            case SC_ROUND_DOWN:      break;
            case SC_ROUND_UP:        up = 1; break;
            case SC_ROUND_FLOOR:     up = !positive; break;
            case SC_ROUND_CEILING:   up = positive; break;
        }
        quotient += positive ? up : -up;
        int        fits = quotient >= INT64_MIN && quotient <= INT64_MAX;
        sc_money_t m = sc_money_ratio(sc_money_minor(n, SC_EUR), top, bottom, rounding);
        SAME(sc_money_ok(m) == fits && (!fits || sc_money_to_minor(m) == quotient));

        /* As text and back, with any number of decimals. */
        char          text[SC_MONEY_TEXT];
        sc_currency_t currency = SC_CURRENCY("XYZ", (uint8_t)below(19));
        sc_money_t    amount = sc_money_minor(n, currency);
        sc_view_t     digits = sc_view(sc_money_text(amount, text));
        digits.length -= 4;
        SAME(sc_money_cmp(sc_money_parse(digits, currency), amount) == 0);

        /* The parts make the whole, and each is at most one coin away from its share. */
        uint32_t   weight[5], total = 0;
        sc_money_t part[5], sum = sc_money_minor(0, currency);
        size_t     parts = 1 + below(5);
        for (size_t i = 0; i < parts; i++) total += weight[i] = (uint32_t)below(one_in(2) ? 4 : 100000);
        SAME(sc_money_split_by(amount, weight, part, parts) == (total ? 0 : -1));
        for (size_t i = 0; total && i < parts; i++) {
            wide_t share = (wide_t)n * weight[i] - (wide_t)sc_money_to_minor(part[i]) * total;
            SAME(share <= (wide_t)total && -share <= (wide_t)total && (weight[i] || sc_money_to_minor(part[i]) == 0));
            sum = sc_money_add(sum, part[i]);
        }
        if (total) SAME(sc_money_cmp(sum, amount) == 0);
    }
    PASS();
}

void models_suite(void) {
    const char *wanted = getenv("SC_TEST_SEED");
    seed = wanted ? strtoull(wanted, NULL, 10) : 1;
#define RUN_MODEL(name) do { state = seed; RUN_TEST(name); } while (0)
    RUN_MODEL(models_vec);
    RUN_MODEL(models_map);
    RUN_MODEL(models_alloc);
    RUN_MODEL(models_rc);
    RUN_MODEL(models_view);
    RUN_MODEL(models_string);
    RUN_MODEL(models_numbers);
    RUN_MODEL(models_utf8);
    RUN_MODEL(models_reader);
    RUN_MODEL(models_memfile);
    RUN_MODEL(models_queue);
    RUN_MODEL(models_signal);
    RUN_MODEL(models_money);
}
