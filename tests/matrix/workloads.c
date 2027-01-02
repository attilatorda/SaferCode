/* A small piece of work for each feature, in steps, so that two of them can take
 * turns. Nothing in here may refer to the address of a state that MOVES. */
#include "matrix.h"

#define MUST(cond) do { if (!(cond)) return #cond; } while (0)

/* The sum of what work(s, round) adds if it adds `round`. */
static int sum_to(int rounds) { return rounds * (rounds - 1) / 2; }

static int  nothing_begin(state_t *s) { (void)s; return 0; }
static void nothing_end(state_t *s)   { (void)s; }

/* ---- memory --------------------------------------------------------------- */
static char letter(const state_t *s, size_t at) { return (char)('a' + (at + (size_t)s->id) % 26); }

static int alloc_begin(state_t *s) { s->u.alloc.text = ALLOC(1); return s->u.alloc.text ? 0 : -1; }
static int alloc_work(state_t *s, int round) {
    size_t bigger = s->u.alloc.size + 5 + (size_t)round;
    char  *moved = REALLOC(s->u.alloc.text, bigger);
    if (!moved) return -1;
    s->u.alloc.text = moved;
    while (s->u.alloc.size < bigger) { moved[s->u.alloc.size] = letter(s, s->u.alloc.size); s->u.alloc.size++; }
    return 0;
}
static const char *alloc_check(state_t *s) {
    for (size_t i = 0; i < s->u.alloc.size; i++) MUST(s->u.alloc.text[i] == letter(s, i));
    MUST(sc_alloc_size(s->u.alloc.text) == (s->u.alloc.size ? s->u.alloc.size : 1));
    return NULL;
}
static void alloc_end(state_t *s) { FREE_PTR(s->u.alloc.text); }

static int arena_begin(state_t *s) { return sc_arena_init(&s->u.arena.arena, 64); }
static int arena_work(state_t *s, int round) {
    int *piece = NULL, *filler = NULL;
    SC_WITH_ARENA(&s->u.arena.arena) {
        piece  = NEW(int);
        filler = NEW_ZERO_ARRAY(int, 10);
    }
    if (!piece || !filler) return -1;
    *piece = s->id + round;
    s->u.arena.piece[round] = piece;
    return 0;
}
static const char *arena_check(state_t *s) {
    for (int i = 0; i < s->rounds; i++) MUST(*s->u.arena.piece[i] == s->id + i);
    MUST(sc_arena_used(&s->u.arena.arena) >= (size_t)s->rounds * 50);
    return NULL;
}
static void arena_end(state_t *s) { sc_arena_destroy(&s->u.arena.arena); }

static int stack_work(state_t *s, int round) {
    int length = -1;
    SC_WITH_STACK(256) {
        char *text = sc_cstr_concat("round", "");
        for (int i = 0; text && i < round % 4; i++) if (sc_cstr_append(&text, "!") != 0) break;
        if (text) length = (int)strlen(text);
    }
    if (length != 5 + round % 4) return -1;
    s->u.number += round;
    return 0;
}
static const char *number_check(state_t *s) { MUST(s->u.number == sum_to(s->rounds)); return NULL; }

static int pool_begin(state_t *s) { return SC_POOL_INIT(&s->u.pool.pool, item_t, 4); }
static int pool_work(state_t *s, int round) {
    item_t *item = sc_pool_alloc(&s->u.pool.pool);
    if (!item) return -1;
    item->number = s->id + round;
    memset(item->padding, round, sizeof item->padding);
    s->u.pool.item[round] = item;
    if (round % 3 == 2) {
        sc_pool_free(&s->u.pool.pool, s->u.pool.item[round - 1]);
        s->u.pool.item[round - 1] = NULL;
    }
    return 0;
}
static const char *pool_check(state_t *s) {
    size_t live = 0;
    for (int i = 0; i < s->rounds; i++) {
        const item_t *item = s->u.pool.item[i];
        if (!item) continue;
        live++;
        MUST(item->number == s->id + i && item->padding[0] == i && item->padding[19] == i);
    }
    MUST(sc_pool_live(&s->u.pool.pool) == live);
    return NULL;
}
static void pool_end(state_t *s) { sc_pool_destroy(&s->u.pool.pool); }

