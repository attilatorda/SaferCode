#include "sc_test.h"
#include "helper_classes.h"
#include "sc_arena.h"
#include "sc_thread.h"

/* ---- interfaces without classes ---- */
typedef struct { int count; } parrot_t;
static const char *parrot_speak(const void *self) { (void)self; return "hello"; }
static int parrot_repeat(void *self, int times, const char *what) {
    ((parrot_t*)self)->count += times;
    return (int)strlen(what) * times;
}
SC_IMPLEMENT(speaker, parrot_t, .speak = parrot_speak, .repeat = parrot_repeat);
typedef struct { int unused; } fish_t;
SC_IMPLEMENT(speaker, fish_t, .repeat = NULL);

TEST(iface_calls) {
    parrot_t p = { 0 };
    fish_t   f = { 0 };
    speaker  s = SC_AS(speaker, parrot_t, &p), silent = SC_AS(speaker, fish_t, &f), copy = s;
    ASSERT_STR("hello", SC_CALL(s, speak));
    ASSERT_INT(6, SC_CALL(copy, repeat, 3, "ab"));
    ASSERT_INT(3, p.count);
    ASSERT(SC_HAS(s, speak) && !SC_HAS(silent, speak));
    PASS();
}
TEST(iface_missing_function_ends_the_program) {
    char out[1024];
    ASSERT(sc_test_run_child("iface_missing", out, sizeof out) != 0);
    ASSERT_CONTAINS(out, "call of speak");
    ASSERT_CONTAINS(out, "does not implement it");
    ASSERT(strstr(out, "survived") == NULL);
    PASS();
}

/* ---- classes ---- */
static char events[256];
static void note(const char *what) { strcat(events, what); strcat(events, " "); }
static const char *fail_in;

static const char *animal_speak(const void *self) { (void)self; return "..."; }
static const char *dog_speak(const void *self)    { (void)self; return "woof"; }
SC_IMPLEMENT(speaker, animal, .speak = animal_speak);
SC_IMPLEMENT(speaker, dog, .speak = dog_speak);

static int animal_construct(void *self) {
    note("+animal");
    speaker s = SC_OBJ_AS(self, speaker);
    note(SC_CALL(s, speak));                       /* not yet a dog */
    ((animal*)self)->legs = 4;
    return fail_in && strcmp(fail_in, "animal") == 0 ? -1 : 0;
}
static void animal_destruct(void *self) { note(SC_ISA(self, dog) ? "wrong" : "-animal"); }
static int dog_construct(void *self) {
    note("+dog");
    if (fail_in && strcmp(fail_in, "dog") == 0) return -1;
    dog *d = self;
    d->name = ALLOC(4);
    if (!d->name) return -1;
    memcpy(d->name, "Rex", 4);
    return 0;
}
static void dog_destruct(void *self) { note("-dog"); FREE(((dog*)self)->name); }

static int animal_grow(void *self, const sc_msg_t *msg) {
    const grow_t *g = msg->data;
    return ((animal*)self)->size += g->by;
}
static int animal_sleep(void *self, const sc_msg_t *msg) {
    note(msg->data == NULL && msg->size == 0 ? "sleep" : "wrong");
    ((animal*)self)->size++;
    return 7;
}
static int dog_grow(void *self, const sc_msg_t *msg) { return 100 + animal_grow(self, msg); }

SC_CLASS(animal, sc_obj, .construct = animal_construct, .destruct = animal_destruct,
         .interfaces = SC_INTERFACES(SC_IMPL(speaker, animal)),
         .messages = SC_MESSAGES(SC_MSG_HANDLER(grow, animal_grow), SC_MSG_HANDLER(sleep, animal_sleep)));
SC_CLASS(dog, animal, .construct = dog_construct, .destruct = dog_destruct,
         .interfaces = SC_INTERFACES(SC_IMPL(speaker, dog)),
         .messages = SC_MESSAGES(SC_MSG_HANDLER(grow, dog_grow)));
typedef struct { SC_EXTENDS(dog); int tricks; } puppy;
SC_CLASS(puppy, dog);
typedef struct { SC_EXTENDS(sc_obj); } stone;
SC_CLASS(stone, sc_obj);

