# weblog: what is in the log of a web server

```console
$ weblog sample/access.txt
      60  requests
  244248  bytes sent
       3  not found or forbidden (4xx)
       4  errors of the server (5xx)
       1  lines that cannot be read

      25  /
       6  /favicon.ico
       5  /blog/first-post.html
       4  /about.html
       4  /api/orders
```

It uses all processors. A log of some gigabytes is only mapped into memory, not loaded.

## How it works

One thread cuts the text into pieces and puts them into a queue. The others take them out, and
each one counts on its own. Nobody has to wait for a lock. In the end, the results are added up.

```c
while (sc_queue_pop(w->pieces, &piece) == 0)      /* waits; ends when the queue is closed */
    if (!w->failed && read_lines(&w->log, piece) != 0) w->failed = 1;
```

| Feature | What it does here |
|---|---|
| [queue](../../docs/wiki/Threads.md) | Hands out the pieces. If it is full, the other side waits. |
| [threads](../../docs/wiki/Threads.md) | The same code on Windows, Linux and macOS. |
| [hash map](../../docs/wiki/Containers.md) | One for each thread: how often each page was requested. |
| [string views](../../docs/wiki/Strings.md) | A piece of the text is a pointer and a length. Nothing is copied. |
| [mapped file](../../docs/wiki/Files.md) | All threads read the same memory. |

## The tests

[`test.c`](test.c) counts a random log with 1 to 8 threads. The result must always be the same as
without threads. If memory runs out in one of them, the program must not hang. CI also runs this
with the thread sanitizer.