static int cleanup_work(state_t *s, int round) {
    int done = 0;
    SC_SCOPE {
        if (round % 2) SC_LEAVE;
        done = 1;
    } SC_FINALLY {
        if (done == (round % 2 == 0)) s->u.number += round;
    }
    return 0;
}

static void counted_free(void *object) { FREE(((counted_t*)object)->text); }
static int rc_begin(state_t *s) {
    s->u.rc.object = SC_RC_NEW(counted_t, counted_free);
    if (!s->u.rc.object) return -1;
    s->u.rc.object->text = sc_cstr_concat("shared", NULL);
    s->u.rc.weak = sc_rc_weak(s->u.rc.object);
    return s->u.rc.object->text ? 0 : -1;
}
static int rc_work(state_t *s, int round) {
    counted_t *second = round % 2 ? sc_weak_lock(s->u.rc.weak) : sc_rc_retain(s->u.rc.object);
    if (!second) { complain("the object is gone"); return -1; }
    second->value += round;
    sc_rc_release(second);
    return 0;
}
static const char *rc_check(state_t *s) {
    MUST(s->u.rc.object->value == sum_to(s->rounds) && sc_rc_count(s->u.rc.object) == 1);
    MUST(strcmp(s->u.rc.object->text, "shared") == 0);
    return NULL;
}
static void rc_end(state_t *s) {
    sc_rc_release(s->u.rc.object);
    if (sc_weak_lock(s->u.rc.weak)) complain("a weak reference kept the object");
    sc_weak_release(s->u.rc.weak);
}

static int reftracker_begin(state_t *s) { return sc_reftracker_init(&s->u.reftracker.tracker); }
static int reftracker_work(state_t *s, int round) {
    s->u.reftracker.ref[round] = "target";
    if (sc_reftracker_add(&s->u.reftracker.tracker, (void**)(void*)&s->u.reftracker.ref[round]) != 0) return -1;
    if (round % 4 == 3) sc_reftracker_remove(&s->u.reftracker.tracker, (void**)(void*)&s->u.reftracker.ref[round]);
    return 0;
}
static const char *reftracker_check(state_t *s) {
    MUST(s->u.reftracker.tracker.count == (size_t)(s->rounds - s->rounds / 4));
    sc_reftracker_clear(&s->u.reftracker.tracker);
    for (int i = 0; i < s->rounds; i++) MUST((s->u.reftracker.ref[i] != NULL) == (i % 4 == 3));
    return NULL;
}
static void reftracker_end(state_t *s) { sc_reftracker_free(&s->u.reftracker.tracker); }

/* ---- text ------------------------------------------------------------------ */
static int string_work(state_t *s, int round) {
    char piece[16];
    (void)snprintf(piece, sizeof piece, "%d,", s->id % 1000 + round);
    if (sc_string_append(&s->u.string.text, piece, strlen(piece)) != 0) return -1;
    return sc_cstr_append(&s->u.string.cstr, piece);
}
/* What string_work and builder_work have put together. */
static void expected_text(const state_t *s, char *out, size_t size) {
    size_t n = 0;
    out[0] = '\0';
    for (int i = 0; i < s->rounds && n < size; i++)
        n += (size_t)snprintf(out + n, size - n, "%d,", s->id % 1000 + i);
}
static const char *string_check(state_t *s) {
    char text[128];
    expected_text(s, text, sizeof text);
    if (!s->rounds) return NULL;
    MUST(strcmp(s->u.string.cstr, text) == 0);
    MUST(sc_view_equal(sc_view_of(s->u.string.text), sc_view(text)));
    return NULL;
}
static void string_end(state_t *s) { sc_string_free(s->u.string.text); FREE(s->u.string.cstr); }

static int view_begin(state_t *s) { s->u.view.rest = SC_VIEW("0; 1;2 ;3;4;5;  6;7;8;9;10;11"); return 0; }
static int view_work(state_t *s, int round) {
    sc_view_t part;
    int64_t   n = -1;
    if (!sc_view_split(&s->u.view.rest, SC_VIEW(";"), &part) || sc_view_to_i64(sc_view_trim(part), &n) != 0 || n != round)
        complain("the wrong part of the text");
    s->u.view.sum += (int)n;
    return 0;
}
static const char *view_check(state_t *s) { MUST(s->u.view.sum == sum_to(s->rounds)); return NULL; }

