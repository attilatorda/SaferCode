/* Strings, views, builders and UTF-8, together with other features. */
#include "matrix.h"

static int is(const SC_String *s, const char *text) { return s && sc_view_equal(sc_view_of(s), sc_view(text)); }

/* ---- strings ---------------------------------------------------------------- */
static const char *string_string(void) {
    const char *why = NULL;
    SC_String  *s = sc_string_from_cstr("ab");
    char       *c = sc_cstr_concat("ab", NULL);
    NEED(s && c);
    for (int i = 0; i < 6; i++) {                       /* it has to move now and then */
        NEED(sc_string_append(&s, s->data, s->length) == 0);
        NEED(sc_cstr_append(&c, c) == 0);
    }
    CHECK(s->length == 128 && strlen(c) == 128 && memcmp(s->data, c, 128) == 0 && strncmp(c + 125, "bab", 4) == 0);
out:
    sc_string_free(s);
    FREE(c);
    return why;
}

static const char *string_view(void) {
    const char *why = NULL;
    SC_String  *s = sc_string_from_cstr("first second"), *copy = NULL;
    NEED(s);
    sc_view_t word = sc_view_from(sc_view_of(s), 6);
    NEED((copy = sc_string_from_view(word)) != NULL);    /* lives on its own */
    NEED(sc_string_append(&s, word.data, word.length) == 0);      /* `word` may be invalid now */
    CHECK(is(copy, "second") && is(s, "first secondsecond"));
out:
    sc_string_free(s);
    sc_string_free(copy);
    return why;
}

static const char *string_builder(void) {
    const char *why = NULL;
    sc_string_builder_t sb;
    SC_String *name = sc_string_from_cstr("Ada"), *s = NULL;
    sc_sb_init(&sb, 64);
    (void)sc_sb_append_cstr(&sb, "Hello, ");
    (void)sc_sb_append_string(&sb, name);
    const char *text = sb.buf;
    long before = sc_test_requests();
    if (sc_sb_append_char(&sb, '!') == 0 && sc_sb_ok(&sb)) CHECK(sb.buf == text && sc_test_requests() == before);
    s = sc_sb_finish(&sb);
    NEED(s && name);
    CHECK(is(s, "Hello, Ada!"));
out:
    sc_sb_free(&sb);
    sc_string_free(s);
    sc_string_free(name);
    return why;
}

static const char *string_utf8(void) {
    const char *why = NULL;
    SC_String  *s = sc_string_from_cstr("z\xC3\xBCrich"), *loud = NULL;
    NEED(s);
    NEED((loud = sc_view_replace(sc_view_of(s), SC_VIEW("\xC3\xBC"), SC_VIEW("ue"))) != NULL);
    CHECK(is(loud, "zuerich") && s->length == 7 && sc_utf8_count(sc_view_of(s)) == 6);
out:
    sc_string_free(s);
    sc_string_free(loud);
    return why;
}

/* The map has its own copy of every key. */
static const char *text_as_key(void) {
    const char *why = NULL;
    numbers_t   ages = { 0 };
    SC_String  *name = sc_string_from_cstr("Ada Bob");
    NEED(name);
    numbers_init(&ages);
    NEED(numbers_put(&ages, sc_view_slice(sc_view_of(name), 0, 3), 36) == 0);    /* no C string needed */
    memset(name->data, 'x', 7);
    CHECK(numbers_get(&ages, SC_VIEW("Ada")) && !numbers_has(&ages, SC_VIEW("xxx")));
out:
    sc_string_free(name);
    numbers_free(&ages);
    return why;
}

static const char *string_reader(void) {
    const char *why = NULL;
    SC_String  *name = NULL;
    char        packet[] = { 3, 'A', 'd', 'a', 9, 'x' };
    sc_reader_t r = sc_reader_make(packet, sizeof packet);
    uint8_t     n = sc_reader_u8(&r);
    const char *in_place = sc_reader_take(&r, n);
    CHECK(sc_reader_ok(&r));
    NEED((name = sc_string_new(in_place, n)) != NULL);
    memset(packet, 0, sizeof packet);                   /* the buffer is used again */
    CHECK(is(name, "Ada"));
out:
    sc_string_free(name);
    return why;
}

