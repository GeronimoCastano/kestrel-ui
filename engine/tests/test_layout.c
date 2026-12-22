#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiNode minimum_scene(KuiApp app, double first_height, double minimum, double maximum) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "minimum-root");
    KuiNode limited = kui_node(app, KUI_COLUMN, root, "limited");
    kui_node_f32(app, limited, KUI_PROP_HEIGHT, 60);
    KuiNode content = kui_node(app, KUI_COLUMN, limited, "content");
    kui_node_f32(app, content, KUI_PROP_FLEX_SHRINK, 1);
    kui_node_f32(app, content, KUI_PROP_MIN_HEIGHT, minimum);
    kui_node_f32(app, content, KUI_PROP_MAX_HEIGHT, maximum);
    kui_node_f32(app, content, KUI_PROP_PADDING_TOP, 3);
    kui_node_f32(app, content, KUI_PROP_PADDING_BOTTOM, 7);
    KuiNode first = kui_node(app, KUI_BOX, content, "first");
    kui_node_f32(app, first, KUI_PROP_HEIGHT, first_height);
    KuiNode second = kui_node(app, KUI_BOX, content, "second");
    kui_node_f32(app, second, KUI_PROP_HEIGHT, 50);
    KuiNode hidden = kui_node(app, KUI_BOX, content, "hidden");
    kui_node_f32(app, hidden, KUI_PROP_HEIGHT, 500);
    kui_node_flag(app, hidden, KUI_FLAG_HIDDEN, true);
    KuiNode absolute = kui_node(app, KUI_BOX, content, "absolute");
    kui_node_f32(app, absolute, KUI_PROP_HEIGHT, 500);
    kui_node_i32(app, absolute, KUI_PROP_POSITION, 1);
    kui_frame_end(app);
    return content;
}

static void check_retained_changes(KuiApp app) {
    double initial_width = 0;
    /* Moving a pooled slot into the first branch means its old owner has
     * not been visited yet. Then switch back to the previous topology. */
    for (int frame = 0; frame < 4; ++frame) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_ROW, 0, "root");
        KuiNode left = kui_node(app, KUI_BOX, root, "left");
        KuiNode right = kui_node(app, KUI_BOX, root, "right");
        kui_node_f32(app, left, KUI_PROP_WIDTH, 150);
        KuiNode item = kui_node(app, KUI_TEXT, frame == 1 ? left : right, "label");
        kui_node_text(app, item, frame == 0 ? "i" : "Measured after content changes");
        if (frame == 3) kui_app_set_safe_area(app, 7, 13, 0, 17);
        kui_frame_end(app);
        double x = kui_node_x(app, item);
        if (frame == 0) initial_width = kui_node_w(app, item);
        if (frame == 1) CHECK(x == 0);
        if (frame == 2) CHECK(x == 150 && kui_node_w(app, item) > initial_width + 10);
        if (frame == 3) CHECK(x == 167 && kui_node_y(app, item) == 7);
    }
    double previous = 0;
    for (int i = 0; i < 2; ++i) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_ROW, 0, "measure-root");
        KuiNode text = kui_node(app, KUI_TEXT, root, "changing");
        kui_node_text(app, text, i == 0 ? "i" : "Wider label");
        kui_frame_end(app);
        if (i == 1) CHECK(kui_node_w(app, text) > previous + 10);
        previous = kui_node_w(app, text);
    }
}

static void check_inner_flex_shrink(KuiApp app, bool row) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode line = kui_node(app, row ? KUI_ROW : KUI_COLUMN, root, "line");
    int extent = row ? KUI_PROP_WIDTH : KUI_PROP_HEIGHT;
    kui_node_f32(app, line, extent, 140);
    KuiNode padded = kui_node(app, KUI_BOX, line, "padded");
    KuiNode plain = kui_node(app, KUI_BOX, line, "plain");
    kui_node_f32(app, padded, extent, 100);
    kui_node_f32(app, plain, extent, 100);
    kui_node_f32(app, padded, KUI_PROP_FLEX_SHRINK, 1);
    kui_node_f32(app, plain, KUI_PROP_FLEX_SHRINK, 1);
    kui_node_f32(app, padded, row ? KUI_PROP_PADDING_LEFT : KUI_PROP_PADDING_TOP, 45);
    kui_node_f32(app, padded, row ? KUI_PROP_BORDER_LEFT : KUI_PROP_BORDER_TOP, 5);
    kui_frame_end(app);
    /* The 60px deficit is split 20:40 by the 50px and 100px content boxes. */
    CHECK(fabs((row ? kui_node_w(app, padded) : kui_node_h(app, padded)) - 80) < 0.001);
    CHECK(fabs((row ? kui_node_w(app, plain) : kui_node_h(app, plain)) - 60) < 0.001);
}

