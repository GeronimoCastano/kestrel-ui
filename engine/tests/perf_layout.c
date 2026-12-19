#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv) {
    int nodes = argc > 1 ? atoi(argv[1]) : 1000;
    int frames = argc > 2 ? atoi(argv[2]) : 120;
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("layout perf", 1280, 800, KUI_APP_HEADLESS);
    if (app == 0) {
        return 1;
    }
    double *samples = calloc((size_t)frames, sizeof(double));
    if (samples == NULL) {
        return 1;
    }
    for (int frame = 0; frame < frames; frame++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 8.0);
        kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 8.0);
        kui_node_f32(app, root, KUI_PROP_GAP, 2.0);
        KuiNode row = kui_node(app, KUI_ROW, root, "row");
        kui_node_f32(app, row, KUI_PROP_GAP, 2.0);
        kui_node_f32(app, row, KUI_PROP_FLEX_WRAP, 1.0);
        for (int i = 0; i < nodes; i++) {
            KuiNode box = kui_node(app, KUI_BOX, row, "");
            kui_node_f32(app, box, KUI_PROP_WIDTH,
                         40.0 + (double)(i % 5) + (i == nodes - 1 ? (double)(frame % 2) : 0.0));
            kui_node_f32(app, box, KUI_PROP_HEIGHT, 24.0);
            if (i % 17 == 0) {
                kui_node_f32(app, box, KUI_PROP_FLEX_GROW, 1.0);
            }
            kui_node_color(app, box, KUI_PROP_FILL, 0x2F6BFFFFu);
        }
        kui_frame_end(app);
        samples[frame] = kui_last_layout_ms(app);
    }
    const char *tree_path = getenv("KUI_TREE");
    long tree_bytes = 0;
    if (tree_path != NULL) {
        kui_tree_json(app, tree_path);
        struct stat info;
        if (stat(tree_path, &info) == 0) tree_bytes = (long)info.st_size;
    }
    qsort(samples, (size_t)frames, sizeof(double), compare_double);
    double p50 = samples[frames / 2];
    double p95 = samples[(int)((double)frames * 0.95)];
    printf("{\"nodes\": %d, \"frames\": %d, \"layout_ms_p50\": %.3f, \"layout_ms_p95\": %.3f, "
           "\"tree_bytes\": %ld}\n",
           nodes, frames, p50, p95, tree_bytes);
    free(samples);
    kui_app_destroy(app);
    return 0;
}
