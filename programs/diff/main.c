#include <stdio.h>

#include "diff.h"

#include "sc_memfile.h"
#include "sc_raii.h"
#include "sc_vec.h"

enum { AROUND = 2 };            /* lines to show before and after a change */

static sc_view_t content(const sc_memfile_t *file) {
    return sc_view_n((const char*)sc_memfile_data(file), sc_memfile_size(file));
}

static int is_near_a_change(const diff_line_t *lines, size_t at) {
    size_t first = at > AROUND ? at - AROUND : 0;
    for (size_t i = first; i <= at + AROUND && i < SC_VEC_LEN(lines); i++)
        if (lines[i].kind != DIFF_SAME) return 1;
    return 0;
}

int main(int argc, char **argv) {
    sc_memfile_t before = { 0 }, after = { 0 };
    diff_line_t *lines  = NULL;
    int          status = 2;

    if (argc != 3) {
        fprintf(stderr, "diff OLD NEW    show what has changed: 0 if nothing has, otherwise 1\n");
        return 2;
    }
    SC_SCOPE {
        if (sc_memfile_map(&before, argv[1]) != SC_MEMFILE_OPEN_OK ||
            sc_memfile_map(&after, argv[2]) != SC_MEMFILE_OPEN_OK) {
            fprintf(stderr, "diff: cannot read %s\n", sc_memfile_is_open(&before) ? argv[2] : argv[1]);
            SC_LEAVE;
        }
        if (diff_lines(content(&before), content(&after), &lines) != 0) {
            fprintf(stderr, "diff: not enough memory\n");
            SC_LEAVE;
        }
        size_t number = 1;                  /* of the line in the new text */
        int    hidden = 0;
        status = 0;
        for (size_t i = 0; i < SC_VEC_LEN(lines); i++) {
            if (is_near_a_change(lines, i)) {
                if (hidden) printf("       ...\n");
                if (lines[i].kind == DIFF_REMOVED) printf("      %c ", lines[i].kind);
                else                               printf("%5zu %c ", number, lines[i].kind);
                printf(SC_VIEW_FMT "\n", SC_VIEW_ARG(lines[i].line));
                status = 1;
                hidden = 0;
            } else {
                hidden = 1;
            }
            number += lines[i].kind != DIFF_REMOVED;
        }
    } SC_FINALLY {
        SC_VEC_FREE(lines);
        (void)sc_memfile_close(&before);
        (void)sc_memfile_close(&after);
    }
    return status;
}
