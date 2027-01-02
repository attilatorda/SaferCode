#include "sc_test.h"
#include "sc_arena.h"
#include "sc_rc.h"
#include "sc_sync.h"

typedef struct image { char *pixels; struct image *other; sc_weak_t *parent; int seen; } image_t;
static volatile int32_t destroyed;
static void close_image(void *p) {
    image_t *i = (image_t*)p;
    FREE(i->pixels);
    sc_rc_release(i->other);
    sc_weak_release(i->parent);
    _sc_atomic_add_i32(&destroyed, 1);
}

TEST(rc_last_owner_frees) {
    destroyed = 0;
    image_t *a = SC_RC_NEW(image_t, close_image);
    ASSERT(a && !a->pixels); ASSERT_INT(0, (uintptr_t)a % SC_TEST_ALIGNMENT);
    a->pixels = (char*)ALLOC(100);
    image_t *b = (image_t*)sc_rc_retain(a);
    ASSERT(b == a); ASSERT_INT(2, sc_rc_count(a));
    sc_rc_release(a); ASSERT_INT(0, destroyed); ASSERT_INT(1, sc_rc_count(b));
    sc_rc_release(b); ASSERT_INT(1, destroyed);
    sc_rc_release(NULL); ASSERT(sc_rc_retain(NULL) == NULL); ASSERT_INT(0, sc_rc_count(NULL));
    PASS();
}
TEST(rc_without_destructor) {
    char *buffer = (char*)SC_RC_ALLOC(50, NULL);
    ASSERT(buffer); memset(buffer, 1, 50); sc_rc_release(buffer);
    PASS();
}
TEST(rc_weak_references) {
    destroyed = 0;
    image_t *a = SC_RC_NEW(image_t, close_image);
    sc_weak_t *w = sc_rc_weak(a), *w2 = sc_rc_weak(a);
    image_t *c = (image_t*)sc_weak_lock(w);
    ASSERT(c == a); ASSERT_INT(2, sc_rc_count(a));
    sc_rc_release(c); sc_rc_release(a);
    ASSERT_INT(1, destroyed);
    ASSERT(sc_weak_lock(w) == NULL); ASSERT(sc_weak_lock(w2) == NULL);
    sc_weak_release(w); sc_weak_release(w2); sc_weak_release(NULL);
    ASSERT(sc_rc_weak(NULL) == NULL); ASSERT(sc_weak_lock(NULL) == NULL);
    PASS();
}
TEST(rc_parent_and_child_are_freed) {
    destroyed = 0;
    image_t *parent = SC_RC_NEW(image_t, close_image), *child = SC_RC_NEW(image_t, close_image);
    ASSERT(parent && child);
    parent->other = child;                     /* owns it */
    child->parent = sc_rc_weak(parent);
    sc_rc_release(parent);
    ASSERT_INT(2, destroyed);
    PASS();
}
TEST(rc_finds_wrong_use) {
    _sc_block_t fake[6];
    memset(fake, 0, sizeof fake);
    image_t *a = SC_RC_NEW(image_t, NULL);
    sc_weak_t *w = sc_rc_weak(a);
    sc_test_catch_panics();
    sc_rc_release(fake + 4); ASSERT_INT(1, sc_test_panics()); ASSERT_CONTAINS(sc_test_last_panic(), "not an object from SC_RC_NEW");
    ASSERT(sc_rc_retain(fake + 4) == NULL); ASSERT_INT(2, sc_test_panics());
    sc_rc_release(a);                          /* the weak reference keeps the memory */
    sc_rc_release(a); ASSERT_INT(3, sc_test_panics()); ASSERT_CONTAINS(sc_test_last_panic(), "more often than retained");
    sc_weak_release(w);
    PASS();
}
TEST(rc_memory) {
    sc_arena_t arena;
    volatile size_t huge = SIZE_MAX - 8;
    ASSERT(SC_RC_ALLOC(huge, NULL) == NULL);
    sc_test_fail_alloc(0); ASSERT(SC_RC_NEW(image_t, NULL) == NULL); sc_test_fail_alloc(-1);
    ASSERT_INT(0, sc_arena_init(&arena, 1024));
    SC_WITH_ARENA(&arena) { image_t *a = SC_RC_NEW(image_t, NULL); ASSERT(a); sc_rc_release(a); }
    sc_arena_destroy(&arena);
    PASS();
}
static void worker(void *p) {
    image_t *a = (image_t*)p;
    sc_weak_t *w = sc_rc_weak(a);
    for (int i = 0; i < 20000; i++) {
        image_t *b = (image_t*)sc_rc_retain(a), *c = (image_t*)sc_weak_lock(w);
        sc_rc_release(b); sc_rc_release(c);
    }
    sc_rc_release(a);                          /* the reference it was given */
    while (1) { image_t *c = (image_t*)sc_weak_lock(w); if (!c) break; sc_rc_release(c); _sc_sleep_ms(0); }
    sc_weak_release(w);
}
TEST(rc_from_several_threads) {
    _sc_os_thread_t t[4];
    destroyed = 0;
    image_t *a = SC_RC_NEW(image_t, close_image);
    for (int i = 0; i < 4; i++) ASSERT_INT(0, _sc_thread_start(&t[i], worker, sc_rc_retain(a)));
    sc_rc_release(a);
    for (int i = 0; i < 4; i++) _sc_thread_join(t[i]);
    ASSERT_INT(1, destroyed);
    PASS();
}
#if SC_RAII_SUPPORTED
static void auto_release(void) { AUTO_RC image_t *a = SC_RC_NEW(image_t, close_image); (void)a; }
TEST(rc_auto_release) { destroyed = 0; auto_release(); ASSERT_INT(1, destroyed); PASS(); }
#endif
void rc_suite(void) {
    RUN_TEST(rc_last_owner_frees);
    RUN_TEST(rc_without_destructor);
    RUN_TEST(rc_weak_references);
    RUN_TEST(rc_parent_and_child_are_freed);
    RUN_TEST(rc_finds_wrong_use);
    RUN_TEST(rc_memory);
    RUN_TEST(rc_from_several_threads);
#if SC_RAII_SUPPORTED
    RUN_TEST(rc_auto_release);
#endif
}