static void check_absolute_containing_block(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "cb-root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 20.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 20.0);
    KuiNode plain = kui_node(app, KUI_BOX, root, "plain-box");
    kui_node_f32(app, plain, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, plain, KUI_PROP_HEIGHT, 100.0);
    KuiNode absolute = kui_node(app, KUI_BOX, plain, "page-anchored");
    kui_node_f32(app, absolute, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, absolute, KUI_PROP_RIGHT, 10.0);
    kui_node_f32(app, absolute, KUI_PROP_BOTTOM, 5.0);
    kui_node_f32(app, absolute, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, absolute, KUI_PROP_HEIGHT, 20.0);
    KuiNode positioned = kui_node(app, KUI_BOX, root, "positioned-box");
    kui_node_f32(app, positioned, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, positioned, KUI_PROP_LEFT, 100.0);
    kui_node_f32(app, positioned, KUI_PROP_TOP, 150.0);
    kui_node_f32(app, positioned, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, positioned, KUI_PROP_HEIGHT, 100.0);
    kui_node_f32(app, positioned, KUI_PROP_BORDER_LEFT, 2.0);
    kui_node_f32(app, positioned, KUI_PROP_BORDER_TOP, 2.0);
    KuiNode fixed = kui_node(app, KUI_BOX, positioned, "viewport-anchored");
    kui_node_f32(app, fixed, KUI_PROP_POSITION, 4.0);
    kui_node_f32(app, fixed, KUI_PROP_RIGHT, 5.0);
    kui_node_f32(app, fixed, KUI_PROP_BOTTOM, 5.0);
    kui_node_f32(app, fixed, KUI_PROP_WIDTH, 10.0);
    kui_node_f32(app, fixed, KUI_PROP_HEIGHT, 10.0);
    KuiNode anchored = kui_node(app, KUI_BOX, positioned, "box-anchored");
    kui_node_f32(app, anchored, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, anchored, KUI_PROP_RIGHT, 5.0);
    kui_node_f32(app, anchored, KUI_PROP_BOTTOM, 5.0);
    kui_node_f32(app, anchored, KUI_PROP_WIDTH, 20.0);
    kui_node_f32(app, anchored, KUI_PROP_HEIGHT, 10.0);
    kui_frame_end(app);
    CHECK(kui_node_x(app, absolute) == kui_node_x(app, root) +
          kui_node_w(app, root) - 10.0 - 40.0);
    CHECK(kui_node_y(app, absolute) == kui_node_y(app, root) +
          kui_node_h(app, root) - 5.0 - 20.0);
    CHECK(kui_node_x(app, anchored) == kui_node_x(app, positioned) +
          kui_node_w(app, positioned) - 5.0 - 20.0);
    CHECK(kui_node_y(app, anchored) == kui_node_y(app, positioned) +
          kui_node_h(app, positioned) - 5.0 - 10.0);
    CHECK(kui_node_x(app, fixed) == kui_node_x(app, root) + kui_node_w(app, root) - 5.0 - 10.0);
    CHECK(kui_node_y(app, fixed) == kui_node_y(app, root) + kui_node_h(app, root) - 5.0 - 10.0);
}

static void check_relative_offsets(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "relative-root");
    KuiNode row = kui_node(app, KUI_ROW, root, "relative-row");
    kui_node_f32(app, row, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, row, KUI_PROP_HEIGHT, 50.0);
    KuiNode shifted = kui_node(app, KUI_BOX, row, "shifted");
    kui_node_f32(app, shifted, KUI_PROP_POSITION, 3.0);
    kui_node_f32(app, shifted, KUI_PROP_LEFT, 10.0);
    kui_node_f32(app, shifted, KUI_PROP_TOP, 5.0);
    kui_node_f32(app, shifted, KUI_PROP_WIDTH, 50.0);
    kui_node_f32(app, shifted, KUI_PROP_HEIGHT, 20.0);
    KuiNode sibling = kui_node(app, KUI_BOX, row, "sibling");
    kui_node_f32(app, sibling, KUI_PROP_WIDTH, 50.0);
    kui_node_f32(app, sibling, KUI_PROP_HEIGHT, 20.0);
    kui_frame_end(app);
    CHECK(kui_node_x(app, shifted) == kui_node_x(app, row) + 10.0);
    CHECK(kui_node_y(app, shifted) == kui_node_y(app, row) + 5.0);
    CHECK(kui_node_x(app, sibling) == kui_node_x(app, row) + 50.0);
    CHECK(kui_node_w(app, row) == 300.0);
    CHECK(kui_node_h(app, row) == 50.0);
}

