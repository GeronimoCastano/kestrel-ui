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

/* One app with other windows: one poll serves all of them, and each event names its window. */
static void test_owned(void) {
    KuiApp first = kui_app_create("first", 300, 200, KUI_APP_HEADLESS);
    kui_app_set_light_theme(first, true);
    KuiApp notes = kui_window_open(first, "notes", "Notes", 200, 100, KUI_APP_RESIZABLE);
    KuiApp tools = kui_window_open(first, "tools", "Tools", 120, 100, 0);
    CHECK(notes != 0 && tools != 0 && notes != tools);
    CHECK(kui_app_width(notes) == 200 && kui_app_height(tools) == 100);
    CHECK(kui_window_named(first, "tools") == tools);
    CHECK(kui_window_named(notes, "tools") == tools);
    CHECK(kui_window_named(tools, "") == first);
    CHECK(kui_window_named(first, "none") == 0);
    build(first, 300, 200, 0x1B2230FFu, "First");
    build(notes, 200, 100, 0x2F6BFFFFu, "Notes");
    build(tools, 120, 100, 0x2F6BFFFFu, "Tools");
    while (kui_event_poll(first, 0.0)) {}
    /* A message to a window arrives at the poll of the first one. */
    kui_app_post(tools, 7, NULL);
    CHECK(kui_event_poll(first, 0.0));
    CHECK(kui_event_window(first) == tools && kui_event_msg(tools) == 7);
    kui_app_post(first, 8, NULL);
    CHECK(kui_event_poll(first, 0.0));
    CHECK(kui_event_window(first) == first && kui_event_msg(first) == 8);
    /* Each has its own pointer and focus. */
    CHECK(kui_test_event(notes, "{\"type\":\"pointer_move\",\"x\":30,\"y\":30}"));
    CHECK(kui_event_poll(first, 0.0));
    CHECK(kui_event_window(first) == notes && kui_event_x(notes) == 30.0);
    /* A window asks before it closes. The app goes on, and closes the rest with its first window. */
    kui_app_request_close(notes);
    CHECK(kui_event_poll(first, 0.0));
    CHECK(kui_event_window(first) == notes && kui_event_kind(notes) == KUI_EVENT_CLOSE);
    CHECK(kui_app_running(notes));
    kui_app_destroy(notes);
    CHECK(kui_window_named(first, "notes") == 0);
    CHECK(kui_event_window(first) == first);
    /* A timer of a window wakes the wait of the first one. */
    int timer = kui_app_timer_every(tools, 5.0, 9);
    CHECK(timer != 0);
    bool woke = false;
    for (int i = 0; i < 50 && !woke; i++) {
        kui_app_tick(tools, 1.0);
        woke = kui_event_poll(first, 1.0) && kui_event_window(first) == tools && kui_event_msg(tools) == 9;
    }
    CHECK(woke);
    kui_app_destroy(first);
    CHECK(!kui_app_running(tools));
    CHECK(kui_window_open(first, "late", "Late", 100, 100, 0) == 0);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    test_owned();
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
