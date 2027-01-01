/*
 * A picture of all allocations. Run it and open memory.html in a browser.
 * The build defines SC_MEMVIZ for this program.
 */
#include <stdio.h>

#include "sc_arena.h"
#include "sc_map.h"
#include "sc_memviz.h"
#include "sc_pool.h"
#include "sc_thread.h"
#include "sc_vec.h"

SC_STRMAP_DEFINE(scores, int);
typedef struct { float position[3], speed[3]; } particle_t;
enum { FRAMES = 8, PARTICLES = 60 };

int main(void) {
    sc_arena_t  frame;
    sc_pool_t   pool;
    scores_t    scores = { 0 };
    int        *history = NULL, rc = 1;
    particle_t *particles[PARTICLES] = { 0 };

    if (sc_memviz_start(50000) != 0) return 1;
    if (sc_arena_init(&frame, 16 * 1024) != 0) return 1;
    if (SC_POOL_INIT(&pool, particle_t, 32) != 0) return 1;
    sc_memviz_name(&frame, "Arena for one frame");
    sc_memviz_name(&pool, "Pool of particles");

    for (int f = 0; f < FRAMES; f++) {
        /* short-lived: everything goes at once at the end of the frame */
        SC_WITH_ARENA(&frame) {
            for (int i = 0; i < 24; i++) {
                char *text = ALLOC((size_t)(100 + 37 * i % 400));
                if (!text) goto done;
                text[0] = '\0';
                if (i % 4 == 0) sc_sleep_ms(2);
            }
        }
        sc_arena_reset(&frame);

        /* growing */
        for (int i = 0; i < 200; i++)
            if (SC_VEC_PUSH(history, f * i) != 0) goto done;
        char name[16];
        (void)snprintf(name, sizeof name, "player %d", f);
        if (scores_put(&scores, sc_view(name), f) != 0) goto done;

        /* coming and going */
        for (int i = 0; i < PARTICLES; i++) {
            int at = (f * 7 + i * 13) % PARTICLES;
            if (particles[at]) { sc_pool_free(&pool, particles[at]); particles[at] = NULL; }
            else if (i % 3 != 0) particles[at] = (particle_t*)sc_pool_calloc(&pool);
        }
    }
    rc = 0;
done:
    SC_VEC_FREE(history);
    scores_free(&scores);
    sc_pool_destroy(&pool);
    sc_arena_destroy(&frame);
    if (sc_memviz_write_html("memory.html") != 0) rc = 1;
    printf("%u events are in memory.html\n", (unsigned)sc_memviz_count());
    sc_memviz_close();
    return rc;
}
