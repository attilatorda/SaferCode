#include <inttypes.h>
#include <stdio.h>

#include "weblog.h"

#include "sc_memfile.h"
#include "sc_raii.h"
#include "sc_thread.h"
#include "sc_vec.h"

int main(int argc, char **argv) {
    sc_memfile_t   file   = { 0 };
    weblog_t       log    = { 0 };
    weblog_page_t *pages  = NULL;
    int            status = 1;

    if (argc != 2) {
        fprintf(stderr, "weblog FILE    show what is in the access log of a web server\n");
        return 2;
    }
    SC_SCOPE {
        /* Mapped: all threads look at the same pages of the file, and nothing is copied. */
        if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
            fprintf(stderr, "weblog: cannot read %s\n", argv[1]);
            SC_LEAVE;
        }
        sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file));
        if (weblog_read(&log, text, sc_cpu_count()) != 0 || weblog_popular(&log, &pages) != 0) {
            fprintf(stderr, "weblog: not enough memory\n");
            SC_LEAVE;
        }
        printf("%8" PRIu64 "  requests\n", log.requests);
        printf("%8" PRIu64 "  bytes sent\n", log.bytes);
        printf("%8" PRIu64 "  not found or forbidden (4xx)\n", log.answers[4]);
        printf("%8" PRIu64 "  errors of the server (5xx)\n", log.answers[5]);
        printf("%8" PRIu64 "  lines that cannot be read\n\n", log.broken);
        for (size_t i = 0; i < SC_VEC_LEN(pages) && i < 5; i++)
            printf("%8" PRIu64 "  " SC_VIEW_FMT "\n", pages[i].requests, SC_VIEW_ARG(pages[i].path));
        status = 0;
    } SC_FINALLY {
        SC_VEC_FREE(pages);
        weblog_free(&log);
        (void)sc_memfile_close(&file);
    }
    return status;
}
