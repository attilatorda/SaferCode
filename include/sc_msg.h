#ifndef SC_MSG_H
#define SC_MSG_H

/*
 * sc_msg.h
 * Messages: ask an object to do something without knowing whether it can.
 *
 * @sc_version 2.0.1
 *
 *   typedef struct { int dx, dy; } move_t;
 *   SC_MSG_DEFINE(move, move_t);                 // with data
 *   SC_MSG_DEFINE(save);                         // without
 *
 *   static int widget_move(void *self, const sc_msg_t *msg) {
 *       const move_t *by = msg->data;
 *       ((widget*)self)->x += by->dx;
 *       return 0;
 *   }
 *   SC_CLASS(widget, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(move, widget_move)));
 *
 *   move_t by = { 5, 0 };
 *   SC_MSG_SEND(w, move, &by);                   // 0, what widget_move returned
 *   SC_MSG_SEND(w, save);                        // -1: nobody knows how
 *
 * An object looks for a handler in its class, then in the parents. If there is
 * none, the nearest `unhandled` function gets the message: it can pass it on to
 * another object, record it, or return -1. This is what makes proxies possible.
 *
 * Messages can also wait in a queue, for another thread or for later:
 *
 *   sc_msg_queue_t queue;
 *   sc_msg_queue_init(&queue, 100);
 *   SC_MSG_POST(&queue, w, move, &by);           // copies the data, keeps w alive
 *   sc_msg_dispatch(&queue);                     // the thread that owns the objects
 *
 * Use a signal (sc_signal.h) if the sender defines what happens and anyone may
 * listen, an interface (sc_iface.h) if the receiver must be able to do it, and a
 * message if it is fine that it cannot.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_obj.h"
#include "sc_panic.h"
#include "sc_rc.h"
#include "sc_ringbuf.h"

/* Posted data up to this size does not need an allocation. */
#ifndef SC_MSG_INLINE_BYTES
#  define SC_MSG_INLINE_BYTES 48
#endif

SC_HEADER_BEGIN

/* One per kind of message and program; its address identifies the kind. */
typedef struct { const char *name; size_t size; } sc_msg_type_t;

typedef struct sc_msg {
    const sc_msg_type_t *type;
    void                *data;     /* what the sender passed; NULL if there is none */
    size_t               size;
} sc_msg_t;

typedef struct sc_msg_handler {
    const sc_msg_type_t *type;
    int (*handle)(void *self, const sc_msg_t *msg);
} sc_msg_handler_t;

/* At file level, usually in a header: SC_MSG_DEFINE(name) or
 * SC_MSG_DEFINE(name, type of the data). */
#define SC_MSG_DEFINE(...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_MSG_DEFINE_0, _SC_MSG_DEFINE_1, __VA_ARGS__)(__VA_ARGS__))
#define _SC_MSG_DEFINE_0(name)       SC_SHARED const sc_msg_type_t SC_Msg_##name = { #name, 0 }
#define _SC_MSG_DEFINE_1(name, type) SC_SHARED const sc_msg_type_t SC_Msg_##name = { #name, sizeof(type) }
#define SC_MSG_ID(name) (&SC_Msg_##name)

/* For SC_CLASS: .messages = SC_MESSAGES(SC_MSG_HANDLER(name, function), ...) */
#define SC_MESSAGES(...) (const sc_msg_handler_t[]){ __VA_ARGS__, { NULL, NULL } }
#define SC_MSG_HANDLER(name, function) { &SC_Msg_##name, (function) }

/* ======================================================================
 * Sending
 * ====================================================================== */

/* Deliver a message now, as it is. Use this to pass on a message in `unhandled`:
 * return sc_msg_deliver(target, msg); -1 if the object does not know it. */
static inline int sc_msg_deliver(void *object, const sc_msg_t *msg) {
    const sc_class_t *first = sc_obj_class(object);
    for (const sc_class_t *cls = first; cls; cls = cls->parent)
        for (const sc_msg_handler_t *h = cls->messages; h && h->type; h++)
            if (h->type == msg->type) return h->handle(object, msg);
    for (const sc_class_t *cls = first; cls; cls = cls->parent)
        if (cls->unhandled) return cls->unhandled(object, msg);
    return -1;
}

static inline int _sc_msg_size_ok(const sc_msg_type_t *type, const void *data, size_t size) {
    if (size == type->size && (data || size == 0)) return 1;
    sc_panicf("message \"%s\" has %zu bytes of data, not %zu", type->name, type->size, data ? size : 0);
    return 0;
}

/* Send data of `size` bytes, which must be the size of the message's type. */
static inline int sc_msg_send(void *object, const sc_msg_type_t *type, void *data, size_t size) {
    sc_msg_t msg;
    if (!_sc_msg_size_ok(type, data, size)) return -1;
    msg.type = type;
    msg.data = data;
    msg.size = size;
    return sc_msg_deliver(object, &msg);
}

