#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    const char *snapshot = getenv("KUI_FOCUS_SNAPSHOT");
    KuiApp app = kui_app_create("focus gallery", 520, 300, KUI_APP_HEADLESS);
    if (app == 0) {
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 32.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 28.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 14.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x10141CFFu);
    KuiNode title = kui_node(app, KUI_TEXT, root, "title");
    kui_node_text(app, title, "Keyboard focus");
    kui_node_f32(app, title, KUI_PROP_FONT_SIZE, 24.0);
    kui_node_color(app, title, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
    for (int i = 0; i < 3; i++) {
        KuiNode button = kui_node(app, KUI_BUTTON, root, "button");
        kui_node_text(app, button, i == 0 ? "First action" : (i == 1 ? "Second action" : "Third action"));
        kui_node_f32(app, button, KUI_PROP_FONT_SIZE, 16.0);
        kui_node_f32(app, button, KUI_PROP_WIDTH, 220.0);
        kui_node_f32(app, button, KUI_PROP_PADDING_LEFT, 12.0);
        kui_node_f32(app, button, KUI_PROP_PADDING_RIGHT, 12.0);
        kui_node_f32(app, button, KUI_PROP_PADDING_TOP, 10.0);
        kui_node_f32(app, button, KUI_PROP_PADDING_BOTTOM, 10.0);
        kui_node_f32(app, button, KUI_PROP_RADIUS_TL, 10.0);
        kui_node_f32(app, button, KUI_PROP_RADIUS_TR, 10.0);
        kui_node_f32(app, button, KUI_PROP_RADIUS_BL, 10.0);
        kui_node_f32(app, button, KUI_PROP_RADIUS_BR, 10.0);
        kui_node_color(app, button, KUI_PROP_FILL, 0x1B2230FFu);
        kui_node_color(app, button, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
    }
    kui_focus_next(app, 1);
    kui_focus_next(app, 1);
    kui_frame_end(app);
    if (snapshot != NULL) {
        kui_snapshot(app, snapshot);
    }
    kui_app_destroy(app);
    printf("focus gallery rendered\n");
    return 0;
}
