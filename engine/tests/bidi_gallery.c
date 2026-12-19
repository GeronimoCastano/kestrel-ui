#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static KuiNode line(KuiApp app, KuiNode parent, const char *key, const char *value, double size) {
    KuiNode node = kui_node(app, KUI_TEXT, parent, key);
    kui_node_text(app, node, value);
    kui_node_f32(app, node, KUI_PROP_FONT_SIZE, size);
    kui_node_color(app, node, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
    return node;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    const char *snapshot = getenv("KUI_BIDI_SNAPSHOT");
    KuiApp app = kui_app_create("text gallery", 960, 600, KUI_APP_HEADLESS);
    if (app == 0) {
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 32.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 28.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 16.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x10141CFFu);
    line(app, root, "title", "Bidi and font fallback", 30.0);
    line(app, root, "latin", "Latin: The quick brown fox jumps over the lazy dog.", 20.0);
    line(app, root, "arabic", "Arabic: مرحبا بالعالم", 26.0);
    line(app, root, "hebrew", "Hebrew: שלום עולם", 26.0);
    line(app, root, "devanagari", "Devanagari: नमस्ते दुनिया", 26.0);
    line(app, root, "cjk", "CJK: 你好世界 こんにちは", 26.0);
    line(app, root, "rtl-numbers", "مرحبا (123) بالعالم", 26.0);
    KuiNode mixed = line(app, root, "mixed", "abc אבג 123", 26.0);
    kui_node_selection(app, mixed, 0, 6);
    kui_node_caret(app, mixed, 6, true);
    line(app, root, "clusters", "Clusters: office é · 中文 日本語 한국어", 26.0);
    kui_frame_end(app);
    if (snapshot != NULL) {
        kui_snapshot(app, snapshot);
    }
    kui_app_destroy(app);
    printf("bidi gallery rendered\n");
    return 0;
}
