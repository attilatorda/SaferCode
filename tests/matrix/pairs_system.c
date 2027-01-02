/* Threads, files, the log and the tools that find mistakes, together. */
#include "matrix.h"

/* ---- threads ------------------------------------------------------------------- */
typedef struct { sc_mutex_t lock; sc_cond_t moved; int turn, left; } game_t;
typedef struct { game_t *game; int me; } player_t;
static int play(void *arg) {
    player_t *p = arg;
    game_t   *g = p->game;
    int       turns = 0;
    SC_WITH_LOCK(&g->lock) {
        while (g->left > 0) {
            if (g->turn != p->me) { sc_cond_wait(&g->moved, &g->lock); continue; }
            g->turn = 1 - p->me;
            g->left--;
            turns++;
            sc_cond_broadcast(&g->moved);
        }
    }
    return turns;
}
static const char *thread_thread(void) {
    const char *why = NULL;
    game_t      game;
    player_t    other = { &game, 1 }, me = { &game, 0 };
    sc_thread_t t;
    int         turns = 0;
    sc_mutex_init(&game.lock, NULL);
    sc_cond_init(&game.moved);
    game.turn = 0;
    game.left = 20;
    NEED(sc_thread_start(&t, play, &other) == 0);
    int mine = play(&me);
    (void)sc_thread_join(&t, &turns);
    CHECK(mine == 10 && turns == 10);
out:
    sc_cond_destroy(&game.moved);
    sc_mutex_destroy(&game.lock);
    return why;
}

static int pass_through(void *queues) {
    sc_queue_t *q = queues;
    int item, count = 0;
    while (sc_queue_pop(&q[0], &item) == 0) {
        item *= 2;
        count += sc_queue_push(&q[1], &item) == 0;
    }
    sc_queue_close(&q[1]);
    return count;
}
static const char *thread_queue(void) {
    const char *why = NULL;
    sc_queue_t  q[2];
    sc_thread_t t;
    int         item, sum = 0, count = 0;
    memset(q, 0, sizeof q);
    NEED(SC_QUEUE_INIT(&q[0], int, 2) == 0 && SC_QUEUE_INIT(&q[1], int, 40) == 0);
    NEED(sc_thread_start(&t, pass_through, q) == 0);
    for (int i = 0; i < 30; i++) CHECK(sc_queue_push(&q[0], &i) == 0);      /* waits when it is full */
    sc_queue_close(&q[0]);
    while (sc_queue_pop(&q[1], &item) == 0) { CHECK(item == 2 * sum); sum++; }   /* in order */
    (void)sc_thread_join(&t, &count);
    CHECK(count == 30 && sum == 30);
out:
    sc_queue_destroy(&q[0]);
    sc_queue_destroy(&q[1]);
    return why;
}

typedef struct { const char *path, *lock_path; sc_mutex_t *lock; int saved; } writer_t;
static int count_in_file(void *arg) {
    writer_t *w = arg;
    for (int i = 0; i < 3; i++) {
        SC_WITH_LOCK(w->lock) {
            sc_memfile_t f;
            char         line[16] = "0";
            if (sc_memfile_load(&f, w->path) == SC_MEMFILE_OPEN_OK) {
                (void)sc_memfile_gets(line, sizeof line, &f);
                sc_memfile_discard(&f);
                (void)snprintf(line, sizeof line, "%d", atoi(line) + 1);
                w->saved += sc_file_save(w->path, line, strlen(line)) == SC_FILE_OK;
            }
        }
    }
    return 0;
}
static const char *thread_file(void) {
    const char *why = NULL;
    char        path[48];
    sc_mutex_t  lock = SC_MUTEX_INIT;
    sc_thread_t threads[2];
    writer_t    writers[2];
    sc_memfile_t f;
    (void)test_path(path, sizeof path, "count", new_id());
    memset(&f, 0, sizeof f);
    NEED(sc_file_save(path, "0", 1) == SC_FILE_OK);
    for (int i = 0; i < 2; i++) {
        writers[i] = (writer_t){ path, NULL, &lock, 0 };
        (void)sc_thread_start(&threads[i], count_in_file, &writers[i]);
    }
    for (int i = 0; i < 2; i++) (void)sc_thread_join(&threads[i], NULL);
    NEED(sc_memfile_load(&f, path) == SC_MEMFILE_OPEN_OK);
    CHECK(sc_memfile_data(&f)[0] - '0' == writers[0].saved + writers[1].saved);
out:
    sc_memfile_discard(&f);
    (void)remove(path);
    return why;
}

