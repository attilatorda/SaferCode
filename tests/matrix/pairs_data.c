/* Vectors, maps, optionals, checked access, the reader, money and units. */
#include "matrix.h"

/* ---- vectors ------------------------------------------------------------------ */
static const char *vec_vec(void) {
    const char *why = NULL;
    int        *v = NULL, **rows = NULL;
    for (int i = 1; i <= 8; i++) NEED(SC_VEC_PUSH(v, i) == 0);
    NEED(SC_VEC_INSERT(v, 0, v[2]) == 0);               /* its own element, while it moves */
    CHECK(v[0] == 3 && v[1] == 1 && v[3] == 3 && v[8] == 8);
    NEED(SC_VEC_APPEND(v, v, SC_VEC_LEN(v)) == 0);
    CHECK(SC_VEC_LEN(v) == 18 && v[9] == 3 && v[17] == 8);
    for (int i = 0; i < 20; i++) {
        int *row = NULL;
        NEED(SC_VEC_PUSH(rows, row) == 0);              /* first the place, then the row in it */
        for (int k = 0; k <= i; k++) NEED(SC_VEC_PUSH(rows[i], i * k) == 0);
    }
    CHECK(SC_VEC_LEN(rows[19]) == 20 && rows[19][19] == 361 && SC_VEC_AT(rows[3], 2) == 6);
out:
    SC_VEC_FOREACH(int*, row, rows) SC_VEC_FREE(*row);
    SC_VEC_FREE(rows);
    SC_VEC_FREE(v);
    return why;
}

SC_STRMAP_DEFINE(groups, int*);
static const char *vec_map(void) {
    const char *why = NULL;
    static const char *const name[] = { "odd", "even", "odd", "even", "odd" };
    groups_t    groups = { 0 };
    groups_init(&groups);
    for (int i = 0; i < 5; i++) {
        int **group = groups_add(&groups, sc_view(name[i]));        /* new: NULL, an empty vector */
        NEED(group);
        NEED(SC_VEC_PUSH(*group, i) == 0);
    }
    CHECK(groups.count == 2 && SC_VEC_LEN(*groups_get(&groups, SC_VIEW("odd"))) == 3);
    CHECK((*groups_get(&groups, SC_VIEW("even")))[1] == 3);
out:
    for (uint32_t i = 0; i < groups.count; i++) SC_VEC_FREE(groups.entries[i].value);
    groups_free(&groups);
    return why;
}

static SC_OPTIONAL(int) find(const int *list, size_t count, int what) {
    for (size_t i = 0; i < count; i++) if (GETS(list, i, count) == what) return SC_SOME(int, (int)i);
    return SC_NONE(int);
}
static const char *vec_optional(void) {
    const char *why = NULL;
    int        *v = NULL;
    CHECK(!find(v, SC_VEC_LEN(v), 0).has_value);
    for (int i = 0; i < 4; i++) NEED(SC_VEC_PUSH(v, -i) == 0);
    SC_OPTIONAL(int) at = find(v, SC_VEC_LEN(v), -3);
    CHECK(at.has_value && SC_VEC_AT(v, at.value) == -3);
    CHECK(!find(v, SC_VEC_LEN(v), 7).has_value);        /* -1 would be an index here */
out:
    SC_VEC_FREE(v);
    return why;
}

static void past_the_end(void *vec) { SC_VEC_AT(*(int**)vec, 2) = 0; }
static void from_an_empty_one(void *vec) { (void)SC_VEC_POP(*(int**)vec); }
static const char *vec_access(void) {
    const char *why = NULL;
    int        *v = NULL;
    NEED(SC_VEC_RESERVE(v, 10) == 0 && SC_VEC_PUSH(v, 5) == 0 && SC_VEC_PUSH(v, 6) == 0);
    CHECK(GETM(v, -1, SC_VEC_LEN(v)) == 6);
    CHECK(panics(past_the_end, &v, "index 2 is out of bounds (length 2)"));    /* though there is memory */
    SC_VEC_CLEAR(v);
    CHECK(panics(from_an_empty_one, &v, "SC_VEC_POP from an empty vector"));
out:
    SC_VEC_FREE(v);
    return why;
}

