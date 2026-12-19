#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t background;
    uint32_t surface;
    uint32_t surface_alt;
    uint32_t text;
    uint32_t muted;
    uint32_t accent;
    uint32_t accent_soft;
    uint32_t border;
} Tokens;

static Tokens tokens_for(const char *theme) {
    Tokens t;
    if (theme != NULL && strcmp(theme, "light") == 0) {
        t.background = kui_oklch(0.97, 0.008, 250.0, 1.0);
        t.surface = kui_oklch(1.0, 0.0, 0.0, 1.0);
        t.surface_alt = kui_oklch(0.94, 0.012, 250.0, 1.0);
        t.text = kui_oklch(0.22, 0.02, 255.0, 1.0);
        t.muted = kui_oklch(0.52, 0.02, 255.0, 1.0);
        t.accent = kui_oklch(0.58, 0.18, 258.0, 1.0);
        t.accent_soft = kui_oklch(0.90, 0.055, 258.0, 1.0);
        t.border = kui_oklch(0.86, 0.012, 255.0, 1.0);
    } else {
        t.background = kui_oklch(0.16, 0.012, 255.0, 1.0);
        t.surface = kui_oklch(0.21, 0.014, 255.0, 1.0);
        t.surface_alt = kui_oklch(0.26, 0.016, 255.0, 1.0);
        t.text = kui_oklch(0.94, 0.008, 250.0, 1.0);
        t.muted = kui_oklch(0.68, 0.018, 250.0, 1.0);
        t.accent = kui_oklch(0.66, 0.17, 258.0, 1.0);
        t.accent_soft = kui_oklch(0.38, 0.09, 258.0, 1.0);
        t.border = kui_oklch(0.31, 0.015, 255.0, 1.0);
    }
    return t;
}

