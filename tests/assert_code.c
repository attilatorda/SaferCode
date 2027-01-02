/* Compiled with and without its assertions by assert_code.cmake. */
#include "sc_panic.h"
#ifdef NO_ASSERTIONS
#  undef SC_ASSERT
#  define SC_ASSERT(cond, what) ((void)0)
#endif

int element(const int *items, int count, int i);
int changed(int n);

int element(const int *items, int count, int i) {
    SC_ASSERT(items && i >= 0 && i < count, "index out of bounds");
    return items[i];
}
int changed(int n) { SC_ASSERT(changed(n - 1) != n++, "never evaluated"); return n; }