/* A queue copies an item, not what its pointers refer to. */
typedef struct { const char *text; } note_t;
SC_MSG_DEFINE(note, note_t);
static _SC_THREAD_LOCAL const char *noted;
static int  note_keep(void *self, const sc_msg_t *msg) { (void)self; noted = ((const note_t*)msg->data)->text; return 0; }
typedef struct { SC_EXTENDS(sc_obj); int x; } notebook;
SC_CLASS(notebook, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(note, note_keep)));
static const char *text_in_message(void) {
    const char *why = NULL;
    static const char lasting[] = "lives as long as the program";
    sc_msg_queue_t queue;
    memset(&queue, 0, sizeof queue);
    notebook *n = SC_OBJ_NEW(notebook);
    note_t    message = { lasting };
    NEED(n && sc_msg_queue_init(&queue, 2) == 0);
    CHECK(SC_MSG_POST(&queue, n, note, &message) == 0);
    message.text = NULL;                                /* the message has been copied */
    CHECK(sc_msg_dispatch(&queue) == 1 && noted == lasting);      /* but not its text */
out:
    sc_msg_queue_destroy(&queue);
    sc_rc_release(n);
    return why;
}

static const char *string_file(void) {
    const char  *why = NULL;
    char         path[48];
    sc_memfile_t f;
    SC_String   *s = sc_string_new("a\0b", 3);
    (void)test_path(path, sizeof path, "text", new_id());
    memset(&f, 0, sizeof f);
    NEED(s);
    NEED(sc_file_save(path, s->data, s->length) == SC_FILE_OK);
    NEED(sc_memfile_load(&f, path) == SC_MEMFILE_OPEN_OK);
    CHECK(sc_memfile_size(&f) == 3 && memcmp(sc_memfile_data(&f), "a\0b", 3) == 0);
out:
    sc_memfile_discard(&f);
    (void)remove(path);
    sc_string_free(s);
    return why;
}

static const char *string_memfile(void) {
    const char  *why = NULL;
    char         line[16];
    sc_memfile_t f;
    SC_String   *all = NULL;
    sc_memfile_create(&f);
    NEED(sc_memfile_printf(&f, "one\ntwo\n") == 8 && sc_memfile_seek(&f, 0, SEEK_SET) == 0);
    NEED((all = sc_string_new("", 0)) != NULL);
    while (sc_memfile_gets(line, sizeof line, &f)) NEED(sc_string_append(&all, line, strlen(line)) == 0);
    CHECK(is(all, "one\ntwo\n"));
out:
    sc_memfile_discard(&f);
    sc_string_free(all);
    return why;
}

/* ---- views -------------------------------------------------------------------- */
static const char *view_view(void) {
    const char *why = NULL;
    sc_view_t   rest = SC_VIEW("a=1;b=22;c"), setting, key;
    int64_t     n, sum = 0, without = 0;
    long        before = sc_test_requests();
    while (sc_view_split(&rest, SC_VIEW(";"), &setting)) {
        CHECK(sc_view_split(&setting, SC_VIEW("="), &key) && key.length == 1);
        if (sc_view_to_i64(setting, &n) == 0) sum += n;
        else without++;
    }
    CHECK(sum == 23 && without == 1 && sc_test_requests() == before);
out:
    return why;
}

static const char *view_builder(void) {
    const char *why = NULL;
    sc_string_builder_t sb;
    sc_sb_init(&sb, 8);
    NEED(sc_sb_append_view(&sb, sc_view_trim(SC_VIEW("  abcdefgh "))) == 0);
    /* A part of its own text, just when the buffer is full and has to move. */
    sc_view_t own = sc_view_slice(sc_view_n(sb.buf, sb.len), 2, 5);
    NEED(sc_sb_append_view(&sb, own) == 0);
    CHECK(sc_view_equal(sc_view_n(sb.buf, sb.len), SC_VIEW("abcdefghcdefg")));
out:
    sc_sb_free(&sb);
    return why;
}