TEST(obj_construct_and_destruct_in_order) {
    events[0] = '\0';
    dog *d = SC_OBJ_NEW(dog);
    ASSERT(d != NULL);
    ASSERT_INT(4, d->base.legs);
    ASSERT_STR("Rex", d->name);
    ASSERT_STR("+animal ... +dog ", events);
    sc_rc_retain(d);
    sc_rc_release(d);
    ASSERT_STR("+animal ... +dog ", events);
    sc_rc_release(d);
    ASSERT_STR("+animal ... +dog -dog -animal ", events);
    PASS();
}
TEST(obj_failed_constructors) {
    events[0] = '\0';
    fail_in = "dog";
    ASSERT(SC_OBJ_NEW(puppy) == NULL);
    fail_in = NULL;
    ASSERT_STR("+animal ... +dog -animal ", events);
    events[0] = '\0';
    fail_in = "animal";
    ASSERT(SC_OBJ_NEW(dog) == NULL);
    fail_in = NULL;
    ASSERT_STR("+animal ... ", events);
    for (int i = 0; ; i++) {                        /* every allocation can fail */
        sc_test_fail_alloc(i);
        dog *d = SC_OBJ_NEW(dog);
        int failed = sc_test_alloc_failed();
        sc_test_fail_alloc(-1);
        ASSERT((d == NULL) == (failed != 0));
        sc_rc_release(d);
        if (!failed) break;
    }
    PASS();
}
TEST(obj_types_and_casts) {
    events[0] = '\0';
    puppy  *p = SC_OBJ_NEW(puppy);
    animal *a = SC_OBJ_NEW(animal);
    stone  *s = SC_OBJ_NEW(stone);
    ASSERT(p && a && s);
    ASSERT(SC_ISA(p, puppy) && SC_ISA(p, dog) && SC_ISA(p, animal) && SC_ISA(p, sc_obj));
    ASSERT(!SC_ISA(a, dog) && !SC_ISA(s, animal) && !SC_ISA(NULL, sc_obj));
    animal *as_animal = &p->base.base;
    ASSERT(SC_CAST(as_animal, puppy) == p);
    ASSERT(SC_CAST(a, dog) == NULL);
    ASSERT(SC_CAST(NULL, dog) == NULL);
    ASSERT_STR("puppy", sc_obj_class_name(as_animal));
    ASSERT_STR("NULL", sc_obj_class_name(NULL));
    /* classes and interfaces are the same in every file */
    ASSERT_INT(1, helper_is_dog(p));
    ASSERT_INT(0, helper_is_dog(a));
    ASSERT_STR("woof", helper_speak(p));
    ASSERT_STR("...", helper_speak(a));
    ASSERT(SC_OBJ_AS(s, speaker).methods == NULL);
    sc_rc_release(p); sc_rc_release(a); sc_rc_release(s);
    PASS();
}
TEST(obj_finds_wrong_pointers) {
    struct { char before[64]; stone s; } fake;
    memset(&fake, 0, sizeof fake);
    sc_test_catch_panics();
    ASSERT(!SC_ISA(&fake.s, stone));
    ASSERT(sc_test_panics() > 0);
    PASS();
}
TEST(obj_in_an_arena) {
    long before = sc_test_live_allocs();
    SC_WITH_STACK(2048) {
        dog *d = SC_OBJ_NEW(dog);
        ASSERT(d && SC_ISA(d, dog));
        ASSERT_INT(before, sc_test_live_allocs());
        sc_rc_release(d);
    }
    PASS();
}

/* ---- messages ---- */
typedef struct { SC_EXTENDS(sc_obj); void *target; int passed; } proxy;
static int proxy_unhandled(void *self, const sc_msg_t *msg) {
    proxy *p = self;
    p->passed++;
    return sc_msg_deliver(p->target, msg);
}
SC_CLASS(proxy, sc_obj, .unhandled = proxy_unhandled);

