/* A value the app sets directly transitions to its new value over the node's transition time when a
 * style change makes a transition apply, as CSS does. A rotation, an inset and a percentage width all
 * move through intermediate values instead of jumping; the per-property switch turns that off. Time is
 * driven by kui_app_tick, so every frame is exact. */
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

static bool contains(const char *key, double x, double y) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_contains(app, node, x, y);
}

static double x_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_x(app, node);
}

static double y_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_y(app, node);
}

static double w_of(const char *key) {
    KuiNode node = kui_node_find(app, key);
    CHECK(node != 0);
    return kui_node_w(app, node);
}

/* A 200 x 400 column with one box in it. The caller places the box; the column resolves a
 * percentage width against its own width. */
static KuiNode begin(const char *key) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 400.0);
    return kui_node(app, KUI_BOX, root, key);
}

static void end(void) {
    kui_frame_end(app);
}

/* The rotated bar lives at (10, 100), 40 x 4, and turns about its centre. */
static void rotate_frame(double degrees, double transition_ms, int transform_on) {
    KuiNode bar = begin("bar");
    kui_node_f32(app, bar, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, bar, KUI_PROP_LEFT, 10.0);
    kui_node_f32(app, bar, KUI_PROP_TOP, 100.0);
    kui_node_f32(app, bar, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, bar, KUI_PROP_HEIGHT, 4.0);
    kui_node_f32(app, bar, KUI_PROP_ROTATE, degrees * 3.14159265358979323846 / 180.0);
    kui_node_f32(app, bar, KUI_PROP_TRANSITION_MS, transition_ms);
    kui_node_f32(app, bar, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
    if (!transform_on) kui_node_f32(app, bar, KUI_PROP_TRANSITION_TRANSFORM, 0.0);
    end();
}

/* The moving box lives at (left, top), 20 x 20. */
static void inset_frame(double left, double top, double transition_ms, int layout_on) {
    KuiNode box = begin("mover");
    kui_node_f32(app, box, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, box, KUI_PROP_LEFT, left);
    kui_node_f32(app, box, KUI_PROP_TOP, top);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 20.0);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 20.0);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_MS, transition_ms);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
    if (!layout_on) kui_node_f32(app, box, KUI_PROP_TRANSITION_LAYOUT, 0.0);
    end();
}

/* The percentage box is 100% wide and 20 high, and the column is 200 wide. */
static void percent_frame(double percent, double transition_ms, int layout_on) {
    KuiNode box = begin("wide");
    kui_node_f32(app, box, KUI_PROP_WIDTH_PERCENT, percent);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 20.0);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_MS, transition_ms);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
    if (!layout_on) kui_node_f32(app, box, KUI_PROP_TRANSITION_LAYOUT, 0.0);
    end();
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    app = kui_app_create("value-transitions", 200, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);

    /* Start at rest. */
    rotate_frame(0.0, 400.0, 1);
    CHECK(!kui_app_animating(app));
    CHECK(contains("bar", 48.0, 102.0));

    /* Turning to 90 degrees starts from the angle on screen. A port that snapped would already have
     * turned the bar vertical here, and the right end would be outside the bar's box. */
    rotate_frame(90.0, 400.0, 1);
    CHECK(kui_app_animating(app));
    CHECK(contains("bar", 48.0, 102.0));
    /* A fortieth of the way in, the bar has barely turned, so its right end still covers the point. */
    kui_app_tick(app, 10.0);
    rotate_frame(90.0, 400.0, 1);
    CHECK(contains("bar", 48.0, 102.0));
    /* At the end it is vertical: 4 wide and 40 tall about its centre. */
    kui_app_tick(app, 390.0);
    rotate_frame(90.0, 400.0, 1);
    CHECK(!kui_app_animating(app));
    CHECK(!contains("bar", 48.0, 102.0));
    CHECK(contains("bar", 30.0, 118.0));

    /* With transform transitions off the turn lands at once. */
    rotate_frame(0.0, 400.0, 1);
    rotate_frame(90.0, 0.0, 0);
    CHECK(!kui_app_animating(app));
    CHECK(!contains("bar", 48.0, 102.0));

    /* An inset moves through the halfway point of its transition time. */
    inset_frame(10.0, 10.0, 200.0, 1);
    CHECK(near(x_of("mover"), 10.0) && near(y_of("mover"), 10.0));
    inset_frame(110.0, 60.0, 200.0, 1);
    CHECK(kui_app_animating(app));
    CHECK(near(x_of("mover"), 10.0) && near(y_of("mover"), 10.0));
    kui_app_tick(app, 100.0);
    inset_frame(110.0, 60.0, 200.0, 1);
    CHECK(near(x_of("mover"), 60.0) && near(y_of("mover"), 35.0));
    kui_app_tick(app, 100.0);
    inset_frame(110.0, 60.0, 200.0, 1);
    CHECK(near(x_of("mover"), 110.0) && near(y_of("mover"), 60.0));
    CHECK(!kui_app_animating(app));

    /* A percentage width resolves against the parent each frame, so it animates as the used width. */
    percent_frame(100.0, 200.0, 1);
    CHECK(near(w_of("wide"), 200.0));
    percent_frame(50.0, 200.0, 1);
    CHECK(kui_app_animating(app));
    CHECK(near(w_of("wide"), 200.0));
    kui_app_tick(app, 100.0);
    percent_frame(50.0, 200.0, 1);
    CHECK(near(w_of("wide"), 150.0));
    kui_app_tick(app, 100.0);
    percent_frame(50.0, 200.0, 1);
    CHECK(near(w_of("wide"), 100.0));
    CHECK(!kui_app_animating(app));

    /* With layout transitions off, the percentage jumps to its new value. */
    percent_frame(100.0, 200.0, 1);
    percent_frame(25.0, 200.0, 0);
    CHECK(near(w_of("wide"), 50.0));
    CHECK(!kui_app_animating(app));

    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d value transition check(s) failed\n", failures);
        return 1;
    }
    printf("value transition tests passed\n");
    return 0;
}
