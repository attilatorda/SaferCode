/* The allocation recorder, which has to be switched on for the whole program. */
#ifndef SC_MEMVIZ
#  define SC_MEMVIZ 1
#endif
#include <stdio.h>
#include <stdlib.h>

/* To see what happens when a block cannot be resized. */
static int no_memory;
#define SC_RAW_MALLOC(sz)       (no_memory ? NULL : malloc(sz))
#define SC_RAW_CALLOC(n, sz)    calloc((n), (sz))
#define SC_RAW_REALLOC(ptr, sz) (no_memory ? NULL : realloc((ptr), (sz)))
#define SC_RAW_FREE(ptr)        free(ptr)

#include "sc_arena.h"
#include "sc_memviz.h"
#include "sc_pool.h"
#include "sc_thread.h"
#include "sc_version.h"

SC_REQUIRE_VERSION(SC_MEMVIZ, 1, 2, 0);   /* although SC_MEMVIZ is a macro here */

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; printf("[FAIL] line %d: %s\n", __LINE__, #cond); } } while (0)

static char text[1 << 20];
static const char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) (void)fclose(f);
    text[n] = '\0';
    return text;
}
static int count(const char *haystack, const char *needle) {
    int n = 0;
    for (const char *p = haystack; (p = strstr(p, needle)) != NULL; p += strlen(needle)) n++;
    return n;
}
/* The events so far, without the header line. */
static const char *events(void) {
    CHECK(sc_memviz_write_csv("memviz.tmp") == 0);
    const char *csv = read_file("memviz.tmp"), *line = strchr(csv, '\n');
    CHECK(strncmp(csv, "time_us,event,address,bytes,allocator,file,line,thread", 54) == 0);
    return line ? line + 1 : "";
}

static void heap_events(void) {
    CHECK(sc_memviz_start(100) == 0);
    char *p = ALLOC(10);
    p = REALLOC(p, 5000);
    FREE(p);
    FREE(NULL);
    CHECK(ALLOC(SIZE_MAX) == NULL);
    CHECK(sc_memviz_count() == 4);
    const char *e = events();
    CHECK(count(e, "\n") == 4);
    CHECK(count(e, ",alloc,") == 2 && count(e, ",free,") == 2);
    CHECK(count(e, ",10,\"heap\",") == 2 && count(e, ",5000,\"heap\",") == 2);
    CHECK(count(e, "test_memviz.c\",") == 4);

    CHECK(sc_memviz_start(100) == 0);             /* forgets the old ones */
    p = SC_ALLOC(20);
    p = SC_REALLOC(p, 30);
    SC_FREE(p);
    p = SC_ALLOC_ZERO(40);
    SC_FREE(p);
    e = events();
    CHECK(count(e, ",alloc,") == 3 && count(e, ",free,") == 3);
    CHECK(count(e, ",20,\"heap\"") == 1 && count(e, ",30,\"heap\"") == 1 && count(e, ",40,\"heap\"") == 1);

    CHECK(sc_memviz_start(100) == 0);             /* a block that cannot be resized stays */
    p = SC_ALLOC(20);
    no_memory = 1;
    CHECK(p != NULL && SC_REALLOC(p, 30) == NULL);
    no_memory = 0;
    e = events();
    CHECK(count(e, ",alloc,") == 2 && count(e, ",free,") == 1 && count(e, ",20,\"heap\"") == 2);
    SC_FREE(p);
    CHECK(count(events(), ",free,") == 2);
}

static void arenas_and_pools(void) {
    sc_arena_t arena;
    sc_pool_t  pool;
    CHECK(sc_memviz_start(100) == 0);
    CHECK(sc_arena_init(&arena, 1000) == 0);
    sc_memviz_name(&arena, "wrong");
    sc_memviz_name(&arena, "my \"arena\"");
    SC_WITH_ARENA(&arena) { char *p = ALLOC(77); p = REALLOC(p, 88); CHECK(p != NULL); }
    void *direct = sc_arena_alloc(&arena, 33);
    direct = sc_arena_realloc(&arena, direct, 33, 44);
    CHECK(direct != NULL);
    sc_arena_reset(&arena);
    sc_arena_destroy(&arena);
    const char *e = events();
    CHECK(count(e, ",77,\"my \"\"arena\"\"\",") == 2);    /* allocated, moved */
    CHECK(count(e, ",88,\"my \"\"arena\"\"\",") == 1);
    CHECK(count(e, ",33,") == 2 && count(e, "\"sc_arena_alloc()\",0,") == 1);
    CHECK(count(e, "\"sc_arena_realloc()\",0,") == 1);
    CHECK(count(e, ",reset,") == 2);
    CHECK(count(e, ",\"heap\",") == 2);                   /* the arena's own memory */

    CHECK(sc_memviz_start(100) == 0);
    CHECK(sc_pool_init(&pool, 64, 4) == 0);
    void *a = sc_pool_alloc(&pool);
    sc_pool_free(&pool, a);
    SC_WITH_POOL(&pool) { char *p = ALLOC(40), *big = ALLOC(400); FREE(big); FREE(p); }
    sc_pool_destroy(&pool);
    e = events();
    CHECK(count(e, ",64,0x") == 2);                       /* each one once */
    CHECK(count(e, ",40,0x") == 2);
    CHECK(count(e, ",400,0x") == 2);
    CHECK(count(e, ",reset,") == 1);
}

