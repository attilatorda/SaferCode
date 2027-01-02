#include <stdio.h>
#include <string.h>

#include "pack.h"

#include "sc_file.h"
#include "sc_memfile.h"

int main(int argc, char **argv) {
    sc_memfile_t file;
    SC_String   *result = NULL;
    int          back   = argc == 4 && strcmp(argv[1], "-d") == 0, status = 1;

    if (argc != 3 && !back) {
        fprintf(stderr, "pack FILE PACKED       make a file smaller\n"
                        "pack -d PACKED FILE    get it back\n");
        return 2;
    }
    const char *from = argv[argc - 2], *to = argv[argc - 1];
    if (sc_memfile_map(&file, from) != SC_MEMFILE_OPEN_OK) {
        fprintf(stderr, "pack: cannot read %s\n", from);
        return 1;
    }
    sc_view_t data = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file));
    int       rc   = back ? unpack(data, &result) : pack(data, &result);
    size_t    size = data.length;
    (void)sc_memfile_close(&file);

    if      (rc == PACK_NO_MEMORY) fprintf(stderr, "pack: not enough memory\n");
    else if (rc == PACK_DAMAGED)   fprintf(stderr, "pack: %s is damaged, or not packed\n", from);
    else if (sc_file_save(to, result->data, result->length) != SC_FILE_OK) fprintf(stderr, "pack: cannot write %s\n", to);
    else {
        printf("%s: %zu bytes, %s: %zu bytes\n", from, size, to, (size_t)result->length);
        status = 0;
    }
    sc_string_free(result);
    return status;
}
