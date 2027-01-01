/*
 * The same mistake in plain C and with SaferCode: what really happens?
 *
 * Every case runs in a process of its own, because many of them end it. The
 * result is what was observed, including the bugs that SaferCode misses.
 *
 *   sc_compare sc_compare_pages sc_compare_release
 *                                   print the table; the other programs are the
 *                                   same one, built with guard pages and built
 *                                   without the sentinel
 *   sc_compare --run safer NAME     run one case
 */
#undef SC_DEBUG_SENTINEL
#ifdef SC_COMPARE_CHECKED
#  define SC_DEBUG_SENTINEL
#endif

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sc_memfile.h"
#include "sc_reader.h"
#include "sc_string_builder.h"
#include "sc_view.h"

#ifdef _WIN32
#  define popen  _popen
#  define pclose _pclose
#  ifdef _MSC_VER
#    include <crtdbg.h>
#  endif
#else
#  include <sys/wait.h>
#endif

/* The compiler must not know that these pointers are used wrongly. */
static char *hide(void *p) { void *volatile hidden = p; return (char*)hidden; }
static size_t hide_size(size_t n) { volatile size_t hidden = n; return hidden; }

/* A case ends with one of these, or it ends the process. */
static void unnoticed(const char *what) { printf("unnoticed: %s\n", what); }
static void handled(const char *what)   { printf("handled: %s\n", what); }

/* ---- writing outside a block ------------------------------------------ */
static void over_c(void)  { char *p = malloc(24); if (!p) return; hide(p)[24] = 1; free(p); unnoticed("heap damaged"); }
static void over_s(void)  { char *p = ALLOC(24);  if (!p) return; hide(p)[24] = 1; FREE(p); unnoticed("heap damaged"); }
/* "^=", because the byte could already be 1. */
static void under_c(void) { char *p = malloc(24); if (!p) return; hide(p)[-1] ^= 1; free(p); unnoticed("heap damaged"); }
static void under_s(void) { char *p = ALLOC(24);  if (!p) return; hide(p)[-1] ^= 1; FREE(p); unnoticed("heap damaged"); }
static void far_c(void) {
    char *p = malloc(24), *big = malloc(4096);
    if (p && big) { hide(p)[200] = 1; unnoticed("wrote 176 bytes past the end"); }
    fflush(stdout); _Exit(0);
}
static void far_s(void) {
    char *p = ALLOC(24), *big = ALLOC(4096);
    if (p && big) { hide(p)[200] = 1; unnoticed("wrote 176 bytes past the end"); }
    fflush(stdout); _Exit(0);
}
static void read_over_c(void) { char *p = calloc(32, 1);  if (p) { volatile char c = hide(p)[32]; (void)c; } free(p); unnoticed("read foreign data"); }
static void read_over_s(void) { char *p = CALLOC(32, 1);  if (p) { volatile char c = hide(p)[32]; (void)c; } FREE(p); unnoticed("read foreign data"); }

/* ---- freeing wrongly -------------------------------------------------- */
static void twice_c(void) { char *p = malloc(24); char *q = hide(p); free(p); free(q); unnoticed("freed twice"); }
static void twice_s(void) { char *p = ALLOC(24);  char *q = hide(p); FREE(p); FREE(q); unnoticed("freed twice"); }
static void inner_c(void) { char *p = malloc(64); free(hide(hide(p) + 16)); unnoticed("freed the middle of a block"); }
static void inner_s(void) { char *p = CALLOC(64, 1); FREE(hide(hide(p) + 16)); unnoticed("freed the middle of a block"); }
static void after_c(void) { char *p = malloc(24); char *q = hide(p); free(p); q[20] = 1; unnoticed("wrote to freed memory"); fflush(stdout); _Exit(0); }
static void after_s(void) { char *p = ALLOC(24);  char *q = hide(p); FREE(p); q[20] = 1; unnoticed("wrote to freed memory"); fflush(stdout); _Exit(0); }
static void null_s(void)  { char *p = ALLOC(24);  FREE_PTR(p); p = hide(p); FREE(p); handled("the pointer was NULL"); }

