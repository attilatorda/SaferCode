#ifndef SC_COMP_H
#define SC_COMP_H

/*
 * sc_comp.h
 * Components: give single objects an extra ability, without a new class.
 *
 * @sc_version 2.0.1
 *
 *   typedef struct { char text[40]; } tooltip;
 *   static void tooltip_free(void *t) { FREE(t); }
 *   SC_COMPONENT(tooltip, tooltip_free);              // at file level
 *
 *   tooltip *t = NEW(tooltip);
 *   if (t && SC_ADD_COMPONENT(w, tooltip, t) != 0) FREE(t);
 *   ...
 *   tooltip *found = SC_GET_COMPONENT(w, tooltip);    // NULL if it has none
 *
 * Works with every object from sc_obj.h. An object has at most one component of
 * each type. It owns its components: when it is destroyed, the function you named
 * is called for each, after the destructors of its classes. Pass NULL instead of a
 * function if somebody else owns them.
 *
 * SC_COMPONENT belongs into one .c file. To use the component in others, put the
 * struct and SC_COMPONENT_DECLARE(tooltip); into a header.
 */

#include "sc_platform.h"   /* first: it selects the system's feature set */

#include <stddef.h>
#include <string.h>

#include "sc_alloc.h"
#include "sc_obj.h"

SC_HEADER_BEGIN

/* One per component type and program; its address identifies the type. */
typedef struct { const char *name; void (*destroy)(void *component); } sc_comp_type_t;

#define SC_COMPONENT_DECLARE(type) extern const sc_comp_type_t SC_Comp_##type
#define SC_COMPONENT(type, destroy) \
    SC_COMPONENT_DECLARE(type); \
    const sc_comp_type_t SC_Comp_##type = { #type, (destroy) }

typedef struct {
    struct sc_components head;         /* must stay first */
    size_t count, capacity;
    struct { const sc_comp_type_t *type; void *component; } entry[];
} _sc_comp_table_t;

static inline void _sc_comp_free_all(struct sc_components *components) {
    _sc_comp_table_t *t = (_sc_comp_table_t*)(void*)components;
    t->capacity = 0;                   /* no new ones: the table would move */
    while (t->count > 0) {             /* the newest first */
        t->count--;
        if (t->entry[t->count].type->destroy) t->entry[t->count].type->destroy(t->entry[t->count].component);
    }
    SC_CTX_FREE(t);
}

static inline _sc_comp_table_t *_sc_comp_table(const void *object) {
    return sc_obj_class(object) ? (_sc_comp_table_t*)(void*)((const sc_obj*)object)->components : NULL;
}

static inline int _sc_comp_add(void *object, const sc_comp_type_t *type, void *component) {
    _sc_comp_table_t *t = _sc_comp_table(object);
    if (!component || !sc_obj_class(object) || (t && t->capacity == 0)) return -1;
    for (size_t i = 0; t && i < t->count; i++)
        if (t->entry[i].type == type) return -1;
    if (!t || t->count == t->capacity) {
        /* The table lives where the object lives, whatever the scope is now. */
        sc_allocator_t *memory = _sc_block_owner((sc_weak_t*)object - 1);
        size_t capacity = t ? t->capacity * 2 : 4;
        _sc_comp_table_t *bigger = (_sc_comp_table_t*)_sc_realloc_at(
            memory, t, sizeof *t + capacity * sizeof t->entry[0], __FILE__, __LINE__);
        if (!bigger) return -1;
        if (!t) { bigger->head.free_all = _sc_comp_free_all; bigger->count = 0; }
        bigger->capacity = capacity;
        t = bigger;
        ((sc_obj*)object)->components = &t->head;
    }
    t->entry[t->count].type      = type;
    t->entry[t->count].component = component;
    t->count++;
    return 0;
}

static inline void *_sc_comp_get(const void *object, const sc_comp_type_t *type) {
    const _sc_comp_table_t *t = _sc_comp_table(object);
    for (size_t i = 0; t && i < t->count; i++)
        if (t->entry[i].type == type) return t->entry[i].component;
    return NULL;
}

static inline void *_sc_comp_remove(void *object, const sc_comp_type_t *type) {
    _sc_comp_table_t *t = _sc_comp_table(object);
    for (size_t i = 0; t && i < t->count; i++) {
        if (t->entry[i].type != type) continue;
        void *component = t->entry[i].component;
        memmove(&t->entry[i], &t->entry[i + 1], (t->count - i - 1) * sizeof t->entry[0]);
        t->count--;
        return component;
    }
    return NULL;
}

/* The object now owns the component. 0 on success. -1 if it has one of this type
 * already, if its components are just being destroyed, or if memory runs out; the
 * component is then still yours. */
#define SC_ADD_COMPONENT(object, type, component) \
    _sc_comp_add((object), &SC_Comp_##type, 1 ? (component) : (type*)0)
/* A pointer to the component, or NULL. */
#define SC_GET_COMPONENT(object, type) ((type*)_sc_comp_get((object), &SC_Comp_##type))
/* Take the component back, or NULL. It is not destroyed. */
#define SC_REMOVE_COMPONENT(object, type) ((type*)_sc_comp_remove((object), &SC_Comp_##type))

SC_HEADER_END

#define SC_COMP_VERSION_MAJOR 2
#define SC_COMP_VERSION_MINOR 0
#define SC_COMP_VERSION_PATCH 1

#endif /* SC_COMP_H */
