#include <stdio.h>

#include "maze.h"

#include "sc_memfile.h"

int main(int argc, char **argv) {
    sc_memfile_t file;
    maze_t       maze;
    size_t       steps = 0;

    if (argc != 2) {
        fprintf(stderr, "maze FILE    show the shortest way from S to E; # is a wall\n");
        return 2;
    }
    if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
        fprintf(stderr, "maze: cannot read %s\n", argv[1]);
        return 1;
    }
    int rc = maze_read(&maze, sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file)));
    if (rc == MAZE_OK) rc = maze_solve(&maze, &steps);
    switch (rc) {
    case MAZE_OK:
        for (size_t y = 0; y < maze.height; y++)
            printf(SC_VIEW_FMT "\n", SC_VIEW_ARG(sc_view_n(maze.cells + y * maze.width, maze.width)));
        printf("%zu steps\n", steps);
        break;
    case MAZE_NO_WAY: printf("there is no way from S to E\n"); break;
    case MAZE_WRONG:  printf("the maze needs one S and one E\n"); break;
    default:          fprintf(stderr, "maze: not enough memory\n"); break;
    }
    maze_free(&maze);
    (void)sc_memfile_close(&file);
    return rc == MAZE_OK ? 0 : 1;
}
