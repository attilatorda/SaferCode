/*
 * Tutorial solution: an HTTP request parser.
 *
 * The request is data from a stranger. Every length in it is checked, and all
 * memory for one request is released together, ready for the next one.
 */
#include <stdio.h>

#include "sc_arena.h"
#include "sc_view.h"

typedef struct {
    sc_view_t name, value;
} header_t;

typedef struct {
    sc_view_t method, path, version, body;
    header_t *headers;           /* in the scope of the caller */
    size_t    header_count;
} request_t;

enum { MAX_HEADERS = 100 };

static sc_view_t find_header(const request_t *r, sc_view_t name) {
    for (size_t i = 0; i < r->header_count; i++)
        if (sc_view_equal_nocase(r->headers[i].name, name)) return r->headers[i].value;
    return sc_view(NULL);
}

/* The views in *r point into `text`. Returns NULL, or what is wrong. */
static const char *parse_request(sc_view_t text, request_t *r) {
    sc_view_t line, name;
    *r = (request_t){ .headers = NULL };

    if (!sc_view_line(&text, &line))                         return "empty request";
    (void)sc_view_split(&line, SC_VIEW(" "), &r->method);
    if (!sc_view_split(&line, SC_VIEW(" "), &r->path))       return "no path";
    r->version = sc_view_n(line.data, line.length);
    if (!sc_view_starts_with(r->version, SC_VIEW("HTTP/1."))) return "not HTTP/1.x";
    if (!sc_view_starts_with(r->path, SC_VIEW("/")))         return "bad path";

    for (;;) {
        if (!sc_view_line(&text, &line)) return "the headers do not end";
        if (line.length == 0) break;                         /* then comes the body */
        if (r->header_count == MAX_HEADERS) return "too many headers";
        if (!sc_view_contains(line, SC_VIEW(":"))) return "a header without a colon";
        (void)sc_view_split(&line, SC_VIEW(":"), &name);

        /* The array is the newest block in the arena, so it grows in place. */
        header_t *bigger = RESIZE_ARRAY(header_t, r->headers, r->header_count + 1);
        if (!bigger) return "out of memory";
        r->headers = bigger;
        r->headers[r->header_count].name  = name;
        r->headers[r->header_count].value = sc_view_trim(line);
        r->header_count++;
    }

    /* Never believe Content-Length: compare it with what has really arrived. */
    uint64_t length = 0;
    sc_view_t declared = find_header(r, SC_VIEW("content-length"));
    if (declared.length > 0 && sc_view_to_u64(declared, &length) != 0) return "bad Content-Length";
    if (length > text.length) return "the body is incomplete";
    r->body = sc_view_slice(text, 0, (size_t)length);
    return NULL;
}

int main(void) {
    static const char *const requests[] = {
        "POST /api/users HTTP/1.1\r\nHost: example.com\r\nContent-Length: 11\r\n\r\nname=Attila",
        "GET / HTTP/1.1\r\nHOST:example.com\r\n\r\n",
        "GET /\r\n\r\n",
        "POST /x HTTP/1.1\r\nContent-Length: 4000000000\r\n\r\nshort",
        "POST /x HTTP/1.1\r\nContent-Length: -1\r\n\r\n",
        "GET / HTTP/1.1\r\nno colon here\r\n\r\n",
        "GET / HTTP/1.1\r\nHost: cut off",
    };
    sc_arena_t arena;            /* reused for every request */
    if (sc_arena_init(&arena, 4096) != 0) return 1;

    for (size_t i = 0; i < sizeof requests / sizeof requests[0]; i++) {
        request_t r;
        const char *error = NULL;
        SC_WITH_ARENA(&arena) { error = parse_request(sc_view(requests[i]), &r); }
        if (error) {
            printf("%u: rejected, %s\n", (unsigned)i + 1, error);
        } else {
            sc_view_t host = find_header(&r, SC_VIEW("Host"));
            printf("%u: " SC_VIEW_FMT " " SC_VIEW_FMT " from " SC_VIEW_FMT ", body \"" SC_VIEW_FMT "\"\n",
                   (unsigned)i + 1, SC_VIEW_ARG(r.method), SC_VIEW_ARG(r.path),
                   SC_VIEW_ARG(host), SC_VIEW_ARG(r.body));
        }
        sc_arena_reset(&arena);  /* the whole request is gone, the memory stays */
    }
    sc_arena_destroy(&arena);
    return 0;
}
