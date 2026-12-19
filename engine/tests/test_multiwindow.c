#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static void build(KuiApp app, int width, int height, unsigned int color, const char *label) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, (double)width);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, (double)height);
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 24.0);
    kui_node_f32(app, root, KUI_PROP_PADDING_TOP, 24.0);
    kui_node_color(app, root, KUI_PROP_FILL, color);
    KuiNode text = kui_node(app, KUI_TEXT, root, label);
    kui_node_text(app, text, label);
    kui_node_f32(app, text, KUI_PROP_FONT_SIZE, 24.0);
    kui_node_color(app, text, KUI_PROP_TEXT_COLOR, 0xFFFFFFFFu);
    kui_frame_end(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp one = kui_app_create("window one", 420, 220, KUI_APP_HEADLESS);
    KuiApp two = kui_app_create("window two", 320, 180, KUI_APP_HEADLESS);
    CHECK(one != 0);
    CHECK(two != 0);
    CHECK(one != two);
    build(one, 420, 220, 0x1B2230FFu, "Window one");
    build(two, 320, 180, 0x2F6BFFFFu, "Window two");
    CHECK(kui_snapshot(one, "/tmp/kui-window-one.png") == 1);
    CHECK(kui_snapshot(two, "/tmp/kui-window-two.png") == 1);
    struct stat s1;
    struct stat s2;
    CHECK(stat("/tmp/kui-window-one.png", &s1) == 0 && s1.st_size > 1000);
    CHECK(stat("/tmp/kui-window-two.png", &s2) == 0 && s2.st_size > 1000);
    kui_app_destroy(two);
    kui_app_destroy(one);
    if (failures == 0) {
        printf("multi-window tests passed\n");
        return 0;
    }
    return 1;
}