static int log_lines(void *id) {
    for (int i = 0; i < 10; i++) sc_log_message(SC_LOG_INFO, "[%d %d] %0200d.", *(int*)id, i, i);
    return 0;
}
static const char *thread_log(void) {
    const char *why = NULL;
    char        expected[240];
    int         ids[3], started[3];
    sc_thread_t threads[3];
    for (int i = 0; i < 3; i++) {
        ids[i]     = new_id();
        started[i] = sc_thread_start(&threads[i], log_lines, &ids[i]) == 0;
    }
    for (int i = 0; i < 3; i++) (void)sc_thread_join(&threads[i], NULL);
    for (int i = 0; i < 3; i++) {
        if (!started[i]) continue;
        (void)snprintf(expected, sizeof expected, "[INFO] [%d 9] %0200d.", ids[i], 9);      /* in one piece */
        CHECK(in_log(0, expected));
    }
out:
    return why;
}

static void lock_again(void *mutex)   { sc_mutex_lock((sc_mutex_t*)mutex); }
static void unlock_it(void *mutex)    { sc_mutex_unlock((sc_mutex_t*)mutex); }
static const char *thread_panic(void) {
    const char *why = NULL;
    sc_mutex_t  lock;
    int         twice = 0;
    sc_mutex_init(&lock, NULL);
    SC_WITH_LOCK(&lock) { twice = panics(lock_again, &lock, "lock"); }      /* would wait forever */
    CHECK(twice && panics(unlock_it, &lock, "lock"));
    CHECK(sc_mutex_trylock(&lock) == 0);
    sc_mutex_unlock(&lock);
out:
    sc_mutex_destroy(&lock);
    return why;
}

static void wrong_size(void *queue) { char c = 0; (void)sc_queue_try_push((sc_queue_t*)queue, &c); }
static const char *queue_panic(void) {
    const char *why = NULL;
    sc_queue_t  queue;
    memset(&queue, 0, sizeof queue);
    NEED(SC_QUEUE_INIT(&queue, int, 1) == 0);
    CHECK(panics(wrong_size, &queue, "queue of 4-byte items used with an item of 1 bytes"));
out:
    sc_queue_destroy(&queue);
    return why;
}

/* ---- files ------------------------------------------------------------------------ */
static const char *file_memfile(void) {
    const char  *why = NULL;
    char         path[48];
    sc_memfile_t f;
    (void)test_path(path, sizeof path, "edit", new_id());
    memset(&f, 0, sizeof f);
    NEED(sc_file_save(path, "a=1\nb=2\n", 8) == SC_FILE_OK);
    NEED(sc_memfile_load(&f, path) == SC_MEMFILE_OPEN_OK);
    CHECK(sc_memfile_seek(&f, 2, SEEK_SET) == 0 && sc_memfile_write("9", 1, 1, &f) == 1);
    NEED(sc_memfile_save_as(&f, path) == 0);            /* crash-safe: old or new */
    sc_memfile_discard(&f);
    NEED(sc_memfile_load(&f, path) == SC_MEMFILE_OPEN_OK);
    CHECK(sc_memfile_size(&f) == 8 && memcmp(sc_memfile_data(&f), "a=9\nb=2\n", 8) == 0);
out:
    sc_memfile_discard(&f);
    (void)remove(path);
    return why;
}

static const char *file_file(void) {
    const char    *why = NULL;
    char           path[48], lock_path[56];
    int            id = new_id();
    sc_file_lock_t mine, other;
    uint64_t       size = 0;
    (void)test_path(path, sizeof path, "data", id);
    (void)test_path(lock_path, sizeof lock_path, "data_lock", id);
    NEED(sc_file_lock(&mine, lock_path) == SC_FILE_OK);
    for (int i = 1; i <= 2 && !why; i++) {
        if (sc_file_save(path, "xx", (size_t)i) != SC_FILE_OK) why = no_memory;
        else if (sc_file_lock(&other, lock_path) != SC_FILE_LOCKED) why = "saving has released the lock";
    }
    if (!why && (sc_file_size(path, &size) != SC_FILE_OK || size != 2)) why = "the file was not replaced";
    sc_file_unlock(&mine);
out:
    (void)remove(path);
    (void)remove(lock_path);
    return why;
}

static const char *memfile_memfile(void) {
    const char  *why = NULL;
    sc_memfile_t a, b;
    sc_memfile_create(&a);
    sc_memfile_create(&b);
    NEED(sc_memfile_printf(&a, "%064d", 7) == 64);
    /* Its own content, just when it is full and has to move. */
    NEED(sc_memfile_write(sc_memfile_data(&a), 1, 64, &a) == 64);
    NEED(sc_memfile_write(sc_memfile_data(&a), 1, sc_memfile_size(&a), &b) == 128);
    CHECK(sc_memfile_size(&b) == 128 && memcmp(sc_memfile_data(&b), sc_memfile_data(&b) + 64, 64) == 0);
    CHECK(sc_memfile_data(&b)[127] == '7');
out:
    sc_memfile_discard(&a);
    sc_memfile_discard(&b);
    return why;
}

