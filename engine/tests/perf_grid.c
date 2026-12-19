#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("grid perf", 1280, 800, KUI_APP_HEADLESS);
    if (app == 0) {
        return 1;
    }
    double samples[180];
    for (int frame = 0; frame < 180; frame++) {
        double start = now_ms();
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 16.0);
        kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 16.0);
        kui_node_f32(app, root, KUI_PROP_GAP, 10.0);
        kui_node_color(app, root, KUI_PROP_FILL, 0x0F1218FFu);
        for (int r = 0; r < 3; r++) {
            KuiNode row = kui_node(app, KUI_ROW, root, "row");
            kui_node_f32(app, row, KUI_PROP_GAP, 10.0);
            for (int c = 0; c < 3; c++) {
                KuiNode tile = kui_node(app, KUI_COLUMN, row, "tile");
                kui_node_f32(app, tile, KUI_PROP_WIDTH, 220.0);
                kui_node_f32(app, tile, KUI_PROP_HEIGHT, 128.0);
                kui_node_f32(app, tile, KUI_PROP_PADDING_LEFT, 10.0);
                kui_node_f32(app, tile, KUI_PROP_PADDING_TOP, 10.0);
                kui_node_f32(app, tile, KUI_PROP_RADIUS_TL, 10.0);
                kui_node_f32(app, tile, KUI_PROP_RADIUS_TR, 10.0);
                kui_node_f32(app, tile, KUI_PROP_RADIUS_BL, 10.0);
                kui_node_f32(app, tile, KUI_PROP_RADIUS_BR, 10.0);
                kui_node_color(app, tile, KUI_PROP_FILL, 0x2B2B40FFu);
                KuiNode label = kui_node(app, KUI_TEXT, tile, "label");
                kui_node_text(app, label, c == 0 ? "Ada" : (c == 1 ? "Grace" : "Linus"));
                kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 14.0);
                kui_node_color(app, label, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
            }
        }
        kui_frame_end(app);
        samples[frame] = now_ms() - start;
    }
    qsort(samples, 180, sizeof(double), compare_double);
    printf("{\"tiles\": 9, \"frames\": 180, \"frame_ms_p50\": %.3f, \"frame_ms_p95\": %.3f}\n",
           samples[90], samples[171]);
    kui_app_destroy(app);
    return 0;
}
