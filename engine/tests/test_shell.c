#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode button(KuiApp app, KuiNode parent, const char *key, const char *label) {
    KuiNode node = kui_node(app, KUI_BUTTON, parent, key);
    kui_node_text(app, node, label);
    kui_node_role(app, node, "button");
    kui_node_label(app, node, label);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 120.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 32.0);
    return node;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("shell", 640, 480, KUI_APP_HEADLESS);
    if (app == 0) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 640.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 480.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 8.0);
    KuiNode menu = kui_node(app, KUI_ROW, root, "menu");
    kui_node_role(app, menu, "menubar");
    kui_node_label(app, menu, "Main menu");
    KuiNode fileItem = button(app, menu, "file", "File");
    kui_node_role(app, fileItem, "menuitem");
    KuiNode view = button(app, menu, "view", "View");
    kui_node_role(app, view, "menuitem");
    KuiNode settings = kui_node(app, KUI_INPUT, root, "settings");
    kui_node_text(app, settings, "Reduce motion");
    kui_node_role(app, settings, "textbox");
    kui_node_label(app, settings, "Settings");
    kui_node_f32(app, settings, KUI_PROP_WIDTH, 240.0);
    kui_node_f32(app, settings, KUI_PROP_HEIGHT, 44.0);
    KuiNode toast = kui_node(app, KUI_ROW, root, "toast");
    kui_node_role(app, toast, "status");
    kui_node_label(app, toast, "Saved");
    kui_node_text(app, toast, "Saved");
    KuiNode dialog = kui_node(app, KUI_COLUMN, root, "dialog");
    kui_node_role(app, dialog, "dialog");
    kui_node_label(app, dialog, "Confirm delete");
    KuiNode cancel = button(app, dialog, "cancel", "Cancel");
    KuiNode confirm = button(app, dialog, "confirm", "Delete");
    kui_frame_end(app);

    CHECK(kui_focus_scope_push(app, dialog));
    kui_focus(app, cancel);
    CHECK(kui_focused(app) == cancel);
    CHECK(kui_focus_next(app, 1) == confirm);
    CHECK(kui_focus_next(app, 1) == cancel);
    CHECK(kui_focus_scope_depth(app) == 1);
    CHECK(kui_focus_scope_pop(app));

    kui_app_shortcut(app, ',', KUI_MOD_GUI, 7);
    kui_app_shortcut(app, 'K', KUI_MOD_GUI, 8);
    kui_app_shortcut(app, '\033', 0, 9);
    CHECK(kui_app_key(app, ',', KUI_MOD_GUI));
    CHECK(kui_event_is(app, KUI_EVENT_SHORTCUT) && kui_event_msg(app) == 7);
    CHECK(kui_app_key(app, 'K', KUI_MOD_GUI));
    CHECK(kui_event_msg(app) == 8);
    CHECK(kui_app_key(app, '\033', 0));
    CHECK(kui_event_msg(app) == 9);

    const char *tree_path = "/tmp/kui-shell-tree.json";
    CHECK(kui_tree_json(app, tree_path) > 0);
    FILE *tree = fopen(tree_path, "rb");
    CHECK(tree != NULL);
    if (tree != NULL) {
        char buffer[8192];
        size_t got = fread(buffer, 1, sizeof(buffer) - 1, tree);
        buffer[got] = '\0';
        fclose(tree);
        CHECK(strstr(buffer, "\"role\":\"menubar\"") != NULL);
        CHECK(strstr(buffer, "\"role\":\"dialog\"") != NULL);
        CHECK(strstr(buffer, "\"role\":\"status\"") != NULL);
        CHECK(strstr(buffer, "Confirm delete") != NULL);
        CHECK(strstr(buffer, "Settings") != NULL);
    }
    kui_app_destroy(app);
    if (failures != 0) return 1;
    printf("shell tests passed\n");
    return 0;
}