static void check_percent_dimensions(KuiApp app) {
    for (int frame = 0; frame < 2; ++frame) {
        double width = frame == 0 ? 400.0 : 600.0;
        double height = frame == 0 ? 200.0 : 300.0;
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "percent-root");
        KuiNode parent = kui_node(app, KUI_COLUMN, root, "percent-parent");
        kui_node_f32(app, parent, KUI_PROP_WIDTH, width);
        kui_node_f32(app, parent, KUI_PROP_HEIGHT, height);
        KuiNode child = kui_node(app, KUI_COLUMN, parent, "percent-child");
        kui_node_f32(app, child, KUI_PROP_WIDTH_PERCENT, 80);
        kui_node_f32(app, child, KUI_PROP_MAX_WIDTH_PERCENT, 50);
        kui_node_f32(app, child, KUI_PROP_HEIGHT_PERCENT, 50);
        kui_node_f32(app, child, KUI_PROP_MIN_HEIGHT_PERCENT, 60);
        KuiNode nested = kui_node(app, KUI_BOX, child, "percent-nested");
        kui_node_f32(app, nested, KUI_PROP_WIDTH_PERCENT, 50);
        kui_node_f32(app, nested, KUI_PROP_HEIGHT_PERCENT, 25);
        KuiNode zero = kui_node(app, KUI_BOX, child, "percent-zero");
        kui_node_f32(app, zero, KUI_PROP_WIDTH_PERCENT, 0);
        kui_node_f32(app, zero, KUI_PROP_HEIGHT_PERCENT, 0);
        kui_frame_end(app);
        CHECK(fabs(kui_node_w(app, child) - width * 0.5) < 0.001);
        CHECK(fabs(kui_node_h(app, child) - height * 0.6) < 0.001);
        CHECK(fabs(kui_node_w(app, nested) - width * 0.25) < 0.001);
        CHECK(fabs(kui_node_h(app, nested) - height * 0.15) < 0.001);
        CHECK(kui_node_w(app, zero) == 0.0);
        CHECK(kui_node_h(app, zero) == 0.0);
    }
}

/* Span metrics feed the measured text, so restyling a span under an otherwise
 * unchanged node must reflow: this guards the span part of the layout hash. */
static void check_measure_invalidations(KuiApp app) {
    const char *text = "The quick brown fox jumps over the lazy dog and keeps running across the open field.";
    double spanned[2];
    for (int pass = 0; pass < 2; pass++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "span-root");
        kui_node_f32(app, root, KUI_PROP_WIDTH, 320.0);
        KuiNode t = kui_node(app, KUI_TEXT, root, "measure-span");
        kui_node_text(app, t, text);
        kui_node_f32(app, t, KUI_PROP_WIDTH, 280.0);
        kui_node_f32(app, t, KUI_PROP_FONT_SIZE, 16.0);
        if (pass == 1) {
            KuiTextSpan span;
            memset(&span, 0, sizeof(span));
            span.start = 0;
            span.end = 60;
            span.font_size = 30.0;
            span.weight = 800;
            kui_node_text_span(app, t, &span);
        }
        kui_frame_end(app);
        spanned[pass] = kui_node_h(app, t);
    }
    CHECK(spanned[1] > spanned[0] + 4.0);
}

/* Two values that change sign together. The change must reach the layout, for one node and for
 * two nodes that each change one value. */
static double signed_margins(KuiApp app, double left, double right, double other) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_ROW, 0, "signs");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 50.0);
    KuiNode box = kui_node(app, KUI_COLUMN, root, "signed");
    kui_node_f32(app, box, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 40.0);
    kui_node_f32(app, box, KUI_PROP_MARGIN_LEFT, left);
    kui_node_f32(app, box, KUI_PROP_MARGIN_RIGHT, right);
    KuiNode after = kui_node(app, KUI_COLUMN, root, "after");
    kui_node_f32(app, after, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, after, KUI_PROP_HEIGHT, 40.0);
    kui_node_f32(app, after, KUI_PROP_MARGIN_LEFT, other);
    kui_frame_end(app);
    return kui_node_x(app, box) - kui_node_x(app, root);
}

