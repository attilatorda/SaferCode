# Objects

Classes, interfaces, signals and messages, for programs that are built from many
kinds of things: widgets, game entities, plug-ins. Each header works without the
ones below it, and nothing has to be registered or set up when the program starts.

| You want | Use | Header |
|---|---|---|
| call a function without knowing the type | an interface | `sc_iface.h` |
| types that build on each other, and safe casts | a class | `sc_obj.h` |
| tell others that something happened | a signal | `sc_signal.h` |
| ask an object for something it may not know, or ask later | a message | `sc_msg.h` |
| add something to single objects | a component | `sc_comp.h` |

## Interfaces

```c
#include "sc_iface.h"
#include <stdio.h>

SC_INTERFACE(shape,
    double (*area)(const void *self);
    void   (*scale)(void *self, double factor);
);

typedef struct { double radius; } circle;
static double circle_area(const void *self) {
    const circle *c = self;
    return 3.14159 * c->radius * c->radius;
}
static void circle_scale(void *self, double factor) { ((circle*)self)->radius *= factor; }
SC_IMPLEMENT(shape, circle, .area = circle_area, .scale = circle_scale);

int main(void) {
    circle c = { 2.0 };
    shape  s = SC_AS(shape, circle, &c);
    SC_CALL(s, scale, 1.5);
    printf("%.1f\n", SC_CALL(s, area));
    return 0;
}
```

A `shape` is two pointers: the object and its functions. `circle` itself stays as it
is, so you can add an interface to a type from another library. The compiler checks
arguments and results.

Calling a function that a type does not implement stops the program with a message.
Ask with `SC_HAS(s, scale)` if that is allowed to happen.

## Classes

A class begins with its parent. `SC_CLASS` adds what the compiler cannot know:

```c
#include "sc_obj.h"
#include "sc_string.h"

typedef struct { SC_EXTENDS(sc_obj); int x, y; }    widget;
typedef struct { SC_EXTENDS(widget); char *label; } button;

static void button_destruct(void *self) { FREE(((button*)self)->label); }

SC_CLASS(widget, sc_obj);
SC_CLASS(button, widget, .destruct = button_destruct);

button *button_new(const char *label) {
    button *b = SC_OBJ_NEW(button);
    if (b && !(b->label = sc_cstr_concat(label, ""))) { sc_rc_release(b); return NULL; }
    return b;
}

void example(void) {
    button *b = button_new("Save");
    if (!b) return;
    widget *w = &b->base;                  /* to the parent: always right */
    b = SC_CAST(w, button);                /* to a child: NULL if it is something else */
    if (SC_ISA(w, button)) printf("%s %s\n", sc_obj_class_name(w), b->label);
    sc_rc_release(w);
}
```

- A new object is filled with zeros and comes from the current
  [allocation scope](Context-Aware-Allocation).
- Objects count their owners, like everything from [`sc_rc.h`](Containers):
  `sc_rc_retain`, `sc_rc_release`, `sc_rc_weak` and `AUTO_RC` work with them.
- Set `.construct` to a function that returns 0, or -1 if it failed. Constructors run
  from the oldest parent down, destructors the other way round. If one fails, only
  what was constructed is destructed, and `SC_OBJ_NEW` returns `NULL`.
- A struct that does not begin with the parent you named does not compile.

To share a class between files, put the struct and `SC_CLASS_DECLARE(button);` into a
header, and `SC_CLASS` into one `.c` file.

## Virtual functions

List interfaces in the class. Children inherit them and can bring their own:

<!-- needs: typedef struct { SC_EXTENDS(sc_obj); int x; } widget; typedef struct { SC_EXTENDS(widget); int on; } button; -->
```c
#include "sc_obj.h"

SC_INTERFACE(drawable, void (*draw)(const void *self););

static void widget_draw(const void *self) { printf("widget at %d\n", ((const widget*)self)->x); }
static void button_draw(const void *self) { widget_draw(self); puts("  with a button"); }

SC_IMPLEMENT(drawable, widget, .draw = widget_draw);
SC_IMPLEMENT(drawable, button, .draw = button_draw);

SC_CLASS(widget, sc_obj, .interfaces = SC_INTERFACES(SC_IMPL(drawable, widget)));
SC_CLASS(button, widget, .interfaces = SC_INTERFACES(SC_IMPL(drawable, button)));

void draw(void *any_widget) {
    drawable d = SC_OBJ_AS(any_widget, drawable);
    SC_CALL(d, draw);
}
```