/* ---- the log --------------------------------------------------------------------------- */
static sc_panic_handler_t next_handler;
static void log_it_first(const char *message) { sc_log_message(SC_LOG_ERROR, "%s", message); next_handler(message); }
static void panic_with(void *text) { SC_PANIC((const char*)text); }
static const char *log_panic(void) {
    const char *why = NULL;
    char        text[32];
    (void)snprintf(text, sizeof text, "the reason is %d", new_id());
    next_handler = sc_get_panic_handler();
    sc_set_panic_handler(log_it_first);
    int caught = panics(panic_with, text, text);
    sc_set_panic_handler(next_handler);
    CHECK(caught);
    CHECK(in_log(0, text));
out:
    return why;
}

/* ---- finding mistakes --------------------------------------------------------------------- */
#ifdef SC_MEMVIZ
static size_t events(void) { return sc_memviz_count() + sc_memviz_lost(); }
#endif
static const char *scopes_memviz(void) {
    const char *why = NULL;
    sc_arena_t  arena;
    sc_pool_t   pool;
    int         ok = 0;
    if (sc_arena_init(&arena, 256) != 0) return no_memory;
    if (SC_POOL_INIT(&pool, item_t, 4) != 0) why = "no pool";
    sc_memviz_name(&arena, "level data");
    sc_memviz_name(&pool, "bullets");
#ifdef SC_MEMVIZ
    size_t before = events();
#endif
    SC_WITH_ARENA(&arena)  { ok += ALLOC(10) != NULL; }
    SC_WITH_STACK(64)      { ok += ALLOC(10) != NULL; }
    ok += sc_pool_alloc(&pool) != NULL;
#ifdef SC_MEMVIZ
    if (ok == 3 && events() - before < 3) why = "not all of them were recorded";
#endif
    if (ok != 3) why = no_memory;
    sc_pool_destroy(&pool);
    sc_arena_destroy(&arena);
    return why;
}
static const char *sentinel_memviz(void) {
    const char *why = NULL;
    char       *p = NEW_ZERO_ARRAY(char, 20), *larger;
    NEED(p);
    NEED((larger = REALLOC(p, 2000)) != NULL);
    p = larger;
    CHECK(sc_sentinel_check_all() == 0);
out:
    FREE(p);
    return why;
}

#define SHOWN "The page shows every arena, pool and stack scope on its own. Choose their sizes from it, and name them with `sc_memviz_name()`."

const pair_t pairs_system[] = {
    { F_thread, F_thread, GOOD, "`SC_WITH_LOCK` with a condition: threads wait for each other without using the processor.", thread_thread, 0 },
    { F_thread, F_queue, GOOD, "Queues between threads need no other locks. A full one slows its writer down, and closing it ends its readers.", thread_queue, HEAP_ONLY },
    { F_thread, F_file, GOOD, "Saving is safe from any thread, but read, change and save are one step only inside of a lock.", thread_file, HEAP_ONLY },
    { F_thread, F_log, GOOD, "Lines of different threads never mix.", thread_log, HEAP_ONLY },
    { F_thread, F_panic, GOOD, "Locking twice, or unlocking what is not locked, is a panic instead of a program that hangs.", thread_panic, 0 },
    { F_queue, F_panic, GOOD, "An item of the wrong size is a panic, not a damaged queue.", queue_panic, 0 },
    { F_file, F_file, GOOD, "Lock a file next to the data, then replace the data. The lock survives that.", file_file, 0 },
    { F_file, F_memfile, GOOD, "Change a file in memory, then replace the old one in one step with `sc_memfile_save_as()`.", file_memfile, 0 },
    { F_memfile, F_memfile, GOOD, "Copy from one to another with `sc_memfile_data()`, also within the same file.", memfile_memfile, 0 },
    { F_log, F_panic, GOOD, "Write the reason of a panic into the log, with a handler of your own or with `sc_set_panic_log_hook()`.", log_panic, 0 },
    { F_arena, F_memviz, GOOD, SHOWN, scopes_memviz, 0 },
    { F_stack, F_memviz, GOOD, SHOWN, scopes_memviz, 0 },
    { F_pool, F_memviz, GOOD, SHOWN, scopes_memviz, 0 },
    { F_sentinel, F_memviz, GOOD, "Both can be switched on together.", sentinel_memviz, 0 },
    { F_alloc, F_alloc, APART, NULL, NULL, 0 }
};
