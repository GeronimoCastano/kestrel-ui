#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double cpu_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("idle", 800, 600, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode label = kui_node(app, KUI_TEXT, root, "label");
    kui_node_text(app, label, "idle");
    kui_frame_end(app);
    double cpu0 = cpu_seconds();
    Uint64 wall0 = SDL_GetTicks();
    for (int i = 0; i < 240; i++) kui_event_poll(app, 32.0);
    double cpu = cpu_seconds() - cpu0;
    double wall = (double)(SDL_GetTicks() - wall0) / 1000.0;
    printf("{\"idle_cpu_percent\": %.3f, \"wall_ms\": %.0f}\n", wall > 0.0 ? 100.0 * cpu / wall : 100.0, wall * 1000.0);
    kui_app_destroy(app);
    return 0;
}
