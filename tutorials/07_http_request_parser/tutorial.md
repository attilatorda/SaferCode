# Tutorial: HTTP Request Parser

Parse the request line, the headers and the body of an HTTP request, and reject
everything that is not one.

**Uses:** `sc_view.h`, `sc_arena.h`, `sc_alloc.h`

## 1. Everything is a view

The request is already in memory, so its method, path and headers are views into
it. No buffers, no `%15s` in a `sscanf`, no limits on how long a path may be:

```c
typedef struct {
    sc_view_t method, path, version, body;
    header_t *headers;
    size_t    header_count;
} request_t;
```

Keep the request text for as long as you use the parsed request.

## 2. The list of headers grows

```c
header_t *bigger = RESIZE_ARRAY(header_t, r->headers, r->header_count + 1);
```

`RESIZE_ARRAY` checks `count * sizeof(header_t)` for overflow and uses the scope
of the caller, like `NEW` and `ALLOC`. In an arena the newest block grows in
place, so adding one header at a time does not copy the others.

## 3. Do not trust the sender

`Content-Length` is a claim. The classic bug is to believe it:

```c
if (length > text.length) return "the body is incomplete";
r->body = sc_view_slice(text, 0, (size_t)length);
```

`sc_view_to_u64` already rejects `-1`, `12abc` and numbers that do not fit, all of
which `atoi` would accept. And if you forgot the comparison, `sc_view_slice`
would still cut the body to what is there.

## 4. One arena for all requests

```c
SC_WITH_ARENA(&arena) { error = parse_request(sc_view(text), &r); }
/* ... answer the request ... */
sc_arena_reset(&arena);
```

After the first few requests the arena is large enough, and the server handles
the next ones without a single `malloc`.

## Try it

- Decode `%20` in the path. Where should the decoded copy live?
- Two different `Content-Length` headers are an attack known as request
  smuggling. Reject them.

The complete program is in [`solution.c`](solution.c).
