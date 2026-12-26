#include "kui/kui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b, tol) (fabs((double)(a) - (double)(b)) <= (tol))

/* CSS features the framework emits as props: percent insets and translations,
 * display: block margin collapsing, an input's intrinsic height and a text strut. */
int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("layout features", 400, 300, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");

    /* left: 50% with translateX(-50%) centres a box in its relative parent. */
    KuiNode frame = kui_node(app, KUI_COLUMN, root, "frame");
    kui_node_f32(app, frame, KUI_PROP_WIDTH, 300);
    kui_node_f32(app, frame, KUI_PROP_HEIGHT, 100);
    kui_node_i32(app, frame, KUI_PROP_POSITION, 3);
    KuiNode centred = kui_node(app, KUI_BOX, frame, "centred");
    kui_node_f32(app, centred, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, centred, KUI_PROP_HEIGHT, 10);
    kui_node_i32(app, centred, KUI_PROP_POSITION, 1);
    kui_node_f32(app, centred, KUI_PROP_LEFT_PERCENT, 50);
    kui_node_f32(app, centred, KUI_PROP_TRANSLATE_X_PERCENT, -50);

    /* display: block collapses the 4px bottom margin and the 8px top margin to 8px. */
    KuiNode block = kui_node(app, KUI_COLUMN, root, "block");
    kui_node_f32(app, block, KUI_PROP_BLOCK_FLOW, 1);
    KuiNode block_a = kui_node(app, KUI_BOX, block, "block-a");
    kui_node_f32(app, block_a, KUI_PROP_HEIGHT, 10);
    kui_node_f32(app, block_a, KUI_PROP_MARGIN_BOTTOM, 4);
    KuiNode block_b = kui_node(app, KUI_BOX, block, "block-b");
    kui_node_f32(app, block_b, KUI_PROP_HEIGHT, 10);
    kui_node_f32(app, block_b, KUI_PROP_MARGIN_TOP, 8);

    /* A flex column, which is the default, keeps both margins: 4px + 8px. */
    KuiNode flex = kui_node(app, KUI_COLUMN, root, "flex");
    KuiNode flex_a = kui_node(app, KUI_BOX, flex, "flex-a");
    kui_node_f32(app, flex_a, KUI_PROP_HEIGHT, 10);
    kui_node_f32(app, flex_a, KUI_PROP_MARGIN_BOTTOM, 4);
    KuiNode flex_b = kui_node(app, KUI_BOX, flex, "flex-b");
    kui_node_f32(app, flex_b, KUI_PROP_HEIGHT, 10);
    kui_node_f32(app, flex_b, KUI_PROP_MARGIN_TOP, 8);

    /* An input without a height is its line box plus its vertical padding: 11 x 1.45
     * truncated to 1/64 px (15.9375), plus 2. */
    KuiNode field = kui_node(app, KUI_INPUT, root, "field");
    kui_node_f32(app, field, KUI_PROP_WIDTH, 120);
    kui_node_f32(app, field, KUI_PROP_FONT_SIZE, 11);
    kui_node_f32(app, field, KUI_PROP_LINE_HEIGHT, 1.45);
    kui_node_f32(app, field, KUI_PROP_PADDING_TOP, 1);
    kui_node_f32(app, field, KUI_PROP_PADDING_BOTTOM, 1);

    /* A 12px run in a 14px strut: its line box is at least the strut's 20.296875px
     * (14 x 1.45 truncated to 1/64 px). */
    KuiNode run = kui_node(app, KUI_TEXT, root, "run");
    kui_node_f32(app, run, KUI_PROP_FONT_SIZE, 12);
    kui_node_f32(app, run, KUI_PROP_LINE_HEIGHT, 1.45);
    kui_node_text(app, run, "Font handbook");
    KuiNode struck = kui_node(app, KUI_TEXT, root, "struck");
    kui_node_f32(app, struck, KUI_PROP_FONT_SIZE, 12);
    kui_node_f32(app, struck, KUI_PROP_LINE_HEIGHT, 1.45);
    kui_node_f32(app, struck, KUI_PROP_STRUT_SIZE, 14);
    kui_node_f32(app, struck, KUI_PROP_STRUT_LINE_HEIGHT, 1.45);
    kui_node_text(app, struck, "Font handbook");

    /* A picture of 128 x 128 keeps its shape under a greatest width, a greatest height and a part of its parent. */
    KuiNode narrow = kui_node(app, KUI_COLUMN, root, "narrow");
    kui_node_f32(app, narrow, KUI_PROP_WIDTH, 80);
    kui_node_i32(app, narrow, KUI_PROP_ALIGN_ITEMS, 1);
    KuiNode pictures[4];
    const char *names[] = {"whole", "part", "wide", "tall"};
    for (int i = 0; i < 4; i++) {
        pictures[i] = kui_node(app, KUI_IMAGE, narrow, names[i]);
        kui_node_image(app, pictures[i], KUI_SOURCE_DIR "/assets/images/checker.png", 0);
        kui_node_f32(app, pictures[i], KUI_PROP_FLEX_SHRINK, 0);
    }
    kui_node_f32(app, pictures[1], KUI_PROP_MAX_WIDTH_PERCENT, 100);
    kui_node_f32(app, pictures[2], KUI_PROP_MAX_WIDTH, 60);
    kui_node_f32(app, pictures[3], KUI_PROP_MAX_HEIGHT, 32);

    kui_frame_end(app);

    double sides[] = {128, 80, 60, 32};
    for (int i = 0; i < 4; i++) {
        CHECK(NEAR(kui_node_w(app, pictures[i]), sides[i], 0.01));
        CHECK(NEAR(kui_node_h(app, pictures[i]), sides[i], 0.01));
    }
    CHECK(NEAR(kui_node_x(app, centred) - kui_node_x(app, frame), 130, 0.01));
    CHECK(NEAR(kui_node_w(app, centred), 40, 0.01));
    CHECK(NEAR(kui_node_y(app, block_b) - kui_node_y(app, block_a), 18, 0.01));
    CHECK(NEAR(kui_node_y(app, flex_b) - kui_node_y(app, flex_a), 22, 0.01));
    CHECK(NEAR(kui_node_h(app, field), 17.9375, 0.001));
    CHECK(NEAR(kui_node_h(app, run), 17.390625, 0.001));
    CHECK(kui_node_h(app, struck) >= 20.296875 - 0.001);
    CHECK(kui_node_h(app, struck) < 21.5);
    kui_app_destroy(app);
    if (failures == 0) { printf("layout feature tests passed\n"); return 0; }
    return 1;
}
