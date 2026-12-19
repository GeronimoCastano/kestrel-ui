#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                  \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static char *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    fseek(file, 0, SEEK_SET);
    char *buffer = malloc((size_t)length + 1);
    if (buffer == NULL) {
        fclose(file);
        return NULL;
    }
    size_t read = fread(buffer, 1, (size_t)length, file);
    buffer[read] = '\0';
    fclose(file);
    return buffer;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("engine test", 640, 480, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) {
        return 1;
    }
    CHECK(kui_app_headless(app));
    CHECK(kui_app_running(app));

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    CHECK(root != 0);
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    kui_node_f32(app, root, KUI_PROP_GAP, 12.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x141821FFu);

    KuiNode title = kui_node(app, KUI_TEXT, root, "title");
    CHECK(kui_node_parent(app, title) == root);
    CHECK(kui_node_parent(app, root) == 0);
    CHECK(kui_node_parent(app, 0) == 0 && kui_node_parent(0, title) == 0);
    kui_node_text(app, title, "Kestrel UI");
    kui_node_f32(app, title, KUI_PROP_FONT_SIZE, 28.0);
    kui_node_color(app, title, KUI_PROP_TEXT_COLOR, 0xF2F4F8FFu);

    KuiNode button = kui_node(app, KUI_BUTTON, root, "counter");
    kui_node_text(app, button, "Clicked 0 times");
    kui_node_msg(app, button, 7);
    kui_node_f32(app, button, KUI_PROP_PADDING_LEFT, 16.0);
    kui_node_f32(app, button, KUI_PROP_PADDING_RIGHT, 16.0);
    kui_node_f32(app, button, KUI_PROP_PADDING_TOP, 10.0);
    kui_node_f32(app, button, KUI_PROP_PADDING_BOTTOM, 10.0);
    kui_node_color(app, button, KUI_PROP_FILL, 0x2E6BFFFFu);
    kui_node_color(app, button, KUI_PROP_TEXT_COLOR, 0xFFFFFFFFu);
    /* CSS :active can replace the cursor without changing the resting cursor. */
    kui_node_f32(app, button, KUI_PROP_CURSOR, 1.0);
    kui_node_f32(app, button, KUI_PROP_ACTIVE_CURSOR, 8.0);
    CHECK(kui_node_get_f32(app, button, KUI_PROP_CURSOR) == 1.0);
    CHECK(kui_node_get_f32(app, button, KUI_PROP_ACTIVE_CURSOR) == 8.0);
    kui_node_role(app, button, "button");
    kui_node_label(app, button, "Increment counter");
    kui_frame_end(app);

    CHECK(kui_snapshot(app, "build/test-spike.png") == 1);
    CHECK(kui_tree_json(app, "build/test-spike.json") == 1);

    char *tree = read_file("build/test-spike.json");
    CHECK(tree != NULL);
    if (tree != NULL) {
        CHECK(strstr(tree, "\"accessibility\"") != NULL);
        CHECK(strstr(tree, "\"role\":\"button\"") != NULL);
        CHECK(strstr(tree, "\"label\":\"Increment counter\"") != NULL);
        CHECK(strstr(tree, "Clicked 0 times") != NULL);
        free(tree);
    }
    char *png = read_file("build/test-spike.png");
    CHECK(png != NULL);
    if (png != NULL) {
        CHECK((unsigned char)png[0] == 0x89);
        CHECK(memcmp(png + 1, "PNG", 3) == 0);
        free(png);
    }

    kui_frame_begin(app);
    root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    title = kui_node(app, KUI_TEXT, root, "title");
    kui_node_text(app, title, "Second frame");
    kui_node_f32(app, title, KUI_PROP_FONT_SIZE, 28.0);
    kui_frame_end(app);
    CHECK(kui_tree_json(app, "build/test-frame2.json") == 1);

    kui_app_destroy(app);
    if (failures == 0) {
        printf("engine tests passed\n");
        return 0;
    }
    fprintf(stderr, "%d engine test failure(s)\n", failures);
    return 1;
}
