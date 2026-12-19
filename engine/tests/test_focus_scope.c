/* A node can turn when another node holds focus inside the same scope, as a CSS :focus-within
 * rule does. The scope node is never focused itself: focus sits on a child of it. */
#include "kui/kui.h"
#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiApp app;

/* A 200 x 200 root holding a scope box that contains a focusable field and a 40 x 4 ring. The ring
 * turns about its centre when the scope holds focus. */
static void frame(double focus_degrees) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 200.0);
    KuiNode scope = kui_node(app, KUI_BOX, root, "scope");
    kui_node_f32(app, scope, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, scope, KUI_PROP_HEIGHT, 200.0);
    KuiNode away = kui_node(app, KUI_INPUT, root, "away");
    kui_node_f32(app, away, KUI_PROP_WIDTH, 20.0);
    kui_node_f32(app, away, KUI_PROP_HEIGHT, 20.0);
    KuiNode field = kui_node(app, KUI_INPUT, scope, "field");
    kui_node_f32(app, field, KUI_PROP_WIDTH, 20.0);
    kui_node_f32(app, field, KUI_PROP_HEIGHT, 20.0);
    KuiNode ring = kui_node(app, KUI_BOX, scope, "ring");
    kui_node_f32(app, ring, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, ring, KUI_PROP_LEFT, 80.0);
    kui_node_f32(app, ring, KUI_PROP_TOP, 98.0);
    kui_node_f32(app, ring, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, ring, KUI_PROP_HEIGHT, 4.0);
    kui_node_f32(app, ring, KUI_PROP_FOCUS_ROTATE, focus_degrees * 3.14159265358979323846 / 180.0);
    kui_node_f32(app, ring, KUI_PROP_FOCUS_MS, 400.0);
    kui_node_f32(app, ring, KUI_PROP_FOCUS_EASING, KUI_EASE_LINEAR);
    kui_node_f32(app, ring, KUI_PROP_TRANSITION_MS, 400.0);
    kui_node_focus_scope(app, ring, "scope");
    kui_frame_end(app);
}

static bool contains(double x, double y) {
    return kui_node_contains(app, kui_node_find(app, "ring"), x, y);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    app = kui_app_create("focus-scope", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);

    /* Flat at rest: a point 18 px right of the ring's centre is inside it, one above is not. */
    frame(90.0);
    CHECK(contains(118.0, 100.0));
    CHECK(!contains(100.0, 82.0));

    /* Focus the field inside the scope; the ring turns over the focus duration. */
    kui_focus(app, kui_node_find(app, "field"));
    frame(90.0);
    CHECK(kui_app_animating(app));
    /* Halfway through the turn the ring is neither flat nor upright, so the point 18 px straight
     * out is already outside it while the turn is still running. */
    kui_app_tick(app, 200.0);
    frame(90.0);
    CHECK(!contains(118.0, 100.0));
    /* At the end it is upright. */
    kui_app_tick(app, 200.0);
    frame(90.0);
    CHECK(!contains(118.0, 100.0));
    CHECK(contains(100.0, 82.0));

    /* Focusing a control outside the scope is how focus leaves it; the ring turns back. */
    kui_focus(app, kui_node_find(app, "away"));
    frame(90.0);
    kui_app_tick(app, 400.0);
    frame(90.0);
    CHECK(contains(118.0, 100.0));

    kui_app_destroy(app);

    /* `<label for>`: a click on a label, or on a box inside it, focuses the field it names. The
     * press comes after the frame that declared the label has ended, as a real click does. */
    app = kui_app_create("label-for", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    for (int pass = 0; pass < 2; pass++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode label = kui_node(app, KUI_BOX, root, "label");
        kui_node_f32(app, label, KUI_PROP_HEIGHT, 20.0);
        kui_node_label_for(app, label, "field");
        KuiNode inner = kui_node(app, KUI_BOX, label, "inner");
        kui_node_f32(app, inner, KUI_PROP_HEIGHT, 10.0);
        KuiNode plain = kui_node(app, KUI_BOX, root, "plain");
        kui_node_f32(app, plain, KUI_PROP_HEIGHT, 20.0);
        KuiNode field = kui_node(app, KUI_INPUT, root, "field");
        kui_node_f32(app, field, KUI_PROP_HEIGHT, 20.0);
        kui_frame_end(app);
    }
    KuiAppRec *rec = kui_internal_app(app);
    int field_index = (int)(kui_node_find(app, "field") & 0xffffffffLL) - 1;
    /* The press clears focus, as on anything unfocusable; the click on release moves it. */
    int inner_index = (int)(kui_node_find(app, "inner") & 0xffffffffLL) - 1;
    kui_press_focus(rec, field_index);
    CHECK(rec->focused == field_index);
    kui_press_focus(rec, inner_index);
    CHECK(rec->focused == -1);
    kui_click_focus(rec, inner_index);
    CHECK(rec->focused == field_index);
    kui_press_focus(rec, (int)(kui_node_find(app, "plain") & 0xffffffffLL) - 1);
    CHECK(rec->focused == -1);
    /* A label is a press target, as in the browser: a press on it reaches it although it
     * has no message of its own, and a press on the plain box reaches nothing. */
    int label_index = (int)(kui_node_find(app, "label") & 0xffffffffLL) - 1;
    CHECK(kui_hit_test(rec, 100, 5) == label_index);
    CHECK(kui_hit_test(rec, 100, 30) == -1);
    kui_app_destroy(app);
    if (failures > 0) fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
