#include "sc_test.h"
#include "sc_arena.h"
#include "sc_ringbuf.h"
#include "sc_thread.h"

typedef struct { int id; char text[9]; } item_t;

TEST(ringbuf_wraps_around) {
    sc_ringbuf_t rb;
    ASSERT_INT(0, SC_RINGBUF_INIT(&rb, item_t, 3));
    ASSERT_INT(4, sc_ringbuf_capacity(&rb));
    item_t in = { 0, "item" }, out;
    ASSERT_INT(-1, sc_ringbuf_pop(&rb, &out));
    int next = 0, expected = 0;
    for (int round = 0; round < 10; round++) {
        for (int i = 0; i < 3; i++) { in.id = next++; ASSERT_INT(0, sc_ringbuf_push(&rb, &in)); }
        ASSERT_INT(3, sc_ringbuf_count(&rb));
        for (int i = 0; i < 3; i++) {
            ASSERT_INT(0, sc_ringbuf_pop(&rb, &out));
            ASSERT_INT(expected++, out.id);
            ASSERT_STR("item", out.text);
        }
    }
    for (int i = 0; i < 4; i++) ASSERT_INT(0, sc_ringbuf_push(&rb, &in));
    ASSERT_INT(-1, sc_ringbuf_push(&rb, &in));
    ASSERT_INT(4, sc_ringbuf_count(&rb));
    sc_ringbuf_destroy(&rb);
    PASS();
}
TEST(ringbuf_rejects_bad_use) {
    sc_ringbuf_t rb;
    sc_queue_t   q;
    char c = 'x';
    ASSERT_INT(-1, sc_ringbuf_init(&rb, 0, 4));
    ASSERT_INT(-1, sc_ringbuf_init(&rb, 4, 0));
    ASSERT_INT(-1, sc_ringbuf_init(&rb, 4, SIZE_MAX));
    ASSERT_INT(-1, sc_ringbuf_init(&rb, SIZE_MAX / 8, 16));
    ASSERT_INT(-1, sc_queue_init(&q, 0, 4));
    ASSERT_INT(-1, sc_queue_init(&q, SIZE_MAX / 2, 4));
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, SC_RINGBUF_INIT(&rb, int, 4));
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, SC_QUEUE_INIT(&q, int, 4));
    sc_test_catch_panics();
    ASSERT_INT(-1, sc_ringbuf_push(&rb, &c));
    ASSERT_CONTAINS(sc_test_last_panic(), "before it was initialised");
    ASSERT_INT(0, SC_RINGBUF_INIT(&rb, int, 4));
    ASSERT_INT(-1, sc_ringbuf_push(&rb, &c));
    ASSERT_STR("queue of 4-byte items used with an item of 1 bytes", sc_test_last_panic());
    ASSERT_INT(-1, sc_ringbuf_pop(&rb, &c));
    ASSERT_INT(0, SC_QUEUE_INIT(&q, int, 4));
    ASSERT_INT(-1, sc_queue_push(&q, &c));
    ASSERT_INT(-1, sc_queue_pop(&q, &c));
    ASSERT_INT(5, sc_test_panics());
    sc_queue_destroy(&q);
    sc_queue_destroy(&q);
    sc_ringbuf_destroy(&rb);
    PASS();
}

enum { MESSAGES = 200000 };
static sc_ringbuf_t stream;
static int write_numbers(void *arg) {
    (void)arg;
    for (uint64_t i = 1; i <= MESSAGES; i++)
        while (sc_ringbuf_push(&stream, &i) != 0) sc_thread_yield();
    return 0;
}
TEST(ringbuf_between_two_threads) {
    sc_thread_t t;
    ASSERT_INT(0, SC_RINGBUF_INIT(&stream, uint64_t, 64));
    ASSERT_INT(0, sc_thread_start(&t, write_numbers, NULL));
    uint64_t got, expected = 1, wrong = 0;
    while (expected <= MESSAGES) {
        if (sc_ringbuf_pop(&stream, &got) != 0) { sc_thread_yield(); continue; }
        wrong += got != expected++;
        if (sc_ringbuf_count(&stream) > 64) wrong++;
    }
    ASSERT_INT(0, sc_thread_join(&t, NULL));
    ASSERT_INT(0, wrong);
    ASSERT_INT(0, sc_ringbuf_count(&stream));
    sc_ringbuf_destroy(&stream);
    PASS();
}

