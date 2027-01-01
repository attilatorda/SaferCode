#ifndef HELPER_CLASSES_H
#define HELPER_CLASSES_H

/* Classes, interfaces and messages that two .c files share. */
#include "sc_comp.h"
#include "sc_msg.h"
#include "sc_obj.h"

SC_INTERFACE(speaker,
    const char *(*speak)(const void *self);
    int         (*repeat)(void *self, int times, const char *what);
);
typedef struct { int by; } grow_t;
SC_MSG_DEFINE(grow, grow_t);
SC_MSG_DEFINE(sleep);

typedef struct { SC_EXTENDS(sc_obj); int legs, size; } animal;
typedef struct { SC_EXTENDS(animal); char *name; }     dog;
SC_CLASS_DECLARE(animal);
SC_CLASS_DECLARE(dog);

typedef struct { int weight; } collar;
SC_COMPONENT_DECLARE(collar);

/* in helper_tu.c */
int         helper_is_dog(void *object);
const char *helper_speak(void *object);
int         helper_grow(void *object, int by);
int         helper_collar_weight(void *object);

#endif /* HELPER_CLASSES_H */
