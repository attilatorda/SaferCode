#ifndef MAZE_H
#define MAZE_H

/* maze.h: the shortest way through a maze.
 *
 *   #########
 *   #S  #   #        # is a wall
 *   # #   #E#        from S to E
 *   #########
 */

#include "sc_view.h"

typedef struct {
    size_t width, height;
    char  *cells;                 /* width * height of them, row by row */
} maze_t;

enum {
    MAZE_OK = 0, MAZE_NO_MEMORY = -1, MAZE_NO_WAY = -2,
    MAZE_WRONG = -3               /* it needs exactly one S and one E */
};

/* Shorter lines are filled up with walls. Free the maze in any case. */
int  maze_read(maze_t *maze, sc_view_t text);
void maze_free(maze_t *maze);

/* Marks the way with dots, and sets the number of steps. */
int maze_solve(maze_t *maze, size_t *steps);

#endif