static int builder_begin(state_t *s) { sc_sb_init(&s->u.builder, 4); return sc_sb_ok(&s->u.builder) ? 0 : -1; }
static int builder_work(state_t *s, int round) {
    if (sc_sb_append_printf(&s->u.builder, "%d", s->id % 1000 + round) < 0) return -1;
    return sc_sb_append_char(&s->u.builder, ',');
}
static const char *builder_check(state_t *s) {
    char text[128];
    expected_text(s, text, sizeof text);
    MUST(sc_view_equal(sc_view_n(s->u.builder.buf, s->u.builder.len), sc_view(text)));
    return NULL;
}
static void builder_end(state_t *s) { sc_sb_free(&s->u.builder); }

static int utf8_work(state_t *s, int round) {
    const sc_view_t text = SC_VIEW("z\xC3\xBC\xE2\x82\xAC\xF0\x9F\x98\x80");   /* 1, 2, 3 and 4 bytes */
    size_t     units = 0;
    uint16_t  *wide = sc_utf8_to_utf16(text, &units);
    SC_String *back = wide ? sc_utf8_from_utf16(wide, units) : NULL;
    int ok = back && units == 5 && sc_view_equal(sc_view_of(back), text) && sc_utf8_count(text) == 4;
    FREE(wide);
    sc_string_free(back);
    if (back && !ok) complain("the text changed on its way through UTF-16");
    s->u.number += round;
    return ok ? 0 : -1;
}

/* ---- data -------------------------------------------------------------------- */
static int vec_work(state_t *s, int round) { return SC_VEC_PUSH(s->u.vec, s->id + round); }
static const char *vec_check(state_t *s) {
    MUST(SC_VEC_LEN(s->u.vec) == (size_t)s->rounds);
    for (int i = 0; i < s->rounds; i++) MUST(SC_VEC_AT(s->u.vec, i) == s->id + i);
    return NULL;
}
static void vec_end(state_t *s) { SC_VEC_FREE(s->u.vec); }

static sc_view_t map_key(int round, char out[16]) {
    (void)snprintf(out, 16, "key %d", round);
    return sc_view(out);
}
static int map_begin(state_t *s) { numbers_init(&s->u.map); return 0; }
static int map_work(state_t *s, int round) {
    char key[16];
    if (numbers_put(&s->u.map, map_key(round, key), s->id + round) != 0) return -1;
    if (round % 3 == 2 && !numbers_remove(&s->u.map, map_key(round - 1, key))) complain("a key is missing");
    return 0;
}
static const char *map_check(state_t *s) {
    char key[16];
    for (int i = 0; i < s->rounds; i++) {
        const int *value = numbers_get(&s->u.map, map_key(i, key));
        int removed = i % 3 == 1 && i + 1 < s->rounds;
        MUST(removed ? value == NULL : value && *value == s->id + i);
    }
    return NULL;
}
static void map_end(state_t *s) { numbers_free(&s->u.map); }

static int optional_work(state_t *s, int round) {
    SC_OPTIONAL(int) next = round % 2 ? SC_SOME(int, round) : SC_NONE(int);
    s->u.optional.last = next;
    s->u.optional.sum += SC_VALUE_OR(int, s->u.optional.last, round);
    return 0;
}
static const char *optional_check(state_t *s) {
    MUST(s->u.optional.sum == sum_to(s->rounds));
    MUST(!s->rounds || s->u.optional.last.has_value == (s->rounds % 2 == 0));
    return NULL;
}

static int access_work(state_t *s, int round) {
    WRITEM(s->u.ring, round - 5, 5, round);
    if (SC_AT(s->u.ring, round % 5) != round || GETS(s->u.ring, round % 5, 5) != round) complain("the wrong element");
    return 0;
}
static const char *access_check(state_t *s) {
    for (int i = s->rounds > 5 ? s->rounds - 5 : 0; i < s->rounds; i++) MUST(GETM(s->u.ring, i, 5) == i);
    return NULL;
}

