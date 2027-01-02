#include "weblog.h"

#include <stdlib.h>

#include "sc_raii.h"
#include "sc_ringbuf.h"
#include "sc_thread.h"
#include "sc_vec.h"

/* The threads get the text in pieces of this size. */
#ifndef WEBLOG_PIECE
#  define WEBLOG_PIECE (64 * 1024)
#endif

/* ======================================================================
 * One line
 * ====================================================================== */
typedef struct { sc_view_t path; uint64_t status, bytes; } entry_t;

/* Takes the text up to the next `end` off the front of *rest. */
static sc_view_t until(sc_view_t *rest, sc_view_t end) {
    sc_view_t part = SC_VIEW("");
    (void)sc_view_split(rest, end, &part);
    return part;
}

static int read_line(sc_view_t line, entry_t *e) {
    (void)until(&line, SC_VIEW("] \""));
    sc_view_t request = until(&line, SC_VIEW("\" "));
    sc_view_t status  = until(&line, SC_VIEW(" ")), bytes = until(&line, SC_VIEW(" "));
    (void)until(&request, SC_VIEW(" "));                         /* GET */
    e->path = until(&request, SC_VIEW(" "));
    e->path = until(&e->path, SC_VIEW("?"));                     /* without parameters */
    if (e->path.length == 0 || sc_view_to_u64(status, &e->status) != 0) return -1;
    if (e->status < 100 || e->status > 599) return -1;
    e->bytes = 0;
    return sc_view_equal(bytes, SC_VIEW("-")) ? 0 : sc_view_to_u64(bytes, &e->bytes);
}

static int read_lines(weblog_t *log, sc_view_t text) {
    sc_view_t line;
    while (sc_view_line(&text, &line)) {
        entry_t e;
        if (read_line(line, &e) != 0) { log->broken++; continue; }
        uint64_t *page = weblog_pages_add(&log->pages, e.path);
        if (!page) return -1;
        ++*page;
        log->requests++;
        log->bytes += e.bytes;
        SC_AT(log->answers, e.status / 100)++;
    }
    return 0;
}

/* ======================================================================
 * Threads
 *
 * Each thread counts on its own, so they do not have to wait for each other. In the end,
 * the results are added up.
 * ====================================================================== */
typedef struct {
    sc_thread_t thread;
    sc_queue_t *pieces;
    weblog_t    log;
    int         failed;
} worker_t;

static int work(void *arg) {
    worker_t *w = arg;
    sc_view_t piece;
    while (sc_queue_pop(w->pieces, &piece) == 0)
        /* After a failure it still takes the pieces: the other side may be waiting for room. */
        if (!w->failed && read_lines(&w->log, piece) != 0) w->failed = 1;
    return 0;
}

/* The next piece ends at the end of a line. */
static sc_view_t next_piece(sc_view_t *text) {
    sc_view_t tail  = sc_view_from(*text, WEBLOG_PIECE);
    size_t    end   = sc_view_find(tail, SC_VIEW("\n"));
    size_t    size  = end == SC_VIEW_NOT_FOUND ? text->length : WEBLOG_PIECE + end + 1;
    sc_view_t piece = sc_view_slice(*text, 0, size);
    *text = sc_view_from(*text, size);
    return piece;
}

static int add_up(weblog_t *total, const weblog_t *log) {
    total->requests += log->requests;
    total->bytes    += log->bytes;
    total->broken   += log->broken;
    for (size_t i = 0; i < SC_COUNT(total->answers); i++) total->answers[i] += log->answers[i];
    for (uint32_t i = 0; i < log->pages.count; i++) {
        uint64_t *page = weblog_pages_add(&total->pages, log->pages.entries[i].key);
        if (!page) return -1;
        *page += log->pages.entries[i].value;
    }
    return 0;
}

int weblog_read(weblog_t *log, sc_view_t text, unsigned threads) {
    sc_queue_t pieces;
    unsigned   started = 0;
    int        rc      = 0;
    memset(log, 0, sizeof *log);

    worker_t *workers = NEW_ZERO_ARRAY(worker_t, threads);
    if (!workers) return -1;
    if (SC_QUEUE_INIT(&pieces, sc_view_t, 2 * (size_t)threads) != 0) { FREE(workers); return -1; }
    while (started < threads) {
        workers[started].pieces = &pieces;
        if (sc_thread_start(&workers[started].thread, work, &workers[started]) != 0) break;
        started++;
    }
    /* If there are fewer threads than we wanted, it takes longer. Without any, this one does
     * the work. */
    if (started == 0) rc = read_lines(log, text);
    while (started > 0 && text.length > 0) {
        sc_view_t piece = next_piece(&text);
        (void)sc_queue_push(&pieces, &piece);
    }
    sc_queue_close(&pieces);
    for (unsigned i = 0; i < started; i++) {
        worker_t *w = &workers[i];
        (void)sc_thread_join(&w->thread, NULL);
        if (w->failed || add_up(log, &w->log) != 0) rc = -1;
        weblog_free(&w->log);
    }
    sc_queue_destroy(&pieces);
    FREE(workers);
    return rc;
}

void weblog_free(weblog_t *log) { weblog_pages_free(&log->pages); }

/* ======================================================================
 * Popular pages
 * ====================================================================== */
static int compare(const void *a, const void *b) {
    const weblog_page_t *x = a, *y = b;
    if (x->requests != y->requests) return x->requests < y->requests ? 1 : -1;
    return sc_view_compare(x->path, y->path);
}

int weblog_popular(const weblog_t *log, weblog_page_t **pages) {
    *pages = NULL;
    for (uint32_t i = 0; i < log->pages.count; i++) {
        weblog_page_t p = { log->pages.entries[i].key, log->pages.entries[i].value };
        if (SC_VEC_PUSH(*pages, p) != 0) { SC_VEC_FREE(*pages); return -1; }
    }
    if (SC_VEC_LEN(*pages) > 1) qsort(*pages, SC_VEC_LEN(*pages), sizeof **pages, compare);
    return 0;
}
