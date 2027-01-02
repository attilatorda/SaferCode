#include <stdio.h>

#include "picture.h"

#include "sc_memfile.h"

int main(int argc, char **argv) {
    int status = 0;
    if (argc < 2) {
        fprintf(stderr, "picture FILE...    show the format and the size of pictures\n");
        return 2;
    }
    for (int i = 1; i < argc; i++) {
        sc_memfile_t file;
        /* A mapped file: however large the picture is, only its beginning is loaded. */
        if (sc_memfile_map(&file, argv[i]) != SC_MEMFILE_OPEN_OK) {
            fprintf(stderr, "picture: cannot read %s\n", argv[i]);
            status = 1;
            continue;
        }
        SC_OPTIONAL(picture_t) p = picture_read(sc_memfile_data(&file), sc_memfile_size(&file));
        if (p.has_value) printf("%s: %s, %u x %u\n", argv[i], p.value.format, p.value.width, p.value.height);
        else             { printf("%s: not a picture that I know\n", argv[i]); status = 1; }
        (void)sc_memfile_close(&file);
    }
    return status;
}
