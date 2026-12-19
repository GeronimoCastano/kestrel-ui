#include "kui/kui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("box sizing", 300, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode content = kui_node(app, KUI_COLUMN, root, "content");
    kui_node_f32(app, content, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, content, KUI_PROP_HEIGHT, 40);
    kui_node_f32(app, content, KUI_PROP_PADDING_LEFT, 8);
    kui_node_f32(app, content, KUI_PROP_PADDING_TOP, 8);
    kui_node_f32(app, content, KUI_PROP_PADDING_RIGHT, 8);
    kui_node_f32(app, content, KUI_PROP_PADDING_BOTTOM, 8);
    kui_node_f32(app, content, KUI_PROP_BORDER_LEFT, 4);
    kui_node_f32(app, content, KUI_PROP_BORDER_TOP, 4);
    kui_node_f32(app, content, KUI_PROP_BORDER_RIGHT, 4);
    kui_node_f32(app, content, KUI_PROP_BORDER_BOTTOM, 4);
    kui_node_color(app, content, KUI_PROP_BORDER_COLOR, 0x22C55EFF);
    kui_node_i32(app, content, KUI_PROP_BOX_SIZING, 1);
    KuiNode border = kui_node(app, KUI_COLUMN, root, "border");
    kui_node_f32(app, border, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, border, KUI_PROP_HEIGHT, 40);
    kui_node_f32(app, border, KUI_PROP_PADDING_LEFT, 8);
    kui_node_f32(app, border, KUI_PROP_PADDING_TOP, 8);
    kui_node_f32(app, border, KUI_PROP_PADDING_RIGHT, 8);
    kui_node_f32(app, border, KUI_PROP_PADDING_BOTTOM, 8);
    kui_node_f32(app, border, KUI_PROP_BORDER_LEFT, 4);
    kui_node_f32(app, border, KUI_PROP_BORDER_TOP, 4);
    kui_node_f32(app, border, KUI_PROP_BORDER_RIGHT, 4);
    kui_node_f32(app, border, KUI_PROP_BORDER_BOTTOM, 4);
    kui_node_color(app, border, KUI_PROP_BORDER_COLOR, 0x22C55EFF);
    /* Auto height: the padding and border are added once. A 20 px child makes a 44 px
     * frame under both box models (20 + 16 + 8), not 68 under content-box. */
    KuiNode auto_content = kui_node(app, KUI_COLUMN, root, "auto-content");
    kui_node_f32(app, auto_content, KUI_PROP_MIN_HEIGHT, -1);
    kui_node_f32(app, auto_content, KUI_PROP_PADDING_LEFT, 8);
    kui_node_f32(app, auto_content, KUI_PROP_PADDING_TOP, 8);
    kui_node_f32(app, auto_content, KUI_PROP_PADDING_RIGHT, 8);
    kui_node_f32(app, auto_content, KUI_PROP_PADDING_BOTTOM, 8);
    kui_node_f32(app, auto_content, KUI_PROP_BORDER_LEFT, 4);
    kui_node_f32(app, auto_content, KUI_PROP_BORDER_TOP, 4);
    kui_node_f32(app, auto_content, KUI_PROP_BORDER_RIGHT, 4);
    kui_node_f32(app, auto_content, KUI_PROP_BORDER_BOTTOM, 4);
    kui_node_i32(app, auto_content, KUI_PROP_BOX_SIZING, 1);
    KuiNode auto_item = kui_node(app, KUI_COLUMN, auto_content, "auto-item");
    kui_node_f32(app, auto_item, KUI_PROP_WIDTH, 50);
    kui_node_f32(app, auto_item, KUI_PROP_HEIGHT, 20);
    KuiNode auto_border = kui_node(app, KUI_COLUMN, root, "auto-border");
    kui_node_f32(app, auto_border, KUI_PROP_MIN_HEIGHT, -1);
    kui_node_f32(app, auto_border, KUI_PROP_PADDING_TOP, 8);
    kui_node_f32(app, auto_border, KUI_PROP_PADDING_BOTTOM, 8);
    kui_node_f32(app, auto_border, KUI_PROP_BORDER_TOP, 4);
    kui_node_f32(app, auto_border, KUI_PROP_BORDER_BOTTOM, 4);
    KuiNode auto_border_item = kui_node(app, KUI_COLUMN, auto_border, "auto-border-item");
    kui_node_f32(app, auto_border_item, KUI_PROP_WIDTH, 50);
    kui_node_f32(app, auto_border_item, KUI_PROP_HEIGHT, 20);
    kui_frame_end(app);
    CHECK(fabs(kui_node_w(app, content) - 124) < 0.001);
    CHECK(fabs(kui_node_h(app, content) - 64) < 0.001);
    CHECK(fabs(kui_node_w(app, border) - 100) < 0.001);
    CHECK(fabs(kui_node_h(app, border) - 40) < 0.001);
    CHECK(fabs(kui_node_h(app, auto_item) - 20) < 0.001);
    CHECK(fabs(kui_node_h(app, auto_content) - 44) < 0.001);
    CHECK(fabs(kui_node_h(app, auto_border) - 44) < 0.001);
    kui_app_destroy(app);
    if (failures == 0) { printf("box sizing tests passed\n"); return 0; }
    return 1;
}