static int reader_begin(state_t *s) {
    static const unsigned char data[] = { 0,0,0, 1,0,0, 2,0,0, 3,0,0, 4,0,0, 5,0,0, 6,0,0, 7,0,0, 8,0,0, 9,0,0, 10,0,0, 11,0,0 };
    s->u.reader.reader = sc_reader_make(data, sizeof data);
    return 0;
}
static int reader_work(state_t *s, int round) {
    int n = sc_reader_u8(&s->u.reader.reader) + 256 * sc_reader_u16(&s->u.reader.reader);
    if (n != round) complain("the wrong record");
    s->u.reader.sum += n;
    return 0;
}
static const char *reader_check(state_t *s) {
    MUST(s->u.reader.sum == sum_to(s->rounds) && sc_reader_ok(&s->u.reader.reader));
    MUST(sc_reader_done(&s->u.reader.reader) == (s->rounds == ROUNDS));
    return NULL;
}

static int money_begin(state_t *s) { s->u.money = sc_money_minor(0, SC_EUR); return 0; }
static int money_work(state_t *s, int round) {
    sc_money_t parts[3];
    (void)sc_money_split(sc_money_minor(round, SC_EUR), parts, 3);
    for (int i = 0; i < 3; i++) s->u.money = sc_money_add(s->u.money, parts[i]);
    return 0;
}
static const char *money_check(state_t *s) {
    MUST(sc_money_ok(s->u.money) && sc_money_to_minor(s->u.money) == sum_to(s->rounds));
    return NULL;
}

static int units_work(state_t *s, int round) {
    s->u.way = meters_add(s->u.way, kilometers_to_meters(kilometers_of(round)));
    return 0;
}
static const char *units_check(state_t *s) { MUST(s->u.way.value == 1000.0 * sum_to(s->rounds)); return NULL; }

/* ---- objects ------------------------------------------------------------------- */
typedef struct { int side; } square_t;
typedef struct { int width, height; } rectangle_t;
static int square_area(const void *self)    { return ((const square_t*)self)->side * ((const square_t*)self)->side; }
static int rectangle_area(const void *self) { return ((const rectangle_t*)self)->width * ((const rectangle_t*)self)->height; }
static int four(const void *self)           { (void)self; return 4; }
SC_IMPLEMENT(shape, square_t, .area = square_area, .corners = four);
SC_IMPLEMENT(shape, rectangle_t, .area = rectangle_area, .corners = four);
static square_t    square    = { 3 };
static rectangle_t rectangle = { 2, 5 };

static int iface_work(state_t *s, int round) {
    s->u.iface.now  = round % 2 ? SC_AS(shape, rectangle_t, &rectangle) : SC_AS(shape, square_t, &square);
    s->u.iface.sum += SC_CALL(s->u.iface.now, area) + SC_CALL(s->u.iface.now, corners);
    return 0;
}
static const char *iface_check(state_t *s) {
    MUST(s->u.iface.sum == 4 * s->rounds + 10 * (s->rounds / 2) + 9 * (s->rounds - s->rounds / 2));
    return NULL;
}

static int  widget_area(const void *self) { const widget *w = self; return w->width * w->height; }
static int  widget_construct(void *self)  { widget *w = self; w->width = 2; w->height = 3; return 0; }
static int  widget_grow(void *self, const sc_msg_t *msg) {
    int by = msg->type == SC_MSG_ID(grow) ? ((const grow_t*)msg->data)->by : ((const grow_far_t*)msg->data)->by;
    ((widget*)self)->width += by;
    return 0;
}
static void button_destruct(void *self) { FREE(((button*)self)->label); }
SC_IMPLEMENT(shape, widget, .area = widget_area, .corners = four);
SC_CLASS(widget, sc_obj, .construct = widget_construct,
         .interfaces = SC_INTERFACES(SC_IMPL(shape, widget)),
         .messages   = SC_MESSAGES(SC_MSG_HANDLER(grow, widget_grow), SC_MSG_HANDLER(grow_far, widget_grow)));
SC_CLASS(button, widget, .destruct = button_destruct);