`SC_OBJ_AS` searches the class and its parents, so keep the result if you call it in
a loop. A class replaces an interface as a whole: list the parent's functions again
if you want to keep some of them. While a constructor or destructor runs, the object
counts as one of that class, as in C++.

## Signals

```c
#include "sc_signal.h"
#include <stdio.h>

SC_SIGNAL_DEFINE(clicked, int x, int y);

static void show(void *name, int x, int y) { printf("%s: %d, %d\n", (char*)name, x, y); }

int main(void) {
    clicked_t on_click = { 0 };                     /* usually a member of a struct */
    int id = clicked_connect(&on_click, show, "first");
    if (id < 0) return 1;                           /* no room */
    SC_SIGNAL_EMIT(&on_click, 10, 20);
    clicked_disconnect(&on_click, id);
    return 0;
}
```

Listeners may connect and disconnect, themselves or others, while the signal is being
emitted. One that was disconnected is not called any more; a new one is called from
the next time on. `clicked_disconnect_user(&on_click, data)` removes all listeners
with this data: call it before the data goes away.

A signal has room for 8 listeners and never allocates. For more, use
`SC_SIGNAL_DEFINE_N(clicked, 32, int x, int y)`.

## Messages

<!-- needs: typedef struct { SC_EXTENDS(sc_obj); int x; } widget; -->
```c
#include "sc_msg.h"

typedef struct { int dx; } move_t;
SC_MSG_DEFINE(move, move_t);
SC_MSG_DEFINE(save);                                /* without data */

static int widget_move(void *self, const sc_msg_t *msg) {
    ((widget*)self)->x += ((const move_t*)msg->data)->dx;
    return 0;
}
SC_CLASS(widget, sc_obj, .messages = SC_MESSAGES(SC_MSG_HANDLER(move, widget_move)));

void example(widget *w, sc_msg_queue_t *queue) {
    move_t by = { 5 };
    SC_MSG_SEND(w, move, &by);                      /* now; returns what the handler does */
    if (SC_MSG_SEND(w, save) == -1) puts("widgets cannot be saved");
    SC_MSG_POST(queue, w, move, &by);               /* when the queue is dispatched */
}
```

A message goes to the handler of the nearest class. If no class has one, the
`.unhandled` function of the nearest class gets it. It can pass the message on with
`return sc_msg_deliver(other, msg);`.

A queue lets [threads](Threads) talk to objects that belong to another thread. Any
thread posts; the owner calls `sc_msg_dispatch` once per frame, or `sc_msg_run` to
wait for messages until the queue is closed. Posted data is copied, and the object
stays alive until its messages have been delivered.

## Components

<!-- needs: typedef struct { SC_EXTENDS(sc_obj); int x; } widget; -->
```c
#include "sc_comp.h"

typedef struct { char text[40]; } tooltip;
static void tooltip_free(void *t) { FREE(t); }
SC_COMPONENT(tooltip, tooltip_free);

int add_tooltip(widget *w, const char *text) {
    tooltip *t = NEW(tooltip);
    if (!t) return -1;
    snprintf(t->text, sizeof t->text, "%s", text);
    if (SC_ADD_COMPONENT(w, tooltip, t) == 0) return 0;
    FREE(t);                                        /* it had one already */
    return -1;
}
void show_tooltip(const widget *w) {
    tooltip *t = SC_GET_COMPONENT(w, tooltip);
    if (t) puts(t->text);
}
```

The object owns its components and frees them last. `SC_REMOVE_COMPONENT` gives one
back to you. An object without components costs nothing but one pointer.

## What it does not have

- Multiple inheritance. Use several interfaces, or components.
- Arguments for constructors. Write a function such as `button_new`.
- Protection from several threads. Only the owner count is thread-safe; use a message
  queue, or a lock.

[`examples/14_objects`](https://github.com/attilatorda/SaferCode/tree/main/examples/14_objects)
puts all of it together.
