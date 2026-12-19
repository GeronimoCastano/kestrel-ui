/* CSS @starting-style: a node that is new this frame runs its transitions from its starting opacity, scale and
 * offset, then holds still. A node that already exists ignores its starting values, and so does a node without
 * a transition time. Time is driven by kui_app_tick, so every frame is exact. */
#include "kui/kui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiApp app;

static bool near(double a, double b) { return fabs(a - b) < 0.01; }

static void frame(bool shown, double transition_ms) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 400.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 800.0);
    if (shown) {
        KuiNode sheet = kui_node(app, KUI_BOX, root, "sheet");
        kui_node_f32(app, sheet, KUI_PROP_HEIGHT, 100.0);
        kui_node_color(app, sheet, KUI_PROP_FILL, 0x336699FFu);
        kui_node_f32(app, sheet, KUI_PROP_TRANSITION_MS, transition_ms);
        kui_node_f32(app, sheet, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
        kui_node_f32(app, sheet, KUI_PROP_START_OPACITY, 0.0);
        kui_node_f32(app, sheet, KUI_PROP_START_SCALE, 0.5);
        kui_node_f32(app, sheet, KUI_PROP_START_DY, 40.0);
    }
    kui_frame_end(app);
}

static double y_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_y(app, node);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    app = kui_app_create("starting-style", 400, 800, KUI_APP_HEADLESS);
    CHECK(app != 0);

    frame(false, 200.0);
    CHECK(!kui_app_animating(app));

    /* The sheet appears 40 px low and moves up into place over 200 ms. */
    frame(true, 200.0);
    CHECK(kui_app_animating(app));
    CHECK(kui_node_transitioning(app, kui_node_find(app, "sheet")));
    CHECK(near(y_of("sheet"), 40.0));
    kui_app_tick(app, 100.0);
    frame(true, 200.0);
    CHECK(near(y_of("sheet"), 20.0));
    kui_app_tick(app, 100.0);
    frame(true, 200.0);
    CHECK(near(y_of("sheet"), 0.0));
    kui_app_tick(app, 16.0);
    frame(true, 200.0);
    CHECK(!kui_app_animating(app));

    /* Once it exists, its starting values no longer apply. */
    kui_app_tick(app, 16.0);
    frame(true, 200.0);
    CHECK(near(y_of("sheet"), 0.0));
    CHECK(!kui_app_animating(app));

    /* Removed and shown again, it enters again. */
    frame(false, 200.0);
    frame(true, 200.0);
    CHECK(near(y_of("sheet"), 40.0));
    CHECK(kui_app_animating(app));
    for (int i = 0; i < 20 && kui_app_animating(app); i++) { kui_app_tick(app, 50.0); frame(true, 200.0); }
    CHECK(near(y_of("sheet"), 0.0));

    /* Without a transition time the starting values do nothing, as in CSS. */
    frame(false, 0.0);
    frame(true, 0.0);
    CHECK(near(y_of("sheet"), 0.0));
    CHECK(!kui_app_animating(app));

    kui_app_destroy(app);
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    puts("starting style: ok");
    return 0;
}
