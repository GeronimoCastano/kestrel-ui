/* A :hover transform holds once its transition ends, rather than drawing at rest again. */
#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200.0f);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 100.0f);
    KuiNode box = kui_node(app, KUI_BOX, root, "box");
    kui_node_f32(app, box, KUI_PROP_WIDTH, 40.0f);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 40.0f);
    kui_node_color(app, box, KUI_PROP_FILL, 0x336699FFu);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_MS, 100.0f);
    kui_node_f32(app, box, KUI_PROP_HOVER_TRANSLATE_X, 10.0f);
    kui_frame_end(app);
}

int main(void) {
    setenv("KUI_POINTER", "20,20", 1);
    KuiApp app = kui_app_create("hover-hold", 200, 100, KUI_APP_HEADLESS);
    if (app == 0) { fprintf(stderr, "no app\n"); return 1; }
    for (int i = 0; i < 30; i++) { kui_app_tick(app, 16.0); frame(app); }
    CHECK(!kui_app_animating(app));
    KuiNode box = kui_node_find(app, "box");
    /* Moved 10 points right: the box now covers 10..50. */
    CHECK(kui_node_contains(app, box, 45, 20));
    CHECK(!kui_node_contains(app, box, 5, 20));
    kui_app_destroy(app);
    unsetenv("KUI_POINTER");
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("hover hold: ok\n");
    return 0;
}
