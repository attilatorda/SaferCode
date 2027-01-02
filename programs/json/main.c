#include <stdio.h>

#include "json.h"

#include "sc_arena.h"
#include "sc_memfile.h"

static int print(const json_value_t *value) {
    sc_string_builder_t sb;
    sc_sb_init(&sb, 0);
    json_write(&sb, value, 2);
    SC_String *s = sc_sb_finish(&sb);
    if (!s) { fprintf(stderr, "json: not enough memory\n"); return 1; }
    /* A text is printed as it is, so that other programs can use it. */
    sc_view_t text = value->type == JSON_TEXT ? value->as.text : sc_view_of(s);
    (void)fwrite(text.data, 1, text.length, stdout);
    printf("\n");
    sc_string_free(s);
    return 0;
}

int main(int argc, char **argv) {
    sc_memfile_t file;
    sc_arena_t   arena;
    int          status = 1;

    if (argc != 2 && argc != 3) {
        fprintf(stderr, "json FILE         check a file and print it in a readable form\n"
                        "json FILE PATH    print one value, such as people.0.name\n");
        return 2;
    }
    if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
        fprintf(stderr, "json: cannot read %s\n", argv[1]);
        return 1;
    }
    if (sc_arena_init(&arena, 64 * 1024) == 0) {
        sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file));
        SC_WITH_ARENA(&arena) {
            json_value_t        value;
            json_error_t        error;
            const json_value_t *found = &value;
            if (json_parse(&value, text, &error) != 0) {
                printf("%s:%zu:%zu: %s\n", argv[1], error.line, error.column, error.what);
                break;
            }
            if (argc == 3) found = json_find(&value, sc_view(argv[2]));
            if (found) status = print(found);
            else       printf("there is no %s\n", argv[2]);
        }
        sc_arena_destroy(&arena);       /* the whole tree at once */
    }
    (void)sc_memfile_close(&file);
    return status;
}