TEST(msg_send) {
    events[0] = '\0';
    dog    *d = SC_OBJ_NEW(dog);
    animal *a = SC_OBJ_NEW(animal);
    stone  *s = SC_OBJ_NEW(stone);
    proxy  *p = SC_OBJ_NEW(proxy);
    ASSERT(d && a && s && p);
    grow_t by = { 5 };
    ASSERT_INT(5, SC_MSG_SEND(a, grow, &by));
    ASSERT_INT(105, SC_MSG_SEND(d, grow, &by));
    ASSERT_INT(8, helper_grow(a, 3));               /* the same message in another file */
    ASSERT_INT(7, SC_MSG_SEND(d, sleep));           /* inherited */
    ASSERT_INT(-1, SC_MSG_SEND(s, sleep));
    ASSERT_INT(-1, SC_MSG_SEND(NULL, sleep));
    p->target = a;
    ASSERT_INT(13, SC_MSG_SEND(p, grow, &by));
    ASSERT_INT(1, p->passed);
    p->target = s;
    ASSERT_INT(-1, SC_MSG_SEND(p, grow, &by));
    /* the size has to be right */
    char c = 1;
    sc_test_catch_panics();
    ASSERT_INT(-1, SC_MSG_SEND(a, grow, &c));
    ASSERT_STR("message \"grow\" has 4 bytes of data, not 1", sc_test_last_panic());
    ASSERT_INT(-1, SC_MSG_SEND(a, grow));
    ASSERT_INT(-1, SC_MSG_SEND(a, sleep, &by));
    ASSERT_INT(3, sc_test_panics());
    ASSERT_INT(13, a->size);
    sc_rc_release(d); sc_rc_release(a); sc_rc_release(s); sc_rc_release(p);
    PASS();
}

typedef struct { char text[100]; } letter_t;
SC_MSG_DEFINE(letter, letter_t);
static char last_letter[100];
static sc_msg_queue_t mail;
static int mailbox_letter(void *self, const sc_msg_t *msg) {
    memcpy(last_letter, ((const letter_t*)msg->data)->text, sizeof last_letter);
    if (last_letter[0] == 'r') {                   /* answer: has to wait for the next round */
        letter_t answer = { "answer" };
        (void)SC_MSG_POST(&mail, self, letter, &answer);
    }
    return 0;
}
typedef struct { SC_EXTENDS(sc_obj); } mailbox;
SC_CLASS(mailbox, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(letter, mailbox_letter)));

/* SSE instructions crash if the data of a message is not aligned. */
typedef struct { _Alignas(SC_TEST_ALIGNMENT) float number[4]; } vector_t;
SC_MSG_DEFINE(shift, vector_t);
static int wrong_address;
static int mover_shift(void *self, const sc_msg_t *msg) {
    (void)self;
    wrong_address += (uintptr_t)msg->data % SC_TEST_ALIGNMENT != 0;
    return 0;
}
typedef struct { SC_EXTENDS(sc_obj); } mover;
SC_CLASS(mover, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(shift, mover_shift)));
TEST(msg_data_is_aligned) {
    mover   *m = SC_OBJ_NEW(mover);
    vector_t v = { { 1, 2, 3, 4 } };
    ASSERT(m);
    ASSERT_INT(0, sc_msg_queue_init(&mail, 3));
    for (int i = 0; i < 3; i++) ASSERT_INT(0, SC_MSG_POST(&mail, m, shift, &v));
    ASSERT_INT(3, sc_msg_dispatch(&mail));
    ASSERT_INT(0, SC_MSG_POST(&mail, m, shift, &v));
    sc_msg_queue_close(&mail);
    sc_msg_run(&mail);
    ASSERT_INT(0, wrong_address);
    sc_msg_queue_destroy(&mail);
    sc_rc_release(m);
    PASS();
}