/* A file says how many numbers follow. It may lie. */
static int read_numbers(sc_reader_t r, uint16_t **list) {
    uint32_t count = sc_reader_u32(&r);
    if (count > r.left / 2) return -1;                  /* first this, then the memory */
    if (SC_VEC_RESERVE(*list, count) != 0) return -2;
    while (count-- > 0) (void)SC_VEC_PUSH(*list, sc_reader_u16(&r));
    return sc_reader_done(&r) ? 0 : -1;
}
static const char *vec_reader(void) {
    const char *why = NULL;
    uint16_t   *list = NULL;
    static const unsigned char good[] = { 2,0,0,0, 7,0, 8,0 }, bad[] = { 255,255,255,255, 7,0 };
    long before = sc_test_requests();
    CHECK(read_numbers(sc_reader_make(bad, sizeof bad), &list) == -1 && sc_test_requests() == before);
    NEED(read_numbers(sc_reader_make(good, sizeof good), &list) != -2);
    CHECK(SC_VEC_LEN(list) == 2 && list[0] == 7 && list[1] == 8);
out:
    SC_VEC_FREE(list);
    return why;
}

static const char *vec_money(void) {
    const char *why = NULL;
    sc_money_t *parts = NULL, sum = sc_money_minor(0, SC_EUR);
    NEED(SC_VEC_RESIZE(parts, 7) == 0);
    CHECK(sc_money_split(sc_money_minor(10000, SC_EUR), parts, SC_VEC_LEN(parts)) == 0);
    SC_VEC_FOREACH(sc_money_t, part, parts) sum = sc_money_add(sum, *part);
    CHECK(sc_money_to_minor(sum) == 10000 && sc_money_to_minor(parts[0]) - sc_money_to_minor(parts[6]) == 1);
out:
    SC_VEC_FREE(parts);
    return why;
}

static const char *vec_units(void) {
    const char *why = NULL;
    meters     *way = NULL, sum = meters_of(0);
    for (int i = 1; i <= 3; i++) NEED(SC_VEC_PUSH(way, kilometers_to_meters(kilometers_of(i))) == 0);
    SC_VEC_FOREACH(meters, m, way) sum = meters_add(sum, *m);
    CHECK(sum.value == 6000 && sizeof *way == sizeof(double));
out:
    SC_VEC_FREE(way);
    return why;
}

typedef struct { int side; } tile_t;
static int tile_area(const void *t)    { return ((const tile_t*)t)->side * ((const tile_t*)t)->side; }
static int tile_corners(const void *t) { (void)t; return 4; }
static int dot_area(const void *d)     { (void)d; return 0; }
SC_IMPLEMENT(shape, tile_t, .area = tile_area, .corners = tile_corners);
SC_IMPLEMENT(shape, item_t, .area = dot_area);          /* has no corners() */
static const char *vec_iface(void) {
    const char *why = NULL;
    shape      *all = NULL;
    tile_t      tile = { 4 };
    item_t      dot  = { 0, { 0 } };
    int         area = 0, corners = 0;
    NEED(SC_VEC_PUSH(all, SC_AS(shape, tile_t, &tile)) == 0);
    NEED(SC_VEC_PUSH(all, SC_AS(shape, item_t, &dot)) == 0);
    SC_VEC_FOREACH(shape, s, all) {
        area += SC_CALL(*s, area);
        if (SC_HAS(*s, corners)) corners += SC_CALL(*s, corners);
    }
    CHECK(area == 16 && corners == 4);
out:
    SC_VEC_FREE(all);
    return why;
}

