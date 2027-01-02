#include "sc_test.h"
#include "sc_string_builder.h"

static int is(const SC_String *s, const char *text) {
    return s && s->length == strlen(text) && memcmp(s->data, text, s->length) == 0;
}
TEST(builder_every_append) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 4);
    SC_String *tail = sc_string_from_cstr("-ok");
    ASSERT_INT(0, sc_sb_append_char(&sb, '['));
    ASSERT_INT(0, sc_sb_append_cstr(&sb, "core"));
    ASSERT_INT(0, sc_sb_append(&sb, "]xyz", 1));
    ASSERT_INT(0, sc_sb_append_string(&sb, tail));
    ASSERT_INT(5, sc_sb_append_printf(&sb, " %d/%s", 42, "a"));
    ASSERT_INT(0, sc_sb_append(&sb, NULL, 0));
    ASSERT(sc_sb_ok(&sb));
    SC_String *s = sc_sb_finish(&sb);
    ASSERT(is(s, "[core]-ok 42/a"));
    sc_string_free(tail);
    sc_string_free(s);
    PASS();
}
/* This used to read the old buffer after it was freed. */
TEST(builder_appends_its_own_text) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 4);
    ASSERT_INT(0, sc_sb_append_cstr(&sb, "abcd"));
    for (int i = 0; i < 6; i++) ASSERT_INT(0, sc_sb_append(&sb, sb.buf, sb.len));
    ASSERT_INT(0, sc_sb_append_view(&sb, sc_view_slice(sc_view_n(sb.buf, sb.len), 1, 2)));
    SC_String *s = sc_sb_finish(&sb);
    ASSERT(s); ASSERT_INT(258, s->length);
    for (uint32_t i = 0; i < 256; i++) ASSERT_INT("abcd"[i % 4], s->data[i]);
    ASSERT_INT('b', s->data[256]); ASSERT_INT('c', s->data[257]);
    sc_string_free(s);
    PASS();
}
/* Appending after finish used to free an invalid pointer. */
TEST(builder_can_be_reused_after_finish) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    sc_sb_append_cstr(&sb, "one");
    SC_String *a = sc_sb_finish(&sb);
    ASSERT_INT(0, sc_sb_append_cstr(&sb, "two"));
    SC_String *b = sc_sb_finish(&sb), *c = sc_sb_finish(&sb);
    ASSERT(is(a, "one") && is(b, "two") && is(c, ""));
    sc_string_free(a); sc_string_free(b); sc_string_free(c);
    PASS();
}
TEST(builder_uses_the_requested_capacity) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 5);
    ASSERT_INT(5, sb.cap);
    sc_test_fail_alloc(0);
    ASSERT_INT(0, sc_sb_append_cstr(&sb, "12345"));   /* no reallocation */
    sc_test_fail_alloc(-1);
    sc_sb_free(&sb);
    PASS();
}
TEST(builder_grows_to_a_large_text) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 1);
    for (int i = 0; i < 20000; i++) ASSERT_INT(0, sc_sb_append_cstr(&sb, "0123456789"));
    SC_String *s = sc_sb_finish(&sb);
    ASSERT(s != NULL);
    ASSERT_INT(200000, s->length);
    ASSERT(memcmp(s->data + 199990, "0123456789", 10) == 0);
    sc_string_free(s);
    PASS();
}
TEST(builder_errors_are_sticky) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 8);
    ASSERT_INT(0, sc_sb_append_cstr(&sb, "start"));
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, sc_sb_append_cstr(&sb, "does not fit"));
    ASSERT(!sc_sb_ok(&sb));
    ASSERT_INT(-1, sc_sb_append_char(&sb, '!'));   /* memory is back, text is incomplete */
    ASSERT(sc_sb_finish(&sb) == NULL);
    ASSERT(sc_sb_ok(&sb));
    sc_sb_append_cstr(&sb, "fresh");
    SC_String *s = sc_sb_finish(&sb);
    ASSERT(is(s, "fresh"));
    sc_string_free(s);
    PASS();
}
TEST(builder_rejects_sizes_that_cannot_fit) {
    volatile size_t sizes[] = { SIZE_MAX, SIZE_MAX - 3, (size_t)UINT32_MAX + 1 };
    for (int i = 0; i < 3; i++) {
        sc_string_builder_t sb;
        sc_sb_init(&sb, 8);
        ASSERT_INT(0, sc_sb_append_cstr(&sb, "abcd"));
        if (sizes[i] > 8) ASSERT_INT(-1, sc_sb_append(&sb, "x", sizes[i]));
        else              sb.failed = 1;      /* 32-bit: the sum wrapped around */
        ASSERT(!sc_sb_ok(&sb));
        ASSERT_INT(4, sb.len);
        sc_sb_free(&sb);
    }
    PASS();
}
/* An allocator that gives out a small buffer and says that it is as large as you want. */
static void *pretend_to_allocate(sc_allocator_t *self, size_t size, int zero, const char *file, int line) {
    static _Alignas(16) char small[256];
    (void)self; (void)size; (void)zero; (void)file; (void)line;
    return small;
}
static void release_nothing(sc_allocator_t *self, void *block, size_t size, const char *file, int line) {
    (void)self; (void)block; (void)size; (void)file; (void)line;
}
TEST(builder_stops_at_the_longest_string) {
    static const sc_allocator_ops_t ops = { pretend_to_allocate, NULL, release_nothing };
    sc_allocator_t      allocator = { &ops };
    sc_string_builder_t sb;
    size_t              longest = UINT32_MAX;
    if (SIZE_MAX / 2 < longest) PASS();          /* 32-bit: there is not so much memory */
    SC_WITH_ALLOCATOR(&allocator) sc_sb_init(&sb, longest + 10);
    ASSERT(sc_sb_ok(&sb));
    ASSERT(sb.cap == longest);                   /* the length of a string has 32 bits */
    sb.len = longest - 1;
    ASSERT_INT(-1, sc_sb_append_cstr(&sb, "ab"));
    ASSERT(sc_sb_finish(&sb) == NULL);           /* an error, not a string that is cut */
    PASS();
}
TEST(builder_null_arguments) {
    sc_string_builder_t sb;
    const char *volatile no_format = NULL;
    sc_sb_init(&sb, 0);
    ASSERT_INT(-1, sc_sb_append_printf(&sb, no_format, 1));
    ASSERT(sc_sb_finish(&sb) == NULL);
    ASSERT_INT(-1, sc_sb_append_printf(NULL, "x"));
    ASSERT_INT(-1, sc_sb_append_cstr(&sb, NULL));
    ASSERT(sc_sb_finish(&sb) == NULL);
    ASSERT_INT(-1, sc_sb_append_string(&sb, NULL));
    sc_sb_reset(&sb);
    ASSERT_INT(-1, sc_sb_append(&sb, NULL, 3));
    sc_sb_free(&sb);
    sc_sb_init(NULL, 0);
    sc_sb_init_arena(NULL, NULL, 0);
    sc_sb_init_arena(&sb, NULL, 0);
    ASSERT(!sc_sb_ok(&sb) && !sc_sb_ok(NULL));
    sc_sb_reset(NULL); sc_sb_free(NULL);
    ASSERT(sc_sb_finish(NULL) == NULL);
    ASSERT_INT(-1, sc_sb_append(NULL, "a", 1));
    PASS();
}
TEST(builder_in_an_arena) {
    sc_arena_t arena;
    ASSERT_INT(0, sc_arena_init(&arena, 64));
    sc_string_builder_t sb;
    sc_sb_init_arena(&sb, &arena, 8);
    for (int i = 0; i < 100; i++) ASSERT(sc_sb_append_printf(&sb, "%d,", i) > 0);
    size_t used = sc_arena_used(&arena);
    SC_String *a = sc_sb_finish(&sb);
    ASSERT(a && a->length == 290);
    ASSERT_INT(used, sc_arena_used(&arena));   /* finishing copies nothing */
    sc_sb_append_cstr(&sb, "again");           /* still uses the arena */
    SC_String *b = sc_sb_finish(&sb);
    ASSERT(is(b, "again") && memcmp(a->data, "0,1,2,", 6) == 0);
    sc_arena_destroy(&arena);                  /* frees both */
    PASS();
}
TEST(builder_fixed_arena_fills_up) {
    unsigned char raw[128];
    sc_arena_t arena;
    sc_arena_init_fixed(&arena, raw, sizeof raw);
    sc_string_builder_t sb;
    sc_sb_init_arena(&sb, &arena, 16);
    int rc = 0;
    for (int i = 0; i < 100 && rc == 0; i++) rc = sc_sb_append_cstr(&sb, "0123456789");
    ASSERT_INT(-1, rc);
    ASSERT(sc_sb_finish(&sb) == NULL);
    PASS();
}
TEST(builder_join) {
    SC_String *a = sc_string_from_cstr("a"), *b = sc_string_from_cstr("bb");
    const SC_String *parts[3];
    parts[0] = a; parts[1] = NULL; parts[2] = b;
    SC_String *j = sc_string_join(parts, 3, ", "), *n = sc_string_join(parts, 3, NULL);
    SC_String *e = sc_string_join(NULL, 0, ",");
    ASSERT(is(j, "a, , bb") && is(n, "abb") && is(e, ""));
    ASSERT(sc_string_join(NULL, 1, ",") == NULL);
    sc_string_free(a); sc_string_free(b); sc_string_free(j); sc_string_free(n); sc_string_free(e);
    PASS();
}
TEST(builder_survives_any_failed_allocation) {
    for (int i = 0; ; i++) {
        sc_string_builder_t sb;
        sc_test_fail_alloc(i);
        sc_sb_init(&sb, 1);
        for (int k = 0; k < 50; k++) (void)sc_sb_append_printf(&sb, "<%d>", k);
        SC_String *s = sc_sb_finish(&sb);
        int failed = sc_test_alloc_failed();
        sc_test_fail_alloc(-1);
        ASSERT(failed ? s == NULL : s != NULL && s->length == 190);
        sc_string_free(s);
        if (!failed) break;
        ASSERT(i < 100);
    }
    PASS();
}
#if SC_RAII_SUPPORTED
TEST(builder_auto_cleanup) {
    { AUTO_STRING_BUILDER sc_string_builder_t sb; sc_sb_init(&sb, 0); sc_sb_append_cstr(&sb, "x"); }
    PASS();
}
#endif
void string_builder_suite(void) {
    RUN_TEST(builder_every_append);
    RUN_TEST(builder_appends_its_own_text);
    RUN_TEST(builder_can_be_reused_after_finish);
    RUN_TEST(builder_uses_the_requested_capacity);
    RUN_TEST(builder_grows_to_a_large_text);
    RUN_TEST(builder_errors_are_sticky);
    RUN_TEST(builder_rejects_sizes_that_cannot_fit);
    RUN_TEST(builder_stops_at_the_longest_string);
    RUN_TEST(builder_null_arguments);
    RUN_TEST(builder_in_an_arena);
    RUN_TEST(builder_fixed_arena_fills_up);
    RUN_TEST(builder_join);
    RUN_TEST(builder_survives_any_failed_allocation);
#if SC_RAII_SUPPORTED
    RUN_TEST(builder_auto_cleanup);
#endif
}
