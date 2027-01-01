#include "sc_test.h"
#include "sc_arena.h"
#include "sc_map.h"

SC_STRMAP_DEFINE(ages, int);
SC_MAP_DEFINE(numbers, int, int, sc_hash_int, SC_EQUAL);
SC_MAP_DEFINE(names, const char *, double, sc_hash_cstr, sc_equal_cstr);
/* Every key collides: the worst case for probing and removing. */
static uint64_t same_hash(int key, uint64_t seed) { (void)key; (void)seed; return 5; }
SC_MAP_DEFINE(crowded, int, int, same_hash, SC_EQUAL);

TEST(map_put_get_remove) {
    ages_t m = { 0 };
    ASSERT(ages_get(&m, SC_VIEW("Ada")) == NULL); ASSERT_INT(0, ages_remove(&m, SC_VIEW("Ada")));
    ASSERT_INT(0, ages_put(&m, SC_VIEW("Ada"), 36)); ASSERT_INT(0, ages_put(&m, SC_VIEW("Alan"), 41));
    ASSERT_INT(0, ages_put(&m, SC_VIEW(""), 7));
    ASSERT_INT(36, *ages_get(&m, SC_VIEW("Ada"))); ASSERT_INT(7, *ages_get(&m, SC_VIEW("")));
    ASSERT_INT(0, ages_put(&m, SC_VIEW("Ada"), 37)); ASSERT_INT(3, m.count);
    ASSERT_INT(37, *ages_get(&m, SC_VIEW("Ada")));
    ASSERT(ages_has(&m, SC_VIEW("Alan"))); ASSERT(!ages_has(&m, SC_VIEW("alan")));
    ASSERT_INT(1, ages_remove(&m, SC_VIEW("Ada"))); ASSERT_INT(0, ages_remove(&m, SC_VIEW("Ada")));
    ASSERT_INT(2, m.count); ASSERT_INT(41, *ages_get(&m, SC_VIEW("Alan")));
    ages_clear(&m); ASSERT_INT(0, m.count); ASSERT(!ages_has(&m, SC_VIEW("Alan")));
    ASSERT_INT(0, ages_put(&m, SC_VIEW("Alan"), 1));
    ages_free(&m); ages_free(&m); ASSERT(!ages_has(&m, SC_VIEW("Alan")));
    PASS();
}
TEST(map_copies_text_keys_and_keeps_order) {
    ages_t m = { 0 };
    char key[16];
    for (int i = 0; i < 200; i++) { (void)snprintf(key, sizeof key, "key %d", i); ASSERT_INT(0, ages_put(&m, sc_view(key), i)); }
    for (uint32_t i = 0; i < m.count; i++) {
        (void)snprintf(key, sizeof key, "key %u", (unsigned)i);
        ASSERT_STR(key, m.entries[i].key.data); ASSERT_INT(i, m.entries[i].value);
    }
    ages_free(&m);
    PASS();
}
TEST(map_counts_words) {
    ages_t m = { 0 };
    sc_view_t text = SC_VIEW("a b a c a b"), word;
    while (sc_view_split(&text, SC_VIEW(" "), &word)) (*ages_add(&m, word))++;
    ASSERT_INT(3, m.count); ASSERT_INT(3, *ages_get(&m, SC_VIEW("a")));
    ASSERT_INT(2, *ages_get(&m, SC_VIEW("b"))); ASSERT_INT(1, *ages_get(&m, SC_VIEW("c")));
    ages_free(&m);
    PASS();
}
/* A random mix of operations must give the same as a plain array. */
#define CHECK_AGAINST_ARRAY(map, keys, steps) do { \
        map##_t m = { 0 }; \
        int value[keys], present[keys] = { 0 }; \
        uint32_t random = 12345, count = 0; \
        for (int step = 0; step < (steps); step++) { \
            random = random * 1664525u + 1013904223u; \
            int key = (int)((random >> 16) % (keys)), slot = key; \
            if ((random >> 8 & 3) == 0) { \
                ASSERT_INT(present[slot], map##_remove(&m, key - (keys) / 2)); \
                count -= (uint32_t)present[slot]; present[slot] = 0; \
            } else { \
                ASSERT_INT(0, map##_put(&m, key - (keys) / 2, step)); \
                count += !present[slot]; present[slot] = 1; value[slot] = step; \
            } \
            ASSERT_INT(count, m.count); \
            if (step % 64 == 0) for (int k = 0; k < (keys); k++) { \
                int *v = map##_get(&m, k - (keys) / 2); \
                ASSERT_INT(present[k], v != NULL); \
                if (v) ASSERT_INT(value[k], *v); \
            } \
        } \
        map##_free(&m); \
    } while (0)
TEST(map_behaves_like_an_array)         { CHECK_AGAINST_ARRAY(numbers, 500, 20000); PASS(); }
TEST(map_survives_colliding_keys)       { CHECK_AGAINST_ARRAY(crowded, 40, 5000); PASS(); }
TEST(map_with_borrowed_keys) {
    names_t m = { 0 };
    char copy[] = "pi";
    ASSERT_INT(0, names_put(&m, "pi", 3.14)); ASSERT(*names_get(&m, copy) > 3.1);
    names_free(&m);
    PASS();
}
TEST(map_in_an_arena) {
    sc_arena_t arena;
    ages_t m;
    ASSERT_INT(0, sc_arena_init(&arena, 1 << 16));
    long live = sc_test_live_allocs();
    SC_WITH_ARENA(&arena) { ages_init(&m); }
    for (int i = 0; i < 100; i++) { char key[16]; (void)snprintf(key, sizeof key, "%d", i); ASSERT_INT(0, ages_put(&m, sc_view(key), i)); }
    ASSERT_INT(live, sc_test_live_allocs());
    ASSERT_INT(99, *ages_get(&m, SC_VIEW("99")));
    sc_arena_destroy(&arena);
    PASS();
}
TEST(map_survives_any_failed_allocation) {
    for (int skip = 0; ; skip++) {
        ages_t m = { 0 };
        int failed_at = -1;
        sc_test_fail_alloc(skip);
        for (int i = 0; i < 40 && failed_at < 0; i++) {
            char key[16];
            (void)snprintf(key, sizeof key, "%d", i);
            if (ages_put(&m, sc_view(key), i) != 0) failed_at = i;
        }
        int failed = sc_test_alloc_failed();
        sc_test_fail_alloc(-1);
        if (failed) ASSERT(failed_at >= 0);
        if (failed_at >= 0) ASSERT_INT(failed_at, m.count);
        for (uint32_t i = 0; i < m.count; i++) ASSERT_INT(i, *ages_get(&m, m.entries[i].key));
        ASSERT_INT(0, ages_put(&m, SC_VIEW("works again"), 1));
        ages_free(&m);
        if (!failed) break;
    }
    PASS();
}
TEST(map_hash_is_siphash_1_3) {
    /* Known answers for the key 00..0f and the message 00 01 02 ... */
    unsigned char message[16];
    for (int i = 0; i < 16; i++) message[i] = (unsigned char)i;
    const uint64_t k0 = UINT64_C(0x0706050403020100), k1 = UINT64_C(0x0f0e0d0c0b0a0908);
    ASSERT(_sc_siphash13(message, 0, k0, k1) == UINT64_C(0xabac0158050fc4dc));
    ASSERT(_sc_siphash13(message, 1, k0, k1) == UINT64_C(0xc9f49bf37d57ca93));
    ASSERT(sc_hash_u64(1, 2) != sc_hash_u64(2, 2)); ASSERT(sc_hash_pointer(message, 1) != sc_hash_pointer(message + 1, 1));
    PASS();
}
void map_suite(void) {
    RUN_TEST(map_put_get_remove);
    RUN_TEST(map_copies_text_keys_and_keeps_order);
    RUN_TEST(map_counts_words);
    RUN_TEST(map_behaves_like_an_array);
    RUN_TEST(map_survives_colliding_keys);
    RUN_TEST(map_with_borrowed_keys);
    RUN_TEST(map_in_an_arena);
    RUN_TEST(map_survives_any_failed_allocation);
    RUN_TEST(map_hash_is_siphash_1_3);
}
