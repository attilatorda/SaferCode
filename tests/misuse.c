/* Mistakes that the compiler has to find. Each is compiled by a test of its own,
 * see CMakeLists.txt; without any of the macros the file has to compile. */
#include "sc_obj.h"
#include "sc_units.h"

typedef struct { SC_EXTENDS(sc_obj); int legs; } animal;
typedef struct { SC_EXTENDS(sc_obj); int size; } stone;
typedef struct { SC_EXTENDS(animal); int name; } dog;
SC_CLASS(animal, sc_obj);
SC_CLASS(stone, sc_obj);

#ifdef WRONG_PARENT
SC_CLASS(dog, stone);
#else
SC_CLASS(dog, animal);
#endif

#ifdef PARENT_NOT_FIRST
typedef struct { int name; SC_EXTENDS(animal); } cat;
SC_CLASS(cat, animal);
#endif

#ifdef NEWER_VERSION
SC_REQUIRE_VERSION(SC_OBJ, 999, 0, 0);     /* sc_check: ignore version-requirement */
#endif

SC_UNIT_DEFINE(meters, double);
SC_UNIT_DEFINE(seconds, double);
#ifdef MIXED_UNITS
double mixed(meters a, seconds b);
double mixed(meters a, seconds b) { return meters_add(a, b).value; }
#endif