/* The listener gets the address of the variable. Elements move. */
static void remember(void *vec, int by) { if (SC_VEC_PUSH(*(int**)vec, by) != 0) return; }
SC_STRMAP_DEFINE(signals, changed_t*);
static const char *containers_signal(void) {
    const char *why = NULL;
    int        *seen = NULL;
    changed_t   on_change = { 0 };
    signals_t   by_name = { 0 };
    signals_init(&by_name);
    (void)changed_connect(&on_change, remember, &seen);
    NEED(signals_put(&by_name, SC_VIEW("change"), &on_change) == 0);      /* a pointer to it */
    for (int i = 0; i < 20; i++) SC_SIGNAL_EMIT(*signals_get(&by_name, SC_VIEW("change")), i);
    NEED(SC_VEC_LEN(seen) == 20);
    CHECK(seen[0] == 0 && seen[19] == 19);
out:
    signals_free(&by_name);
    SC_VEC_FREE(seen);
    return why;
}

static const char *vec_file(void) {
    const char  *why = NULL;
    char         path[48];
    int         *out = NULL, *in = NULL;
    sc_memfile_t f;
    (void)test_path(path, sizeof path, "numbers", new_id());
    memset(&f, 0, sizeof f);
    for (int i = 0; i < 100; i++) NEED(SC_VEC_PUSH(out, i * i) == 0);
    NEED(sc_file_save(path, out, SC_VEC_LEN(out) * sizeof *out) == SC_FILE_OK);
    NEED(sc_memfile_load(&f, path) == SC_MEMFILE_OPEN_OK);
    NEED(SC_VEC_RESIZE(in, sc_memfile_size(&f) / sizeof *in) == 0);
    CHECK(sc_memfile_read(in, sizeof *in, SC_VEC_LEN(in), &f) == 100 && memcmp(in, out, 100 * sizeof *in) == 0);
out:
    sc_memfile_discard(&f);
    (void)remove(path);
    SC_VEC_FREE(in);
    SC_VEC_FREE(out);
    return why;
}

/* A whole vector changes its owner. Nothing is copied. */
static int add_up(void *queue) {
    int *list, sum = 0;
    while (sc_queue_pop((sc_queue_t*)queue, &list) == 0) {
        SC_VEC_FOREACH(int, n, list) sum += *n;
        SC_VEC_FREE(list);
    }
    return sum;
}
static const char *vec_queue(void) {
    const char *why = NULL;
    int         result = 0, sent = 0;
    sc_queue_t  queue;
    sc_thread_t t;
    memset(&queue, 0, sizeof queue);
    NEED(SC_QUEUE_INIT(&queue, int*, 2) == 0);
    NEED(sc_thread_start(&t, add_up, &queue) == 0);
    for (int i = 0; i < 5; i++) {
        int *list = NULL, ok = 1;
        for (int k = 0; k < 10 && ok; k++) ok = SC_VEC_PUSH(list, k) == 0;
        if (!ok) { SC_VEC_FREE(list); break; }
        sent += sc_queue_push(&queue, &list) == 0;
    }
    sc_queue_close(&queue);
    (void)sc_thread_join(&t, &result);
    CHECK(result == 45 * sent);
    NEED(sent == 5);
out:
    sc_queue_destroy(&queue);
    return why;
}

/* ---- maps --------------------------------------------------------------------- */
SC_STRMAP_DEFINE(tables, numbers_t);
static const char *map_map(void) {
    const char *why = NULL;
    tables_t    all = { 0 };
    char        key[16];
    tables_init(&all);
    for (int i = 0; i < 20; i++) {
        (void)snprintf(key, sizeof key, "table %d", i);
        numbers_t *inner = tables_add(&all, sc_view(key));          /* the inner maps move as well */
        NEED(inner);
        numbers_init(inner);
        NEED(numbers_put(inner, SC_VIEW("n"), i) == 0);
    }
    for (int i = 0; i < 20; i++) {
        (void)snprintf(key, sizeof key, "table %d", i);
        CHECK(*numbers_get(tables_get(&all, sc_view(key)), SC_VIEW("n")) == i);
    }
out:
    for (uint32_t i = 0; i < all.count; i++) numbers_free(&all.entries[i].value);
    tables_free(&all);
    return why;
}