static void check_sign_changes(KuiApp app) {
    CHECK(signed_margins(app, 8.0, 8.0, 8.0) == 58.0);
    CHECK(signed_margins(app, -8.0, -8.0, 8.0) == 42.0);
    CHECK(signed_margins(app, 8.0, 0.0, 8.0) == 58.0);
    CHECK(signed_margins(app, -8.0, 0.0, -8.0) == 42.0);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("layout test", 900, 600, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 20.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 20.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 10.0);

    KuiNode row = kui_node(app, KUI_ROW, root, "row");
    kui_node_f32(app, row, KUI_PROP_HEIGHT, 100.0);
    kui_node_i32(app, row, KUI_PROP_JUSTIFY_CONTENT, 2);
    kui_node_i32(app, row, KUI_PROP_ALIGN_ITEMS, 2);
    kui_node_f32(app, row, KUI_PROP_GAP, 8.0);
    KuiNode a = kui_node(app, KUI_BOX, row, "a");
    kui_node_f32(app, a, KUI_PROP_WIDTH, 50.0);
    kui_node_f32(app, a, KUI_PROP_HEIGHT, 40.0);
    KuiNode b = kui_node(app, KUI_BOX, row, "b");
    kui_node_f32(app, b, KUI_PROP_WIDTH, 60.0);
    kui_node_f32(app, b, KUI_PROP_HEIGHT, 60.0);

    KuiNode grow = kui_node(app, KUI_ROW, root, "grow");
    kui_node_f32(app, grow, KUI_PROP_HEIGHT, 50.0);
    KuiNode fixed = kui_node(app, KUI_BOX, grow, "fixed");
    kui_node_f32(app, fixed, KUI_PROP_WIDTH, 100.0);
    KuiNode flexible = kui_node(app, KUI_BOX, grow, "flexible");
    kui_node_f32(app, flexible, KUI_PROP_FLEX_GROW, 1.0);
    kui_node_f32(app, flexible, KUI_PROP_HEIGHT, 40.0);

    KuiNode wrap = kui_node(app, KUI_ROW, root, "wrap");
    kui_node_f32(app, wrap, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, wrap, KUI_PROP_FLEX_WRAP, 1.0);
    kui_node_f32(app, wrap, KUI_PROP_GAP, 4.0);
    for (int i = 0; i < 3; i++) {
        KuiNode item = kui_node(app, KUI_BOX, wrap, "");
        kui_node_f32(app, item, KUI_PROP_WIDTH, 80.0);
        kui_node_f32(app, item, KUI_PROP_HEIGHT, 20.0);
    }

    KuiNode absolute_row = kui_node(app, KUI_BOX, root, "absolute-row");
    kui_node_f32(app, absolute_row, KUI_PROP_HEIGHT, 80.0);
    KuiNode absolute = kui_node(app, KUI_BOX, absolute_row, "absolute");
    kui_node_f32(app, absolute, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, absolute, KUI_PROP_LEFT, 30.0);
    kui_node_f32(app, absolute, KUI_PROP_TOP, 15.0);
    kui_node_f32(app, absolute, KUI_PROP_WIDTH, 40.0);
    kui_node_f32(app, absolute, KUI_PROP_HEIGHT, 20.0);
    kui_frame_end(app);

    CHECK(kui_node_x(app, b) > kui_node_x(app, a));
    CHECK(kui_node_w(app, flexible) > 300.0);
    CHECK(kui_node_y(app, wrap) > kui_node_y(app, grow));
    CHECK(kui_node_x(app, absolute) == kui_node_x(app, root) + 30.0);
    CHECK(kui_node_y(app, absolute) == kui_node_y(app, root) + 15.0);
    CHECK(kui_node_w(app, row) > 0.0);
    CHECK(kui_node_x(app, row) == 20.0);

    uint32_t orange = kui_oklch(0.72, 0.16, 55.0, 1.0);
    CHECK((orange & 0xFF) == 255);
    CHECK(((orange >> 24) & 0xFF) > 150);
    uint32_t dark = kui_oklch(0.20, 0.02, 240.0, 1.0);
    CHECK(((dark >> 24) & 0xFF) < 80);

    KuiNode content = minimum_scene(app, 50, -1, 0);
    CHECK(fabs(kui_node_h(app, content) - 110) < 0.001);
    /* Only a deep descendant changes: unchanged ancestors must still recurse. */
    content = minimum_scene(app, 20.25, -1, 0);
    CHECK(fabs(kui_node_h(app, content) - 80.25) < 0.001);
    content = minimum_scene(app, 20.25, 0, 0);
    CHECK(fabs(kui_node_h(app, content) - 60) < 0.001);
    content = minimum_scene(app, 20.25, -1, 45);
    CHECK(fabs(kui_node_h(app, content) - 45) < 0.001);
    check_inner_flex_shrink(app, true);
    check_inner_flex_shrink(app, false);
    check_retained_changes(app);
    check_absolute_containing_block(app);
    check_relative_offsets(app);
    check_percent_dimensions(app);
    check_measure_invalidations(app);
    check_sign_changes(app);
    /* Cached nodes and their config must also be released after an empty frame. */
    kui_frame_begin(app);
    kui_frame_end(app);
    kui_app_destroy(app);
    if (failures == 0) {
        printf("layout tests passed\n");
        return 0;
    }
    return 1;
}
