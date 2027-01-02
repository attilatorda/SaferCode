#include <stdio.h>

#include "words.h"

#include "sc_memfile.h"
#include "sc_raii.h"
#include "sc_vec.h"

int main(int argc, char **argv) {
    uint64_t      show   = 10;
    sc_memfile_t  file   = { 0 };
    word_counts_t counts = { 0 };
    word_t       *list   = NULL;
    int           status = 1;

    if (argc < 2 || argc > 3 || (argc == 3 && sc_view_to_u64(sc_view(argv[2]), &show) != 0)) {
        fprintf(stderr, "words FILE [NUMBER]    show the most frequent words of a text\n");
        return 2;
    }
    SC_SCOPE {
        /* The file is mapped, not read: the system loads the parts that are looked at. */
        if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
            fprintf(stderr, "words: cannot read %s\n", argv[1]);
            SC_LEAVE;
        }
        sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file));
        if (words_count(&counts, text) != 0 || words_sorted(&counts, &list) != 0) {
            fprintf(stderr, "words: not enough memory\n");
            SC_LEAVE;
        }
        size_t total = 0;
        SC_VEC_FOREACH(const word_t, w, list) total += w->count;
        printf("%zu words, %zu different ones\n", total, SC_VEC_LEN(list));
        for (size_t i = 0; i < SC_VEC_LEN(list) && i < show; i++)
            printf("%6zu  " SC_VIEW_FMT "\n", list[i].count, SC_VIEW_ARG(list[i].word));
        status = 0;
    } SC_FINALLY {
        SC_VEC_FREE(list);
        word_counts_free(&counts);
        (void)sc_memfile_close(&file);
    }
    return status;
}
