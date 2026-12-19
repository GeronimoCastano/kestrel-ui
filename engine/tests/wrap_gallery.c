#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    const char *snapshot = getenv("KUI_WRAP_SNAPSHOT");
    KuiApp app = kui_app_create("wrap gallery", 640, 420, KUI_APP_HEADLESS);
    if (app == 0) {
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 28.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 12.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x10141CFFu);
    KuiNode title = kui_node(app, KUI_TEXT, root, "title");
    kui_node_text(app, title, "Line breaking");
    kui_node_f32(app, title, KUI_PROP_FONT_SIZE, 26.0);
    kui_node_color(app, title, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
    KuiNode body = kui_node(app, KUI_TEXT, root, "body");
    kui_node_text(app, body,
                  "Kestrel breaks this paragraph at Unicode line break opportunities. "
                  "The width comes from Yoga, the breaks come from libunibreak, and "
                  "the shaped runs come from HarfBuzz. A second line should appear "
                  "when the paragraph no longer fits the available width.");
    kui_node_f32(app, body, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, body, KUI_PROP_FONT_SIZE, 18.0);
    kui_node_color(app, body, KUI_PROP_TEXT_COLOR, 0xC8CEDAFFu);
    KuiNode mixed = kui_node(app, KUI_TEXT, root, "mixed");
    kui_node_text(app, mixed, "Mixed: hello مرحبا world שלום नमस्ते 你好");
    kui_node_f32(app, mixed, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_color(app, mixed, KUI_PROP_TEXT_COLOR, 0xFFD166FFu);
    KuiNode rtl = kui_node(app, KUI_TEXT, root, "rtl");
    kui_node_text(app, rtl, "مرحبا hello world");
    kui_node_f32(app, rtl, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_color(app, rtl, KUI_PROP_TEXT_COLOR, 0xFF7FDBFFFFu);
    kui_frame_end(app);
    double body_height = kui_node_h(app, body);
    if (body_height < 40.0) {
        fprintf(stderr, "wrap: body height %.1f did not wrap\n", body_height);
        kui_app_destroy(app);
        return 1;
    }
    if (snapshot != NULL) {
        kui_snapshot(app, snapshot);
    }
    kui_app_destroy(app);
    printf("wrap gallery rendered: body height %.1f\n", body_height);
    return 0;
}
