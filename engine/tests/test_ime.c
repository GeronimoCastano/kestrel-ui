#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("ime test", 480, 240, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x10141CFFu);
    KuiNode input = kui_node(app, KUI_INPUT, root, "input");
    kui_node_text(app, input, "Hello");
    kui_node_f32(app, input, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, input, KUI_PROP_HEIGHT, 40.0);
    kui_node_f32(app, input, KUI_PROP_FONT_SIZE, 18.0);
    kui_node_f32(app, input, KUI_PROP_PADDING_LEFT, 10.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_TL, 8.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_TR, 8.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_BL, 8.0);
    kui_node_f32(app, input, KUI_PROP_RADIUS_BR, 8.0);
    kui_node_color(app, input, KUI_PROP_FILL, 0x232C3CFFu);
    kui_node_color(app, input, KUI_PROP_TEXT_COLOR, 0xE8EAF0FFu);
    kui_node_selection(app, input, 1, 4);
    kui_node_caret(app, input, 5, true);
    kui_node_preedit(app, input, "世界", 0);
    kui_focus(app, input);
    kui_frame_end(app);
    const char *snapshot = getenv("KUI_IME_SNAPSHOT");
    if (snapshot != NULL) {
        CHECK(kui_snapshot(app, snapshot) == 1);
    }
    CHECK(kui_tree_json(app, "/tmp/kui-ime-tree.json") == 1);
    kui_app_destroy(app);

    FILE *file = fopen("/tmp/kui-ime-tree.json", "rb");
    CHECK(file != NULL);
    if (file != NULL) {
        char buffer[8192];
        size_t length = fread(buffer, 1, sizeof(buffer) - 1, file);
        buffer[length] = '\0';
        fclose(file);
        CHECK(strstr(buffer, "\"selection\":[1,4]") != NULL);
        CHECK(strstr(buffer, "\"caret\":5") != NULL);
        CHECK(strstr(buffer, "\"preedit\":\"世界\"") != NULL);
    }
    if (failures == 0) {
        printf("ime tests passed\n");
        return 0;
    }
    return 1;
}
