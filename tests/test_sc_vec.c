#include "sc_test.h"
#include "sc_arena.h"
#include "sc_vec.h"

typedef struct { double x; char tag; } item_t;

TEST(vec_push_and_read) {
    int *v = NULL;
    ASSERT_INT(0, SC_VEC_LEN(v)); ASSERT_INT(0, SC_VEC_CAPACITY(v));
    for (int i = 0; i < 1000; i++) ASSERT_INT(0, SC_VEC_PUSH(v, i * 3));
    ASSERT_INT(1000, SC_VEC_LEN(v)); ASSERT(SC_VEC_CAPACITY(v) >= 1000);
    for (int i = 0; i < 1000; i++) { ASSERT_INT(i * 3, v[i]); ASSERT_INT(i * 3, SC_VEC_AT(v, i)); }
    SC_VEC_AT(v, 5) = -1; ASSERT_INT(-1, v[5]);
    ASSERT_INT(2997, SC_VEC_LAST(v)); SC_VEC_LAST(v)++; ASSERT_INT(2998, SC_VEC_POP(v));
    ASSERT_INT(999, SC_VEC_LEN(v));
    SC_VEC_FREE(v); ASSERT(v == NULL);
    SC_VEC_FREE(v);
    PASS();
}
TEST(vec_of_structs) {
    item_t *v = NULL;
    ASSERT_INT(0, SC_VEC_PUSH(v, (item_t){ 1.5, 'a' }));
    SC_VEC_PUSH(v, (item_t){ .tag = 'b' });
    ASSERT_INT(0, (uintptr_t)v % sizeof(double));
    ASSERT_INT('a', v[0].tag); ASSERT_INT('b', v[1].tag);
    SC_VEC_FREE(v);
    PASS();
}
TEST(vec_insert_and_remove) {
    int *v = NULL;
    for (int i = 0; i < 4; i++) ASSERT_INT(0, SC_VEC_INSERT(v, 0, i));       /* 3 2 1 0 */
    ASSERT_INT(0, SC_VEC_INSERT(v, 4, 40)); ASSERT_INT(0, SC_VEC_INSERT(v, 2, 20));
    static const int a[] = { 3, 2, 20, 1, 0, 40 };
    ASSERT_INT(6, SC_VEC_LEN(v)); ASSERT(memcmp(v, a, sizeof a) == 0);
    SC_VEC_REMOVE(v, 2); SC_VEC_REMOVE(v, 4);
    static const int b[] = { 3, 2, 1, 0 };
    ASSERT_INT(4, SC_VEC_LEN(v)); ASSERT(memcmp(v, b, sizeof b) == 0);
    SC_VEC_REMOVE_SWAP(v, 0); ASSERT_INT(0, v[0]); ASSERT_INT(3, SC_VEC_LEN(v));
    SC_VEC_REMOVE_SWAP(v, 2); ASSERT_INT(2, SC_VEC_LEN(v)); ASSERT_INT(2, v[1]);
    SC_VEC_FREE(v);
    PASS();
}
TEST(vec_append_resize_reserve) {
    static const int more[] = { 7, 8, 9 };
    int *v = NULL;
    ASSERT_INT(0, SC_VEC_APPEND(v, more, 0)); ASSERT(v == NULL);
    ASSERT_INT(0, SC_VEC_APPEND(v, more, 3)); ASSERT_INT(3, SC_VEC_LEN(v));
    for (int i = 0; i < 6; i++) ASSERT_INT(0, SC_VEC_APPEND(v, v, SC_VEC_LEN(v)));   /* itself */
    ASSERT_INT(192, SC_VEC_LEN(v));
    for (int i = 0; i < 192; i++) ASSERT_INT(more[i % 3], v[i]);
    ASSERT_INT(0, SC_VEC_RESIZE(v, 2)); ASSERT_INT(8, SC_VEC_LAST(v));
    ASSERT_INT(0, SC_VEC_RESIZE(v, 5)); ASSERT_INT(0, v[2]); ASSERT_INT(0, v[4]);
    int *before;
    ASSERT_INT(0, SC_VEC_RESERVE(v, 5000)); before = v;
    for (int i = 5; i < 5000; i++) SC_VEC_PUSH(v, i);
    ASSERT(v == before);
    SC_VEC_CLEAR(v); ASSERT_INT(0, SC_VEC_LEN(v)); ASSERT(SC_VEC_CAPACITY(v) >= 5000);
    SC_VEC_FREE(v);
    SC_VEC_CLEAR(v); ASSERT(v == NULL);
    PASS();
}
TEST(vec_foreach_and_once) {
    int *v = NULL, sum = 0, n = 0;
    SC_VEC_FOREACH(int, it, v) sum += *it;
    for (int i = 0; i < 10; i++) SC_VEC_PUSH(v, n++);
    ASSERT_INT(10, n);
    SC_VEC_FOREACH(int, it, v) { if (*it == 3) continue; sum += *it; }
    ASSERT_INT(42, sum);
    SC_VEC_PUSH(v, v[9]); ASSERT_INT(9, SC_VEC_LAST(v));
    SC_VEC_FREE(v);
    PASS();
}
/* The value used to be read after the elements had moved. */
TEST(vec_insert_one_of_its_own) {
    typedef struct { int n; char rest[600]; } large_t;
    int     *v = NULL;
    large_t *w = NULL, one = { 0, { 0 } };
    for (int i = 1; i <= 3; i++) {
        one.n = i; one.rest[599] = (char)i;
        ASSERT_INT(0, SC_VEC_PUSH(v, i)); ASSERT_INT(0, SC_VEC_PUSH(w, one));
    }
    ASSERT_INT(0, SC_VEC_INSERT(v, 0, v[2])); ASSERT_INT(0, SC_VEC_INSERT(w, 0, w[2]));
    static const int expected[] = { 3, 1, 2, 3 };
    for (int i = 0; i < 4; i++) {
        ASSERT_INT(expected[i], v[i]); ASSERT_INT(expected[i], w[i].n); ASSERT_INT(expected[i], w[i].rest[599]);
    }
    SC_VEC_FREE(v); SC_VEC_FREE(w);
    PASS();
}
/* This used to compile only if the element type was not written with a star. */
static int asked;
static const char **names(const char **list) { asked++; return list; }
TEST(vec_foreach_with_pointers) {
    const char **v = NULL;
    size_t       length = 0;
    int          seen = 0;
    SC_VEC_FOREACH(const char *, s, v) length += strlen(*s);
    ASSERT_INT(0, SC_VEC_PUSH(v, "a")); ASSERT_INT(0, SC_VEC_PUSH(v, "bc")); ASSERT_INT(0, SC_VEC_PUSH(v, "def"));
    SC_VEC_FOREACH(const char *, s, names(v)) length += strlen(*s);
    ASSERT_INT(6, length); ASSERT_INT(1, asked);
    SC_VEC_FOREACH(const char *, s, v) {
        if (**s == 'b') break;                              /* leaves all of it */
        SC_VEC_FOREACH(const char *, inner, v) { if (**inner == 'b') continue; seen++; }
    }
    ASSERT_INT(2, seen);
    SC_VEC_FREE(v);
    PASS();
}
/* With GCC, the length had already changed when the value was read. */
TEST(vec_push_what_it_knows_itself) {
    size_t *v = NULL;
    for (size_t i = 0; i < 20; i++) ASSERT_INT(0, SC_VEC_PUSH(v, SC_VEC_LEN(v)));
    for (size_t i = 0; i < 20; i++) ASSERT_INT(i, v[i]);
    for (size_t i = 0; i < 20; i++) ASSERT_INT(0, SC_VEC_PUSH(v, SC_VEC_LAST(v)));
    ASSERT_INT(40, SC_VEC_LEN(v)); ASSERT_INT(19, v[20]); ASSERT_INT(19, v[39]);
    SC_VEC_FREE(v);
    PASS();
}
static int add_to(int **list, int value) { return SC_VEC_PUSH(*list, value); }
TEST(vec_through_a_pointer_and_in_scopes) {
    int *v = NULL;
    sc_arena_t arena;
    ASSERT_INT(0, sc_arena_init(&arena, 4096));
    long live = 0;
    SC_WITH_ARENA(&arena) { add_to(&v, 1); live = sc_test_live_allocs(); }
    for (int i = 0; i < 100; i++) ASSERT_INT(0, add_to(&v, i));     /* stays in the arena */
    ASSERT_INT(live, sc_test_live_allocs());
    ASSERT_INT(99, v[100]);
    sc_arena_destroy(&arena);
    SC_WITH_STACK(1024) { int *s = NULL; for (int i = 0; i < 50; i++) SC_VEC_PUSH(s, i); ASSERT_INT(49, s[49]); }
    PASS();
}
TEST(vec_keeps_its_content_when_memory_runs_out) {
    int *v = NULL;
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, SC_VEC_PUSH(v, 1)); ASSERT(v == NULL);
    for (int i = 0; i < 8; i++) ASSERT_INT(0, SC_VEC_PUSH(v, i));
    sc_test_fail_alloc(0); ASSERT_INT(-1, SC_VEC_PUSH(v, 8));
    sc_test_fail_alloc(0); ASSERT_INT(-1, SC_VEC_INSERT(v, 0, 8));
    sc_test_fail_alloc(0); ASSERT_INT(-1, SC_VEC_APPEND(v, v, 8));
    sc_test_fail_alloc(0); ASSERT_INT(-1, SC_VEC_RESIZE(v, 100));
    sc_test_fail_alloc(-1);
    volatile size_t huge = SIZE_MAX / sizeof(int);
    ASSERT_INT(-1, SC_VEC_RESERVE(v, huge)); ASSERT_INT(-1, SC_VEC_RESIZE(v, huge + 5));
    ASSERT_INT(-1, SC_VEC_APPEND(v, (const int*)NULL, 1));
    huge = SIZE_MAX - 2; ASSERT_INT(-1, SC_VEC_APPEND(v, v, huge));
    ASSERT_INT(8, SC_VEC_LEN(v));
    for (int i = 0; i < 8; i++) ASSERT_INT(i, v[i]);
    SC_VEC_FREE(v);
    PASS();
}
TEST(vec_wrong_index_ends_the_program) {
    static const struct { const char *child, *message; } c[] = {
        { "vec_at", "index 3 is out of bounds (length 1)" },     { "vec_pop", "SC_VEC_POP from an empty vector at " },
        { "vec_last", "index -1 is out of bounds (length 0)" },  { "vec_remove", "index 1 is out of bounds (length 1)" },
        { "vec_insert", "index 1 is out of bounds (length 1)" },
    };
    char out[512];
    for (size_t k = 0; k < sizeof c / sizeof c[0]; k++) {
        ASSERT(sc_test_run_child(c[k].child, out, sizeof out) != 0);
        ASSERT_CONTAINS(out, c[k].message);
        ASSERT(!strstr(out, "survived"));
    }
    PASS();
}
#if SC_RAII_SUPPORTED
static size_t auto_length(void) { AUTO_VEC int *v = NULL; SC_VEC_PUSH(v, 1); return SC_VEC_LEN(v); }
TEST(vec_auto_free) { ASSERT_INT(1, auto_length()); PASS(); }      /* the framework finds leaks */
#endif
void vec_suite(void) {
    RUN_TEST(vec_push_and_read);
    RUN_TEST(vec_of_structs);
    RUN_TEST(vec_insert_and_remove);
    RUN_TEST(vec_append_resize_reserve);
    RUN_TEST(vec_foreach_and_once);
    RUN_TEST(vec_insert_one_of_its_own);
    RUN_TEST(vec_foreach_with_pointers);
    RUN_TEST(vec_push_what_it_knows_itself);
    RUN_TEST(vec_through_a_pointer_and_in_scopes);
    RUN_TEST(vec_keeps_its_content_when_memory_runs_out);
    RUN_TEST(vec_wrong_index_ends_the_program);
#if SC_RAII_SUPPORTED
    RUN_TEST(vec_auto_free);
#endif
}