TEST(queue_order_and_limits) {
    sc_queue_t q;
    int out = 0;
    ASSERT_INT(0, SC_QUEUE_INIT(&q, int, 3));
    ASSERT_INT(-1, sc_queue_try_pop(&q, &out));
    ASSERT_INT(-1, sc_queue_pop_ms(&q, &out, 5));
    int next = 0, expected = 0;
    for (int round = 0; round < 7; round++) {
        for (int i = 0; i < 2; i++, next++) ASSERT_INT(0, sc_queue_push(&q, &next));
        for (int i = 0; i < 2; i++) { ASSERT_INT(0, sc_queue_pop(&q, &out)); ASSERT_INT(expected++, out); }
    }
    for (int i = 0; i < 3; i++) ASSERT_INT(0, sc_queue_try_push(&q, &i));
    ASSERT_INT(-1, sc_queue_try_push(&q, &next));
    uint64_t start = sc_clock_ms();
    ASSERT_INT(-1, sc_queue_push_ms(&q, &next, 40));
    ASSERT(sc_clock_ms() - start >= 25);
    ASSERT_INT(3, sc_queue_count(&q));
    sc_queue_close(&q);
    ASSERT_INT(-1, sc_queue_push(&q, &next));
    for (int i = 0; i < 3; i++) { ASSERT_INT(0, sc_queue_pop(&q, &out)); ASSERT_INT(i, out); }
    ASSERT_INT(-1, sc_queue_pop(&q, &out));
    sc_queue_destroy(&q);
    PASS();
}

static sc_queue_t jobs, results;
static int producer(void *arg) {
    int first = *(int*)arg;
    for (int i = 0; i < 5000; i++) { int job = first + i; if (sc_queue_push(&jobs, &job) != 0) return 1; }
    return 0;
}
static int consumer(void *arg) {
    int job;
    long long sum = 0;
    (void)arg;
    while (sc_queue_pop(&jobs, &job) == 0) sum += job;
    return sc_queue_push(&results, &sum);
}
TEST(queue_with_many_threads) {
    sc_thread_t p[3], c[3];
    int first[3] = { 0, 5000, 10000 };
    long long total = 0, part;
    ASSERT_INT(0, SC_QUEUE_INIT(&jobs, int, 16));
    ASSERT_INT(0, SC_QUEUE_INIT(&results, long long, 3));
    for (int i = 0; i < 3; i++) ASSERT_INT(0, sc_thread_start(&c[i], consumer, NULL));
    for (int i = 0; i < 3; i++) ASSERT_INT(0, sc_thread_start(&p[i], producer, &first[i]));
    for (int i = 0; i < 3; i++) { int rc; ASSERT_INT(0, sc_thread_join(&p[i], &rc)); ASSERT_INT(0, rc); }
    sc_queue_close(&jobs);
    for (int i = 0; i < 3; i++) ASSERT_INT(0, sc_thread_join(&c[i], NULL));
    for (int i = 0; i < 3; i++) { ASSERT_INT(0, sc_queue_pop(&results, &part)); total += part; }
    ASSERT_INT(15000LL * 14999 / 2, total);
    sc_queue_destroy(&jobs);
    sc_queue_destroy(&results);
    PASS();
}
static int close_later(void *arg) { sc_sleep_ms(30); sc_queue_close((sc_queue_t*)arg); return 0; }
TEST(queue_close_wakes_waiting_threads) {
    sc_queue_t q;
    sc_thread_t t;
    int x = 1;
    ASSERT_INT(0, SC_QUEUE_INIT(&q, int, 1));
    ASSERT_INT(0, sc_thread_start(&t, close_later, &q));
    ASSERT_INT(-1, sc_queue_pop(&q, &x));
    ASSERT_INT(0, sc_thread_join(&t, NULL));
    sc_queue_destroy(&q);
    PASS();
}
TEST(queue_uses_the_current_scope) {
    long before = sc_test_live_allocs();
    SC_WITH_STACK(1024) {
        sc_queue_t q;
        int x = 7, y = 0;
        ASSERT_INT(0, SC_QUEUE_INIT(&q, int, 8));
        ASSERT_INT(0, sc_queue_push(&q, &x));
        ASSERT_INT(0, sc_queue_pop(&q, &y));
        ASSERT_INT(7, y);
        ASSERT_INT(before, sc_test_live_allocs());
        sc_queue_destroy(&q);
    }
    PASS();
}

void ringbuf_suite(void);
void ringbuf_suite(void) {
    RUN_TEST(ringbuf_wraps_around);
    RUN_TEST(ringbuf_rejects_bad_use);
    RUN_TEST(ringbuf_between_two_threads);
    RUN_TEST(queue_order_and_limits);
    RUN_TEST(queue_with_many_threads);
    RUN_TEST(queue_close_wakes_waiting_threads);
    RUN_TEST(queue_uses_the_current_scope);
}
