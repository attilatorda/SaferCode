/*
 * How fast is SaferCode compared with the same work written by hand in C?
 *
 *   sc_benchmark [--quick] [sc_benchmark_checked]
 *
 * Prints a table with the median time of each task. The second program is the
 * same one, built with the sentinel; it fills the last column.
 */
#undef SC_DEBUG_SENTINEL
#ifdef SC_BENCHMARK_CHECKED
#  define SC_DEBUG_SENTINEL
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sc_map.h"
#include "sc_memfile.h"
#include "sc_pool.h"
#include "sc_reader.h"
#include "sc_string_builder.h"
#include "sc_vec.h"
#include "sc_view.h"

#ifdef _WIN32
#  define popen  _popen
#  define pclose _pclose
#endif

static uint64_t now_ns(void) {
#ifdef _WIN32
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (uint64_t)((double)t.QuadPart * 1e9 / (double)f.QuadPart);
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
#endif
}

/* Results go here, so that the compiler cannot leave out the work. */
static volatile uint64_t sink;
static void check(int ok, int line) {
    if (ok) return;
    fprintf(stderr, "benchmark.c:%d: failed\n", line);
    exit(1);
}
#define must(condition) check((condition), __LINE__)

/* ---- a list of small nodes -------------------------------------------- */
enum { NODES = 1000 };
typedef struct node { struct node *next; uint64_t value; } node_t;
static sc_arena_t arena;

static uint64_t sum(const node_t *n) {
    uint64_t total = 0;
    for (; n; n = n->next) total += n->value;
    return total;
}
static void list_c(void) {
    node_t *first = NULL;
    for (uint64_t i = 0; i < NODES; i++) {
        node_t *n = malloc(sizeof *n);
        must(n != NULL);
        n->next = first; n->value = i; first = n;
    }
    sink += sum(first);
    while (first) { node_t *next = first->next; free(first); first = next; }
}
static node_t *new_list(void) {
    node_t *first = NULL;
    for (uint64_t i = 0; i < NODES; i++) {
        node_t *n = NEW(node_t);
        must(n != NULL);
        n->next = first; n->value = i; first = n;
    }
    return first;
}
static void list_heap(void) {
    node_t *first = new_list();
    sink += sum(first);
    while (first) { node_t *next = first->next; FREE(first); first = next; }
}
static void list_arena(void) {
    SC_WITH_ARENA(&arena) { sink += sum(new_list()); }
    sc_arena_reset(&arena);
}

/* ---- containers -------------------------------------------------------- */
static sc_pool_t pool;
static void list_pool(void) {
    node_t *first = NULL;
    for (uint64_t i = 0; i < NODES; i++) {
        node_t *n = sc_pool_alloc(&pool);
        must(n != NULL);
        n->next = first; n->value = i; first = n;
    }
    sink += sum(first);
    while (first) { node_t *next = first->next; sc_pool_free(&pool, first); first = next; }
}
enum { NUMBERS = 10000 };
static void push_c(void) {
    uint32_t *list = NULL, total = 0;
    size_t length = 0, capacity = 0;
    for (uint32_t i = 0; i < NUMBERS; i++) {
        if (length == capacity) {
            uint32_t *bigger = realloc(list, (capacity = capacity ? capacity * 2 : 8) * sizeof *list);
            must(bigger != NULL);
            list = bigger;
        }
        list[length++] = i;
    }
    for (size_t i = 0; i < length; i++) total += list[i];
    sink += total;
    free(list);
}
static void push_s(void) {
    uint32_t *list = NULL, total = 0;
    for (uint32_t i = 0; i < NUMBERS; i++) must(SC_VEC_PUSH(list, i) == 0);
    for (size_t i = 0; i < SC_VEC_LEN(list); i++) total += SC_VEC_AT(list, i);
    sink += total;
    SC_VEC_FREE(list);
}
/* A hash map as one would write it for the job: chains and FNV-1a. */
enum { KEYS = 4096, BUCKETS = 4096 };
static char keys[KEYS][16];
typedef struct word { struct word *next; char *key; int count; } word_t;
static uint32_t fnv1a(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}
static void map_c(void) {
    static word_t *buckets[BUCKETS];
    memset(buckets, 0, sizeof buckets);
    for (int round = 0; round < 4; round++)
        for (int i = 0; i < KEYS; i++) {
            word_t **at = &buckets[fnv1a(keys[i]) % BUCKETS];
            while (*at && strcmp((*at)->key, keys[i]) != 0) at = &(*at)->next;
            if (!*at) {
                size_t n = strlen(keys[i]) + 1;
                *at = calloc(1, sizeof **at);
                must(*at && ((*at)->key = malloc(n)) != NULL);
                memcpy((*at)->key, keys[i], n);
            }
            (*at)->count++;
        }
    for (int b = 0; b < BUCKETS; b++)
        for (word_t *w = buckets[b], *next; w; w = next) { next = w->next; sink += (uint64_t)w->count; free(w->key); free(w); }
}
SC_STRMAP_DEFINE(counts, int);
static void map_s(void) {
    counts_t m = { 0 };
    for (int round = 0; round < 4; round++)
        for (int i = 0; i < KEYS; i++) {
            int *count = counts_add(&m, sc_view(keys[i]));
            must(count != NULL);
            (*count)++;
        }
    for (uint32_t i = 0; i < m.count; i++) sink += (uint64_t)m.entries[i].value;
    counts_free(&m);
}

