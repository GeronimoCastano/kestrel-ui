#include "kui/kui.h"
#include "../src/internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static double tree_opacity(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return -1.0;
    }
    char buffer[4096];
    size_t length = fread(buffer, 1, sizeof(buffer) - 1, file);
    buffer[length] = '\0';
    fclose(file);
    const char *key = strstr(buffer, "\"opacity\":");
    return key != NULL ? atof(key + 10) : -1.0;
}

static KuiNode build_view(KuiApp app, int animate) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode box = kui_node(app, KUI_BOX, root, "fade");
    kui_node_f32(app, box, KUI_PROP_WIDTH, 120.0);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60.0);
    kui_node_color(app, box, KUI_PROP_FILL, 0x2F6BFFFFu);
    kui_node_f32(app, box, KUI_PROP_OPACITY, 0.0);
    if (animate) {
        kui_node_animate(app, box, KUI_PROP_OPACITY, 0.0, 1.0, 100.0, KUI_ANIM_ONCE);
    }
    return box;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("anim", 320, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    kui_frame_begin(app);
    build_view(app, 1);
    kui_app_tick(app, 50.0);
    kui_frame_end(app);
    CHECK(kui_tree_json(app, "/tmp/kui-anim-50.json") == 1);
    double mid = tree_opacity("/tmp/kui-anim-50.json");
    CHECK(mid > 0.5 && mid < 1.0);

    kui_frame_begin(app);
    build_view(app, 0);
    kui_app_tick(app, 100.0);
    kui_frame_end(app);
    CHECK(kui_tree_json(app, "/tmp/kui-anim-150.json") == 1);
    double end = tree_opacity("/tmp/kui-anim-150.json");
    CHECK(end < 0.0 || end > 0.999);
    printf("animation tests passed opacity=%.3f time=%.0f\n", mid, kui_app_time(app));
    kui_app_destroy(app);

    /* No cap on running animations: 500 tracks at once all start, and all finish. A fixed table of
     * 64 once dropped the third checklist row's tracks, which froze that row halfway. */
    KuiApp many = kui_app_create("anim many", 320, 120, KUI_APP_HEADLESS);
    CHECK(many != 0);
    enum { TRACKS = 500 };
    KuiNode boxes[TRACKS];
    kui_frame_begin(many);
    KuiNode root = kui_node(many, KUI_COLUMN, 0, "root");
    for (int i = 0; i < TRACKS; i++) {
        char key[16];
        snprintf(key, sizeof(key), "b%d", i);
        boxes[i] = kui_node(many, KUI_BOX, root, key);
        kui_node_animate(many, boxes[i], KUI_PROP_OPACITY, 0.0, 1.0, 100.0, KUI_ANIM_ONCE);
    }
    kui_frame_end(many);
    int running = 0;
    for (int i = 0; i < TRACKS; i++) running += kui_node_animating(many, boxes[i], KUI_PROP_OPACITY) ? 1 : 0;
    CHECK(running == TRACKS);
    CHECK(kui_internal_app(many)->anim_capacity >= TRACKS);
    kui_frame_begin(many);
    kui_app_tick(many, 200.0);
    kui_frame_end(many);
    running = 0;
    for (int i = 0; i < TRACKS; i++) running += kui_node_animating(many, boxes[i], KUI_PROP_OPACITY) ? 1 : 0;
    CHECK(running == 0);
    CHECK(kui_internal_app(many)->anim_capacity == 0);
    printf("animation store passed tracks=%d\n", TRACKS);
    kui_app_destroy(many);
    return failures == 0 ? 0 : 1;
}