button *button_new(const char *label) {
    button *b = SC_OBJ_NEW(button);
    if (b && !(b->label = sc_cstr_concat(label, NULL))) { sc_rc_release(b); return NULL; }
    return b;
}

static int obj_begin(state_t *s) { s->u.obj = button_new("OK"); return s->u.obj ? 0 : -1; }
static int obj_work(state_t *s, int round) {
    widget *w = SC_CAST(s->u.obj, widget);
    shape   h = SC_OBJ_AS(w, shape);
    button *b = SC_CAST(w, button);
    if (!b || SC_CALL(h, area) != 6) { complain("the object lost its class"); return -1; }
    b->presses += round;
    return 0;
}
static const char *obj_check(state_t *s) {
    MUST(s->u.obj->presses == sum_to(s->rounds) && strcmp(s->u.obj->label, "OK") == 0);
    MUST(strcmp(sc_obj_class_name(s->u.obj), "button") == 0);
    return NULL;
}
static void obj_end(state_t *s) { sc_rc_release(s->u.obj); }

static void add_to(void *sum, int by) { *(int*)sum += by; }
static int signal_work(state_t *s, int round) {
    /* Connect again each time: the state may have moved. */
    int id = changed_connect(&s->u.signal.on_change, add_to, &s->u.signal.sum);
    if (id < 0) complain("no room for a listener");
    SC_SIGNAL_EMIT(&s->u.signal.on_change, round);
    (void)changed_disconnect(&s->u.signal.on_change, id);
    SC_SIGNAL_EMIT(&s->u.signal.on_change, 1000);
    return 0;
}
static const char *signal_check(state_t *s) {
    MUST(s->u.signal.sum == sum_to(s->rounds) && changed_count(&s->u.signal.on_change) == 0);
    return NULL;
}

static int msg_begin(state_t *s) {
    if (sc_msg_queue_init(&s->u.msg.queue, 4) != 0) return -1;
    s->u.msg.receiver = SC_OBJ_NEW(widget);
    return s->u.msg.receiver ? 0 : -1;
}
static int msg_work(state_t *s, int round) {
    grow_t     small = { round };
    grow_far_t large = { round, { 0 } };
    if (SC_MSG_POST(&s->u.msg.queue, s->u.msg.receiver, grow, &small) != 0) return -1;
    if (SC_MSG_POST(&s->u.msg.queue, s->u.msg.receiver, grow_far, &large) != 0) return -1;
    if (sc_msg_dispatch(&s->u.msg.queue) != 2) complain("a message got lost");
    return 0;
}
static const char *msg_check(state_t *s) {
    MUST(s->u.msg.receiver->width == 2 + 2 * sum_to(s->rounds) && sc_rc_count(s->u.msg.receiver) == 1);
    return NULL;
}
static void msg_end(state_t *s) { sc_msg_queue_destroy(&s->u.msg.queue); sc_rc_release(s->u.msg.receiver); }

static void badge_free(void *b) { FREE(b); }
SC_COMPONENT(badge, badge_free);
static int comp_begin(state_t *s) {
    s->u.comp.object = SC_OBJ_NEW(widget);
    badge *b = s->u.comp.object ? NEW_ZERO(badge) : NULL;
    if (b && SC_ADD_COMPONENT(s->u.comp.object, badge, b) == 0) return 0;
    FREE(b);
    return -1;
}
static int comp_work(state_t *s, int round) {
    badge *b = SC_GET_COMPONENT(s->u.comp.object, badge);
    if (!b) { complain("the component is gone"); return -1; }
    b->count += round;
    return 0;
}
static const char *comp_check(state_t *s) {
    MUST(SC_GET_COMPONENT(s->u.comp.object, badge)->count == sum_to(s->rounds));
    return NULL;
}
static void comp_end(state_t *s) { sc_rc_release(s->u.comp.object); }

