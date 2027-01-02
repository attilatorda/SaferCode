# maze: the shortest way

```console
$ cat sample/maze.txt
#####################
#S  #     #         #
### # ### # ##### ###
#   #   #   #   #   #
# ##### ##### # ### #
#   #   #     #     #
### # ### ##### ### #
#   # #   #   # #   #
# ### # ### # ### ###
#       #   #      E#
#####################
$ maze sample/maze.txt
#####################
#S..#     #         #
###.# ### # ##### ###
#...#   #   #...#   #
#.##### #####.#.### #
#...#   #.....#.....#
###.# ###.##### ###.#
#...# #...#   # #...#
#.### #.### # ###.###
#.......#   #    ..E#
#####################
50 steps
```

## How it works

[`maze.c`](maze.c) walks in all directions at the same time, as water would. Each cell remembers
from where it was reached first. When the water arrives at E, the way is found by going back.

The cells that were reached last wait in a queue. Each cell gets there only once, so a queue with
as many places as the maze has cells is never full.

| Feature | What it does here |
|---|---|
| [ring buffer](../../docs/wiki/Threads.md) | The queue. It is made for two threads, but one is fine, too. |
| [stack scope](../../docs/wiki/Context-Aware-Allocation.md) | The list and the queue of a small maze are on the stack. Those of a large one go to the heap, with the same code. |
| [checked access](../../docs/wiki/Containers.md) | `GETS` and `WRITES` stop the program if it ever leaves the maze. |
| [string views](../../docs/wiki/Strings.md) | Reading the lines, which may have different lengths. |

## The tests

[`test.c`](test.c) makes 1000 random mazes and solves them in a second way that is slow, but very
simple. Both must need the same number of steps.
