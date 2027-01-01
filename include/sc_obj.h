#ifndef SC_OBJ_H
#define SC_OBJ_H

/*
 * sc_obj.h
 * Classes with single inheritance, constructors, destructors and safe casts.
 *
 * @sc_version 1.3.0
 *
 *   typedef struct { SC_EXTENDS(sc_obj); int x, y; }       widget;
 *   typedef struct { SC_EXTENDS(widget); char *label; }    button;
 *
 *   static void button_destruct(void *self) { FREE(((button*)self)->label); }
 *
 *   SC_CLASS(widget, sc_obj);
 *   SC_CLASS(button, widget, .destruct = button_destruct);
 *
 *   button *b = SC_OBJ_NEW(button);         // zeroed, then constructed
 *   widget *w = &b->base;                   // the parent is the first member
 *   b = SC_CAST(w, button);                 // NULL if w is something else
 *   sc_rc_release(b);                       // destructed when the last owner lets go
 *
 * Objects are counted references as in sc_rc.h: use sc_rc_retain, sc_rc_release,
 * sc_rc_weak and AUTO_RC.
 *
 * Constructors run from the oldest parent to the class itself, and destructors
 * the other way round. A constructor returns 0, or -1 if it failed: what has been
 * constructed is then destructed, and SC_OBJ_NEW returns NULL. Constructors take
 * no arguments. Write a function for that:
 *
 *   button *button_new(const char *label) {
 *       button *b = SC_OBJ_NEW(button);
 *       if (b && !(b->label = copy(label))) { sc_rc_release(b); return NULL; }
 *       return b;
 *   }
 *
 * Virtual functions are interfaces (see sc_iface.h) that a class lists. Classes
 * inherit them from their parents and can replace them:
 *
 *   SC_IMPLEMENT(drawable, button, .draw = button_draw);
 *   SC_CLASS(button, widget, .interfaces = SC_INTERFACES(SC_IMPL(drawable, button)));
 *
 *   drawable d = SC_OBJ_AS(w, drawable);
 *   SC_CALL(d, draw, canvas);
 *
 * SC_CLASS belongs into one .c file. To use the class in others, put the struct
 * and SC_CLASS_DECLARE(button); into a header.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <stdint.h>

#include "sc_alloc.h"
#include "sc_iface.h"
#include "sc_panic.h"
#include "sc_rc.h"

SC_HEADER_BEGIN

typedef struct sc_class sc_class_t;
struct sc_msg;
struct sc_msg_handler;
struct sc_components;

/* What an object of any class begins with. */
typedef struct sc_obj {
    const sc_class_t     *cls;
    struct sc_components *components;     /* see sc_comp.h; NULL if it has none */
} sc_obj;

typedef struct {
    const sc_iface_id_t *id;
    const void          *methods;
} sc_class_interface_t;

/* One per class and program; its address identifies the class. */
struct sc_class {
    const char       *name;
    const sc_class_t *parent;             /* NULL for sc_obj */
    size_t            size;
    /* These can be set in SC_CLASS. All are optional. */
    int             (*construct)(void *self);
    void            (*destruct)(void *self);
    const sc_class_interface_t  *interfaces;      /* SC_INTERFACES(...) */
    const struct sc_msg_handler *messages;        /* SC_MESSAGES(...), see sc_msg.h */
    int             (*unhandled)(void *self, const struct sc_msg *msg);
};

/* The class that all others extend. */
SC_SHARED const sc_class_t SC_Class_sc_obj = { "sc_obj", NULL, sizeof(sc_obj), NULL, NULL, NULL, NULL, NULL };

/* ======================================================================
 * Defining classes
 * ====================================================================== */

/* The first member of a class: struct { SC_EXTENDS(widget); char *label; } */
#define SC_EXTENDS(parent) parent base

#define SC_CLASS_DECLARE(type) extern const sc_class_t SC_Class_##type

/* SC_CLASS(type, parent) or SC_CLASS(type, parent, .destruct = ..., ...). Does
 * not compile if the struct does not begin with its parent. */
#define SC_CLASS(type, ...) \
    _SC_EXPAND(_SC_ONE_OR_MORE(_SC_CLASS_0, _SC_CLASS_N, __VA_ARGS__)(type, __VA_ARGS__))
