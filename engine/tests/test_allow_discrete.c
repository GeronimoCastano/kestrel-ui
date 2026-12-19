/* transition-behavior: allow-discrete: a hidden node animates out before it goes, takes no input
 * while it does, and plays its starting style again when it comes back. */
#include "kui/kui.h"
#include <math.h>
#include <stdio.h>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static KuiApp app;

static void frame(bool open, double opacity_when_open) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 400.0f);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 300.0f);
    KuiNode pop = kui_node(app, KUI_BOX, root, "pop");
    kui_node_f32(app, pop, KUI_PROP_WIDTH, 100.0f);
    kui_node_f32(app, pop, KUI_PROP_HEIGHT, 100.0f);
    kui_node_color(app, pop, KUI_PROP_FILL, 0xFF0000FF);
    kui_node_f32(app, pop, KUI_PROP_TRANSITION_MS, 200.0f);
    kui_node_f32(app, pop, KUI_PROP_START_OPACITY, 0.0f);
    kui_node_f32(app, pop, KUI_PROP_OPACITY, open ? (float)opacity_when_open : 0.0f);
    kui_node_msg(app, pop, 7);
    kui_node_flag(app, pop, KUI_FLAG_ALLOW_DISCRETE, true);
    if (!open) kui_node_flag(app, pop, KUI_FLAG_HIDDEN, true);
    kui_frame_end(app);
}

static bool drawn(void) { return kui_node_contains(app, kui_node_find(app, "pop"), 50, 50) || kui_app_animating(app); }

int main(void) {
    app = kui_app_create("allow-discrete", 400, 300, KUI_APP_HEADLESS);
    if (app == 0) { fprintf(stderr, "no app\n"); return 1; }
    frame(true, 1.0);
    for (int i = 0; i < 20; i++) { kui_app_tick(app, 16.0); frame(true, 1.0); }
    CHECK(!kui_app_animating(app));
    CHECK(kui_node_contains(app, kui_node_find(app, "pop"), 50, 50));

    /* Hiding it starts the exit: it keeps drawing and animating, but a click goes past it. */
    kui_app_tick(app, 16.0);
    frame(false, 1.0);
    kui_app_tick(app, 16.0);
    frame(false, 1.0);
    CHECK(kui_app_animating(app));
    CHECK(!kui_node_contains(app, kui_node_find(app, "pop"), 50, 50));
    CHECK(kui_node_w(app, kui_node_find(app, "pop")) > 99.0);

    /* Once the exit ends the node is gone. */
    for (int i = 0; i < 20; i++) { kui_app_tick(app, 16.0); frame(false, 1.0); }
    CHECK(!kui_app_animating(app));
    CHECK(kui_node_w(app, kui_node_find(app, "pop")) < 1.0);

    /* Shown again, it fades in from its starting style. */
    kui_app_tick(app, 16.0);
    frame(true, 1.0);
    kui_app_tick(app, 16.0);
    frame(true, 1.0);
    CHECK(kui_app_animating(app));
    (void)drawn;

    kui_app_destroy(app);
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("allow discrete: ok\n");
    return 0;
}