static const char *view_utf8(void) {
    const char *why = NULL;
    sc_view_t   text = SC_VIEW("10 \xE2\x82\xAC"), cut = sc_utf8_cut(text, 5);
    uint32_t    c = 0, last = 0;
    CHECK(cut.data == text.data && cut.length == 3);    /* not half a euro */
    while (sc_utf8_next(&text, &c)) last = c;
    CHECK(last == 0x20AC && text.length == 0);
out:
    return why;
}

/* A view in a container or a queue does not keep its text. */
SC_STRMAP_DEFINE(words, sc_view_t);
static const char *views_kept(void) {
    const char *why = NULL;
    static const char text[] = "b a c";                 /* lives longer than all of them */
    sc_view_t   rest = sc_view(text), word, *list = NULL;
    words_t     by_name = { 0 };
    sc_queue_t  queue;
    memset(&queue, 0, sizeof queue);
    words_init(&by_name);
    NEED(SC_QUEUE_INIT(&queue, sc_view_t, 4) == 0);
    while (sc_view_split(&rest, SC_VIEW(" "), &word)) {
        NEED(SC_VEC_PUSH(list, word) == 0);
        NEED(words_put(&by_name, word, word) == 0);
        CHECK(sc_queue_push(&queue, &word) == 0);
    }
    CHECK(SC_VEC_LEN(list) == 3 && list[1].data == text + 2);
    CHECK(words_get(&by_name, SC_VIEW("c"))->data == text + 4);
    CHECK(sc_queue_pop(&queue, &word) == 0 && word.data == text);
out:
    sc_queue_destroy(&queue);
    words_free(&by_name);
    SC_VEC_FREE(list);
    return why;
}

SC_OPTIONAL_DEFINE_AS(text, sc_view_t);
static SC_OPTIONAL(text) setting(sc_view_t all, sc_view_t name) {
    sc_view_t line, key;
    while (sc_view_line(&all, &line))
        if (sc_view_split(&line, SC_VIEW("="), &key) && sc_view_equal(key, name)) return SC_SOME(text, line);
    return SC_NONE(text);
}
static const char *view_optional(void) {
    const char *why = NULL;
    const sc_view_t file = SC_VIEW("color=\nsize=3\n");
    SC_OPTIONAL(text) color = setting(file, SC_VIEW("color")), font = setting(file, SC_VIEW("font"));
    CHECK(color.has_value && color.value.length == 0);              /* there, but empty */
    CHECK(!font.has_value);
    CHECK(sc_view_equal(SC_VALUE_OR(text, font, SC_VIEW("Arial")), SC_VIEW("Arial")));
out:
    return why;
}

static void last_but_9(void *view) { sc_view_t v = *(sc_view_t*)view; noted = &GETS(v.data, v.length - 9, v.length); }
static const char *view_access(void) {
    const char *why = NULL;
    sc_view_t   v = sc_view_slice(SC_VIEW("abcdefghij"), 2, 4);
    CHECK(GETS(v.data, 0, v.length) == 'c' && GETM(v.data, -1, v.length) == 'f');
    CHECK(panics(last_but_9, &v, "out of bounds (length 4)"));
out:
    return why;
}

static const char *view_reader(void) {
    const char *why = NULL;
    static const unsigned char data[] = { 2, 0, 'h', 'i', 200, 0, '!' };
    sc_reader_t r = sc_reader_make(data, sizeof data);
    size_t      n = sc_reader_u16(&r);
    sc_view_t   good = sc_view_n(sc_reader_take(&r, n), n);
    CHECK(sc_reader_ok(&r) && sc_view_equal(good, SC_VIEW("hi")) && (const void*)good.data == data + 2);
    n = sc_reader_u16(&r);                              /* a lie: one byte is left */
    CHECK(sc_reader_take(&r, n) == NULL && !sc_reader_ok(&r));
out:
    return why;
}