/* ---- a short-lived buffer --------------------------------------------- */
static void use(char *p) { memset(p, 1, 200); char *volatile seen = p; sink += (uint64_t)seen[100]; }
static void temp_malloc(void) { char *p = malloc(200); must(p != NULL); use(p); free(p); }
static void temp_array(void)  { char p[200]; use(p); }
static void temp_scope(void)  { SC_WITH_STACK(512) { char *p = ALLOC(200); must(p != NULL); use(p); } }

/* ---- text ------------------------------------------------------------- */
enum { PIECES = 10000 };
static const char *const words[8] = { "a", "string", "is", "built", "from", "many", "different", "words " };
static size_t word_length[8];
static void build_c(void) {
    size_t length = 0, capacity = 64;
    char *text = malloc(capacity);
    must(text != NULL);
    for (int i = 0; i < PIECES; i++) {
        size_t n = word_length[i & 7];
        if (length + n + 1 > capacity) {
            char *bigger = realloc(text, capacity *= 2);
            must(bigger != NULL);
            text = bigger;
        }
        memcpy(text + length, words[i & 7], n);
        length += n;
    }
    text[length] = '\0';
    sink += (uint64_t)text[length - 1];
    free(text);
}
static void build_s(void) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 64);
    for (int i = 0; i < PIECES; i++) sc_sb_append(&sb, words[i & 7], word_length[i & 7]);
    SC_String *s = sc_sb_finish(&sb);
    must(s != NULL);
    sink += (uint64_t)s->data[s->length - 1];
    sc_string_free(s);
}
static char *concat_c(const char *a, const char *b) {
    size_t na = strlen(a), nb = strlen(b);
    char *s = malloc(na + nb + 1);
    must(s != NULL);
    memcpy(s, a, na);
    memcpy(s + na, b, nb + 1);
    return s;
}
static void paths_c(void) {
    for (int i = 0; i < 100; i++) {
        char *a = concat_c("/home/user/", "documents/"), *b = concat_c(a, "letter.txt");
        sink += strlen(b);
        free(a); free(b);
    }
}
static void paths_s(void) {
    SC_WITH_STACK(1024) {
        for (int i = 0; i < 100; i++) {
            char *b = sc_cstr_concat("/home/user/", "documents/");
            must(b != NULL && sc_cstr_append(&b, "letter.txt") == 0);
            sink += strlen(b);
            FREE(b);
        }
    }
}

static char  *table_text;      /* lines of "12345,some text,67890\n" */
static size_t table_length;
static void split_c(void) {
    uint64_t total = 0;
    const char *p = table_text, *end = table_text + table_length;
    while (p < end) {
        const char *line_end = memchr(p, '\n', (size_t)(end - p));
        while (p < line_end) {
            const char *comma = memchr(p, ',', (size_t)(line_end - p));
            if (!comma) comma = line_end;
            total += (uint64_t)(comma - p);
            p = comma + 1;
        }
        p = line_end + 1;
    }
    sink += total;
}
static void split_s(void) {
    uint64_t total = 0;
    sc_view_t text = sc_view_n(table_text, table_length), line, field;
    while (sc_view_line(&text, &line))
        while (sc_view_split(&line, SC_VIEW(","), &field)) total += field.length;
    sink += total;
}
static void numbers_c(void) {
    uint64_t total = 0;
    for (const char *p = table_text; p; p = strchr(p, '\n')) {
        char *end;
        if (*p == '\n' && *++p == '\0') break;
        long long n = strtoll(p, &end, 10);
        if (end != p && *end == ',') total += (uint64_t)n;
    }
    sink += total;
}
static void numbers_s(void) {
    uint64_t total = 0;
    sc_view_t text = sc_view_n(table_text, table_length), line, field;
    while (sc_view_line(&text, &line)) {
        int64_t n;
        if (sc_view_split(&line, SC_VIEW(","), &field) && sc_view_to_i64(field, &n) == 0) total += (uint64_t)n;
    }
    sink += total;
}

