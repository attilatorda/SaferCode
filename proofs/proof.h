/*
 * proof.h
 * What all proofs need. See README.md.
 *
 * A proof is a function without arguments. ANY_ gives a value about which nothing is known,
 * ASSUME limits it, and PROVE must hold for all values that are left. CBMC also shows that
 * the code neither reads nor writes outside of its memory, that no signed number overflows,
 * that no pointer is invalid, that no memory leaks and that all loops end.
 */
#ifndef SC_PROOF_H
#define SC_PROOF_H

#include "sc_platform.h"
#include "sc_panic.h"

#include <string.h>

size_t   nondet_size_t(void);
uint8_t  nondet_uint8_t(void);
uint16_t nondet_uint16_t(void);
uint32_t nondet_uint32_t(void);
uint64_t nondet_uint64_t(void);
int64_t  nondet_int64_t(void);
int      nondet_int(void);
char     nondet_char(void);
_Bool    nondet__Bool(void);

#define ANY(type)       nondet_##type()
#define ASSUME(cond)    __CPROVER_assume(cond)
#define PROVE(cond)     __CPROVER_assert((cond), #cond)
#define PROOF(name)     void proof_##name(void)
/* At the end of each proof. This one must fail: it shows that the end can be reached. Left out
 * when a bug is looked for, because then the first failure is the answer. */
#ifdef LOOK_FOR_A_BUG
#  define END_OF_PROOF  ((void)0)
#else
#  define END_OF_PROOF  __CPROVER_assert(0, "END OF PROOF")
#endif

typedef unsigned __int128 uint128_t;

/* Panics are counted, and the code goes on as if the handler had returned. */
static int panics;
#undef SC_PANIC
#define SC_PANIC(msg)   ((void)panics++)
#define sc_panicf(...)  ((void)panics++)

/* abort() ends the path. It is only allowed where the proof expects it. */
static _Bool may_abort;
static inline void proof_abort(void) { PROVE(may_abort && panics > 0); ASSUME(0); }
#define abort() proof_abort()

/* A block of any size, or of at most `max` bytes, with unknown content. */
#define ANY_SIZE (SIZE_MAX / 2048)     /* the largest object that CBMC can have here */
static inline char *any_block(size_t max, size_t *size) {
    *size = ANY(size_t);
    ASSUME(*size <= max);
    char *p = (char*)malloc(*size);
    ASSUME(p != NULL);
    return p;
}

/* CBMC knows most functions of the C library, but not this one. */
void *memchr(const void *block, int byte, size_t n) {
    const unsigned char *p = (const unsigned char*)block;
    for (size_t i = 0; i < n; i++)
        if (p[i] == (unsigned char)byte) return (void*)(p + i);
    return NULL;
}

/* A text of at most `max` bytes as the variables NAME and NAME_length. It ends where its
 * memory ends, so that reading one byte too many is found. Faster than any_block(). */
#define ANY_SHORT_TEXT(name, max) \
    char name##_memory[(max)]; \
    size_t name##_length = ANY(size_t); \
    ASSUME(name##_length <= (max)); \
    char *name = name##_memory + (max) - name##_length

#endif