static const char *view_money(void) {
    const char *why = NULL;
    sc_view_t   prices = SC_VIEW("1.99; 20 ;0.01"), one;
    sc_money_t  sum = sc_money_minor(0, SC_EUR);
    while (sc_view_split(&prices, SC_VIEW(";"), &one)) sum = sc_money_add(sum, sc_money_parse(sc_view_trim(one), SC_EUR));
    CHECK(sc_money_ok(sum) && sc_money_to_minor(sum) == 2200);
    CHECK(!sc_money_ok(sc_money_add(sum, sc_money_parse(SC_VIEW("1.999"), SC_EUR))));
out:
    return why;
}

static const char *view_units(void) {
    const char *why = NULL;
    sc_view_t   text = SC_VIEW("1.5 km"), number;
    double      value = 0;
    CHECK(sc_view_split(&text, SC_VIEW(" "), &number) && sc_view_to_f64(number, &value) == 0);
    CHECK(sc_view_equal(text, SC_VIEW("km")));
    CHECK(meters_cmp(kilometers_to_meters(kilometers_of(value)), meters_of(1500)) == 0);
out:
    return why;
}

/* One file, mapped and cut into words. Nothing is copied. */
static const char *view_file(void) {
    const char  *why = NULL;
    char         path[48];
    sc_memfile_t f;
    (void)test_path(path, sizeof path, "words", new_id());
    memset(&f, 0, sizeof f);
    NEED(sc_file_save(path, "a b\nc", 5) == SC_FILE_OK);
    NEED(sc_memfile_map(&f, path) == SC_MEMFILE_OPEN_OK);
    long      before = sc_test_requests();
    sc_view_t text = sc_view_n((const char*)sc_memfile_data(&f), sc_memfile_size(&f)), line;
    CHECK(sc_view_line(&text, &line) && sc_view_equal(line, SC_VIEW("a b")));
    CHECK(sc_view_line(&text, &line) && sc_view_equal(line, SC_VIEW("c")) && !sc_view_line(&text, &line));
    CHECK(sc_test_requests() == before);
out:
    sc_memfile_discard(&f);
    (void)remove(path);
    return why;
}

static const char *view_log(void) {
    const char *why = NULL;
    char        expected[48];
    int         id = new_id();
    sc_view_t   part = sc_view_slice(SC_VIEW("not this, this, not this"), 10, 4);
    sc_log_message(SC_LOG_INFO, "view %d [" SC_VIEW_FMT "]", id, SC_VIEW_ARG(part));
    (void)snprintf(expected, sizeof expected, "view %d [this]", id);
    CHECK(in_log(0, expected));
out:
    return why;
}

/* ---- builders ------------------------------------------------------------------------ */
static const char *builder_builder(void) {
    const char *why = NULL;
    sc_string_builder_t list, item;
    SC_String *s = NULL;
    sc_sb_init(&list, 4);
    sc_sb_init(&item, 4);
    for (int i = 0; i < 3; i++) {
        sc_sb_reset(&item);                             /* keeps its buffer */
        (void)sc_sb_append_printf(&item, "(%d)", i);
        if (!sc_sb_ok(&item)) break;
        (void)sc_sb_append(&list, item.buf, item.len);
    }
    (void)sc_sb_append(&list, list.buf, list.len);      /* all of it twice, while it grows */
    s = sc_sb_finish(&list);
    NEED(sc_sb_ok(&item) && s);
    CHECK(is(s, "(0)(1)(2)(0)(1)(2)"));
out:
    sc_sb_free(&list);
    sc_sb_free(&item);
    sc_string_free(s);
    return why;
}