static KuiNode text(KuiApp app, KuiNode parent, const char *key, const char *value, double size,
                    uint32_t color) {
    KuiNode node = kui_node(app, KUI_TEXT, parent, key);
    kui_node_text(app, node, value);
    kui_node_f32(app, node, KUI_PROP_FONT_SIZE, size);
    kui_node_color(app, node, KUI_PROP_TEXT_COLOR, color);
    return node;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    const char *theme = getenv("KUI_THEME");
    Tokens t = tokens_for(theme);
    const char *snapshot = getenv("KUI_THEME_SNAPSHOT");
    const char *tree = getenv("KUI_THEME_TREE");
    KuiApp app = kui_app_create("theme gallery", 960, 600, KUI_APP_HEADLESS);
    if (app == 0) {
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_ROW, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, t.background);

    KuiNode sidebar = kui_node(app, KUI_COLUMN, root, "sidebar");
    kui_node_f32(app, sidebar, KUI_PROP_WIDTH, 230.0);
    kui_node_f32(app, sidebar, KUI_PROP_PADDING_LEFT, 18.0);
    kui_node_f32(app, sidebar, KUI_PROP_PADDING_TOP, 20.0);
    kui_node_f32(app, sidebar, KUI_PROP_PADDING_RIGHT, 18.0);
    kui_node_f32(app, sidebar, KUI_PROP_GAP, 10.0);
    kui_node_color(app, sidebar, KUI_PROP_FILL, t.surface);
    kui_node_f32(app, sidebar, KUI_PROP_BORDER_RIGHT, 1.0);
    kui_node_color(app, sidebar, KUI_PROP_BORDER_COLOR, t.border);
    text(app, sidebar, "brand", "kestrel", 24.0, t.text);
    text(app, sidebar, "nav1", "Overview", 15.0, t.accent);
    text(app, sidebar, "nav2", "Projects", 15.0, t.muted);
    text(app, sidebar, "nav3", "Messages", 15.0, t.muted);
    text(app, sidebar, "nav4", "Settings", 15.0, t.muted);

    KuiNode content = kui_node(app, KUI_COLUMN, root, "content");
    kui_node_f32(app, content, KUI_PROP_FLEX_GROW, 1.0);
    kui_node_f32(app, content, KUI_PROP_PADDING_LEFT, 26.0);
    kui_node_f32(app, content, KUI_PROP_PADDING_TOP, 22.0);
    kui_node_f32(app, content, KUI_PROP_PADDING_RIGHT, 26.0);
    kui_node_f32(app, content, KUI_PROP_GAP, 14.0);
    text(app, content, "title", "Workspace overview", 28.0, t.text);
    text(app, content, "subtitle", "A layout assembled from typed tokens, no stylesheet", 14.0,
         t.muted);

    KuiNode cards = kui_node(app, KUI_ROW, content, "cards");
    kui_node_f32(app, cards, KUI_PROP_GAP, 12.0);
    kui_node_f32(app, cards, KUI_PROP_HEIGHT, 120.0);
    for (int i = 0; i < 3; i++) {
        char key[16];
        snprintf(key, sizeof(key), "card%d", i);
        KuiNode card = kui_node(app, KUI_COLUMN, cards, key);
        kui_node_f32(app, card, KUI_PROP_FLEX_GROW, 1.0);
        kui_node_f32(app, card, KUI_PROP_PADDING_LEFT, 16.0);
        kui_node_f32(app, card, KUI_PROP_PADDING_TOP, 14.0);
        kui_node_f32(app, card, KUI_PROP_PADDING_RIGHT, 16.0);
        kui_node_f32(app, card, KUI_PROP_GAP, 6.0);
        kui_node_f32(app, card, KUI_PROP_RADIUS_TL, 12.0);
        kui_node_f32(app, card, KUI_PROP_RADIUS_TR, 12.0);
        kui_node_f32(app, card, KUI_PROP_RADIUS_BL, 12.0);
        kui_node_f32(app, card, KUI_PROP_RADIUS_BR, 12.0);
        kui_node_color(app, card, KUI_PROP_FILL, i == 0 ? t.accent_soft : t.surface_alt);
        text(app, card, "label", i == 0 ? "Active tasks" : (i == 1 ? "Open reviews" : "Deploys"),
             13.0, t.muted);
        text(app, card, "value", i == 0 ? "18" : (i == 1 ? "7" : "42"), 26.0, t.text);
    }

    KuiNode list = kui_node(app, KUI_COLUMN, content, "list");
    kui_node_f32(app, list, KUI_PROP_GAP, 1.0);
    kui_node_f32(app, list, KUI_PROP_RADIUS_TL, 10.0);
    kui_node_f32(app, list, KUI_PROP_RADIUS_TR, 10.0);
    kui_node_f32(app, list, KUI_PROP_RADIUS_BL, 10.0);
    kui_node_f32(app, list, KUI_PROP_RADIUS_BR, 10.0);
    kui_node_color(app, list, KUI_PROP_FILL, t.surface);
    kui_node_f32(app, list, KUI_PROP_BORDER_LEFT, 1.0);
    kui_node_f32(app, list, KUI_PROP_BORDER_TOP, 1.0);
    kui_node_f32(app, list, KUI_PROP_BORDER_RIGHT, 1.0);
    kui_node_f32(app, list, KUI_PROP_BORDER_BOTTOM, 1.0);
    kui_node_color(app, list, KUI_PROP_BORDER_COLOR, t.border);
    for (int i = 0; i < 5; i++) {
        char key[16];
        snprintf(key, sizeof(key), "row%d", i);
        KuiNode row = kui_node(app, KUI_ROW, list, key);
        kui_node_f32(app, row, KUI_PROP_HEIGHT, 42.0);
        kui_node_f32(app, row, KUI_PROP_PADDING_LEFT, 14.0);
        kui_node_f32(app, row, KUI_PROP_ALIGN_ITEMS, 2);
        kui_node_f32(app, row, KUI_PROP_GAP, 10.0);
        kui_node_f32(app, row, KUI_PROP_BORDER_BOTTOM, i == 4 ? 0.0 : 1.0);
        kui_node_color(app, row, KUI_PROP_BORDER_COLOR, t.border);
        KuiNode dot = kui_node(app, KUI_BOX, row, "dot");
        kui_node_f32(app, dot, KUI_PROP_WIDTH, 8.0);
        kui_node_f32(app, dot, KUI_PROP_HEIGHT, 8.0);
        kui_node_f32(app, dot, KUI_PROP_RADIUS_TL, 4.0);
        kui_node_f32(app, dot, KUI_PROP_RADIUS_TR, 4.0);
        kui_node_f32(app, dot, KUI_PROP_RADIUS_BL, 4.0);
        kui_node_f32(app, dot, KUI_PROP_RADIUS_BR, 4.0);
        kui_node_color(app, dot, KUI_PROP_FILL, i % 2 == 0 ? t.accent : t.muted);
        char label[64];
        snprintf(label, sizeof(label), "Pipeline run %d", i + 1);
        text(app, row, "name", label, 14.0, t.text);
    }

    kui_frame_end(app);
    if (snapshot != NULL) {
        kui_snapshot(app, snapshot);
    }
    if (tree != NULL) {
        kui_tree_json(app, tree);
    }
    kui_app_destroy(app);
    printf("theme gallery rendered\n");
    return 0;
}
