#include <stdio.h>

#include "letters.h"

#include "sc_log.h"
#include "sc_memfile.h"
#include "sc_raii.h"

static int print(void *user, sc_view_t letter) {
    int *first = user;
    if (!*first) printf("----------------------------------------\n");
    *first = 0;
    return fwrite(letter.data, 1, letter.length, stdout) == letter.length ? 0 : -1;
}

static sc_view_t content(const sc_memfile_t *file) {
    return sc_view_n((const char*)sc_memfile_data(file), sc_memfile_size(file));
}

int main(int argc, char **argv) {
    sc_memfile_t    letter = { 0 }, table = { 0 };
    letters_error_t error;
    int             status = 1, first = 1;

    if (argc != 3) {
        fprintf(stderr, "letters LETTER TABLE    fill in {{names}} from a CSV file\n");
        return 2;
    }
    /* The letters go to the standard output, and messages to the log: here it is the standard
     * error output, but it could also be a file or the system log. */
    (void)sc_log_init(SC_LOG_STDERR, SC_LOG_INFO, NULL);
    SC_SCOPE {
        if (sc_memfile_map(&letter, argv[1]) != SC_MEMFILE_OPEN_OK ||
            sc_memfile_map(&table, argv[2]) != SC_MEMFILE_OPEN_OK) {
            sc_log_message(SC_LOG_ERROR, "cannot read %s", sc_memfile_is_open(&letter) ? argv[2] : argv[1]);
            SC_LEAVE;
        }
        int count = letters_make(content(&letter), content(&table), print, &first, &error);
        if (count < 0) {
            sc_log_message(SC_LOG_ERROR, "%s, line %zu: %s " SC_VIEW_FMT, argv[2], error.line, error.what,
                           SC_VIEW_ARG(error.name));
            SC_LEAVE;
        }
        sc_log_message(SC_LOG_INFO, "%d letters", count);
        status = 0;
    } SC_FINALLY {
        (void)sc_memfile_close(&letter);
        (void)sc_memfile_close(&table);
        sc_log_close();
    }
    return status;
}