static const char *builder_utf8(void) {
    const char *why = NULL;
    sc_string_builder_t sb;
    sc_view_t text = SC_VIEW("\xC3\xBC\xE2\x82\xAC");
    uint32_t  c;
    sc_sb_init(&sb, 0);
    while (sc_utf8_next(&text, &c)) (void)sc_sb_append_codepoint(&sb, c);
    (void)sc_sb_append_codepoint(&sb, 0xD800);          /* is not a character */
    NEED(sc_sb_ok(&sb));
    CHECK(sc_view_equal(sc_view_n(sb.buf, sb.len), SC_VIEW("\xC3\xBC\xE2\x82\xAC\xEF\xBF\xBD")));
    CHECK(sc_utf8_valid(sc_view_n(sb.buf, sb.len)));
out:
    sc_sb_free(&sb);
    return why;
}

static const char *builder_reader(void) {
    const char *why = NULL;
    sc_string_builder_t sb;
    sc_sb_init(&sb, 1);
    (void)sc_sb_append_u8(&sb, 250);
    (void)sc_sb_append_u16(&sb, 65000);
    (void)sc_sb_append_u32(&sb, 4000000000u);
    (void)sc_sb_append_u64(&sb, UINT64_MAX - 1);
    NEED(sc_sb_ok(&sb));
    sc_reader_t r = sc_reader_make(sb.buf, sb.len);
    CHECK(sc_reader_u8(&r) == 250 && sc_reader_u16(&r) == 65000 && sc_reader_u32(&r) == 4000000000u);
    CHECK(sc_reader_u64(&r) == UINT64_MAX - 1 && sc_reader_done(&r));
out:
    sc_sb_free(&sb);
    return why;
}

static const char *builder_money(void) {
    const char *why = NULL;
    char        text[SC_MONEY_TEXT];
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    for (int i = -5; i <= 1995; i += 2000) NEED(sc_sb_append_printf(&sb, "%s\n", sc_money_text(sc_money_minor(i, SC_EUR), text)) > 0);
    CHECK(sc_view_equal(sc_view_n(sb.buf, sb.len), SC_VIEW("-0.05 EUR\n19.95 EUR\n")));
out:
    sc_sb_free(&sb);
    return why;
}

SC_INTERFACE(printable, int (*print)(const void *self, sc_string_builder_t *out););
static int item_print(const void *self, sc_string_builder_t *out) {
    return sc_sb_append_printf(out, "#%d", ((const item_t*)self)->number);
}
static int money_print(const void *self, sc_string_builder_t *out) {
    char text[SC_MONEY_TEXT];
    return sc_sb_append_cstr(out, sc_money_text(*(const sc_money_t*)self, text));
}
SC_IMPLEMENT(printable, item_t, .print = item_print);
SC_IMPLEMENT(printable, sc_money_t, .print = money_print);
static const char *builder_iface(void) {
    const char *why = NULL;
    item_t      item  = { 7, { 0 } };
    sc_money_t  price = sc_money_minor(250, SC_USD);
    printable   row[] = { SC_AS(printable, item_t, &item), SC_AS(printable, sc_money_t, &price) };
    sc_string_builder_t sb;
    sc_sb_init(&sb, 2);
    for (size_t i = 0; i < COUNT(row); i++) NEED(SC_CALL(row[i], print, &sb) >= 0);
    CHECK(sc_view_equal(sc_view_n(sb.buf, sb.len), SC_VIEW("#72.50 USD")));
out:
    sc_sb_free(&sb);
    return why;
}

static const char *builder_files(void) {
    const char  *why = NULL;
    char         path[48];
    sc_memfile_t f;
    sc_string_builder_t sb;
    (void)test_path(path, sizeof path, "built", new_id());
    sc_memfile_create(&f);
    sc_sb_init(&sb, 0);
    for (int i = 0; i < 50; i++) (void)sc_sb_append_printf(&sb, "line %d\n", i);
    NEED(sc_sb_ok(&sb) && sc_file_save(path, sb.buf, sb.len) == SC_FILE_OK);
    NEED(sc_memfile_write(sb.buf, 1, sb.len, &f) == sb.len);
    uint64_t size = 0;
    CHECK(sc_file_size(path, &size) == SC_FILE_OK && size == 390 && sc_memfile_size(&f) == 390);
out:
    (void)remove(path);
    sc_memfile_discard(&f);
    sc_sb_free(&sb);
    return why;
}