/* ---- sizes ------------------------------------------------------------ */
typedef struct { uint32_t x[4]; } item_t;
static void mul_c(void) {
    size_t count = hide_size(SIZE_MAX / sizeof(item_t) + 2);
    item_t *p = malloc(count * sizeof(item_t));      /* wraps around to 16 bytes */
    if (p) unnoticed("got 16 bytes for 2^60 items"); else handled("NULL");
    free(p);
}
static void mul_s(void) {
    size_t count = hide_size(SIZE_MAX / sizeof(item_t) + 2);
    item_t *p = NEW_ARRAY(item_t, count);
    if (p) unnoticed("got a block that is too small"); else handled("NULL");
    FREE(p);
}
static void length_c(void) {
    unsigned char packet[8] = { 200, 0, 0, 0, 'a', 'b', 'c', 'd' };
    uint32_t n;
    memcpy(&n, hide(packet), 4);                     /* the sender claims 200 bytes */
    volatile char last = hide(packet)[4 + n - 1];
    (void)last;
    unnoticed("read 196 bytes past the packet");
}
static void length_s(void) {
    unsigned char packet[8] = { 200, 0, 0, 0, 'a', 'b', 'c', 'd' };
    sc_reader_t r = sc_reader_make(hide(packet), sizeof packet);
    (void)sc_reader_take(&r, sc_reader_u32(&r));
    if (sc_reader_ok(&r)) unnoticed("accepted"); else handled("rejected the packet");
}

/* ---- text ------------------------------------------------------------- */
static void append_c(void) {
    struct { char text[8]; char next[24]; } s = { "user: ", "important" };
    strcpy(hide(s.text) + 6, hide("administrator"));
    if (strcmp(hide(s.next), "important") != 0) unnoticed("overwrote the next variable");
}
static void append_s(void) {
    char *text = NULL;
    if (sc_cstr_append(&text, "user: ") == 0 && sc_cstr_append(&text, "administrator") == 0)
        handled("the text grew");
    FREE(text);
}
static void number_c(void) { if (atoi(hide("12abc")) == 12) unnoticed("\"12abc\" is 12"); }
static void number_s(void) {
    int64_t n;
    if (sc_view_to_i64(SC_VIEW("12abc"), &n) != 0) handled("rejected \"12abc\"");
    else unnoticed("accepted");
}

/* ---- lifetimes -------------------------------------------------------- */
static void grow_c(void) {
    int *list = malloc(4 * sizeof *list);
    if (!list) return;
    uintptr_t first = (uintptr_t)list;               /* somebody keeps &list[0] */
    void *other = malloc(64);
    int *bigger = realloc(list, 100000 * sizeof *list);
    if (bigger && (uintptr_t)bigger != first) unnoticed("an older pointer is dangling");
    else handled("did not move this time");
    free(bigger); free(other);
}
static void grow_s(void) {
    sc_arena_t arena;
    if (sc_arena_init(&arena, 64) != 0) return;
    int *first = SC_ARENA_NEW(&arena, int);
    if (!first) return;
    *first = 42;
    for (int i = 0; i < 100000; i++) (void)SC_ARENA_NEW(&arena, int);
    if (*first == 42) handled("arena memory never moves");
    sc_arena_destroy(&arena);
}
static int leaky(int fail) {
    char *a = malloc(100), *b = malloc(100);
    if (!a || !b || fail) return -1;                 /* forgot to free */
    free(a); free(b);
    return 0;
}
static void leak_c(void) { if (leaky(1) != 0) unnoticed("lost 200 bytes"); }
static int not_leaky(int fail) {
    int rc = -1;
    SC_WITH_STACK(512) {
        char *a = ALLOC(100), *b = ALLOC(100);
        if (!a || !b || fail) break;
        rc = 0;
    }
    return rc;
}
static void leak_s(void) { if (not_leaky(1) != 0) handled("freed by the end of the scope"); }