static SC_OPTIONAL(int) look_up(const numbers_t *m, const char *key) {
    const int *found = numbers_get(m, sc_view(key));
    return found ? SC_SOME(int, *found) : SC_NONE(int);
}
static const char *map_optional(void) {
    const char *why = NULL;
    numbers_t   m = { 0 };
    numbers_init(&m);
    NEED(numbers_put(&m, SC_VIEW("zero"), 0) == 0);
    SC_OPTIONAL(int) zero = look_up(&m, "zero"), none = look_up(&m, "none");
    numbers_clear(&m);                                  /* a pointer would be invalid now */
    CHECK(zero.has_value && zero.value == 0 && !none.has_value);
out:
    numbers_free(&m);
    return why;
}

SC_STRMAP_DEFINE(accounts, sc_money_t);
static const char *map_money(void) {
    const char *why = NULL;
    accounts_t  all = { 0 };
    accounts_init(&all);
    for (int i = 0; i < 4; i++) {
        sc_money_t amount = sc_money_minor(100 * i + 1, i % 2 ? SC_USD : SC_EUR);
        sc_money_t *sum = accounts_get(&all, sc_view(amount.currency.code));
        if (sum) *sum = sc_money_add(*sum, amount);
        else     NEED(accounts_put(&all, sc_view(amount.currency.code), amount) == 0);
    }
    CHECK(sc_money_to_minor(*accounts_get(&all, SC_VIEW("EUR"))) == 202);
    CHECK(sc_money_to_minor(*accounts_get(&all, SC_VIEW("USD"))) == 402);
    sc_money_t *fresh = accounts_add(&all, SC_VIEW("GBP"));
    NEED(fresh);                                        /* zeros have no currency */
    CHECK(!sc_money_ok(sc_money_add(*fresh, sc_money_minor(1, SC_GBP))));
out:
    accounts_free(&all);
    return why;
}

SC_MAP_DEFINE(distances, int, meters, sc_hash_int, SC_EQUAL);
static const char *map_units(void) {
    const char *why = NULL;
    distances_t all = { 0 };
    distances_init(&all);
    for (int i = 0; i < 10; i++) {
        meters *sum = distances_add(&all, i % 3);       /* a new one is 0 meters */
        NEED(sum);
        *sum = meters_add(*sum, meters_of(i));
    }
    CHECK(distances_get(&all, 0)->value == 18 && distances_get(&all, 2)->value == 15);
out:
    distances_free(&all);
    return why;
}

SC_STRMAP_DEFINE(shapes, shape);
static const char *map_iface(void) {
    const char *why = NULL;
    shapes_t    by_name = { 0 };
    tile_t      small = { 1 }, large = { 5 };
    shapes_init(&by_name);
    NEED(shapes_put(&by_name, SC_VIEW("small"), SC_AS(shape, tile_t, &small)) == 0);
    NEED(shapes_put(&by_name, SC_VIEW("large"), SC_AS(shape, tile_t, &large)) == 0);
    shape *s = shapes_get(&by_name, SC_VIEW("large"));
    CHECK(s && SC_CALL(*s, area) == 25);
out:
    shapes_free(&by_name);
    return why;
}

/* ---- optionals ------------------------------------------------------------------ */
SC_OPTIONAL_DEFINE_AS(price, sc_money_t);
SC_OPTIONAL_DEFINE(meters);
static const char *optional_values(void) {
    const char *why = NULL;
    SC_OPTIONAL(price)  unknown = SC_NONE(price), zero = SC_SOME(price, sc_money_minor(0, SC_EUR));
    SC_OPTIONAL(meters) height = SC_NONE(meters);
    CHECK(!unknown.has_value && zero.has_value && sc_money_to_minor(zero.value) == 0);
    CHECK(SC_VALUE_OR(meters, height, meters_of(2)).value == 2);
    height = SC_SOME(meters, kilometers_to_meters(kilometers_of(8.8)));
    CHECK(meters_cmp(SC_UNWRAP(meters, height), meters_of(8800)) == 0);
out:
    return why;
}
static void unwrap(void *optional) { (void)SC_UNWRAP(int, *(SC_OPTIONAL(int)*)optional); }
static const char *optional_panic(void) {
    const char *why = NULL;
    SC_OPTIONAL(int) none = SC_NONE(int), some = SC_SOME(int, 0);
    CHECK(panics(unwrap, &none, "the optional int has no value"));
    CHECK(!panics(unwrap, &some, ""));
out:
    return why;
}
static SC_OPTIONAL(int) read_int(const void *data, size_t size) {
    sc_reader_t r = sc_reader_make(data, size);
    int value = (int)sc_reader_u32(&r);
    return sc_reader_ok(&r) ? SC_SOME(int, value) : SC_NONE(int);
}
static const char *optional_reader(void) {
    const char *why = NULL;
    static const unsigned char zero[4] = { 0 };
    CHECK(read_int(zero, 4).has_value && !read_int(zero, 3).has_value);
out:
    return why;
}

