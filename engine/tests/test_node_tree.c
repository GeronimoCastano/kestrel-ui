/* A month-swipe gesture asks whether a drag began inside the "grid" column. kui_node_at answers with the
 * nearest interactive node, which can be an ancestor of the grid, so that question needs kui_node_contains.
 * This test covers the parent walk from a day box, a point in a cell that no child covers, and clipping. */
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("node-tree", 402, 874, KUI_APP_HEADLESS);
    CHECK(app != 0);

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 402.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 874.0);
    KuiNode grid = kui_node(app, KUI_COLUMN, root, "grid");
    KuiNode week = kui_node(app, KUI_ROW, grid, "week-0");
    KuiNode cell = kui_node(app, KUI_BOX, week, "cell-0");
    kui_node_f32(app, cell, KUI_PROP_WIDTH, 46.0);
    kui_node_f32(app, cell, KUI_PROP_HEIGHT, 27.0);
    KuiNode day = kui_node(app, KUI_BOX, cell, "day-1");
    kui_node_msg(app, day, 1000001);
    kui_node_f32(app, day, KUI_PROP_WIDTH, 27.0);
    kui_node_f32(app, day, KUI_PROP_HEIGHT, 27.0);
    kui_frame_end(app);

    KuiNode found = kui_node_find(app, "grid");
    CHECK(found != 0);
    KuiNode target = kui_node_find(app, "day-1");
    CHECK(target != 0);

    double x = kui_node_x(app, target) + kui_node_w(app, target) / 2.0;
    double y = kui_node_y(app, target) + kui_node_h(app, target) / 2.0;
    KuiNode hit = kui_node_at(app, x, y);
    CHECK(hit != 0);
    CHECK(kui_node_value(hit) == kui_node_value(target));

    int reached = 0;
    KuiNode cursor = hit;
    for (int steps = 0; cursor != 0 && steps < 16; steps++) {
        fprintf(stderr, "ancestor %d: %s\n", steps, kui_node_key_text(app, cursor));
        if (kui_node_value(cursor) == kui_node_value(found)) {
            reached = 1;
            break;
        }
        cursor = kui_node_parent(app, cursor);
    }
    CHECK(reached);

    /* The cell is 46 points wide and the day box covers only its first 27, so this point lies in the
     * cell and the grid, yet no interactive node answers for it. */
    double gap_x = kui_node_x(app, cell) + 40.0;
    double gap_y = kui_node_y(app, cell) + kui_node_h(app, cell) / 2.0;
    CHECK(kui_node_at(app, gap_x, gap_y) == 0);
    CHECK(kui_node_contains(app, found, gap_x, gap_y));
    CHECK(kui_node_contains(app, target, x, y));
    CHECK(!kui_node_contains(app, target, gap_x, gap_y));
    CHECK(!kui_node_contains(app, found, gap_x, kui_node_y(app, grid) - 5.0));
    CHECK(!kui_node_contains(app, found, kui_node_x(app, grid) + kui_node_w(app, grid) + 5.0, gap_y));

    /* A clipping ancestor cuts off a child that extends past its edge. */
    kui_frame_begin(app);
    KuiNode clip_root = kui_node(app, KUI_COLUMN, 0, "clip-root");
    kui_node_f32(app, clip_root, KUI_PROP_WIDTH, 402.0);
    kui_node_f32(app, clip_root, KUI_PROP_HEIGHT, 874.0);
    KuiNode viewport = kui_node(app, KUI_SCROLL, clip_root, "viewport");
    kui_node_f32(app, viewport, KUI_PROP_WIDTH, 100.0);
    kui_node_f32(app, viewport, KUI_PROP_HEIGHT, 100.0);
    KuiNode inner = kui_node(app, KUI_BOX, viewport, "inner");
    kui_node_f32(app, inner, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, inner, KUI_PROP_HEIGHT, 300.0);
    kui_frame_end(app);

    KuiNode inner_node = kui_node_find(app, "inner");
    CHECK(inner_node != 0);
    double ix = kui_node_x(app, inner_node);
    double iy = kui_node_y(app, inner_node);
    CHECK(kui_node_contains(app, inner_node, ix + 50.0, iy + 50.0));
    CHECK(!kui_node_contains(app, inner_node, ix + 250.0, iy + 250.0));

    kui_frame_begin(app);
    clip_root = kui_node(app, KUI_COLUMN, 0, "clip-root");
    kui_node_f32(app, clip_root, KUI_PROP_WIDTH, 402.0);
    kui_node_f32(app, clip_root, KUI_PROP_HEIGHT, 874.0);
    viewport = kui_node(app, KUI_SCROLL, clip_root, "viewport");
    kui_node_f32(app, viewport, KUI_PROP_WIDTH, 100.0);
    kui_node_f32(app, viewport, KUI_PROP_HEIGHT, 100.0);
    kui_node_f32(app, viewport, KUI_PROP_SCROLL_Y, 40.0);
    inner = kui_node(app, KUI_BOX, viewport, "inner");
    kui_node_f32(app, inner, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, inner, KUI_PROP_HEIGHT, 300.0);
    kui_frame_end(app);
    inner_node = kui_node_find(app, "inner");
    CHECK(kui_node_y(app, inner_node) - kui_node_viewport_y(app, inner_node) == 40.0);

    kui_app_destroy(app);
    if (failures == 0) {
        printf("node tree tests passed\n");
        return 0;
    }
    return 1;
}