/* ---- files ------------------------------------------------------------ */
static const char config[] = "compare_config.tmp";
static void keep(void) {                             /* what is in the file now? */
    char text[32] = { 0 };
    FILE *f = fopen(config, "rb");
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    (void)remove(config);
    if (n == 11 && strcmp(text, "old content") == 0) handled("the old content is intact");
    else unnoticed("the old content is lost");
}
static void crash_c(void) {
    if (sc_file_save(config, "old content", 11) != 0) return;
    /* sc_check: ignore raw-fopen */
    FILE *f = fopen(config, "wb");                   /* empties the file */
    if (f) fputs("new", f);                          /* ... and here the program dies */
    keep();
}
static void crash_s(void) {
    sc_memfile_t mf;
    if (sc_file_save(config, "old content", 11) != 0) return;
    if (sc_memfile_open(&mf, config, NULL, SC_MEMFILE_MEMORY_WRITEBACK) != SC_MEMFILE_OPEN_OK) return;
    (void)sc_memfile_write("new", 1, 3, &mf);        /* ... and here the program dies */
    keep();
}

/* ======================================================================
 * Running and reporting
 * ====================================================================== */
typedef enum { UNNOTICED, HANDLED, STOPPED, CRASHED } outcome_t;
static const char *const outcome_names[] = { "**not noticed**", "handled", "stopped with a message", "crashed" };

typedef struct {
    const char *name, *title;
    void      (*plain)(void), (*safer)(void);
    outcome_t   debug, pages, release;               /* what SaferCode should do */
} case_t;

static const case_t cases[] = {
    { "over",   "Write 1 byte past the end",                over_c,      over_s,      STOPPED,   STOPPED,   UNNOTICED },
    { "under",  "Write 1 byte before the start",            under_c,     under_s,     STOPPED,   STOPPED,   STOPPED },
    { "twice",  "Free twice",                               twice_c,     twice_s,     STOPPED,   CRASHED,   STOPPED },
    { "null",   "Free twice, using `FREE_PTR`",             twice_c,     null_s,      HANDLED,   HANDLED,   HANDLED },
    { "inner",  "Free a pointer into a block",              inner_c,     inner_s,     STOPPED,   STOPPED,   STOPPED },
    { "mul",    "`count * size` overflows",                 mul_c,       mul_s,       HANDLED,   HANDLED,   HANDLED },
    { "length", "Believe a length in a packet",             length_c,    length_s,    HANDLED,   HANDLED,   HANDLED },
    { "append", "Append to a string that is too small",     append_c,    append_s,    HANDLED,   HANDLED,   HANDLED },
    { "number", "Parse `12abc` as a number",                number_c,    number_s,    HANDLED,   HANDLED,   HANDLED },
    { "grow",   "Keep a pointer while a container grows",   grow_c,      grow_s,      HANDLED,   HANDLED,   HANDLED },
    { "leak",   "Return early without freeing",             leak_c,      leak_s,      HANDLED,   HANDLED,   HANDLED },
    { "crash",  "Crash while saving a file",                crash_c,     crash_s,     HANDLED,   HANDLED,   HANDLED },
    { "far",    "Write far past the end",                   far_c,       far_s,       UNNOTICED, CRASHED,   UNNOTICED },
    { "readov", "Read 1 byte past the end",                 read_over_c, read_over_s, UNNOTICED, CRASHED,   UNNOTICED },
    { "after",  "Write to freed memory",                    after_c,     after_s,     UNNOTICED, CRASHED,   UNNOTICED },
};
enum { CASES = sizeof cases / sizeof cases[0] };

