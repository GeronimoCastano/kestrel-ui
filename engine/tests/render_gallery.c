#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static void text_node(KuiApp app, KuiNode parent, const char *key, const char *text, double size,
                      uint32_t color) {
    KuiNode node = kui_node(app, KUI_TEXT, parent, key);
    kui_node_text(app, node, text);
    kui_node_f32(app, node, KUI_PROP_FONT_SIZE, size);
    kui_node_color(app, node, KUI_PROP_TEXT_COLOR, color);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    const char *snapshot = getenv("KUI_GALLERY_SNAPSHOT");
    const char *tree = getenv("KUI_GALLERY_TREE");
    KuiApp app = kui_app_create("render gallery", 960, 640, KUI_APP_HEADLESS);
    if (app == 0) {
        fprintf(stderr, "gallery: app failed\n");
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_RIGHT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_BOTTOM, 24.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 16.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x10141CFFu);
    text_node(app, root, "title", "kestrel-ui render gallery", 26.0, 0xF2F4F8FFu);
    text_node(app, root, "subtitle", "rounded, border, shadow, gradients, image, glyph, vector, clip",
              14.0, 0x9AA4B2FFu);

    KuiNode row1 = kui_node(app, KUI_ROW, root, "row1");
    kui_node_f32(app, row1, KUI_PROP_GAP, 16.0);
    kui_node_f32(app, row1, KUI_PROP_HEIGHT, 120.0);

    KuiNode solid = kui_node(app, KUI_BOX, row1, "solid");
    kui_node_f32(app, solid, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, solid, KUI_PROP_HEIGHT, 110.0);
    kui_node_f32(app, solid, KUI_PROP_RADIUS_TL, 18.0);
    kui_node_f32(app, solid, KUI_PROP_RADIUS_TR, 18.0);
    kui_node_f32(app, solid, KUI_PROP_RADIUS_BL, 18.0);
    kui_node_f32(app, solid, KUI_PROP_RADIUS_BR, 18.0);
    kui_node_color(app, solid, KUI_PROP_FILL, 0x2F6BFFFFu);

    KuiNode bordered = kui_node(app, KUI_BOX, row1, "bordered");
    kui_node_f32(app, bordered, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, bordered, KUI_PROP_HEIGHT, 110.0);
    kui_node_f32(app, bordered, KUI_PROP_RADIUS_TL, 12.0);
    kui_node_f32(app, bordered, KUI_PROP_RADIUS_TR, 12.0);
    kui_node_f32(app, bordered, KUI_PROP_RADIUS_BL, 12.0);
    kui_node_f32(app, bordered, KUI_PROP_RADIUS_BR, 12.0);
    kui_node_f32(app, bordered, KUI_PROP_BORDER_LEFT, 3.0);
    kui_node_f32(app, bordered, KUI_PROP_BORDER_TOP, 3.0);
    kui_node_f32(app, bordered, KUI_PROP_BORDER_RIGHT, 3.0);
    kui_node_f32(app, bordered, KUI_PROP_BORDER_BOTTOM, 3.0);
    kui_node_color(app, bordered, KUI_PROP_FILL, 0x1A2030FFu);
    kui_node_color(app, bordered, KUI_PROP_BORDER_COLOR, 0x59E3B2FFu);

    KuiNode shadow = kui_node(app, KUI_BOX, row1, "shadow");
    kui_node_f32(app, shadow, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, shadow, KUI_PROP_HEIGHT, 110.0);
    kui_node_f32(app, shadow, KUI_PROP_RADIUS_TL, 14.0);
    kui_node_f32(app, shadow, KUI_PROP_RADIUS_TR, 14.0);
    kui_node_f32(app, shadow, KUI_PROP_RADIUS_BL, 14.0);
    kui_node_f32(app, shadow, KUI_PROP_RADIUS_BR, 14.0);
    kui_node_color(app, shadow, KUI_PROP_FILL, 0x232B3CFFu);
    kui_node_color(app, shadow, KUI_PROP_SHADOW_COLOR, 0x00000099u);
    kui_node_f32(app, shadow, KUI_PROP_SHADOW_Y, 6.0);
    kui_node_f32(app, shadow, KUI_PROP_SHADOW_BLUR, 18.0);

    KuiNode row2 = kui_node(app, KUI_ROW, root, "row2");
    kui_node_f32(app, row2, KUI_PROP_GAP, 16.0);
    kui_node_f32(app, row2, KUI_PROP_HEIGHT, 120.0);

    KuiNode linear = kui_node(app, KUI_BOX, row2, "linear");
    kui_node_f32(app, linear, KUI_PROP_WIDTH, 240.0);
    kui_node_f32(app, linear, KUI_PROP_HEIGHT, 110.0);
    kui_node_f32(app, linear, KUI_PROP_RADIUS_TL, 10.0);
    kui_node_f32(app, linear, KUI_PROP_RADIUS_TR, 10.0);
    kui_node_f32(app, linear, KUI_PROP_RADIUS_BL, 10.0);
    kui_node_f32(app, linear, KUI_PROP_RADIUS_BR, 10.0);
    kui_node_color(app, linear, KUI_PROP_FILL, 0x00000000u);
    kui_node_color(app, linear, KUI_PROP_GRADIENT_A, 0x2F6BFFFFu);
    kui_node_color(app, linear, KUI_PROP_GRADIENT_B, 0xE04FB4FFu);
    kui_node_f32(app, linear, KUI_PROP_GRADIENT_MODE, 1.0);
    kui_node_f32(app, linear, KUI_PROP_GRADIENT_ANGLE, 0.0);

    KuiNode radial = kui_node(app, KUI_BOX, row2, "radial");
    kui_node_f32(app, radial, KUI_PROP_WIDTH, 160.0);
    kui_node_f32(app, radial, KUI_PROP_HEIGHT, 110.0);
    kui_node_f32(app, radial, KUI_PROP_RADIUS_TL, 55.0);
    kui_node_f32(app, radial, KUI_PROP_RADIUS_TR, 55.0);
    kui_node_f32(app, radial, KUI_PROP_RADIUS_BL, 55.0);
    kui_node_f32(app, radial, KUI_PROP_RADIUS_BR, 55.0);
    kui_node_color(app, radial, KUI_PROP_GRADIENT_A, 0xFFD166FFu);
    kui_node_color(app, radial, KUI_PROP_GRADIENT_B, 0x1F2937FFu);
    kui_node_f32(app, radial, KUI_PROP_GRADIENT_MODE, 2.0);

    KuiNode image = kui_node(app, KUI_IMAGE, row2, "image");
    kui_node_image(app, image, "assets/images/checker.png", 1);
    kui_node_f32(app, image, KUI_PROP_WIDTH, 150.0);
    kui_node_f32(app, image, KUI_PROP_HEIGHT, 110.0);
    kui_node_f32(app, image, KUI_PROP_RADIUS_TL, 10.0);
    kui_node_f32(app, image, KUI_PROP_RADIUS_TR, 10.0);
    kui_node_f32(app, image, KUI_PROP_RADIUS_BL, 10.0);
    kui_node_f32(app, image, KUI_PROP_RADIUS_BR, 10.0);

    KuiNode row3 = kui_node(app, KUI_ROW, root, "row3");
    kui_node_f32(app, row3, KUI_PROP_GAP, 16.0);
    kui_node_f32(app, row3, KUI_PROP_HEIGHT, 130.0);

    KuiNode vector = kui_node(app, KUI_VECTOR, row3, "vector");
    kui_node_vector(app, vector, 40.0, 420.0, 220.0, 460.0, 10.0);
    kui_node_color(app, vector, KUI_PROP_FILL, 0x59E3B2FFu);

    KuiNode triangle = kui_node(app, KUI_TRIANGLE, row3, "triangle");
    kui_node_triangle(app, triangle, 280.0, 520.0, 360.0, 400.0, 440.0, 520.0);
    kui_node_color(app, triangle, KUI_PROP_FILL, 0xFFB84CFFu);

    KuiNode clip = kui_node(app, KUI_BOX, row3, "clip");
    kui_node_f32(app, clip, KUI_PROP_WIDTH, 220.0);
    kui_node_f32(app, clip, KUI_PROP_HEIGHT, 110.0);
    kui_node_color(app, clip, KUI_PROP_FILL, 0x1A2030FFu);
    kui_node_flag(app, clip, KUI_FLAG_CLIP, true);
    KuiNode overflow = kui_node(app, KUI_BOX, clip, "overflow");
    kui_node_f32(app, overflow, KUI_PROP_WIDTH, 360.0);
    kui_node_f32(app, overflow, KUI_PROP_HEIGHT, 180.0);
    kui_node_color(app, overflow, KUI_PROP_FILL, 0xE04FB4FFu);
    KuiNode clipped_text = kui_node(app, KUI_TEXT, clip, "clipped-text");
    kui_node_text(app, clipped_text, "clipped");
    kui_node_f32(app, clipped_text, KUI_PROP_FONT_SIZE, 18.0);
    kui_node_color(app, clipped_text, KUI_PROP_TEXT_COLOR, 0xFFFFFFFFu);

    kui_frame_end(app);
    if (snapshot != NULL) {
        if (kui_snapshot(app, snapshot) != 1) {
            fprintf(stderr, "gallery: snapshot failed\n");
            return 1;
        }
    }
    if (tree != NULL) {
        kui_tree_json(app, tree);
    }
    kui_app_destroy(app);
    printf("gallery rendered\n");
    return 0;
}
