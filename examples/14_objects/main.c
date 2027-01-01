/*
 * The widgets of a small text interface: classes, an interface, a signal,
 * messages and a component.
 */
#include <stdio.h>
#include <string.h>

#include "sc_comp.h"
#include "sc_msg.h"
#include "sc_obj.h"
#include "sc_signal.h"
#include "sc_string.h"

/* ---- what every widget can do ------------------------------------------- */
SC_INTERFACE(drawable,
    void (*draw)(const void *self);
);

/* ---- widget: the parent of all others ----------------------------------- */
typedef struct { SC_EXTENDS(sc_obj); int x, y; } widget;

typedef struct { int dx, dy; } move_t;
SC_MSG_DEFINE(move, move_t);

static int widget_move(void *self, const sc_msg_t *msg) {
    widget       *w  = self;
    const move_t *by = msg->data;
    w->x += by->dx;
    w->y += by->dy;
    return 0;
}
static void widget_draw(const void *self) {
    const widget *w = self;
    printf("%s at %d,%d\n", sc_obj_class_name(self), w->x, w->y);
}
SC_IMPLEMENT(drawable, widget, .draw = widget_draw);
SC_CLASS(widget, sc_obj,
         .interfaces = SC_INTERFACES(SC_IMPL(drawable, widget)),
         .messages   = SC_MESSAGES(SC_MSG_HANDLER(move, widget_move)));

/* ---- spacer: adds nothing, so it needs nothing --------------------------- */
typedef struct { SC_EXTENDS(widget); } spacer;
SC_CLASS(spacer, widget);

/* ---- button: draws itself, and tells others when it is pressed ----------- */
SC_SIGNAL_DEFINE(pressed, const char *label);
typedef struct { SC_EXTENDS(widget); char *label; pressed_t on_press; } button;

static void button_draw(const void *self) {
    const button *b = self;
    printf("[%s] at %d,%d\n", b->label, b->base.x, b->base.y);
}
static void button_destruct(void *self) { FREE(((button*)self)->label); }

SC_IMPLEMENT(drawable, button, .draw = button_draw);
SC_CLASS(button, widget, .destruct = button_destruct,
         .interfaces = SC_INTERFACES(SC_IMPL(drawable, button)));

static button *button_new(const char *label) {
    button *b = SC_OBJ_NEW(button);
    if (b && !(b->label = sc_cstr_concat(label, ""))) {
        sc_rc_release(b);
        return NULL;
    }
    return b;
}

/* ---- a component: some widgets have a hint ------------------------------- */
typedef struct { const char *text; } hint;
SC_COMPONENT(hint, NULL);                       /* not owned: it is a static variable */

/* ------------------------------------------------------------------------- */
static void count_press(void *user, const char *label) {
    ++*(int*)user;
    printf("%s was pressed\n", label);
}

static void draw_all(void *const *widgets, size_t count) {
    for (size_t i = 0; i < count; i++) {
        drawable d = SC_OBJ_AS(widgets[i], drawable);
        SC_CALL(d, draw);
        hint *h = SC_GET_COMPONENT(widgets[i], hint);
        if (h) printf("  (%s)\n", h->text);
    }
}

int main(void) {
    static hint    save_hint = { "Ctrl+S" };
    button        *save      = button_new("Save");
    spacer        *space     = SC_OBJ_NEW(spacer);
    void          *all[]     = { save, space };
    int            presses   = 0, rc = 1;
    sc_msg_queue_t later;

    if (sc_msg_queue_init(&later, 16) != 0 || !save || !space) goto done;
    if (SC_ADD_COMPONENT(save, hint, &save_hint) != 0) goto done;
    if (pressed_connect(&save->on_press, count_press, &presses) < 0) goto done;

    draw_all(all, 2);
    for (size_t i = 0; i < 2; i++) {
        button *b = SC_CAST(all[i], button);    /* NULL for the spacer */
        if (b) SC_SIGNAL_EMIT(&b->on_press, b->label);
    }

    move_t by = { 3, 1 };
    SC_MSG_SEND(space, move, &by);              /* now */
    SC_MSG_POST(&later, save, move, &by);       /* when the queue is dispatched */
    printf("%zu message was waiting\n", sc_msg_dispatch(&later));
    draw_all(all, 2);
    rc = presses == 1 && save->base.x == 3 && space->base.y == 1 ? 0 : 1;

done:
    sc_msg_queue_destroy(&later);
    sc_rc_release(save);
    sc_rc_release(space);
    return rc;
}