#define _SC_CLASS_0(type, parent_type) _SC_CLASS_N(type, parent_type, .construct = NULL)
#define _SC_CLASS_N(type, parent_type, ...) \
    _SC_STATIC_ASSERT(offsetof(type, base) == 0 && \
                      _Generic(&((type*)0)->base, parent_type*: 1, default: 0), \
                      #type " must begin with SC_EXTENDS(" #parent_type ")"); \
    SC_CLASS_DECLARE(type); \
    const sc_class_t SC_Class_##type = { \
        .name = #type, .parent = &SC_Class_##parent_type, .size = sizeof(type), __VA_ARGS__ }

/* The interfaces of a class: SC_INTERFACES(SC_IMPL(drawable, button), ...) */
#define SC_INTERFACES(...) (const sc_class_interface_t[]){ __VA_ARGS__, { NULL, NULL } }
#define SC_IMPL(iface, type) { &SC_IfaceId_##iface, &SC_Impl_##iface##_##type }

/* ======================================================================
 * Objects
 * ====================================================================== */
struct sc_components { void (*free_all)(struct sc_components *components); };

/* From the class of the object up to the oldest parent. While the functions of a
 * class run, the object counts as one of that class, as in C++: an interface
 * never leads to a child that is not constructed yet, or not any more. */
static inline void _sc_obj_destroy(void *self) {
    sc_obj *object = (sc_obj*)self;
    for (; object->cls->parent; object->cls = object->cls->parent)
        if (object->cls->destruct) object->cls->destruct(self);
    if (object->components) object->components->free_all(object->components);
}

/* Parents first. After a failure, the object is of the last class that succeeded. */
static inline int _sc_obj_construct(sc_obj *object, const sc_class_t *cls) {
    if (!cls->parent) return 0;
    if (_sc_obj_construct(object, cls->parent) != 0) return -1;
    object->cls = cls;
    if (!cls->construct || cls->construct(object) == 0) return 0;
    object->cls = cls->parent;
    return -1;
}

static inline void *_sc_obj_new_at(const sc_class_t *cls, const char *file, int line) {
    sc_obj *object = (sc_obj*)_sc_rc_new_at(cls->size, _sc_obj_destroy, file, line);
    if (!object) return NULL;
    object->cls = &SC_Class_sc_obj;
    if (_sc_obj_construct(object, cls) == 0) return object;
    sc_rc_release(object);
    return NULL;
}

/* A new object with one owner, from the current scope (see sc_alloc.h). NULL if
 * memory runs out or a constructor fails. */
#define SC_OBJ_NEW(type) ((type*)_sc_obj_new_at(&SC_Class_##type, __FILE__, __LINE__))

/* The class of an object. Panics and returns NULL for anything else. */
static inline const sc_class_t *sc_obj_class(const void *object) {
    return object && _sc_rc_open(object, "sc_obj_class") ? ((const sc_obj*)object)->cls : NULL;
}
static inline const char *sc_obj_class_name(const void *object) {
    const sc_class_t *cls = sc_obj_class(object);
    return cls ? cls->name : "NULL";
}

static inline int sc_obj_isa(const void *object, const sc_class_t *wanted) {
    for (const sc_class_t *cls = sc_obj_class(object); cls; cls = cls->parent)
        if (cls == wanted) return 1;
    return 0;
}
/* 1 if the object is of this class or of one that extends it. 0 for NULL. */
#define SC_ISA(object, type) sc_obj_isa((object), &SC_Class_##type)

static inline void *_sc_obj_cast(const void *object, const sc_class_t *wanted) {
    return sc_obj_isa(object, wanted) ? (void*)(uintptr_t)object : NULL;
}
/* The object as another class of its family, or NULL if it is not one. */
#define SC_CAST(object, type) ((type*)_sc_obj_cast((object), &SC_Class_##type))

static inline const void *_sc_obj_methods(const void *object, const sc_iface_id_t *id) {
    for (const sc_class_t *cls = sc_obj_class(object); cls; cls = cls->parent)
        for (const sc_class_interface_t *i = cls->interfaces; i && i->id; i++)
            if (i->id == id) return i->methods;
    return NULL;
}
/* The object as an interface. The class that is nearest to the object decides
 * all of its functions. If there is none, `methods` is NULL and SC_CALL panics. */
#define SC_OBJ_AS(object, iface) \
    ((iface){ (object), (const SC_Iface_##iface*)_sc_obj_methods((object), &SC_IfaceId_##iface) })

SC_HEADER_END

#define SC_OBJ_VERSION_MAJOR 1
#define SC_OBJ_VERSION_MINOR 3
#define SC_OBJ_VERSION_PATCH 0

#endif /* SC_OBJ_H */
