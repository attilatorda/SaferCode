#include "maze.h"

#include "sc_access.h"
#include "sc_arena.h"
#include "sc_raii.h"
#include "sc_ringbuf.h"

int maze_read(maze_t *maze, sc_view_t text) {
    sc_view_t rest = text, line;
    size_t    size, starts = 0, ends = 0;
    *maze = (maze_t){ 0, 0, NULL };
    while (sc_view_line(&rest, &line)) {
        maze->height++;
        if (line.length > maze->width) maze->width = line.length;
    }
    if (sc_size_mul(maze->width, maze->height, &size) != 0) return MAZE_NO_MEMORY;
    maze->cells = NEW_ARRAY(char, size);
    if (!maze->cells) return MAZE_NO_MEMORY;

    for (size_t y = 0; sc_view_line(&text, &line); y++) {
        for (size_t x = 0; x < maze->width; x++) {
            char c = x < line.length ? line.data[x] : '#';
            WRITES(maze->cells, y * maze->width + x, size, c);
            starts += c == 'S';
            ends   += c == 'E';
        }
    }
    return starts == 1 && ends == 1 ? MAZE_OK : MAZE_WRONG;
}

void maze_free(maze_t *maze) {
    FREE(maze->cells);
    maze->cells = NULL;
}

/* The cell next to `at`, or `at` itself at the edge. */
static size_t neighbour(const maze_t *maze, size_t at, int direction) {
    size_t x = at % maze->width, y = at / maze->width;
    switch (direction) {
    case 0:  return x + 1 < maze->width  ? at + 1 : at;
    case 1:  return y + 1 < maze->height ? at + maze->width : at;
    case 2:  return x > 0 ? at - 1 : at;
    default: return y > 0 ? at - maze->width : at;
    }
}

/*
 * It walks in all directions at the same time. Whatever is reached first is first in the
 * queue, so the first time it gets to E is on a shortest way. Each cell remembers from where
 * it was reached; the way is found by going back.
 */
int maze_solve(maze_t *maze, size_t *steps) {
    const size_t size  = maze->width * maze->height;
    const size_t start = sc_view_find(sc_view_n(maze->cells, size), SC_VIEW("S"));
    const size_t end   = sc_view_find(sc_view_n(maze->cells, size), SC_VIEW("E"));
    int          rc    = MAZE_NO_MEMORY;
    *steps = 0;
    if (start == SC_VIEW_NOT_FOUND || end == SC_VIEW_NOT_FOUND) return MAZE_WRONG;

    /* For a small maze, all of this fits on the stack. */
    SC_WITH_STACK(8192) {
        sc_ringbuf_t queue;
        size_t      *from = NEW_ARRAY(size_t, size), at;
        if (!from || SC_RINGBUF_INIT(&queue, size_t, size) != 0) break;
        for (size_t i = 0; i < size; i++) from[i] = SC_VIEW_NOT_FOUND;        /* not reached yet */

        WRITES(from, start, size, start);
        (void)sc_ringbuf_push(&queue, &start);
        while (GETS(from, end, size) == SC_VIEW_NOT_FOUND && sc_ringbuf_pop(&queue, &at) == 0) {
            for (int direction = 0; direction < 4; direction++) {
                size_t next = neighbour(maze, at, direction);
                if (GETS(maze->cells, next, size) == '#' || GETS(from, next, size) != SC_VIEW_NOT_FOUND) continue;
                WRITES(from, next, size, at);
                (void)sc_ringbuf_push(&queue, &next);      /* each cell once: there is room */
            }
        }
        rc = GETS(from, end, size) == SC_VIEW_NOT_FOUND ? MAZE_NO_WAY : MAZE_OK;
        for (at = end; rc == MAZE_OK && at != start; at = GETS(from, at, size)) {
            if (at != end) WRITES(maze->cells, at, size, '.');
            ++*steps;
        }
    }
    return rc;
}