/* ---- checked access ----------------------------------------------------------------- */
typedef struct { int list[4]; int secret; } packed_t;
static void into_the_neighbour(void *p) {
    volatile int fourth = 4;                            /* so that the compiler cannot see it */
    SC_AT(((packed_t*)p)->list, fourth) = 0;
}
static const char *access_sentinel(void) {
    const char *why = NULL;
    packed_t   *p = NEW_ZERO(packed_t);
    NEED(p);
    p->secret = 42;
    CHECK(panics(into_the_neighbour, p, "index 4 is out of bounds (length 4)"));
    CHECK(p->secret == 42 && sc_sentinel_check_all() == 0);
out:
    FREE(p);
    return why;
}
static void minus_one(void *list) { ((int*)list)[SC_INDEX(-1, 3)] = 0; }
static const char *access_panic(void) {
    const char *why = NULL;
    int         list[3] = { 1, 2, 3 };
    CHECK(panics(minus_one, list, "pairs_data.c:"));    /* the place of the mistake */
    CHECK(list[0] == 1);
out:
    return why;
}
static const char *access_memfile(void) {
    const char  *why = NULL;
    sc_memfile_t f;
    sc_memfile_create(&f);
    NEED(sc_memfile_printf(&f, "abc") == 3);
    CHECK(GETM(sc_memfile_data(&f), -1, sc_memfile_size(&f)) == 'c');
out:
    sc_memfile_discard(&f);
    return why;
}

/* ---- the reader ------------------------------------------------------------------------ */
static const char *reader_reader(void) {
    const char *why = NULL;
    /* Two chunks, each with its length. The first one has a field nobody knows. */
    static const unsigned char data[] = { 3, 7, 99, 99, 1, 8 };
    sc_reader_t r = sc_reader_make(data, sizeof data);
    sc_reader_t first  = sc_reader_sub(&r, sc_reader_u8(&r));
    sc_reader_t second = sc_reader_sub(&r, sc_reader_u8(&r));
    CHECK(sc_reader_u8(&first) == 7 && sc_reader_u8(&second) == 8 && sc_reader_done(&r));
    CHECK(sc_reader_u16(&second) == 0 && !sc_reader_ok(&second) && sc_reader_ok(&r));
out:
    return why;
}
/* A reader in a container or a queue does not keep its data. */
SC_STRMAP_DEFINE(files, sc_reader_t);
static const char *reader_kept(void) {
    const char *why = NULL;
    static const unsigned char data[] = { 1, 2 };       /* lives longer than all of them */
    files_t     parts = { 0 };
    sc_queue_t  queue;
    sc_reader_t r = sc_reader_make(data, sizeof data);
    memset(&queue, 0, sizeof queue);
    files_init(&parts);
    NEED(SC_QUEUE_INIT(&queue, sc_reader_t, 1) == 0);
    NEED(files_put(&parts, SC_VIEW("all"), r) == 0);
    CHECK(sc_queue_push(&queue, &r) == 0 && sc_queue_pop(&queue, &r) == 0);
    CHECK(sc_reader_u8(&r) == 1 && sc_reader_u16(files_get(&parts, SC_VIEW("all"))) == 0x201);
out:
    sc_queue_destroy(&queue);
    files_free(&parts);
    return why;
}
static const char *reader_numbers(void) {
    const char *why = NULL;
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    NEED(sc_sb_append_u64(&sb, (uint64_t)sc_money_to_minor(sc_money_minor(-1999, SC_EUR))) == 0);
    sc_reader_t r = sc_reader_make(sb.buf, sb.len);
    sc_money_t  m = sc_money_minor((int64_t)sc_reader_u64(&r), SC_EUR);
    CHECK(sc_reader_done(&r) && sc_money_cmp(m, sc_money_minor(-1999, SC_EUR)) == 0);
out:
    sc_sb_free(&sb);
    return why;
}
static const char *reader_memfile(void) {
    const char  *why = NULL;
    sc_memfile_t f;
    sc_memfile_create(&f);
    NEED(sc_memfile_write("\1\0\0\0rest", 1, 8, &f) == 8);
    sc_reader_t r = sc_reader_make(sc_memfile_data(&f), sc_memfile_size(&f));
    CHECK(sc_reader_u32(&r) == 1 && sc_reader_take(&r, 5) == NULL && !sc_reader_ok(&r));
out:
    sc_memfile_discard(&f);
    return why;
}

