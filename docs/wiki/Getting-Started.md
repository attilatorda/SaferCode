# Getting started

## Get the library

SaferCode consists of headers only. Choose what fits your project.

**Copy the headers.** Download the headers from the
[latest release](https://github.com/attilatorda/SaferCode/releases/latest) and add
the folder to your include path:

```sh
cc -std=c11 -Iinclude app.c -o app -pthread       # Linux, macOS
gcc -std=gnu11 -Iinclude app.c -o app -lws2_32    # Windows, MinGW
cl /std:c11 /Iinclude app.c                       # Windows, MSVC
```

`-pthread` and `ws2_32` are only needed for logging and the memory checks.

**CMake, without installing anything:**

```cmake
include(FetchContent)
FetchContent_Declare(SaferCode
    GIT_REPOSITORY https://github.com/attilatorda/SaferCode.git
    GIT_TAG        v2.0.0)
FetchContent_MakeAvailable(SaferCode)

target_link_libraries(app PRIVATE SaferCode::safercode)
```

**Installed, with CMake or pkg-config:**

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --install build --prefix /usr/local
```

```cmake
find_package(SaferCode 1.0 REQUIRED)
target_link_libraries(app PRIVATE SaferCode::safercode)
```

```sh
cc app.c $(pkg-config --cflags --libs safercode) -o app
```

pkg-config has to look in `<prefix>/share/pkgconfig`.

## A first program

```c
#include <stdio.h>

#include "sc_arena.h"
#include "sc_view.h"

int main(void) {
    sc_view_t list = SC_VIEW("red, green, blue"), color;

    SC_WITH_STACK(256) {                       /* memory for this block */
        while (sc_view_split(&list, SC_VIEW(","), &color)) {
            char *line = sc_cstr_from_view(sc_view_trim(color));
            if (!line || sc_cstr_append(&line, " paint") != 0) break;
            puts(line);
        }
    }                                          /* and everything is released */
    return 0;
}
```

It cuts a text into pieces, trims them and builds new strings. There is no buffer
size to get wrong, no `free` to forget, and for texts this short no `malloc`.

## Turn on the memory checks

Define `SC_DEBUG_SENTINEL` for the whole program while you develop. The CMake
target does that for Debug builds. The cache variable of the same name can be
`AUTO`, `ON` or `OFF`.

Use the same setting for every `.c` file of a program. See
[Finding memory errors](Finding-Memory-Errors).

## Check the version

```c
#include "sc_arena.h"
#include "sc_version.h"

SC_REQUIRE_VERSION(SC, 1, 0, 0);          /* the library */
SC_REQUIRE_VERSION(SC_ARENA, 1, 0, 0);    /* one header */
```

The program does not compile if the headers are older. The version of a header is
the release in which it last changed.
