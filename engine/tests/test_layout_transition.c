/* A box whose height changes animates to the new height over its transition time, and the boxes after it
 * reflow with it, as a CSS transition does. Time is driven by kui_app_tick, so every frame is exact. */
#include "kui/kui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiApp app;

static bool near(double a, double b) {
    return fabs(a - b) < 0.01;
}

/* One frame: a column holding a panel of the given height, then a 50 px box under it. */
static void frame(double panel_height, double transition_ms, int layout_on, const char *panel_key) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 402.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 874.0);
    KuiNode panel = kui_node(app, KUI_BOX, root, panel_key);
    kui_node_f32(app, panel, KUI_PROP_HEIGHT, panel_height);
    kui_node_f32(app, panel, KUI_PROP_TRANSITION_MS, transition_ms);
    kui_node_f32(app, panel, KUI_PROP_TRANSITION_EASING, KUI_EASE_IN_OUT);
    if (!layout_on) kui_node_f32(app, panel, KUI_PROP_TRANSITION_LAYOUT, 0.0);
    KuiNode below = kui_node(app, KUI_BOX, root, "below");
    kui_node_f32(app, below, KUI_PROP_HEIGHT, 50.0);
    kui_frame_end(app);
}

static double height_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_h(app, node);
}

static double top_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_y(app, node);
}

/* A child transitions from 40px to 100% as its parent shrinks from 300 to 200.
 * Its X keyframes must not acquire the layout transition's delay or easing. */
static void mixed_width(void) {
    setenv("KUI_POINTER", "10,10", 1);
    app = kui_app_create("mixed width", 400, 200, KUI_APP_HEADLESS);
    CHECK(app);
    if (!app) return;
    for (int i = 0; i < 3; i++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode panel = kui_node(app, KUI_BOX, root, "panel");
        KuiNode child = kui_node(app, KUI_BOX, panel, "child");
        kui_node_f32(app, panel, KUI_PROP_WIDTH, 300);
        kui_node_f32(app, panel, KUI_PROP_HEIGHT, 100);
        kui_node_f32(app, panel, KUI_PROP_HOVER_WIDTH, 200);
        kui_node_f32(app, child, KUI_PROP_WIDTH, 40);
        kui_node_f32(app, child, KUI_PROP_HEIGHT, 50);
        kui_node_f32(app, child, KUI_PROP_HOVER_WIDTH_PERCENT, 100);
        kui_node_hover_scope(app, child, "panel");
        for (int j = 0; j < 2; j++) {
            kui_node_f32(app, j ? child : panel, KUI_PROP_TRANSITION_MS, 100);
            kui_node_f32(app, j ? child : panel, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
        }
        if (!i) kui_node_keyframes_timed(app, child, KUI_PROP_TRANSLATE_X,
            (double[]){0, 20}, 2, 100, (double[]){0,1,0,2,0}, 5);
        kui_app_tick(app, i ? 50 : 0);
        kui_frame_end(app);
        CHECK(near(kui_node_w(app, child), i == 0 ? 40 : i == 1 ? 145 : 200));
        CHECK(near(kui_node_get_f32(app, child, KUI_PROP_TRANSLATE_X), 10*i));
    }
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    app = kui_app_create("layout-transition", 402, 874, KUI_APP_HEADLESS);
    CHECK(app != 0);

    /* The first frame sets the height. Nothing has changed yet, so nothing animates. */
    frame(200.0, 300.0, 1, "panel");
    CHECK(near(height_of("panel"), 200.0));
    CHECK(!kui_app_animating(app));

    /* Closing: 200 to 0 over 300 ms, six ticks of 50 ms. The box below follows the panel's bottom edge. */
    frame(0.0, 300.0, 1, "panel");
    CHECK(kui_app_animating(app));
    double previous = height_of("panel");
    CHECK(near(previous, 200.0));
    int ticks = 0;
    while (kui_app_animating(app) && ticks < 20) {
        kui_app_tick(app, 50.0);
        frame(0.0, 300.0, 1, "panel");
        ticks++;
        double h = height_of("panel");
        CHECK(h <= previous + 0.001);
        CHECK(near(top_of("below"), h));
        if (ticks < 6) CHECK(h > 0.5 && h < 199.5);
        previous = h;
    }
    CHECK(ticks == 6);
    CHECK(near(previous, 0.0));

    /* Reopening starts from 0. Reversing part way starts from the height on screen, so nothing jumps. */
    frame(200.0, 300.0, 1, "panel");
    kui_app_tick(app, 100.0);
    frame(200.0, 300.0, 1, "panel");
    double opening = height_of("panel");
    CHECK(opening > 0.5 && opening < 199.5);
    frame(0.0, 300.0, 1, "panel");
    CHECK(near(height_of("panel"), opening));
    CHECK(kui_app_animating(app));

    /* With layout transitions off, or with no transition time, the height jumps to its new value. */
    frame(0.0, 300.0, 0, "panel");
    CHECK(near(height_of("panel"), 0.0));
    CHECK(!kui_app_animating(app));
    frame(200.0, 0.0, 1, "panel");
    CHECK(near(height_of("panel"), 200.0));
    CHECK(!kui_app_animating(app));

    /* A different node that takes the same place starts fresh and does not animate from the old node's height. */
    frame(120.0, 300.0, 1, "other");
    CHECK(near(height_of("other"), 120.0));
    CHECK(!kui_app_animating(app));

    /* A loop that never calls kui_app_tick still animates. The engine reads the clock at each frame start, so the
     * height moves in real time between frames, and wait_frame paces the loop as an app's own loop does. */
    KuiApp ticked = app;
    app = kui_app_create("layout-clock", 402, 874, KUI_APP_HEADLESS);
    CHECK(app != 0);
    frame(200.0, 300.0, 1, "panel");
    frame(0.0, 300.0, 1, "panel");
    CHECK(kui_app_animating(app));
    double clock_previous = height_of("panel");
    int moved = 0;
    for (int i = 0; i < 100 && kui_app_animating(app); i++) {
        kui_app_wait_frame(app);
        frame(0.0, 300.0, 1, "panel");
        double h = height_of("panel");
        CHECK(h <= clock_previous + 0.001);
        if (h > 0.5 && h < 199.5) moved++;
        clock_previous = h;
    }
    CHECK(moved > 3);
    CHECK(near(clock_previous, 0.0));
    CHECK(!kui_app_animating(app));
    kui_app_destroy(app);
    app = ticked;

    kui_app_destroy(app);
    mixed_width();
    if (failures != 0) {
        fprintf(stderr, "%d layout transition check(s) failed\n", failures);
        return 1;
    }
    printf("layout transition tests passed\n");
    return 0;
}