/* ---- UTF-8 ------------------------------------------------------------------------------- */
static const char *utf8_access(void) {
    const char *why = NULL;
    sc_view_t   text = SC_VIEW("\xC3\xBC" "b");
    CHECK(GETS(text.data, 1, text.length) != 'b');      /* half of the first character */
    sc_view_t second = sc_utf8_slice(text, 1, 1);
    CHECK(sc_view_equal(second, SC_VIEW("b")));
out:
    return why;
}

/* Text from a packet or file can be anything. */
static const char *utf8_input(void) {
    const char  *why = NULL;
    SC_String   *fixed = NULL;
    sc_memfile_t f;
    static const char packet[] = { 3, 'a', '\xC3', 'b' };
    sc_memfile_create(&f);
    NEED(sc_memfile_write(packet, 1, sizeof packet, &f) == sizeof packet);
    sc_reader_t r = sc_reader_make(sc_memfile_data(&f), sc_memfile_size(&f));
    size_t      n = sc_reader_u8(&r);
    sc_view_t   text = sc_view_n(sc_reader_take(&r, n), n);
    CHECK(sc_reader_done(&r) && !sc_utf8_valid(text));
    NEED((fixed = sc_utf8_repair(text)) != NULL);
    CHECK(is(fixed, "a\xEF\xBF\xBD" "b"));
out:
    sc_string_free(fixed);
    sc_memfile_discard(&f);
    return why;
}

static const char *utf8_vec(void) {
    const char *why = NULL;
    uint32_t   *letters = NULL, c;
    sc_view_t   text = SC_VIEW("\xC3\xBC\xE2\x82\xAC!");
    while (sc_utf8_next(&text, &c)) NEED(SC_VEC_PUSH(letters, c) == 0);
    CHECK(SC_VEC_LEN(letters) == 3 && letters[0] == 0xFC && letters[1] == 0x20AC && SC_VEC_LAST(letters) == '!');
out:
    SC_VEC_FREE(letters);
    return why;
}

static const char *utf8_map(void) {
    const char *why = NULL;
    numbers_t   m = { 0 };
    numbers_init(&m);
    NEED(numbers_put(&m, SC_VIEW("\xC3\xBC"), 1) == 0);
    CHECK(numbers_has(&m, SC_VIEW("\xC3\xBC")));
    CHECK(!numbers_has(&m, SC_VIEW("u\xCC\x88")));      /* looks the same: u and two dots */
out:
    numbers_free(&m);
    return why;
}

#define VIEW_LIVES  "A view does not keep its text. The text has to live longer than the view, or copy it with `sc_string_from_view()`."
#define OWN_KEYS    "Look up any part of a text without making a C string first. The map keeps its own copies of the keys."
#define NOT_COPIED  "A message is copied, but not what it points to. Point to something that lives on, or post it to an object that holds the text."
#define ONE_SAVE    "Put the whole text together, then save it at once. After a crash, the file is either old or new."
#define OUTSIDE     "Text from outside can be broken. Ask `sc_utf8_valid()`, or use `sc_utf8_repair()`."
#define NO_COPIES   "Map a file and cut it into lines and words. Nothing is copied."

