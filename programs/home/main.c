#include <stdio.h>
#include <string.h>

#include "home.h"

int main(int argc, char **argv) {
    FILE   *from = argc == 2 ? fopen(argv[1], "r") : stdin;
    home_t *home = home_new();
    char    line[200];
    int     rc   = home ? HOME_OK : HOME_NO_MEMORY;

    if (argc > 2) fprintf(stderr, "home [FILE]    do what the lines of a file say, or what you type\n");
    else if (!from) fprintf(stderr, "home: cannot read %s\n", argv[1]);
    if (argc > 2 || !from) { home_free(home); return 2; }

    while (rc != HOME_NO_MEMORY && fgets(line, sizeof line, from)) {
        sc_string_builder_t out;
        sc_sb_init(&out, 0);
        if (argc == 2 && line[0] != '#' && line[0] != '\n') printf("> %s%s", line, strchr(line, '\n') ? "" : "\n");
        rc = home_do(home, sc_view(line), &out);
        SC_String *answer = sc_sb_finish(&out);
        if (answer) (void)fwrite(answer->data, 1, answer->length, stdout);
        else        rc = HOME_NO_MEMORY;
        sc_string_free(answer);
    }
    if (rc == HOME_NO_MEMORY) fprintf(stderr, "home: not enough memory\n");
    if (argc == 2) (void)fclose(from);
    home_free(home);
    return rc == HOME_NO_MEMORY;
}