TEST(msg_queue) {
    events[0] = '\0';
    animal  *a = SC_OBJ_NEW(animal);
    mailbox *m = SC_OBJ_NEW(mailbox);
    ASSERT(a && m);
    ASSERT_INT(0, sc_msg_queue_init(&mail, 3));
    ASSERT_INT(0, sc_msg_dispatch(&mail));
    grow_t   by = { 2 };
    letter_t l  = { "reply, please" };
    ASSERT_INT(0, SC_MSG_POST(&mail, a, grow, &by));
    by.by = 1000;                                  /* it was copied */
    ASSERT_INT(0, SC_MSG_POST(&mail, a, sleep));
    ASSERT_INT(0, SC_MSG_POST(&mail, m, letter, &l));
    ASSERT_INT(-1, SC_MSG_POST(&mail, m, letter, &l));      /* full */
    ASSERT_INT(-1, SC_MSG_POST(&mail, NULL, sleep));
    ASSERT_INT(0, a->size);
    ASSERT_INT(3, sc_rc_count(a));
    sc_rc_release(a);                              /* the queue keeps it alive */
    ASSERT_INT(3, sc_msg_dispatch(&mail));
    ASSERT_CONTAINS(events, "sleep -animal");
    ASSERT_STR("reply, please", last_letter);
    ASSERT_INT(1, sc_msg_dispatch(&mail));
    ASSERT_STR("answer", last_letter);

    sc_test_fail_alloc(0);
    ASSERT_INT(-1, SC_MSG_POST(&mail, m, letter, &l));
    ASSERT_INT(1, sc_rc_count(m));
    ASSERT_INT(0, SC_MSG_POST(&mail, m, letter, &l));
    sc_msg_queue_close(&mail);
    ASSERT_INT(-1, SC_MSG_POST(&mail, m, letter, &l));
    last_letter[0] = '\0';
    sc_msg_run(&mail);                             /* returns, because it is closed */
    ASSERT_STR("reply, please", last_letter);
    sc_msg_queue_destroy(&mail);

    ASSERT_INT(0, sc_msg_queue_init(&mail, 3));    /* undelivered messages do not leak */
    ASSERT_INT(0, SC_MSG_POST(&mail, m, letter, &l));
    sc_rc_release(m);
    sc_msg_queue_destroy(&mail);
    sc_msg_queue_destroy(&mail);
    PASS();
}

enum { POSTERS = 4, POSTS = 500 };
static int post_grow(void *object) {
    grow_t by = { 1 };
    for (int i = 0; i < POSTS; i++)
        while (SC_MSG_POST(&mail, object, grow, &by) != 0) sc_thread_yield();     /* full */
    sc_rc_release(object);
    return 0;
}
TEST(msg_queue_between_threads) {
    sc_thread_t threads[POSTERS];
    size_t      delivered = 0;
    animal     *a = SC_OBJ_NEW(animal);
    ASSERT(a != NULL);
    ASSERT_INT(0, sc_msg_queue_init(&mail, 16));
    for (int i = 0; i < POSTERS; i++)
        ASSERT_INT(0, sc_thread_start(&threads[i], post_grow, sc_rc_retain(a)));
    while (delivered < POSTERS * POSTS) {
        delivered += sc_msg_dispatch(&mail);            /* only this thread touches the animal */
        sc_thread_yield();
    }
    for (int i = 0; i < POSTERS; i++) ASSERT_INT(0, sc_thread_join(&threads[i], NULL));
    ASSERT_INT(POSTERS * POSTS, a->size);
    ASSERT_INT(1, sc_rc_count(a));
    sc_rc_release(a);
    sc_msg_queue_destroy(&mail);
    PASS();
}

/* ---- components ---- */
typedef struct { char text[16]; } tag;
typedef struct { int n; } borrowed;
static int collars_freed;
static void collar_free(void *c) { collars_freed++; FREE(c); }
static void tag_free(void *t)    { note(((tag*)t)->text); FREE(t); }
SC_COMPONENT(collar, collar_free);
SC_COMPONENT(tag, tag_free);
SC_COMPONENT(borrowed, NULL);
typedef struct { int n; } c1; typedef struct { int n; } c2;
SC_COMPONENT(c1, NULL);
SC_COMPONENT(c2, NULL);