static outcome_t observe(const char *program, const char *side, const char *name, char *detail, size_t size) {
    char command[1200], out[2048] = { 0 };
#ifdef _WIN32
    (void)snprintf(command, sizeof command, "\"\"%s\" --run %s %s 2>&1\"", program, side, name);
#else
    (void)snprintf(command, sizeof command, "'%s' --run %s %s 2>&1", program, side, name);
#endif
    fflush(stdout);
    FILE *p = popen(command, "r");
    if (!p) { (void)snprintf(detail, size, "could not start"); return CRASHED; }
    size_t n = fread(out, 1, sizeof out - 1, p);
    out[n] = '\0';
    int status = pclose(p);
    char *line = strstr(out, "[SC PANIC] "), *said = strstr(out, ": ");
    outcome_t result;
    if (line) { result = STOPPED; line += 11; }
    else if (status != 0) { result = CRASHED; line = out; }
    else if (strncmp(out, "handled: ", 9) == 0)   { result = HANDLED;   line = said + 2; }
    else if (strncmp(out, "unnoticed: ", 11) == 0) { result = UNNOTICED; line = said + 2; }
    else { result = CRASHED; line = out; }
    line[strcspn(line, "\r\n")] = '\0';
    (void)snprintf(detail, size, "%.300s", line);
    return result;
}

#if defined(_MSC_VER) && defined(_DEBUG)
static int __cdecl debug_heap_report(int type, char *message, int *result) {
    (void)result;
    if (type == _CRT_WARN) return 0;
    fprintf(stderr, "%s\n", message);
    _Exit(3);
}
#endif

static void prepare_child(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);   /* no dialogs */
    (void)_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#  if defined(_MSC_VER) && defined(_DEBUG)
    /* Microsoft's debug heap would open a window. Make it end the process. */
    (void)_CrtSetReportHook(debug_heap_report);
#  endif
#endif
}

int main(int argc, char **argv) {
    if (argc == 4 && strcmp(argv[1], "--run") == 0) {
        prepare_child();
        for (int i = 0; i < CASES; i++) {
            if (strcmp(cases[i].name, argv[3]) != 0) continue;
            (argv[2][0] == 'p' ? cases[i].plain : cases[i].safer)();
            return 0;
        }
        return 2;
    }

    /* Column 0 is plain C, column 1 this program, 2 and 3 the other builds. */
    static const char *const titles[] = { "Plain C", "SaferCode, debug", "debug with guard pages", "release" };
    const char *programs[4] = { argv[0], argv[0], argc > 1 ? argv[1] : NULL, argc > 2 ? argv[2] : NULL };
    int unexpected = 0, columns = argc > 3 ? 4 : argc + 1;
    printf("| Mistake |");
    for (int k = 0; k < columns; k++) printf(" %s |", titles[k]);
    printf("\n|---|");
    for (int k = 0; k < columns; k++) printf("---|");
    printf("\n");
    for (int i = 0; i < CASES; i++) {
        const case_t *c = &cases[i];
        const outcome_t expected[4] = { CRASHED, c->debug, c->pages, c->release };
        printf("| %s |", c->title);
        for (int k = 0; k < columns; k++) {
            char detail[320] = "";
            outcome_t seen = observe(programs[k], k == 0 ? "plain" : "safer", c->name, detail, sizeof detail);
            if (k == 0 && seen != CRASHED)     printf(" %s: %s |", outcome_names[seen], detail);
            else if (k == 2 && seen == CRASHED) printf(" crashed at the line |");
            else                                printf(" %s |", outcome_names[seen]);
            /* A mistake that is not caught may still crash, depending on the system. */
            if (k == 0 || seen == expected[k] || (expected[k] == UNNOTICED && seen == CRASHED)) continue;
            unexpected++;
            fprintf(stderr, "UNEXPECTED for %s, %s: \"%s\"\n", c->name, titles[k], detail);
        }
        printf("\n");
    }
    return unexpected ? 1 : 0;
}
