#include "sc_test.h"
#include "sc_arena.h"

TEST(arena_basic_use) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 128));
    ASSERT_INT(128, sc_arena_capacity(&a));
    void *p = sc_arena_alloc(&a, 10), *q = sc_arena_alloc(&a, 32);
    ASSERT(p && q);
    ASSERT_INT(16, (char*)q - (char*)p);
    ASSERT_INT(48, sc_arena_used(&a));
    ASSERT_INT(80, sc_arena_remaining(&a));
    sc_arena_reset(&a);
    ASSERT_INT(0, sc_arena_used(&a));
    ASSERT(sc_arena_alloc(&a, 10) == p);
    sc_arena_destroy(&a);
    sc_arena_destroy(&a);
    ASSERT_INT(0, sc_arena_capacity(&a));
    ASSERT(sc_arena_alloc(&a, 1) == NULL);
    PASS();
}
/* The bug that made 0.9.x arenas unsafe: growing used to move everything. */
TEST(arena_pointers_survive_growth) {
    enum { N = 2000 };
    static int *p[N];
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 64));
    for (int i = 0; i < N; i++) {
        p[i] = SC_ARENA_NEW(&a, int);
        ASSERT(p[i] != NULL);
        *p[i] = i;
    }
    for (int i = 0; i < N; i++) ASSERT_INT(i, *p[i]);
    ASSERT(sc_arena_capacity(&a) >= N * sizeof(int));
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_reset_reuses_every_block) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 64));
    for (int i = 0; i < 100; i++) ASSERT(sc_arena_alloc(&a, 48) != NULL);
    size_t capacity = sc_arena_capacity(&a), used = sc_arena_used(&a);
    long allocations = sc_test_live_allocs();
    for (int round = 0; round < 5; round++) {
        sc_arena_reset(&a);
        for (int i = 0; i < 100; i++) ASSERT(sc_arena_alloc(&a, 48) != NULL);
        ASSERT_INT(used, sc_arena_used(&a));
    }
    ASSERT_INT(capacity, sc_arena_capacity(&a));
    ASSERT_INT(allocations, sc_test_live_allocs());
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_oversized_request_gets_its_own_block) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 64));
    char *small = sc_arena_strdup(&a, "small");
    char *big = (char*)sc_arena_alloc(&a, 100000);
    ASSERT(small && big);
    memset(big, 'x', 100000);
    ASSERT_STR("small", small);
    sc_arena_reset(&a);
    ASSERT(sc_arena_alloc(&a, 90000) != NULL);   /* skips the first block */
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_exact_capacity_fits) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 4096));
    ASSERT(sc_arena_alloc(&a, 4096) != NULL);
    ASSERT_INT(4096, sc_arena_capacity(&a));
    ASSERT_INT(0, sc_arena_remaining(&a));
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_alignment) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 64));
    for (size_t align = 1; align <= 4096; align *= 2) {
        ASSERT(sc_arena_alloc(&a, 1) != NULL);
        void *p = sc_arena_alloc_aligned(&a, 3, align);
        ASSERT(p != NULL);
        ASSERT_INT(0, (uintptr_t)p % align);
    }
    ASSERT(sc_arena_alloc_aligned(&a, 8, 0) == NULL);
    ASSERT(sc_arena_alloc_aligned(&a, 8, 24) == NULL);
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_fixed_respects_the_buffers_alignment) {
    unsigned char raw[128 + 16];
    for (size_t shift = 0; shift < 16; shift++) {
        sc_arena_t a;
        sc_arena_init_fixed(&a, raw + shift, 128);
        size_t count = 0;
        unsigned char *p;
        while ((p = (unsigned char*)sc_arena_alloc(&a, 16)) != NULL) {
            ASSERT_INT(0, (uintptr_t)p % 16);
            ASSERT(p >= raw + shift && p + 16 <= raw + shift + 128);
            count++;
        }
        ASSERT(count >= 7);
        ASSERT_INT(128, sc_arena_capacity(&a));
        sc_arena_reset(&a);
        ASSERT(sc_arena_alloc(&a, 16) != NULL);
        sc_arena_destroy(&a);   /* must not free the buffer */
    }
    PASS();
}
TEST(arena_impossible_sizes) {
    sc_arena_t a;
    ASSERT_INT(-1, sc_arena_init(&a, SIZE_MAX));
    ASSERT_INT(-1, sc_arena_init(&a, SIZE_MAX - 20));
    ASSERT_INT(0, sc_arena_init(&a, 0));
    ASSERT(sc_arena_alloc(&a, 0) == NULL);
    ASSERT(sc_arena_alloc(&a, SIZE_MAX) == NULL);
    ASSERT(sc_arena_alloc(&a, SIZE_MAX - 15) == NULL);
    volatile size_t n = SIZE_MAX / 8 + 2;
    ASSERT(sc_arena_alloc_array(&a, n, 8) == NULL);
    ASSERT(SC_ARENA_NEW_ARRAY(&a, double, n) == NULL);
    ASSERT(SC_ARENA_NEW_ARRAY(&a, double, 4) != NULL);
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_null_arguments) {
    sc_arena_t a;
    ASSERT_INT(-1, sc_arena_init(NULL, 10));
    sc_arena_init_fixed(NULL, &a, 1);
    sc_arena_init_fixed(&a, NULL, 100);
    ASSERT(sc_arena_alloc(&a, 1) == NULL);
    ASSERT(sc_arena_alloc(NULL, 1) == NULL);
    ASSERT(sc_arena_strdup(&a, NULL) == NULL);
    ASSERT(sc_arena_string_dup(&a, NULL) == NULL);
    sc_arena_reset(NULL);
    sc_arena_destroy(NULL);
    ASSERT_INT(0, sc_arena_used(NULL) + sc_arena_remaining(NULL) + sc_arena_capacity(NULL));
    PASS();
}
TEST(arena_out_of_memory) {
    sc_arena_t a;
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_arena_init(&a, 64));
    ASSERT(sc_arena_alloc(&a, 1) == NULL);
    sc_arena_destroy(&a);

    ASSERT_INT(0, sc_arena_init(&a, 64));
    char *kept = sc_arena_strdup(&a, "kept");
    sc_test_fail_alloc(0);
    ASSERT(sc_arena_alloc(&a, 1000) == NULL);
    ASSERT_STR("kept", kept);
    ASSERT(sc_arena_alloc(&a, 1000) != NULL);   /* works once memory is back */
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_copies_of_data) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 64));
    unsigned char *z = (unsigned char*)sc_arena_alloc(&a, 32);
    ASSERT(z != NULL);
    memset(z, 0xFF, 32);
    sc_arena_reset(&a);
    z = (unsigned char*)sc_arena_calloc(&a, 32);
    ASSERT(z && z[0] == 0 && z[31] == 0);
    SC_String *s = sc_string_new("a\0b", 3);
    SC_String *d = sc_arena_string_dup(&a, s);
    ASSERT(d != NULL && d != s && sc_string_equal(s, d));
    sc_string_free(s);
    ASSERT_INT(3, d->length);
    sc_arena_destroy(&a);
    PASS();
}
TEST(arena_realloc) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 128));
    char *p = (char*)sc_arena_realloc(&a, NULL, 0, 10);
    ASSERT(p != NULL);
    memcpy(p, "123456789", 10);
    ASSERT(sc_arena_realloc(&a, p, 10, 100) == p);       /* in place */
    ASSERT_INT(100, sc_arena_used(&a));
    ASSERT(sc_arena_realloc(&a, p, 100, 20) == p);
    ASSERT_INT(20, sc_arena_used(&a));
    ASSERT(sc_arena_alloc(&a, 8) != NULL);
    ASSERT(sc_arena_realloc(&a, p, 20, 10) == p);
    char *moved = (char*)sc_arena_realloc(&a, p, 10, 40);
    ASSERT(moved && moved != p);
    ASSERT_STR("123456789", moved);
    char *far_away = (char*)sc_arena_realloc(&a, moved, 40, 5000);
    ASSERT_STR("123456789", far_away);
    ASSERT(sc_arena_realloc(&a, far_away, 5000, SIZE_MAX) == NULL);
    ASSERT(sc_arena_realloc(&a, far_away, 5000, 0) == NULL);
    ASSERT(sc_arena_realloc(NULL, far_away, 5000, 1) == NULL);
    sc_arena_destroy(&a);
    PASS();
}
/* Text that grows in an arena stays where it is and leaves nothing behind. */
TEST(arena_strings_grow_in_place) {
    sc_arena_t a;
    ASSERT_INT(0, sc_arena_init(&a, 8192));
    long before = sc_test_live_allocs();
    SC_WITH_ARENA(&a) {
        SC_String *s = sc_string_from_cstr("x"), *first = s;
        for (int i = 0; i < 1000; i++) ASSERT_INT(0, sc_string_append(&s, "abc", 3));
        ASSERT(s == first);
        ASSERT_INT(3001, s->length);
        ASSERT_INT(16 + sizeof(SC_String) + 3001, sc_arena_used(&a));

        char *c = sc_arena_strdup(&a, "path"), *start = c;
        ASSERT_INT(0, sc_cstr_append(&c, "/to"));
        ASSERT_INT(0, sc_cstr_append(&c, "/file"));
        ASSERT(c == start);
        ASSERT_STR("path/to/file", c);

        /* s is not the newest any more: it is copied, and still correct. */
        ASSERT_INT(0, sc_string_append(&s, "END", 3));
        ASSERT(s != first && memcmp(s->data + 2998, "abcEND", 6) == 0);
        /* Too big for this block: the arena adds another one. */
        for (int i = 0; i < 4000; i++) ASSERT_INT(0, sc_string_append(&s, "0123456789", 10));
        ASSERT_INT(43004, s->length);
        ASSERT(memcmp(s->data, "xabcabc", 7) == 0);
    }
    ASSERT(sc_test_live_allocs() > before);
    sc_arena_destroy(&a);
    PASS();
}
#if SC_RAII_SUPPORTED
TEST(arena_auto_cleanup) {
    {
        AUTO_ARENA sc_arena_t a;
        ASSERT_INT(0, sc_arena_init(&a, 16));
        ASSERT(sc_arena_alloc(&a, 5000) != NULL);
    }
    PASS();
}
#endif
void arena_suite(void) {
    RUN_TEST(arena_basic_use);
    RUN_TEST(arena_pointers_survive_growth);
    RUN_TEST(arena_reset_reuses_every_block);
    RUN_TEST(arena_oversized_request_gets_its_own_block);
    RUN_TEST(arena_exact_capacity_fits);
    RUN_TEST(arena_alignment);
    RUN_TEST(arena_fixed_respects_the_buffers_alignment);
    RUN_TEST(arena_impossible_sizes);
    RUN_TEST(arena_null_arguments);
    RUN_TEST(arena_out_of_memory);
    RUN_TEST(arena_copies_of_data);
    RUN_TEST(arena_realloc);
    RUN_TEST(arena_strings_grow_in_place);
#if SC_RAII_SUPPORTED
    RUN_TEST(arena_auto_cleanup);
#endif
}
