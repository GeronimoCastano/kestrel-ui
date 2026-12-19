#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int cmp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static void build(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    for (int i = 0; i < 20; i++) {
        KuiNode row = kui_node(app, KUI_ROW, root, "row");
        kui_node_f32(app, row, KUI_PROP_GAP, 8.0);
        for (int j = 0; j < 80; j++) {
            KuiNode item = kui_node(app, KUI_TEXT, row, "item");
            kui_node_text(app, item, "Message row");
            kui_node_f32(app, item, KUI_PROP_FONT_SIZE, 14.0);
        }
    }
    KuiNode button = kui_node(app, KUI_BUTTON, root, "target");
    kui_node_text(app, button, "Send");
    kui_node_msg(app, button, 7);
    kui_node_f32(app, button, KUI_PROP_WIDTH, 88.0);
    kui_node_f32(app, button, KUI_PROP_HEIGHT, 44.0);
    kui_frame_end(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("input", 1280, 720, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    build(app);
    double samples[100];
    for (int i = 0; i < 100; i++) {
        build(app);
        Uint64 start = SDL_GetPerformanceCounter();
        kui_app_touch_down(app, 40.0, 40.0);
        kui_app_touch_up(app, 40.0, 40.0);
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
        kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
        KuiNode label = kui_node(app, KUI_TEXT, root, "label");
        kui_node_text(app, label, "painted");
        kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 18.0);
        kui_frame_end(app);
        Uint64 end = SDL_GetPerformanceCounter();
        samples[i] = (double)(end - start) * 1000.0 / (double)SDL_GetPerformanceFrequency();
    }
    qsort(samples, 100, sizeof(double), cmp);
    printf("{\"input_ms_p95\": %.3f, \"input_ms_p50\": %.3f}\n", samples[94], samples[49]);
    kui_app_destroy(app);
    return 0;
}