/* ---- binary data ------------------------------------------------------ */
enum { RECORDS = 10000 };
static unsigned char records[RECORDS * 14];
static void records_c(void) {          /* no bounds checks at all */
    uint64_t total = 0;
    const unsigned char *p = records;
    for (int i = 0; i < RECORDS; i++) {
        uint16_t a; uint32_t b; uint64_t c;
        memcpy(&a, p, 2); memcpy(&b, p + 2, 4); memcpy(&c, p + 6, 8);
        p += 14;
        total += a + b + c;
    }
    sink += total;
}
static void records_s(void) {
    uint64_t total = 0;
    sc_reader_t r = sc_reader_make(records, sizeof records);
    for (int i = 0; i < RECORDS; i++) {
        uint16_t a = sc_reader_u16(&r);
        uint32_t b = sc_reader_u32(&r);
        total += a + b + sc_reader_u64(&r);
    }
    must(sc_reader_ok(&r));
    sink += total;
}

/* ---- files ------------------------------------------------------------ */
enum { FILE_SIZE = 4 << 20 };
static const char big_file[] = "benchmark_read.tmp", small_file[] = "benchmark_write.tmp";
static unsigned char *file_data;
static uint64_t touch(const unsigned char *p) {
    uint64_t total = 0;
    for (size_t i = 0; i < FILE_SIZE; i += 4096) total += p[i];
    return total;
}
static void read_c(void) {
    FILE *f = fopen(big_file, "rb");
    unsigned char *p = malloc(FILE_SIZE);
    must(f && p && fread(p, 1, FILE_SIZE, f) == FILE_SIZE);
    sink += touch(p);
    free(p); fclose(f);
}
static void read_with(int mapped) {
    sc_memfile_t mf;
    must((mapped ? sc_memfile_map(&mf, big_file) : sc_memfile_load(&mf, big_file)) == SC_MEMFILE_OPEN_OK);
    sink += touch(sc_memfile_data(&mf));
    sc_memfile_discard(&mf);
}
static void read_load(void) { read_with(0); }
static void read_map(void)  { read_with(1); }
static void write_c(void) {
    FILE *f = fopen(small_file, "wb");
    must(f && fwrite(file_data, 1, 65536, f) == 65536 && fclose(f) == 0);
}
static void write_s(void) { must(sc_file_save(small_file, file_data, 65536) == SC_FILE_OK); }

/* ======================================================================
 * Measuring
 * ====================================================================== */
typedef struct { const char *title; void (*plain)(void), (*safer)(void); } task_t;
static const task_t tasks[] = {
    { "1,000 nodes: `malloc`/`free` vs. `NEW` in an arena",               list_c,      list_arena },
    { "1,000 nodes: `malloc`/`free` vs. `NEW`/`FREE` on the heap",        list_c,      list_heap },
    { "1,000 nodes: `malloc`/`free` vs. a pool",                          list_c,      list_pool },
    { "Push 10,000 numbers: `realloc` vs. `SC_VEC_PUSH`",                 push_c,      push_s },
    { "Count 4,096 words 4 times: simple hash map vs. `SC_STRMAP`",       map_c,       map_s },
    { "200-byte buffer: `malloc`/`free` vs. `SC_WITH_STACK`",             temp_malloc, temp_scope },
    { "200-byte buffer: local array vs. `SC_WITH_STACK`",                 temp_array,  temp_scope },
    { "Join 3 strings, 100 times: `malloc` vs. `SC_WITH_STACK`",          paths_c,     paths_s },
    { "Build a text from 10,000 words: `realloc` vs. string builder",  build_c,     build_s },
    { "Split 1 MB of CSV: `memchr` vs. views",                            split_c,     split_s },
    { "Parse numbers in 1 MB of CSV: `strtoll` vs. views",                numbers_c,   numbers_s },
    { "10,000 binary records: unchecked `memcpy` vs. checked reader",     records_c,   records_s },
    { "Read a 4 MB file: `fread` vs. `sc_memfile_load`",                  read_c,      read_load },
    { "Read a 4 MB file: `fread` vs. `sc_memfile_map`",                   read_c,      read_map },
    { "Save 64 KB: `fwrite` vs. crash-safe `sc_file_save`",               write_c,     write_s },
};
enum { TASKS = sizeof tasks / sizeof tasks[0], MAX_SAMPLES = 41 };