static void overwriting_and_stopping(void) {
    CHECK(sc_memviz_start(10) == 0);
    for (size_t i = 1; i <= 12; i++) FREE(ALLOC(i));
    CHECK(sc_memviz_count() == 10 && sc_memviz_lost() == 14);
    const char *e = events();
    CHECK(count(e, "\n") == 10);
    CHECK(count(e, ",7,\"heap\"") == 0 && count(e, ",8,\"heap\"") == 2);
    CHECK(strstr(e, ",8,\"heap\"") < strstr(e, ",12,\"heap\""));      /* oldest first */
    sc_memviz_stop();
    FREE(ALLOC(1));
    CHECK(sc_memviz_lost() == 14);
    sc_memviz_close();
    sc_memviz_close();
    CHECK(sc_memviz_count() == 0);
    CHECK(sc_memviz_write_csv("memviz.tmp") == -1);
    CHECK(sc_memviz_start(0) == -1);
    CHECK(sc_memviz_start(SIZE_MAX / 2) == -1);
}

static int allocate(void *unused) {
    (void)unused;
    for (size_t i = 1; i <= 500; i++) FREE(ALLOC(i));
    return 0;
}
static void page(void) {
    sc_thread_t t[3];
    CHECK(sc_memviz_start(10000) == 0);
    sc_memviz_name(&failures, "</script>\n");             /* must not end the script */
    for (int i = 0; i < 40; i++) sc_memviz_name(&text[i], "more than there is room for");
    for (int i = 0; i < 3; i++) CHECK(sc_thread_start(&t[i], allocate, NULL) == 0);
    for (int i = 0; i < 3; i++) CHECK(sc_thread_join(&t[i], NULL) == 0);
    CHECK(sc_memviz_count() == 3000);
    CHECK(sc_memviz_write_html("memviz.tmp") == 0);
    const char *html = read_file("memviz.tmp");
    CHECK(strncmp(html, "<!DOCTYPE html>", 15) == 0);
    CHECK(strstr(html, "</script></body></html>") != NULL);
    CHECK(count(html, "</script>") == 1);
    CHECK(strstr(html, "\\u003c/script>\\u000a") != NULL);
    char *list = strstr(text, "E=["), *after = list ? strstr(list, "],files=[") : NULL;
    CHECK(after != NULL);
    if (after) { *after = '\0'; CHECK(count(list, "\n[") == 3000); }
    CHECK(sc_memviz_write_html("no/such/folder/x.html") == -1);
    CHECK(sc_memviz_write_html(NULL) == -1);
    sc_memviz_close();
}

/* Every source file has its own copy of a header's name. */
static void names_of_files(void) {
    enum { MANY = 600 };
    static char copies[2][8] = { "same.h", "same.h" }, many[MANY][8];
    CHECK(sc_memviz_start(10000) == 0);
    for (int i = 0; i < 2; i++) _sc_free_at(_sc_alloc_from_at(NULL, 7, 0, copies[i], 5), "last.c", 6);
    CHECK(sc_memviz_write_html("memviz.tmp") == 0);
    const char *html = read_file("memviz.tmp");
    CHECK(strstr(html, "],files=[\"more files\",\"same.h\",\"last.c\"];") != NULL);
    CHECK(count(html, ",7,0,1,5,") == 2 && count(html, ",7,0,2,6,") == 2);

    for (int i = 0; i < MANY; i++) {
        (void)snprintf(many[i], sizeof many[i], "%d.c", i);
        FREE(_sc_alloc_from_at(NULL, 9, 0, many[i], 1));
    }
    CHECK(sc_memviz_write_html("memviz.tmp") == 0);
    html = read_file("memviz.tmp");
    /* There is room for 512 names. Four are same.h, same.h, last.c and this file. */
    CHECK(count(html, "\"507.c\"") == 1 && count(html, "\"508.c\"") == 0);
    CHECK(count(html, ",9,0,0,1,") == MANY - 508);
    sc_memviz_close();
}

int main(void) {
    names_of_files();
    heap_events();
    arenas_and_pools();
    overwriting_and_stopping();
    page();
    (void)remove("memviz.tmp");
    printf("%s\n", failures ? "FAILED" : "passed");
    return failures != 0;
}