const pair_t pairs_text[] = {
    { F_string, F_string, GOOD, "A text can be appended to itself, also if it has to move for that.", string_string, 0 },
    { F_string, F_view, CARE, VIEW_LIVES, string_view, 0 },
    { F_string, F_builder, GOOD, "The builder writes straight into the string that you get in the end. Nothing is copied.", string_builder, 0 },
    { F_string, F_utf8, GOOD, "Finding, splitting, replacing and comparing work with UTF-8 as it is.", string_utf8, 0 },
    { F_string, F_map, GOOD, OWN_KEYS, text_as_key, 0 },
    { F_view, F_map, CARE, VIEW_LIVES, views_kept, 0 },
    { F_string, F_reader, GOOD, "`sc_reader_take()` points into the data. Make a string of what has to stay.", string_reader, 0 },
    { F_string, F_msg, CARE, NOT_COPIED, text_in_message, 0 },
    { F_view, F_msg, CARE, NOT_COPIED, text_in_message, 0 },
    { F_string, F_file, GOOD, ONE_SAVE, string_file, 0 },
    { F_string, F_memfile, GOOD, "`sc_memfile_printf()` and `sc_memfile_gets()` work as with `FILE`, without a file.", string_memfile, 0 },
    { F_view, F_view, GOOD, "Split a text, then split the parts. That needs no memory, and empty parts are not lost.", view_view, 0 },
    { F_view, F_builder, GOOD, "Append any part of a text, also of the builder's own.", view_builder, 0 },
    { F_view, F_utf8, GOOD, "`sc_utf8_cut()` and `sc_utf8_slice()` never cut a character in half, and they copy nothing.", view_utf8, 0 },
    { F_view, F_vec, CARE, VIEW_LIVES, views_kept, 0 },
    { F_view, F_queue, CARE, VIEW_LIVES, views_kept, 0 },
    { F_view, F_optional, GOOD, "An optional view tells a text that is empty from one that is not there.", view_optional, 0 },
    { F_view, F_access, GOOD, "`GETS(v.data, i, v.length)` checks an index against the part, not against the whole text.", view_access, 0 },
    { F_view, F_reader, GOOD, "Texts in a packet can be used in place. A wrong length gives `NULL`.", view_reader, 0 },
    { F_view, F_money, GOOD, "`sc_money_parse()` reads a part of a text, and refuses what is not exactly an amount.", view_money, 0 },
    { F_view, F_units, GOOD, "Read the number with `sc_view_to_f64()`, and give it its unit at once.", view_units, 0 },
    { F_view, F_file, GOOD, NO_COPIES, view_file, 0 },
    { F_view, F_memfile, GOOD, NO_COPIES, view_file, 0 },
    { F_view, F_log, GOOD, "`SC_VIEW_FMT` and `SC_VIEW_ARG` print a view.", view_log, 0 },
    { F_builder, F_builder, GOOD, "Build the parts in a second builder. `sc_sb_reset()` keeps its memory for the next one.", builder_builder, 0 },
    { F_builder, F_utf8, GOOD, "`sc_sb_append_codepoint()` writes only valid text.", builder_utf8, 0 },
    { F_builder, F_reader, GOOD, "`sc_sb_append_u32()` and its relatives write what the reader reads, on every computer.", builder_reader, 0 },
    { F_builder, F_money, GOOD, "`sc_money_text()` writes an amount into a small array, without a `double`.", builder_money, 0 },
    { F_builder, F_iface, GOOD, "An interface with `print(self, builder)` gives every type a text.", builder_iface, 0 },
    { F_builder, F_file, GOOD, ONE_SAVE, builder_files, 0 },
    { F_builder, F_memfile, GOOD, ONE_SAVE, builder_files, 0 },
    { F_utf8, F_access, CARE, "An index counts bytes, not characters. Use `sc_utf8_slice()` or `sc_utf8_next()`.", utf8_access, 0 },
    { F_utf8, F_reader, CARE, OUTSIDE, utf8_input, 0 },
    { F_utf8, F_memfile, CARE, OUTSIDE, utf8_input, 0 },
    { F_utf8, F_vec, GOOD, "Decode a text into a vector of characters if you need the one at an index.", utf8_vec, 0 },
    { F_utf8, F_map, CARE, "Keys are compared byte by byte. `\xC3\xBC` can also be written as `u` with two dots, and that is another key.", utf8_map, 0 },
    { F_alloc, F_alloc, APART, NULL, NULL, 0 }
};
