#include "kui/kui.h"

#include <stdio.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode positioned(KuiApp app, int kind, KuiNode parent, const char *key,
                          int x, int y, int w, int h) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    return node;
}

static void nested_scroll(KuiApp app, int outer_offset, bool already_focused) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    KuiNode first = kui_node(app, KUI_BOX, root, "first");
    KuiNode field = positioned(app, KUI_INPUT, first, "field", 16, 42, 60, 32);
    kui_node_text(app, field, "abcd");
    KuiNode outer = positioned(app, KUI_SCROLL, root, "outer", 30, 25, 180, 130);
    kui_node_f32(app, outer, KUI_PROP_SCROLL_X, 4);
    kui_node_f32(app, outer, KUI_PROP_SCROLL_Y, outer_offset);
    KuiNode inner = positioned(app, KUI_SCROLL, outer, "inner", 20, 30, 120, 90);
    kui_node_f32(app, inner, KUI_PROP_SCROLL_X, 2);
    kui_node_f32(app, inner, KUI_PROP_SCROLL_Y, 7);
    CHECK(kui_node_reparent(app, field, inner));
    kui_frame_end(app);
    CHECK(kui_node_x(app, field) == 66 && kui_node_y(app, field) == 97);
    CHECK(kui_hit_test_node(app, 62, 92 - outer_offset) == field);
    CHECK(kui_text_caret_x(app, field, 0) == 70);
    if (already_focused) CHECK(kui_focused(app) == field);
    else kui_focus(app, field);
}

int main(void) {
    KuiApp app = kui_app_create("reparent", 300, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = positioned(app, KUI_BOX, 0, "root", 0, 0, 300, 200);
    KuiNode first = positioned(app, KUI_BOX, root, "first", 10, 10, 60, 40);
    KuiNode second = positioned(app, KUI_BOX, root, "second", 100, 10, 60, 40);
    KuiNode child = positioned(app, KUI_BOX, first, "child", 0, 0, 20, 20);
    CHECK(kui_node_parent(app, child) == first);
    CHECK(kui_node_reparent(app, child, second));
    CHECK(kui_node_parent(app, child) == second);
    CHECK(!kui_node_reparent(app, second, child));
    CHECK(!kui_node_reparent(app, root, second));
    kui_frame_end(app);
    CHECK(kui_node_parent(app, child) == second);
    CHECK(kui_node_x(app, child) == 100);
    CHECK(kui_node_y(app, child) == 10);
    nested_scroll(app, 18, false);
    nested_scroll(app, 24, true);
    kui_app_destroy(app);
    if (failures != 0) return 1;
    printf("reparent: ok\n");
    return 0;
}
