#ifndef HOME_H
#define HOME_H

/* home.h: a small simulation of lamps and heaters that are told what to do.
 *
 *   lamp NAME WATTS      adds a lamp           dim NAME PERCENT     only lamps
 *   heater NAME WATTS    adds a heater         warm NAME DEGREES    only heaters
 *   on NAME              timer NAME MINUTES    switches it off later
 *   off NAME             wait MINUTES          time passes
 *   remove NAME          show                  all devices
 */

#include "sc_string_builder.h"
#include "sc_view.h"

typedef struct home home_t;

home_t *home_new(void);                  /* NULL if memory runs out */
void    home_free(home_t *home);

enum { HOME_OK = 0, HOME_NO_MEMORY = -1, HOME_WRONG = -2 };

/* Does what one line says, and adds the answer to *out: what was switched, what "show"
 * shows, or why it does not work (HOME_WRONG). */
int home_do(home_t *home, sc_view_t line, sc_string_builder_t *out);

#endif