TEST(comp_add_get_remove) {
    events[0] = '\0';
    collars_freed = 0;
    dog *d = SC_OBJ_NEW(dog);
    ASSERT(d != NULL);
    ASSERT(SC_GET_COMPONENT(d, collar) == NULL);
    ASSERT(SC_REMOVE_COMPONENT(d, collar) == NULL);
    collar *c = NEW(collar), *other = NEW(collar);
    tag    *t = NEW(tag);
    borrowed b = { 1 };
    c1 one = { 1 };
    c2 two = { 2 };
    ASSERT(c && other && t);
    c->weight = 42;
    strcpy(t->text, "tag");
    ASSERT_INT(0, SC_ADD_COMPONENT(d, collar, c));
    ASSERT_INT(-1, SC_ADD_COMPONENT(d, collar, other));         /* one of each type */
    ASSERT_INT(-1, SC_ADD_COMPONENT(d, tag, (tag*)NULL));
    ASSERT_INT(0, SC_ADD_COMPONENT(d, tag, t));
    ASSERT_INT(0, SC_ADD_COMPONENT(d, borrowed, &b));
    ASSERT_INT(0, SC_ADD_COMPONENT(d, c1, &one));
    ASSERT_INT(0, SC_ADD_COMPONENT(d, c2, &two));               /* the table grows */
    ASSERT(SC_GET_COMPONENT(d, c2) == &two && SC_GET_COMPONENT(d, tag) == t);
    ASSERT_INT(42, helper_collar_weight(d));
    ASSERT(SC_REMOVE_COMPONENT(d, collar) == c);
    ASSERT(SC_GET_COMPONENT(d, collar) == NULL);
    ASSERT(SC_GET_COMPONENT(d, c2) == &two);
    ASSERT_INT(0, collars_freed);
    FREE(c);
    ASSERT_INT(0, SC_ADD_COMPONENT(d, collar, other));
    sc_rc_release(d);
    ASSERT_INT(1, collars_freed);
    ASSERT_STR("+animal ... +dog -dog -animal tag ", events);   /* components last */
    PASS();
}
static dog *dying;
static int  refused;
static c1   late1; static c2 late2;
static void tag_wants_more(void *unused) {
    (void)unused;
    refused += SC_ADD_COMPONENT(dying, c1, &late1) == -1;
    refused += SC_ADD_COMPONENT(dying, c2, &late2) == -1;
}
typedef struct { int n; } greedy;
SC_COMPONENT(greedy, tag_wants_more);
/* The table of the components must not move while they are destroyed. */
TEST(comp_nothing_is_added_while_they_are_destroyed) {
    borrowed b = { 1 };
    greedy   g = { 1 };
    collars_freed = refused = 0;
    dying = SC_OBJ_NEW(dog);
    collar *c = NEW(collar);
    tag    *t = NEW(tag);
    ASSERT(dying && c && t);
    strcpy(t->text, "tag");
    ASSERT_INT(0, SC_ADD_COMPONENT(dying, collar, c));
    ASSERT_INT(0, SC_ADD_COMPONENT(dying, tag, t));
    ASSERT_INT(0, SC_ADD_COMPONENT(dying, borrowed, &b));
    ASSERT_INT(0, SC_ADD_COMPONENT(dying, greedy, &g));          /* now the table is full */
    sc_rc_release(dying);
    ASSERT_INT(2, refused);
    ASSERT_INT(1, collars_freed);
    PASS();
}
TEST(comp_memory) {
    borrowed b = { 1 };
    stone *s = SC_OBJ_NEW(stone);
    ASSERT(s != NULL);
    sc_test_fail_alloc(0);
    ASSERT_INT(-1, SC_ADD_COMPONENT(s, borrowed, &b));
    ASSERT(SC_GET_COMPONENT(s, borrowed) == NULL);
    long before = sc_test_live_allocs();
    SC_WITH_STACK(512) {                                        /* not in the stack buffer */
        ASSERT_INT(0, SC_ADD_COMPONENT(s, borrowed, &b));
    }
    ASSERT(sc_test_live_allocs() > before);
    ASSERT(SC_GET_COMPONENT(s, borrowed) == &b);
    sc_rc_release(s);
    SC_WITH_STACK(2048) {                                       /* in it, like the object */
        before = sc_test_live_allocs();
        s = SC_OBJ_NEW(stone);
        ASSERT(s != NULL);
        SC_WITH_HEAP() { ASSERT_INT(0, SC_ADD_COMPONENT(s, borrowed, &b)); }
        ASSERT_INT(before, sc_test_live_allocs());
        ASSERT(SC_GET_COMPONENT(s, borrowed) == &b);
        sc_rc_release(s);
    }
    PASS();
}

void obj_suite(void);
void obj_suite(void) {
    RUN_TEST(iface_calls);
    RUN_TEST(iface_missing_function_ends_the_program);
    RUN_TEST(obj_construct_and_destruct_in_order);
    RUN_TEST(obj_failed_constructors);
    RUN_TEST(obj_types_and_casts);
    RUN_TEST(obj_finds_wrong_pointers);
    RUN_TEST(obj_in_an_arena);
    RUN_TEST(msg_send);
    RUN_TEST(msg_data_is_aligned);
    RUN_TEST(msg_queue);
    RUN_TEST(msg_queue_between_threads);
    RUN_TEST(comp_add_get_remove);
    RUN_TEST(comp_nothing_is_added_while_they_are_destroyed);
    RUN_TEST(comp_memory);
}