/* ---- threads --------------------------------------------------------------------- */
static int thread_begin(state_t *s) {
    sc_mutex_init(&s->u.thread.lock, NULL);
    s->u.thread.ready = 1;
    return 0;
}
typedef struct { state_t *s; int by; } addend_t;
static int thread_add(void *arg) {
    addend_t *a = arg;
    SC_WITH_LOCK(&a->s->u.thread.lock) { a->s->u.thread.sum += a->by; }
    return 7;
}
static int thread_work(state_t *s, int round) {
    addend_t    a = { s, round };
    sc_thread_t t;
    int         result = 0;
    if (round % 4) { (void)thread_add(&a); return 0; }     /* starting one takes time */
    if (sc_thread_start(&t, thread_add, &a) != 0) return -1;
    if (sc_thread_join(&t, &result) != 0 || result != 7) complain("the thread did not finish");
    return 0;
}
static const char *thread_check(state_t *s) {
    int sum = 0;
    SC_WITH_LOCK(&s->u.thread.lock) { sum = s->u.thread.sum; }
    MUST(sum == sum_to(s->rounds));
    return NULL;
}
static void thread_end(state_t *s) { if (s->u.thread.ready) sc_mutex_destroy(&s->u.thread.lock); }

static int queue_begin(state_t *s) {
    if (SC_QUEUE_INIT(&s->u.queue.queue, int, 3) != 0) return -1;
    return SC_RINGBUF_INIT(&s->u.queue.ring, int, 3);
}
static int queue_work(state_t *s, int round) {
    int n = -1;
    if (sc_queue_try_push(&s->u.queue.queue, &round) != 0 || sc_queue_pop(&s->u.queue.queue, &n) != 0 ||
        sc_ringbuf_push(&s->u.queue.ring, &n) != 0 || sc_ringbuf_pop(&s->u.queue.ring, &n) != 0)
        complain("an item got lost");
    s->u.queue.sum += n;
    return 0;
}
static const char *queue_check(state_t *s) {
    MUST(s->u.queue.sum == sum_to(s->rounds) && sc_queue_count(&s->u.queue.queue) == 0);
    return NULL;
}
static void queue_end(state_t *s) { sc_queue_destroy(&s->u.queue.queue); sc_ringbuf_destroy(&s->u.queue.ring); }

/* ---- files ------------------------------------------------------------------------- */
static int file_begin(state_t *s) {
    (void)test_path(s->u.file.path, sizeof s->u.file.path, "file", s->id);
    (void)test_path(s->u.file.lock_path, sizeof s->u.file.lock_path, "lock", s->id);
    if (sc_file_lock(&s->u.file.lock, s->u.file.lock_path) != SC_FILE_OK) complain("the file cannot be locked");
    return 0;
}
static int file_work(state_t *s, int round) {
    uint64_t size = 0;
    if (round == 0) return sc_file_save(s->u.file.path, "saved", 5);      /* waits for the disk */
    if (sc_file_size(s->u.file.path, &size) != SC_FILE_OK || size != 5) complain("the file has the wrong size");
    return 0;
}
static const char *file_check(state_t *s) {
    sc_file_lock_t second;
    MUST(sc_file_exists(s->u.file.path) == (s->rounds > 0));
    MUST(sc_file_lock(&second, s->u.file.lock_path) == SC_FILE_LOCKED);
    return NULL;
}
static void file_end(state_t *s) {
    sc_file_unlock(&s->u.file.lock);
    (void)remove(s->u.file.path);
    (void)remove(s->u.file.lock_path);
}

static int memfile_begin(state_t *s) { sc_memfile_create(&s->u.memfile); return 0; }
static int memfile_work(state_t *s, int round) { return sc_memfile_printf(&s->u.memfile, "%d\n", s->id + round) > 0 ? 0 : -1; }
static const char *memfile_check(state_t *s) {
    char line[32];
    MUST(sc_memfile_seek(&s->u.memfile, 0, SEEK_SET) == 0);
    for (int i = 0; i < s->rounds; i++)
        MUST(sc_memfile_gets(line, sizeof line, &s->u.memfile) && atoi(line) == s->id + i);
    MUST(sc_memfile_gets(line, sizeof line, &s->u.memfile) == NULL);
    return NULL;
}
static void memfile_end(state_t *s) { sc_memfile_discard(&s->u.memfile); }

