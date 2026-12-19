#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("secure", 360, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    const char *tree_path = getenv("KUI_SECURE_TREE");
    const char *snapshot_path = getenv("KUI_SECURE_SNAPSHOT");
    if (tree_path == NULL) tree_path = "/tmp/kui-secure.json";
    if (snapshot_path == NULL) snapshot_path = "/tmp/kui-secure.png";
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 20.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 28.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x10141CFFu);
    KuiNode input = kui_node(app, KUI_INPUT, root, "password");
    kui_node_text(app, input, "hunter2");
    kui_node_f32(app, input, KUI_PROP_WIDTH, 280.0);
    kui_node_f32(app, input, KUI_PROP_HEIGHT, 44.0);
    kui_node_f32(app, input, KUI_PROP_FONT_SIZE, 16.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_TL, 10.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_TR, 10.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_BL, 10.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_BR, 10.0);
    kui_node_color(app, input, KUI_PROP_FILL, 0x232C3CFFu);
    kui_node_color(app, input, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
    kui_node_secure(app, input, true);
    kui_frame_end(app);
    CHECK(kui_tree_json(app, tree_path) == 1);
    CHECK(kui_snapshot(app, snapshot_path) == 1);
    FILE *file = fopen(tree_path, "rb");
    CHECK(file != NULL);
    if (file != NULL) {
        char buffer[4096];
        size_t length = fread(buffer, 1, sizeof(buffer) - 1, file);
        buffer[length] = '\0';
        fclose(file);
        CHECK(strstr(buffer, "\"secure\":true") != NULL);
        CHECK(strstr(buffer, "hunter2") == NULL);
    }
    kui_app_destroy(app);
    if (failures == 0) {
        printf("secure tests passed\n");
        return 0;
    }
    return 1;
}