/* ---- money and units ---------------------------------------------------------------------- */
static const char *money_money(void) {
    const char *why = NULL;
    sc_money_t  eur = sc_money_minor(100, SC_EUR), usd = sc_money_minor(100, SC_USD);
    CHECK(!sc_money_ok(sc_money_add(sc_money_add(eur, usd), eur)));           /* stays invalid */
    CHECK(!sc_money_ok(sc_money_add(sc_money_minor(INT64_MAX, SC_EUR), eur)));
    sc_money_t sum = sc_money_add(eur, sc_money_convert(usd, SC_EUR, 9, 10, SC_ROUND_HALF_EVEN));
    CHECK(sc_money_ok(sum) && sc_money_to_minor(sum) == 190);
out:
    return why;
}
static void compare(void *pair) { (void)sc_money_cmp(((sc_money_t*)pair)[0], ((sc_money_t*)pair)[1]); }
static const char *money_panic(void) {
    const char *why = NULL;
    sc_money_t  pair[2] = { sc_money_minor(100, SC_EUR), sc_money_minor(100, SC_USD) };
    CHECK(panics(compare, pair, "1.00 EUR and 1.00 USD cannot be compared"));
out:
    return why;
}
static const char *money_log(void) {
    const char *why = NULL;
    char        text[SC_MONEY_TEXT], expected[48];
    int         id = new_id();
    sc_log_message(SC_LOG_INFO, "paid %d: %s", id, sc_money_text(sc_money_minor(-7, SC_KWD), text));
    (void)snprintf(expected, sizeof expected, "paid %d: -0.007 KWD", id);
    CHECK(in_log(0, expected));
out:
    return why;
}

SC_UNIT_DEFINE(hours, double);
SC_UNIT_DEFINE(kilometers_per_hour, double);
SC_UNIT_QUOTIENT(kilometers, hours, kilometers_per_hour);
static const char *units_units(void) {
    const char *why = NULL;
    kilometers_per_hour speed = kilometers_div_hours(meters_to_kilometers(meters_of(9000)), hours_of(0.5));
    CHECK(speed.value == 18);
    CHECK(kilometers_to_meters(kilometers_per_hour_mul_hours(speed, hours_of(2))).value == 36000);
out:
    return why;
}

#define DATA_LIVES "A reader does not keep its data. The data has to live longer than the reader."
#define ADDRESS "Elements move when the container grows. Keep pointers to signals in it, and give a listener the address of the container's variable, not of an element."

