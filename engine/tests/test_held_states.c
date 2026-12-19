/* Values a hover or press rule holds for as long as its state lasts, as two batch-6 ports met:
 *   - a layout value with no transition (switches-6's `:active` knob takes margin-top and
 *     margin-left 2px) must stay applied on every frame of the press, not only the first;
 *   - `visibility: hidden` takes a box out of paint and hit testing, and a hover rule that makes
 *     it visible again does so at once (tooltips-6's tooltip). */
#include "kui/kui.h"
#include "../src/internal.h"

#include <stdio.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static int index_of_key(KuiApp app, const char *key) {
    return (int)(kui_node_find(app, key) & 0xffffffffLL) - 1;
}

static void size(KuiApp app, KuiNode node, double w, double h) {
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
}

static void place(KuiApp app, KuiNode node, double left, double top) {
    kui_node_f32(app, node, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, node, KUI_PROP_LEFT, left);
    kui_node_f32(app, node, KUI_PROP_TOP, top);
}

/* A 100x100 hover area at the origin holding a positioned knob that takes a 30px left margin
 * while the area is hovered. Its transition lists only the transform, so the margin snaps. */
static void margin_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 200.0, 200.0);
    KuiNode area = kui_node(app, KUI_BOX, root, "area");
    size(app, area, 100.0, 100.0);
    kui_node_f32(app, area, KUI_PROP_POSITION, 3.0);
    KuiNode knob = kui_node(app, KUI_BOX, area, "knob");
    size(app, knob, 20.0, 20.0);
    place(app, knob, 0.0, 0.0);
    kui_node_hover_scope(app, knob, "area");
    kui_node_f32(app, knob, KUI_PROP_HOVER_MARGIN_LEFT, 30.0);
    kui_node_f32(app, knob, KUI_PROP_TRANSITION_MS, 300.0);
    kui_node_f32(app, knob, KUI_PROP_TRANSITION_TRANSFORM, 1.0);
    kui_node_f32(app, knob, KUI_PROP_TRANSITION_LAYOUT, 0.0);
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

/* A hidden tooltip over a 50x50 trigger, shown while the container is hovered. */
static void tooltip_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 200.0, 200.0);
    KuiNode container = kui_node(app, KUI_BOX, root, "container");
    size(app, container, 50.0, 50.0);
    place(app, container, 100.0, 100.0);
    KuiNode tip = kui_node(app, KUI_BOX, container, "tip");
    size(app, tip, 100.0, 40.0);
    place(app, tip, -25.0, -60.0);
    kui_node_f32(app, tip, KUI_PROP_VISIBILITY_HIDDEN, 1.0);
    kui_node_f32(app, tip, KUI_PROP_HOVER_VISIBLE, 1.0);
    kui_node_hover_scope(app, tip, "container");
    KuiNode inner = kui_node(app, KUI_BOX, tip, "inner");
    size(app, inner, 20.0, 20.0);
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

int main(void) {
    KuiApp app = kui_app_create("held-margin", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    KuiAppRec *rec = kui_internal_app(app);
    rec->pointer_present = false;
    margin_frame(app);
    CHECK(rec->nodes[index_of_key(app, "knob")].x == 0.0);
    rec->pointer_present = true;
    rec->pointer_x = 80.0;
    rec->pointer_y = 80.0;
    /* The frame the hover begins, and every later frame it lasts, place the knob 30px in. */
    for (int i = 0; i < 4; i++) {
        margin_frame(app);
        CHECK(rec->nodes[index_of_key(app, "knob")].x == 30.0);
    }
    rec->pointer_present = false;
    margin_frame(app);
    margin_frame(app);
    CHECK(rec->nodes[index_of_key(app, "knob")].x == 0.0);
    kui_app_destroy(app);

    app = kui_app_create("visibility", 200, 200, KUI_APP_HEADLESS);
    rec = kui_internal_app(app);
    rec->pointer_present = false;
    tooltip_frame(app);
    tooltip_frame(app);
    /* Hidden: the tooltip and its child are not hit; the pointer reaches what is behind. */
    CHECK(kui_node_invisible(rec, index_of_key(app, "tip")));
    CHECK(kui_hover_test(rec, 110.0, 50.0) == index_of_key(app, "root"));
    CHECK(kui_hover_test(rec, 80.0, 45.0) == index_of_key(app, "root"));
    /* Hovering the container shows it at once, and it then takes the pointer itself. */
    rec->pointer_present = true;
    rec->pointer_x = 120.0;
    rec->pointer_y = 120.0;
    tooltip_frame(app);
    tooltip_frame(app);
    CHECK(!kui_node_invisible(rec, index_of_key(app, "tip")));
    CHECK(kui_hover_test(rec, 110.0, 50.0) == index_of_key(app, "tip"));
    CHECK(kui_hover_test(rec, 80.0, 45.0) == index_of_key(app, "inner"));
    kui_app_destroy(app);
    if (failures > 0) fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
