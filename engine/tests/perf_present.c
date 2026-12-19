#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int cmp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv) {
    KuiApp app = kui_app_create("present pacing", 640, 360, 0);
    if (app == 0) return 1;
    if (argc > 1) {
        int requested = atoi(argv[1]);
        if (!kui_app_set_target_hz(app, requested)) {
            fprintf(stderr, "target %d Hz is not available\n", requested);
            kui_app_destroy(app);
            return 1;
        }
    }
    int target = kui_app_target_hz(app);
    int mailed = kui_app_set_present_mode(app, KUI_PRESENT_MAILBOX) ? 1 : 0;
    Uint64 starts[300];
    for (int frame = 0; frame < 270; frame++) {
        Uint64 start = SDL_GetPerformanceCounter();
        starts[frame] = start;
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        kui_node_f32(app, root, KUI_PROP_WIDTH, 640.0);
        kui_node_f32(app, root, KUI_PROP_HEIGHT, 360.0);
        kui_node_color(app, root, KUI_PROP_FILL, 0x0F1218FFu);
        KuiNode box = kui_node(app, KUI_BOX, root, "box");
        kui_node_f32(app, box, KUI_PROP_WIDTH, 120.0 + (double)(frame % 40));
        kui_node_f32(app, box, KUI_PROP_HEIGHT, 80.0);
        kui_node_color(app, box, KUI_PROP_FILL, 0x2F6BFFFFu);
        kui_frame_end(app);
        kui_app_wait_frame(app);
    }
    double intervals[240];
    for (int i = 0; i < 240; i++) {
        intervals[i] = (double)(starts[i + 30] - starts[i + 29]) * 1000.0 /
                       (double)SDL_GetPerformanceFrequency();
    }
    qsort(intervals, 240, sizeof(double), cmp);
    double mean = 0.0;
    for (int i = 0; i < 240; i++) mean += intervals[i];
    mean /= 240.0;
    printf("{\n");
    printf("  \"refresh_rate_hz\": %d,\n", kui_app_refresh_rate(app));
    printf("  \"target_hz\": %d,\n", target);
    printf("  \"present_mode\": \"%s\",\n", mailed ? "mailbox" : "vsync");
    printf("  \"frame_interval_ms_p50\": %.3f,\n", intervals[120]);
    printf("  \"frame_interval_ms_p95\": %.3f,\n", intervals[228]);
    printf("  \"frame_interval_ms_mean\": %.3f,\n", mean);
    printf("  \"fps_mean\": %.1f\n", 1000.0 / mean);
    printf("}\n");
    kui_app_destroy(app);
    return 0;
}
