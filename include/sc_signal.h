#ifndef SC_SIGNAL_H
#define SC_SIGNAL_H

/*
 * sc_signal.h
 * Signals: tell any number of listeners that something happened.
 *
 * @sc_version 1.3.0
 *
 *   SC_SIGNAL_DEFINE(clicked, int x, int y);     // at file level
 *
 *   typedef struct { clicked_t on_click; } button_t;
 *   static void save(void *document, int x, int y) { ... }
 *
 *   button_t b = { 0 };                          // zeros are a valid signal
 *   int id = clicked_connect(&b.on_click, save, &document);
 *   SC_SIGNAL_EMIT(&b.on_click, 10, 20);         // calls save(&document, 10, 20)
 *   clicked_disconnect(&b.on_click, id);
 *
 * The compiler checks the types of listeners and arguments. A signal without
 * arguments is SC_SIGNAL_DEFINE(closed); and SC_SIGNAL_EMIT(&on_close);
 *
 * Listeners are called in the order in which they were connected. While a signal
 * is being emitted, they may connect and disconnect, themselves or others, and
 * emit it again:
 *   - a listener that was disconnected is not called any more
 *   - a new listener is called from the next time on
 * They must not free the signal. If a listener may release the object that the
 * signal belongs to, hold a reference while you emit (see sc_rc.h).
 *
 * Disconnect a listener before the data it uses goes away.
 *
 * A signal has room for 8 listeners and never allocates memory. Define
 * SC_SIGNAL_SLOTS for another default, or use SC_SIGNAL_DEFINE_N(name, slots, ...).
 * It belongs to one thread.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <limits.h>
#include <stddef.h>

#ifndef SC_SIGNAL_SLOTS
#  define SC_SIGNAL_SLOTS 8
#endif

/* Defines the types <name>_t and <name>_fn and these functions:
 *   int  <name>_connect(name_t *, name_fn listener, void *user)
 *                       a number above 0, or -1 if there is no room
 *   int  <name>_disconnect(name_t *, int id)       0, or -1 if it is not connected
 *   int  <name>_disconnect_user(name_t *, const void *user)
 *                       all listeners with this data; returns how many
 *   int  <name>_count(const name_t *)
 */
#define SC_SIGNAL_DEFINE(...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_SIGNAL_DEFINE_0, _SC_SIGNAL_DEFINE_MORE, __VA_ARGS__)(__VA_ARGS__))
#define _SC_SIGNAL_DEFINE_0(name) \
    typedef void (*name##_fn)(void *user); _SC_SIGNAL_TYPE(name, SC_SIGNAL_SLOTS)
#define _SC_SIGNAL_DEFINE_MORE(name, ...) \
    typedef void (*name##_fn)(void *user, __VA_ARGS__); _SC_SIGNAL_TYPE(name, SC_SIGNAL_SLOTS)

/* The same with room for `slots` listeners. */
#define SC_SIGNAL_DEFINE_N(name, ...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_SIGNAL_DEFINE_N_0, _SC_SIGNAL_DEFINE_N_MORE, __VA_ARGS__)(name, __VA_ARGS__))
#define _SC_SIGNAL_DEFINE_N_0(name, slots) \
    typedef void (*name##_fn)(void *user); _SC_SIGNAL_TYPE(name, slots)
#define _SC_SIGNAL_DEFINE_N_MORE(name, slots, ...) \
    typedef void (*name##_fn)(void *user, __VA_ARGS__); _SC_SIGNAL_TYPE(name, slots)

/* While it is being emitted, slots only ever get empty. They move together when
 * the outermost emission has ended. */
#define _SC_SIGNAL_TYPE(name, slots) \
    typedef struct { \
        int count, last_id, emitting; \
        struct { name##_fn fn; void *user; int id; } slot[slots]; \
    } name##_t; \
    _SC_GENERATED void name##_tidy(name##_t *s) { \
        int kept = 0; \
        if (s->emitting > 0) return; \
        for (int i = 0; i < s->count; i++) \
            if (s->slot[i].fn) { if (i != kept) s->slot[kept] = s->slot[i]; kept++; } \
        s->count = kept; \
    } \
    _SC_GENERATED int name##_connect(name##_t *s, name##_fn listener, void *user) { \
        if (!listener || s->count >= (int)(slots) || s->last_id == INT_MAX) return -1; \
        s->slot[s->count].fn   = listener; \
        s->slot[s->count].user = user; \
        s->slot[s->count].id   = ++s->last_id; \
        s->count++; \
        return s->last_id; \
    } \
    _SC_GENERATED int name##_disconnect(name##_t *s, int id) { \
        for (int i = 0; i < s->count; i++) \
            if (s->slot[i].fn && s->slot[i].id == id) { s->slot[i].fn = NULL; name##_tidy(s); return 0; } \
        return -1; \
    } \
    _SC_GENERATED int name##_disconnect_user(name##_t *s, const void *user) { \
        int n = 0; \
        for (int i = 0; i < s->count; i++) \
            if (s->slot[i].fn && s->slot[i].user == user) { s->slot[i].fn = NULL; n++; } \
        name##_tidy(s); \
        return n; \
    } \
    _SC_GENERATED int name##_count(const name##_t *s) { \
        int n = 0; \
        for (int i = 0; i < s->count; i++) n += s->slot[i].fn != NULL; \
        return n; \
    } \
    typedef int name##_needs_a_semicolon

/* SC_SIGNAL_EMIT(&signal, arguments...) calls all listeners. The pointer is
 * evaluated several times, and the arguments once for each listener. */
#define SC_SIGNAL_EMIT(...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_SIGNAL_EMIT_0, _SC_SIGNAL_EMIT_N, __VA_ARGS__)(__VA_ARGS__))
#define _SC_SIGNAL_EMIT_0(signal)      _SC_SIGNAL_LOOP(signal, ((signal)->slot[_sc_i].user))
#define _SC_SIGNAL_EMIT_N(signal, ...) _SC_SIGNAL_LOOP(signal, ((signal)->slot[_sc_i].user, __VA_ARGS__))
#define _SC_SIGNAL_LOOP(signal, arguments) \
    do { \
        int _sc_n = (signal)->count;      /* without the ones that are added now */ \
        (signal)->emitting++; \
        for (int _sc_i = 0; _sc_i < _sc_n; _sc_i++) \
            if ((signal)->slot[_sc_i].fn) (signal)->slot[_sc_i].fn arguments; \
        if (--(signal)->emitting == 0) { \
            int _sc_kept = 0; \
            for (int _sc_i = 0; _sc_i < (signal)->count; _sc_i++) \
                if ((signal)->slot[_sc_i].fn) { \
                    if (_sc_i != _sc_kept) (signal)->slot[_sc_kept] = (signal)->slot[_sc_i]; \
                    _sc_kept++; \
                } \
            (signal)->count = _sc_kept; \
        } \
    } while (0)

#define SC_SIGNAL_VERSION_MAJOR 1
#define SC_SIGNAL_VERSION_MINOR 3
#define SC_SIGNAL_VERSION_PATCH 0

#endif /* SC_SIGNAL_H */
