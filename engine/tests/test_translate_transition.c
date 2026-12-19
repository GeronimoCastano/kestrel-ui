/* A box whose translate changes moves to the new translate over its transition time, as a CSS transform transition
 * does, and a node that takes over an index starts with no motion of its own. Time is driven by kui_app_tick, so
 * every frame is exact. */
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

/* One frame: a column holding a 100 px box translated by translate_y, then a 50 px box under it. The translate
 * moves the box on screen but not the box below it, which keeps its own place in the column. */
static void frame(const char *key, double translate_y, double transition_ms, int transform_on) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 402.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 874.0);
    KuiNode sheet = kui_node(app, KUI_BOX, root, key);
    kui_node_f32(app, sheet, KUI_PROP_HEIGHT, 100.0);
    kui_node_f32(app, sheet, KUI_PROP_TRANSLATE_Y, translate_y);
    kui_node_f32(app, sheet, KUI_PROP_TRANSITION_MS, transition_ms);
    kui_node_f32(app, sheet, KUI_PROP_TRANSITION_EASING, KUI_EASE_IN_OUT);
    if (!transform_on) kui_node_f32(app, sheet, KUI_PROP_TRANSITION_TRANSFORM, 0.0);
    KuiNode below = kui_node(app, KUI_BOX, root, "below");
    kui_node_f32(app, below, KUI_PROP_HEIGHT, 50.0);
    kui_frame_end(app);
}

static double y_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_y(app, node);
}

static bool moving(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_transitioning(app, node);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    app = kui_app_create("translate-transition", 402, 874, KUI_APP_HEADLESS);
    CHECK(app != 0);

    /* The first frame sets the translate. Nothing has changed yet, so nothing animates. */
    frame("sheet", 300.0, 300.0, 1);
    CHECK(near(y_of("sheet"), 300.0));
    CHECK(near(y_of("below"), 100.0));
    CHECK(!kui_app_animating(app));
    CHECK(!moving("sheet"));

    /* Sliding up: 300 to 0 over 300 ms, in 50 ms ticks. The box below keeps its place in the column. */
    frame("sheet", 0.0, 300.0, 1);
    CHECK(kui_app_animating(app));
    CHECK(moving("sheet"));
    /* The frame that first sees the new translate starts the move, so the sheet is still where it was. */
    double previous = y_of("sheet");
    CHECK(near(previous, 300.0));
    int ticks = 0;
    while (kui_app_animating(app) && ticks < 20) {
        kui_app_tick(app, 50.0);
        frame("sheet", 0.0, 300.0, 1);
        ticks++;
        double y = y_of("sheet");
        CHECK(y <= previous + 0.001);
        CHECK(near(y_of("below"), 100.0));
        if (ticks < 6) CHECK(y > 0.5 && y < 299.5);
        previous = y;
    }
    CHECK(ticks == 6);
    CHECK(near(previous, 0.0));
    CHECK(!moving("sheet"));

    /* Sliding down again, to 300, then back up to 40 while it is still on the way down. The move starts from the
     * position on screen, so nothing jumps, and it settles at the new value rather than at an old one. */
    frame("sheet", 300.0, 300.0, 1);
    kui_app_tick(app, 100.0);
    frame("sheet", 300.0, 300.0, 1);
    double sliding = y_of("sheet");
    CHECK(sliding > 0.5 && sliding < 299.5);
    frame("sheet", 40.0, 300.0, 1);
    CHECK(near(y_of("sheet"), sliding));
    for (int i = 0; i < 20 && kui_app_animating(app); i++) {
        kui_app_tick(app, 50.0);
        frame("sheet", 40.0, 300.0, 1);
    }
    CHECK(near(y_of("sheet"), 40.0));
    CHECK(!kui_app_animating(app));

    /* With transform transitions off, or with no transition time, the translate jumps to its new value. */
    frame("sheet", 0.0, 300.0, 0);
    CHECK(near(y_of("sheet"), 0.0));
    CHECK(!kui_app_animating(app));
    frame("sheet", 200.0, 0.0, 1);
    CHECK(near(y_of("sheet"), 200.0));
    CHECK(!kui_app_animating(app));

    /* A different node that takes the same place starts fresh. It does not slide from the translate the old node
     * had, even though its own translate is 0. */
    frame("other", 0.0, 300.0, 1);
    CHECK(near(y_of("other"), 0.0));
    CHECK(!kui_app_animating(app));

    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d translate transition check(s) failed\n", failures);
        return 1;
    }
    printf("translate transition tests passed\n");
    return 0;
}
