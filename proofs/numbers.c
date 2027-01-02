/* sc_platform.h and sc_access.h: sizes and indexes. */
#include "proof.h"
#include "sc_access.h"

/* sc_size_add() gives a + b, or -1 if that is too large. All numbers.
 *
 * bug: sc_platform.h: b > SIZE_MAX - a => b >= SIZE_MAX - a
 * bug: sc_platform.h: if (b > SIZE_MAX - a) return -1; => if (a + b < b && a != 1) return -1;
 */
PROOF(size_add) {
    size_t a = ANY(size_t), b = ANY(size_t), before = ANY(size_t), out = before;
    uint128_t sum = (uint128_t)a + b;
    int rc = sc_size_add(a, b, &out);
    PROVE(rc == (sum > SIZE_MAX ? -1 : 0));
    PROVE(out == (rc == 0 ? sum : before));
    END_OF_PROOF;
}

/* sc_size_mul() gives a * b, or -1 if that is too large: a * b fits exactly if
 * a <= SIZE_MAX / b. All numbers.
 *
 * solver: bitwuzla
 * bug: sc_platform.h: a > SIZE_MAX / b => a >= SIZE_MAX / b
 * bug: sc_platform.h: if (b != 0 && a > SIZE_MAX / b) return -1; => if (b > 1 && a > SIZE_MAX / 2) return -1;
 */
PROOF(size_mul) {
    size_t a = ANY(size_t), b = ANY(size_t), before = ANY(size_t), out = before;
    int rc = sc_size_mul(a, b, &out);
    PROVE(rc == (b == 0 || a <= SIZE_MAX / b ? 0 : -1));
    PROVE(out == (rc == 0 ? a * b : before));
    END_OF_PROOF;
}

/* A container that grows always gets what it needs, never less than it had, and the
 * calculation ends. All numbers.
 *
 * unwind: 66
 * bug: sc_platform.h: if (cap > SIZE_MAX / 2) return needed; => if (cap > SIZE_MAX / 2) return cap;
 * bug: sc_platform.h: if (cap > SIZE_MAX / 2) return needed; =>
 */
PROOF(grow_capacity) {
    size_t current = ANY(size_t), needed = ANY(size_t), minimum = ANY(size_t);
    ASSUME(minimum > 0);
    size_t capacity = _sc_grow_capacity(current, needed, minimum);
    PROVE(capacity >= needed);
    PROVE(needed <= current ? capacity == (current ? current : minimum) : capacity > current);
    END_OF_PROOF;
}

/* A checked index is returned if it is smaller than the length, and else the program stops.
 * All numbers.
 *
 * bug: sc_access.h: if (index >= length) => if (index > length)
 */
PROOF(index) {
    size_t index = ANY(size_t), length = ANY(size_t);
    may_abort = index >= length;
    PROVE(SC_INDEX(index, length) == index);
    PROVE(index < length);
    END_OF_PROOF;
}

/* An index that wraps around is the mathematical remainder, also for negative numbers. All
 * indexes, all lengths up to INT64_MAX.
 *
 * solver: bitwuzla
 * bug: sc_access.h: (r < 0 ? r + n : r) => (r <= 0 ? r + n : r)
 * bug: sc_access.h: if (length == 0) => if (length <= 1)
 */
PROOF(index_wrapped) {
    int64_t index = ANY(int64_t);
    size_t  length = ANY(size_t);
    ASSUME(length <= INT64_MAX);
    may_abort = length == 0;
    size_t   at   = SC_INDEX_WRAPPED(index, length);
    uint64_t size = index < 0 ? 0 - (uint64_t)index : (uint64_t)index, rest = size % length;
    PROVE(at < length);
    PROVE(at == (index >= 0 || rest == 0 ? rest : length - rest));
    END_OF_PROOF;
}
