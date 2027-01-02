/* sc_reader.h: reading data that may be cut or wrong. */
#include "proof.h"
#include "sc_reader.h"

/* A reader anywhere in a block of any size, which may have failed before. */
static sc_reader_t any_reader(const uint8_t **start, size_t *size) {
    *start = (const uint8_t*)any_block(ANY_SIZE, size);
    sc_reader_t r = sc_reader_make(*start, *size);
    size_t at = ANY(size_t);
    ASSUME(at <= *size);
    r.pos   += at;
    r.left  -= at;
    r.failed = ANY(int);
    return r;
}

/* sc_reader_take() gives the next n bytes, all inside of the data, or NULL. After a failure
 * nothing more can be read. Any data, any position, any n.
 *
 * bug: sc_reader.h: if (r->failed || n > r->left) => if (n > r->left)
 * bug: sc_reader.h: if (r->failed || n > r->left) => if (r->failed || n > r->left + 1)
 * bug: sc_reader.h: r->left -= n; =>
 */
PROOF(reader_take) {
    const uint8_t *start;
    size_t size, n = ANY(size_t);
    sc_reader_t r = any_reader(&start, &size), before = r;
    const uint8_t *p = (const uint8_t*)sc_reader_take(&r, n);
    PROVE((p != NULL) == (!before.failed && n <= before.left));
    PROVE(sc_reader_ok(&r) == (p != NULL));
    if (p) {
        PROVE(p == before.pos && r.pos == p + n);
        PROVE((size_t)(r.pos - start) + r.left == size);
        PROVE(n == 0 || __CPROVER_r_ok(p, n));
    } else {
        PROVE(r.pos == before.pos && r.left == before.left);
    }
    free((void*)start);
    END_OF_PROOF;
}

/* sc_reader_copy() copies exactly n bytes, or clears them all. Up to 16 bytes.
 *
 * solver: cadical
 * bug: sc_reader.h: else   memset(out, 0, n); => else   memset(out, 0, n / 2);
 * bug: sc_reader.h: if (p) memcpy(out, p, n); => if (p) memcpy(out, p, n + 1);
 */
PROOF(reader_copy) {
    const uint8_t *start;
    uint8_t out[16];
    size_t size, n = ANY(size_t), k = ANY(size_t);
    sc_reader_t r = any_reader(&start, &size), before = r;
    ASSUME(n <= sizeof out && k < sizeof out);
    uint8_t old = out[k];
    int rc = sc_reader_copy(&r, out, n);
    PROVE(rc == (!before.failed && n <= before.left ? 0 : -1));
    PROVE(out[k] == (k >= n ? old : rc == 0 ? before.pos[k] : 0));
    free((void*)start);
    END_OF_PROOF;
}

/* sc_reader_sub() gives a reader that cannot leave its part, and the first one goes on
 * behind it. Any data, any n.
 *
 * bug: sc_reader.h: sub.failed = p == NULL; => sub.failed = 0;
 * bug: sc_reader.h: sc_reader_make(p, p ? n : 0) => sc_reader_make(p, r->left)
 */
PROOF(reader_sub) {
    const uint8_t *start;
    size_t size, n = ANY(size_t);
    sc_reader_t r = any_reader(&start, &size), before = r;
    sc_reader_t sub = sc_reader_sub(&r, n);
    PROVE(sc_reader_ok(&sub) == sc_reader_ok(&r));
    if (sc_reader_ok(&sub)) {
        PROVE(sub.pos == before.pos && sub.left == n);
        PROVE(r.pos == before.pos + n && r.left == before.left - n);
    } else {
        PROVE(sub.left == 0);
    }
    free((void*)start);
    END_OF_PROOF;
}

/* Integers are little-endian and have 1 to 8 bytes; every other width fails. Any data, any
 * width.
 *
 * unwind: 10
 * solver: cadical
 * bug: sc_reader.h: width <= 8 ? => width <= 9 ?
 * bug: sc_reader.h: v |= (uint64_t)p[i] << (8 * i) => v |= (uint64_t)(p[i] << (8 * i))
 */
PROOF(reader_uint) {
    const uint8_t *start;
    size_t size;
    unsigned width = ANY(uint32_t), k = ANY(uint32_t);
    sc_reader_t r = any_reader(&start, &size), before = r;
    uint64_t v = sc_reader_uint(&r, width);
    PROVE(sc_reader_ok(&r) == (!before.failed && width <= 8 && width <= before.left));
    if (sc_reader_ok(&r)) {
        ASSUME(k < 8);
        PROVE((uint8_t)(v >> (8 * k)) == (k < width ? before.pos[k] : 0));
    } else {
        PROVE(v == 0);
    }
    free((void*)start);
    END_OF_PROOF;
}