/* All of them write to the same log. */
static int log_begin(state_t *s) { return sc_file_size(log_path(), &s->u.log_start) == SC_FILE_OK ? 0 : -1; }
static int log_work(state_t *s, int round) {
    sc_log_message(SC_LOG_INFO, "<%d:%d> %*s", s->id, round, round == 3 ? 1200 : 1, "x");
    return 0;
}
static const char *log_check(state_t *s) {
    char tag[32];
    for (int i = 0; i < s->rounds; i++) {
        (void)snprintf(tag, sizeof tag, "[INFO] <%d:%d> ", s->id, i);
        MUST(in_log(s->u.log_start, tag));
    }
    return NULL;
}

/* ---- finding mistakes ---------------------------------------------------------------- */
static void panic_now(void *what) { SC_PANIC(what); }
static int panic_work(state_t *s, int round) {
    SC_CHECK(round >= 0, "rounds count up");
    if (round % 4 == 0 && !panics(panic_now, "on purpose", "on purpose")) complain("the panic was lost");
    s->u.number += round;
    return 0;
}

static int sentinel_work(state_t *s, int round) {
    if (sc_sentinel_check_all() != 0) complain("a block is damaged");
    s->u.number += round;
    return 0;
}

static int memviz_work(state_t *s, int round) {
#ifdef SC_MEMVIZ
    if (sc_memviz_count() == 0) complain("nothing was recorded");
#else
    if (sc_memviz_count() != 0) complain("recorded, although it is switched off");
#endif
    s->u.number += round;
    return 0;
}

/* ---- the tables ------------------------------------------------------------------------ */
static const steps_t steps[FEATURES] = {
    [F_alloc]       = { alloc_begin, alloc_work, alloc_check, alloc_end },
    [F_arena]       = { arena_begin, arena_work, arena_check, arena_end },
    [F_stack]       = { nothing_begin, stack_work, number_check, nothing_end },
    [F_pool]        = { pool_begin, pool_work, pool_check, pool_end },
    [F_cleanup]     = { nothing_begin, cleanup_work, number_check, nothing_end },
    [F_rc]          = { rc_begin, rc_work, rc_check, rc_end },
    [F_reftracker]  = { reftracker_begin, reftracker_work, reftracker_check, reftracker_end },
    [F_string]      = { nothing_begin, string_work, string_check, string_end },
    [F_view]        = { view_begin, view_work, view_check, nothing_end },
    [F_builder]     = { builder_begin, builder_work, builder_check, builder_end },
    [F_utf8]        = { nothing_begin, utf8_work, number_check, nothing_end },
    [F_vec]         = { nothing_begin, vec_work, vec_check, vec_end },
    [F_map]         = { map_begin, map_work, map_check, map_end },
    [F_optional]    = { nothing_begin, optional_work, optional_check, nothing_end },
    [F_access]      = { nothing_begin, access_work, access_check, nothing_end },
    [F_reader]      = { reader_begin, reader_work, reader_check, nothing_end },
    [F_money]       = { money_begin, money_work, money_check, nothing_end },
    [F_units]       = { nothing_begin, units_work, units_check, nothing_end },
    [F_iface]       = { nothing_begin, iface_work, iface_check, nothing_end },
    [F_obj]         = { obj_begin, obj_work, obj_check, obj_end },
    [F_signal]      = { nothing_begin, signal_work, signal_check, nothing_end },
    [F_msg]         = { msg_begin, msg_work, msg_check, msg_end },
    [F_comp]        = { comp_begin, comp_work, comp_check, comp_end },
    [F_thread]      = { thread_begin, thread_work, thread_check, thread_end },
    [F_queue]       = { queue_begin, queue_work, queue_check, queue_end },
    [F_file]        = { file_begin, file_work, file_check, file_end },
    [F_memfile]     = { memfile_begin, memfile_work, memfile_check, memfile_end },
    [F_log]         = { log_begin, log_work, log_check, nothing_end },
    [F_panic]       = { nothing_begin, panic_work, number_check, nothing_end },
    [F_sentinel]    = { nothing_begin, sentinel_work, number_check, nothing_end },
    [F_memviz]      = { nothing_begin, memviz_work, number_check, nothing_end },
};

const feature_t features[FEATURES] = {
#define FEATURE(name, title, page, memory, value, sharing) \
    { #name, title, page, memory, value, sharing, &steps[F_##name] },
#include "features.inc"
#undef FEATURE
};
