#include "testing.h"

#include "maze.c"

/* Solves it and returns the steps, or the error. */
static long long solve(const char *text, const char *expected) {
    maze_t maze;
    size_t steps = 0;
    int    rc    = maze_read(&maze, sc_view(text));
    if (rc == MAZE_OK) rc = maze_solve(&maze, &steps);
    if (rc == MAZE_OK && expected) CHECK_TEXT(sc_view_n(maze.cells, maze.width * maze.height), expected);
    maze_free(&maze);
    return rc == MAZE_OK ? (long long)steps : rc;
}

static void test_ways(void) {
    CHECK_INT(solve("SE", "SE"), 1);
    CHECK_INT(solve("S  E", "S..E"), 3);
    CHECK_INT(solve("E\n \nS\n", "E.S"), 2);
    CHECK_INT(solve("S#E\n   \n", "S#E..."), 4);
    CHECK_INT(solve("S \n\n E", NULL), MAZE_NO_WAY);           /* the empty line is a wall */
    CHECK_INT(solve("S#E", NULL), MAZE_NO_WAY);
    /* a short line ends with walls, and there is no way around the edge */
    CHECK_INT(solve("#S\n\nE ", NULL), MAZE_NO_WAY);
    CHECK_INT(solve("    S\nE####\n", "....SE####"), 5);
    /* the shorter one of two ways */
    CHECK_INT(solve("S    \n ### \n  E  \n", "S    .### ..E  "), 4);
}

static void test_wrong_mazes(void) {
    CHECK_INT(solve("", NULL), MAZE_WRONG);
    CHECK_INT(solve("S   ", NULL), MAZE_WRONG);
    CHECK_INT(solve("E   ", NULL), MAZE_WRONG);
    CHECK_INT(solve("SES ", NULL), MAZE_WRONG);
}

static int smaller(int a, int b) { return a < b ? a : b; }

/* The number of steps, found in a slow and simple way: each round, every cell looks at its
 * neighbours. */
static long long slow_steps(const char *cells, int width, int height) {
    int away[64] = { 0 }, changed = 1, end = 0;
    for (int i = 0; i < width * height; i++) {
        SC_AT(away, i) = cells[i] == 'S' ? 0 : 1000;
        if (cells[i] == 'E') end = i;
    }
    while (changed) {
        changed = 0;
        for (int i = 0; i < width * height; i++) {
            int x = i % width, best = away[i];
            if (cells[i] == '#') continue;
            if (x > 0)                      best = smaller(best, SC_AT(away, i - 1) + 1);
            if (x + 1 < width)              best = smaller(best, SC_AT(away, i + 1) + 1);
            if (i >= width)                 best = smaller(best, SC_AT(away, i - width) + 1);
            if (i + width < width * height) best = smaller(best, SC_AT(away, i + width) + 1);
            if (best < away[i]) { SC_AT(away, i) = best; changed = 1; }
        }
    }
    return away[end] >= 1000 ? MAZE_NO_WAY : away[end];
}

static void test_random_mazes(void) {
    for (int round = 0; round < 1000; round++) {
        enum { WIDTH = 8, HEIGHT = 7 };
        char cells[WIDTH * HEIGHT + 1] = "", text[(WIDTH + 1) * HEIGHT + 1] = "";
        for (size_t i = 0; i < WIDTH * HEIGHT; i++) cells[i] = test_random(3) == 0 ? '#' : ' ';
        uint32_t start = test_random(WIDTH * HEIGHT), end = (start + 1 + test_random(WIDTH * HEIGHT - 1)) % (WIDTH * HEIGHT);
        cells[start] = 'S';
        cells[end]   = 'E';
        for (size_t y = 0; y < HEIGHT; y++) {
            memcpy(text + y * (WIDTH + 1), cells + y * WIDTH, WIDTH);
            text[y * (WIDTH + 1) + WIDTH] = '\n';
        }
        CHECK_INT(solve(text, NULL), slow_steps(cells, WIDTH, HEIGHT));
    }
}

static int solve_large(void) {              /* too large for the stack */
    char text[60 * 61];
    memset(text, ' ', sizeof text);
    for (size_t y = 0; y < 60; y++) text[y * 61 + 60] = '\n';
    text[0] = 'S';
    text[sizeof text - 2] = 'E';
    maze_t maze;
    size_t steps = 0;
    int    rc    = maze_read(&maze, sc_view_n(text, sizeof text));
    if (rc == MAZE_OK) rc = maze_solve(&maze, &steps);
    if (rc == MAZE_OK) CHECK_INT(steps, 118);
    else               CHECK_INT(rc, MAZE_NO_MEMORY);
    maze_free(&maze);
    return rc == MAZE_OK ? 0 : -1;
}

int main(void) {
    RUN(test_ways);
    RUN(test_wrong_mazes);
    RUN(test_random_mazes);
    RUN_OUT_OF_MEMORY(solve_large);
    return TEST_RESULT();
}
