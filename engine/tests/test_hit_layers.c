/* How the pointer finds a node, as Chrome does, in three cases a port met:
 *   - `pointer-events` inherits, and a descendant's explicit `auto` takes the pointer back;
 *   - a clipping box with rounded corners clips its in-flow content to the rounded border, but a
 *     positioned descendant (its own paint layer) only to the box's rectangle;
 *   - a `:hover` letter-spacing widens the text, and the boxes around it, while hovered;
 *   - a `:focus` shadow layer eases in and out with the node's transition. */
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

static void pointer_events_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 200.0, 200.0);
    KuiNode none = kui_node(app, KUI_BOX, root, "none");
    size(app, none, 200.0, 200.0);
    kui_node_f32(app, none, KUI_PROP_POINTER_EVENTS, 1.0);
    KuiNode quiet = kui_node(app, KUI_BOX, none, "quiet");
    size(app, quiet, 50.0, 50.0);
    place(app, quiet, 0.0, 0.0);
    KuiNode back = kui_node(app, KUI_BOX, none, "back");
    size(app, back, 50.0, 50.0);
    place(app, back, 100.0, 0.0);
    kui_node_f32(app, back, KUI_PROP_POINTER_EVENTS, -1.0);
    KuiNode inner = kui_node(app, KUI_BOX, back, "inner");
    size(app, inner, 20.0, 20.0);
    kui_frame_end(app);
}

static void corner_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 200.0, 200.0);
    /* A 100 x 40 pill at (50, 50), clipping. */
    KuiNode pill = kui_node(app, KUI_BOX, root, "pill");
    size(app, pill, 100.0, 40.0);
    place(app, pill, 50.0, 50.0);
    kui_node_flag(app, pill, KUI_FLAG_CLIP, true);
    for (int corner = KUI_PROP_RADIUS_TL; corner <= KUI_PROP_RADIUS_BR; corner++)
        kui_node_f32(app, pill, corner, 20.0);
    /* An in-flow child that fills the pill, and a positioned one twice its size. */
    KuiNode flow = kui_node(app, KUI_BOX, pill, "flow");
    size(app, flow, 100.0, 40.0);
    KuiNode glow = kui_node(app, KUI_BOX, pill, "glow");
    size(app, glow, 200.0, 80.0);
    place(app, glow, -50.0, -20.0);
    kui_frame_end(app);
}

static double text_width(KuiApp app, bool hover) {
    KuiAppRec *rec = kui_internal_app(app);
    rec->pointer_present = hover;
    rec->pointer_x = 10.0;
    rec->pointer_y = 10.0;
    for (int pass = 0; pass < 3; pass++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_ROW, 0, "root");
        size(app, root, 400.0, 100.0);
        KuiNode label = kui_node(app, KUI_TEXT, root, "label");
        kui_node_text(app, label, "Share");
        kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 14.0);
        kui_node_f32(app, label, KUI_PROP_HOVER_LETTER_SPACING, 1.0);
        kui_frame_end(app);
        kui_app_tick(app, 16.0);
    }
    return rec->nodes[index_of_key(app, "label")].w;
}

static float focus_ring_gate(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 200.0, 200.0);
    KuiNode field = kui_node(app, KUI_INPUT, root, "field");
    size(app, field, 100.0, 40.0);
    kui_node_f32(app, field, KUI_PROP_TRANSITION_MS, 300.0);
    kui_node_f32(app, field, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
    kui_node_color(app, field, KUI_PROP_SHADOW_LAYER_BASE, 0x242424FFu);
    kui_node_f32(app, field, KUI_PROP_SHADOW_LAYER_BASE + 4, 2.0);
    kui_node_f32(app, field, KUI_PROP_SHADOW_LAYER_BASE + 5, 2.0 * KUI_SHADOW_WHEN_FOCUS);
    kui_frame_end(app);
    kui_app_tick(app, 50.0);
    KuiAppRec *rec = kui_internal_app(app);
    return kui_shadow_layer(rec, &rec->nodes[index_of_key(app, "field")].style, 0)->gate;
}

int main(void) {
    KuiApp app = kui_app_create("hit-layers", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    pointer_events_frame(app);
    KuiAppRec *rec = kui_internal_app(app);
    /* Under `none`, a plain child is transparent; an `auto` child and its own children answer. */
    CHECK(kui_hover_test(rec, 10.0, 10.0) == index_of_key(app, "root"));
    CHECK(kui_hover_test(rec, 140.0, 40.0) == index_of_key(app, "back"));
    CHECK(kui_hover_test(rec, 110.0, 10.0) == index_of_key(app, "inner"));
    kui_app_destroy(app);

    app = kui_app_create("hit-corner", 200, 200, KUI_APP_HEADLESS);
    corner_frame(app);
    rec = kui_internal_app(app);
    /* The centre reaches the topmost child, the glow. */
    CHECK(kui_hover_test(rec, 100.0, 70.0) == index_of_key(app, "glow"));
    /* (52, 52) is inside the pill's rectangle but outside its rounded corner: only the positioned
     * glow still takes it; past the rectangle only the root does. */
    CHECK(kui_hover_test(rec, 52.0, 52.0) == index_of_key(app, "glow"));
    CHECK(kui_hover_test(rec, 45.0, 70.0) == index_of_key(app, "root"));
    kui_app_destroy(app);

    /* Without the glow, the in-flow child stays inside the rounded border. */
    app = kui_app_create("hit-corner-flow", 200, 200, KUI_APP_HEADLESS);
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 200.0, 200.0);
    KuiNode pill = kui_node(app, KUI_BOX, root, "pill");
    size(app, pill, 100.0, 40.0);
    place(app, pill, 50.0, 50.0);
    kui_node_flag(app, pill, KUI_FLAG_CLIP, true);
    for (int corner = KUI_PROP_RADIUS_TL; corner <= KUI_PROP_RADIUS_BR; corner++)
        kui_node_f32(app, pill, corner, 20.0);
    KuiNode flow = kui_node(app, KUI_BOX, pill, "flow");
    size(app, flow, 100.0, 40.0);
    kui_frame_end(app);
    rec = kui_internal_app(app);
    CHECK(kui_hover_test(rec, 52.0, 52.0) == index_of_key(app, "root"));
    CHECK(kui_hover_test(rec, 100.0, 70.0) == index_of_key(app, "flow"));
    kui_app_destroy(app);

    app = kui_app_create("hover-letter-spacing", 400, 100, KUI_APP_HEADLESS);
    double rest = text_width(app, false);
    double hovered = text_width(app, true);
    /* Five letters, one pixel each. */
    CHECK(rest > 0.0);
    CHECK(hovered > rest + 4.0 && hovered < rest + 6.0);
    CHECK(text_width(app, false) == rest);
    kui_app_destroy(app);

    app = kui_app_create("focus-ring", 200, 200, KUI_APP_HEADLESS);
    CHECK(focus_ring_gate(app) == 0.0f);
    rec = kui_internal_app(app);
    CHECK(kui_focus_set_rec(rec, index_of_key(app, "field")));
    float first = focus_ring_gate(app);
    float later = focus_ring_gate(app);
    for (int i = 0; i < 8; i++) focus_ring_gate(app);
    float settled = focus_ring_gate(app);
    CHECK(first >= 0.0f && first < later && later < 1.0f);
    CHECK(settled == 1.0f);
    rec->focused = -1;
    rec->focus_identity = 0;
    float leaving = focus_ring_gate(app);
    leaving = focus_ring_gate(app);
    CHECK(leaving > 0.0f && leaving < 1.0f);
    kui_app_destroy(app);

    if (failures > 0) fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