const pair_t pairs_data[] = {
    { F_vec, F_vec, GOOD, NULL, vec_vec, 0 },
    { F_vec, F_map, GOOD, NULL, vec_map, 0 },
    { F_vec, F_optional, GOOD, "A search returns an index that may be missing, instead of -1.", vec_optional, 0 },
    { F_vec, F_access, GOOD, "`SC_VEC_AT()` and `SC_VEC_POP()` check against the length, which the vector knows.", vec_access, 0 },
    { F_vec, F_reader, CARE, "Compare a length from outside with `reader.left` before you reserve memory for it.", vec_reader, 0 },
    { F_vec, F_money, GOOD, "`sc_money_split()` into a vector: the parts always add up to the whole.", vec_money, 0 },
    { F_vec, F_units, GOOD, "A vector of `meters` is as small as one of `double`.", vec_units, 0 },
    { F_vec, F_iface, GOOD, "One container for objects of different types. Call them all in one loop.", vec_iface, 0 },
    { F_vec, F_signal, CARE, ADDRESS, containers_signal, 0 },
    { F_map, F_signal, CARE, ADDRESS, containers_signal, 0 },
    { F_vec, F_file, GOOD, "Elements are in one piece, so that a vector can be saved in one call.", vec_file, 0 },
    { F_vec, F_panic, GOOD, "An index that does not exist is a panic with file and line, also in release builds.", vec_access, 0 },
    { F_vec, F_queue, GOOD, "Hand a whole vector to another thread by pushing the pointer. The receiver frees it.", vec_queue, HEAP_ONLY },
    { F_map, F_map, GOOD, NULL, map_map, 0 },
    { F_map, F_optional, GOOD, "Copy what you find into an optional. The pointer from `get` is only valid until the map changes.", map_optional, 0 },
    { F_map, F_money, CARE, "A new entry is zero, which is no amount in any currency. Use `put` with the first amount.", map_money, 0 },
    { F_map, F_units, GOOD, "A new entry is zero of its unit, so you can add to it at once.", map_units, 0 },
    { F_map, F_iface, GOOD, "Find the object that does the work by its name.", map_iface, 0 },
    { F_optional, F_money, GOOD, "Tells a missing value from zero.", optional_values, 0 },
    { F_optional, F_units, GOOD, "Tells a missing value from zero.", optional_values, 0 },
    { F_optional, F_panic, GOOD, "`SC_UNWRAP()` of a missing value is a panic, not a wrong number.", optional_panic, 0 },
    { F_optional, F_reader, GOOD, "Read everything, ask `sc_reader_ok()` once, and return all or nothing.", optional_reader, 0 },
    { F_access, F_sentinel, GOOD, "`SC_AT()` also finds what no guard can: an index that hits the next member of the same struct.", access_sentinel, 0 },
    { F_access, F_panic, GOOD, "An index that does not exist is a panic with file and line, also in release builds.", access_panic, 0 },
    { F_access, F_memfile, GOOD, "Look at single bytes with `GETS(sc_memfile_data(f), i, sc_memfile_size(f))`.", access_memfile, 0 },
    { F_reader, F_reader, GOOD, "`sc_reader_sub()` gives each part a reader of its own. An error in one part does not hurt the next.", reader_reader, 0 },
    { F_map, F_reader, CARE, DATA_LIVES, reader_kept, 0 },
    { F_queue, F_reader, CARE, DATA_LIVES, reader_kept, 0 },
    { F_reader, F_money, GOOD, "Save an amount as the integer that it is, with `sc_money_to_minor()`.", reader_numbers, 0 },
    { F_reader, F_memfile, GOOD, "Read a file format straight from `sc_memfile_data()`. Nothing is copied.", reader_memfile, 0 },
    { F_money, F_money, GOOD, "Two currencies or an overflow make the sum invalid, and it stays so. One `sc_money_ok()` at the end is enough.", money_money, 0 },
    { F_money, F_panic, CARE, "Comparing two currencies, or an invalid amount, is a panic. Ask `sc_money_ok()` first.", money_panic, 0 },
    { F_money, F_log, GOOD, "`sc_money_text()` writes an amount into a small array, without a `double`.", money_log, 0 },
    { F_units, F_units, GOOD, "Only conversions that you wrote down compile.", units_units, 0 },
    { F_alloc, F_alloc, APART, NULL, NULL, 0 }
};