/* SC_MSG_SEND(object, name) or SC_MSG_SEND(object, name, &data). Returns what
 * the handler returned, or -1 if there is none. Handlers may change the data. */
#define SC_MSG_SEND(object, ...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_MSG_SEND_0, _SC_MSG_SEND_1, __VA_ARGS__)(object, __VA_ARGS__))
#define _SC_MSG_SEND_0(object, name)       sc_msg_send((object), &SC_Msg_##name, NULL, 0)
#define _SC_MSG_SEND_1(object, name, data) sc_msg_send((object), &SC_Msg_##name, (data), sizeof *(data))

/* ======================================================================
 * Queues
 * ====================================================================== */
typedef struct {
    void                *object;       /* an owner of it, until it is delivered */
    const sc_msg_type_t *type;
    void                *large;        /* data that does not fit below */
    union { _Alignas(2 * sizeof(void*)) unsigned char bytes[SC_MSG_INLINE_BYTES]; } small;   /* like malloc() */
} _sc_msg_posted_t;

typedef struct { sc_queue_t queue; } sc_msg_queue_t;

/* Room for `capacity` messages, from the current scope. 0, or -1 if out of memory. */
static inline int sc_msg_queue_init(sc_msg_queue_t *q, size_t capacity) {
    return SC_QUEUE_INIT(&q->queue, _sc_msg_posted_t, capacity);
}

/* Copy a message into the queue. Any thread may do that, as long as it owns a
 * reference to the object. Never waits: -1 if the queue is full or closed, or if
 * memory runs out. */
static inline int sc_msg_post(sc_msg_queue_t *q, void *object, const sc_msg_type_t *type,
                              const void *data, size_t size) {
    _sc_msg_posted_t m;
    if (!object || !_sc_msg_size_ok(type, data, size)) return -1;
    memset(&m, 0, sizeof m);
    m.type = type;
    if (size > sizeof m.small) {
        m.large = SC_ALLOC_FROM(sc_heap_allocator(), size);
        if (!m.large) return -1;
        memcpy(m.large, data, size);
    } else if (size > 0) {
        memcpy(m.small.bytes, data, size);
    }
    m.object = sc_rc_retain(object);
    if (m.object && sc_queue_try_push(&q->queue, &m) == 0) return 0;
    SC_CTX_FREE(m.large);
    sc_rc_release(m.object);
    return -1;
}

/* SC_MSG_POST(&queue, object, name) or SC_MSG_POST(&queue, object, name, &data) */
#define SC_MSG_POST(queue, object, ...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_MSG_POST_0, _SC_MSG_POST_1, __VA_ARGS__)(queue, object, __VA_ARGS__))
#define _SC_MSG_POST_0(queue, object, name)       sc_msg_post((queue), (object), &SC_Msg_##name, NULL, 0)
#define _SC_MSG_POST_1(queue, object, name, data) \
    sc_msg_post((queue), (object), &SC_Msg_##name, (data), sizeof *(data))

static inline void _sc_msg_finish(_sc_msg_posted_t *m, int deliver) {
    if (deliver)
        (void)sc_msg_send(m->object, m->type,
                          m->large ? m->large : m->type->size > 0 ? m->small.bytes : NULL, m->type->size);
    SC_CTX_FREE(m->large);
    sc_rc_release(m->object);
}

/* Deliver what is waiting now, in order, and return how many messages that were.
 * Messages that handlers post meanwhile have to wait for the next call, so this
 * always ends. Call it once per frame or whenever there is time. */
static inline size_t sc_msg_dispatch(sc_msg_queue_t *q) {
    _sc_msg_posted_t m;
    size_t n = sc_queue_count(&q->queue), done = 0;
    while (done < n && sc_queue_try_pop(&q->queue, &m) == 0) {
        _sc_msg_finish(&m, 1);
        done++;
    }
    return done;
}

/* Wait for messages and deliver them until the queue is closed and empty. */
static inline void sc_msg_run(sc_msg_queue_t *q) {
    _sc_msg_posted_t m;
    while (sc_queue_pop(&q->queue, &m) == 0) _sc_msg_finish(&m, 1);
}

/* Accept no more messages. */
static inline void sc_msg_queue_close(sc_msg_queue_t *q) { sc_queue_close(&q->queue); }

/* Forget the messages that were not delivered. No thread may use the queue. */
static inline void sc_msg_queue_destroy(sc_msg_queue_t *q) {
    _sc_msg_posted_t m;
    while (q->queue.items && sc_queue_try_pop(&q->queue, &m) == 0) _sc_msg_finish(&m, 0);
    sc_queue_destroy(&q->queue);
}

SC_HEADER_END

#define SC_MSG_VERSION_MAJOR 2
#define SC_MSG_VERSION_MINOR 0
#define SC_MSG_VERSION_PATCH 1

#endif /* SC_MSG_H */
