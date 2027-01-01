#include <stdio.h>

#include "sc_arena.h"
#include "sc_log.h"
#include "sc_money.h"
#include "sc_sentinel.h"
#include "sc_version.h"
#include "sc_view.h"

int main(void) {
    int ok = 0;
    SC_WITH_STACK(256) {
        char *s = sc_cstr_concat("SaferCode ", SC_VERSION_STRING);
        ok = s && sc_view_starts_with(sc_view(s), SC_VIEW("SaferCode "));
        if (ok) puts(s);
    }
    sc_sentinel_check_all();
    return ok && sc_money_ok(sc_money_minor(1, SC_EUR)) ? 0 : 1;
}