static double time_calls(void (*f)(void), unsigned calls) {
    uint64_t start = now_ns();
    for (unsigned i = 0; i < calls; i++) f();
    return (double)(now_ns() - start) / calls;
}
/* How many calls take about 4 ms? */
static unsigned calibrate(void (*f)(void)) {
    unsigned calls = 1;
    while (calls < (1u << 24) && time_calls(f, calls) * calls < 2e6) calls *= 2;
    return calls;
}
static int by_value(const void *a, const void *b) {
    double x = *(const double*)a, y = *(const double*)b;
    return (x > y) - (x < y);
}
static double median(double *values, int count) {
    qsort(values, (size_t)count, sizeof *values, by_value);
    return values[count / 2];
}
/* The two sides take turns, so that a slow moment hits both. */
static void measure(const task_t *t, int samples, double *plain, double *safer) {
    double a[MAX_SAMPLES], b[MAX_SAMPLES];
    unsigned calls_a = samples > 1 ? calibrate(t->plain) : 1, calls_b = samples > 1 ? calibrate(t->safer) : 1;
    for (int i = 0; i < samples; i++) {
        a[i] = time_calls(t->plain, calls_a);
        b[i] = time_calls(t->safer, calls_b);
    }
    *plain = median(a, samples);
    *safer = median(b, samples);
}

static const char *show_time(char *out, size_t size, double ns) {
    if (ns < 1e3)      (void)snprintf(out, size, "%.0f ns", ns);
    else if (ns < 1e6) (void)snprintf(out, size, "%.1f µs", ns / 1e3);
    else               (void)snprintf(out, size, "%.1f ms", ns / 1e6);
    return out;
}
static const char *show_ratio(char *out, size_t size, double plain, double safer) {
    double r = safer > 0 ? plain / safer : 1;
    if (r >= 1.15)     (void)snprintf(out, size, "%.1fx faster", r);
    else if (r > 0.87) (void)snprintf(out, size, "same");
    else               (void)snprintf(out, size, "%.1fx slower", 1 / r);
    return out;
}

static void prepare(void) {
    sc_string_builder_t sb;
    must(sc_arena_init(&arena, 65536) == 0);
    must(SC_POOL_INIT(&pool, node_t, NODES) == 0);
    for (unsigned i = 0; i < KEYS; i++) (void)snprintf(keys[i], sizeof keys[i], "word%u", i * 2654435761u % 1000003u);
    for (int i = 0; i < 8; i++) word_length[i] = strlen(words[i]);
    sc_sb_init(&sb, 1 << 20);
    for (unsigned i = 0; sb.len < (1 << 20); i++)
        must(sc_sb_append_printf(&sb, "%u,some text %u,%u\n", i * 7919u % 1000000u, i, i * 31u) > 0);
    table_length = sb.len;
    table_text = malloc(table_length + 1);
    must(table_text != NULL);
    memcpy(table_text, sb.buf, table_length);
    table_text[table_length] = '\0';
    sc_sb_free(&sb);
    for (size_t i = 0; i < sizeof records; i++) records[i] = (unsigned char)(i * 31);
    file_data = malloc(FILE_SIZE);
    must(file_data != NULL);
    memset(file_data, 7, FILE_SIZE);
    must(sc_file_save(big_file, file_data, FILE_SIZE) == SC_FILE_OK);
}

/* Ask the other build for its SaferCode times. */
static void measure_checked(const char *program, int quick, double *times) {
    char command[1200];
#ifdef _WIN32
    (void)snprintf(command, sizeof command, "\"\"%s\" %s --raw\"", program, quick ? "--quick" : "");
#else
    (void)snprintf(command, sizeof command, "'%s' %s --raw", program, quick ? "--quick" : "");
#endif
    FILE *p = popen(command, "r");
    must(p != NULL);
    for (int i = 0; i < TASKS; i++) must(fscanf(p, "%lf", &times[i]) == 1);
    must(pclose(p) == 0);
}

int main(int argc, char **argv) {
    int samples = MAX_SAMPLES, raw = 0;
    const char *checked_program = NULL;
    double checked[TASKS] = { 0 };
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--quick") == 0) samples = 1;
        else if (strcmp(argv[i], "--raw") == 0) raw = 1;
        else checked_program = argv[i];
    }
    if (checked_program) measure_checked(checked_program, samples == 1, checked);
    prepare();
    if (!raw) printf("| Task | Plain C | SaferCode | Difference |%s\n|---|---|---|---|%s\n",
                     checked_program ? " With the sentinel |" : "", checked_program ? "---|" : "");
    for (int i = 0; i < TASKS; i++) {
        double plain, safer;
        char a[32], b[32], c[32], d[32];
        measure(&tasks[i], samples, &plain, &safer);
        if (raw) { printf("%.3f\n", safer); continue; }
        printf("| %s | %s | %s | %s |", tasks[i].title, show_time(a, sizeof a, plain),
               show_time(b, sizeof b, safer), show_ratio(c, sizeof c, plain, safer));
        if (checked_program) printf(" %s |", show_time(d, sizeof d, checked[i]));
        printf("\n");
        fflush(stdout);
    }
    (void)remove(big_file);
    (void)remove(small_file);
    free(table_text); free(file_data);
    sc_pool_destroy(&pool);
    sc_arena_destroy(&arena);
    return 0;
}
