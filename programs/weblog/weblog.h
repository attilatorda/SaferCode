#ifndef WEBLOG_H
#define WEBLOG_H

/* weblog.h: numbers from the access log of a web server, counted by several threads.
 *
 *   192.0.2.7 - - [02/Jan/2027:10:15:00 +0100] "GET /index.html HTTP/1.1" 200 5120
 */

#include "sc_map.h"
#include "sc_view.h"

SC_STRMAP_DEFINE(weblog_pages, uint64_t);

typedef struct {
    uint64_t       requests, bytes;
    uint64_t       answers[6];     /* answers[4]: those with a status from 400 to 499 */
    uint64_t       broken;         /* lines that cannot be read */
    weblog_pages_t pages;          /* how often each one was requested */
} weblog_t;

/* `threads` is at least 1. The result does not depend on it. 0, or -1 if memory runs out.
 * Free the log in both cases. */
int  weblog_read(weblog_t *log, sc_view_t text, unsigned threads);
void weblog_free(weblog_t *log);

typedef struct { sc_view_t path; uint64_t requests; } weblog_page_t;

/* The pages, the most popular ones first, as a new vector that points into the log. */
int weblog_popular(const weblog_t *log, weblog_page_t **pages);

#endif
