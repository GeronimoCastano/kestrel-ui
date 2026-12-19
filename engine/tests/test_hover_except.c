/* `hoverExcept` is the second half of CSS's `.bb8:hover .eye { left: 50% !important }`: the group
 * rule (`hoverScope`) drives the node while the pointer is anywhere in the pill, and the nearer rule
 * wins whenever the pointer is on the thing the group rule overrides. This test builds that pair —
 * a scope, a subject inside it, and an "except" node elsewhere — and moves the pointer between them. */
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;
static KuiNode subject_handle;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

/* The tree is rebuilt every frame, and hover resolves against the frame it was built in, so the
 * pointer is moved and the app ticked twice before each assertion. */
static void frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 200.0);

    KuiNode except = kui_node(app, KUI_BOX, root, "except");
    kui_node_f32(app, except, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, except, KUI_PROP_LEFT, 0.0);
    kui_node_f32(app, except, KUI_PROP_TOP, 0.0);
    kui_node_f32(app, except, KUI_PROP_WIDTH, 60.0);
    kui_node_f32(app, except, KUI_PROP_HEIGHT, 30.0);
    kui_node_color(app, except, KUI_PROP_FILL, 0x808080FF);
    kui_node_msg(app, except, 1);

    KuiNode scope = kui_node(app, KUI_BOX, root, "scope");
    kui_node_f32(app, scope, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, scope, KUI_PROP_LEFT, 50.0);
    kui_node_f32(app, scope, KUI_PROP_TOP, 50.0);
    kui_node_f32(app, scope, KUI_PROP_WIDTH, 120.0);
    kui_node_f32(app, scope, KUI_PROP_HEIGHT, 120.0);
    kui_node_color(app, scope, KUI_PROP_FILL, 0x404040FF);

    KuiNode subject = kui_node(app, KUI_BOX, scope, "subject");
    subject_handle = subject;
    kui_node_f32(app, subject, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, subject, KUI_PROP_LEFT, 10.0);
    kui_node_f32(app, subject, KUI_PROP_TOP, 10.0);
    kui_node_f32(app, subject, KUI_PROP_WIDTH, 20.0);
    kui_node_f32(app, subject, KUI_PROP_HEIGHT, 20.0);
    kui_node_color(app, subject, KUI_PROP_FILL, 0xFF0000FF);
    kui_node_hover_scope(app, subject, "scope");
    kui_node_hover_except(app, subject, "except");
    kui_frame_end(app);
}

/* `KUI_POINTER` is read when the app is created, so every position gets its own app. */
static KuiApp open_at(double x, double y) {
    char pointer[64];
    snprintf(pointer, sizeof(pointer), "%f,%f", x, y);
    setenv("KUI_POINTER", pointer, 1);
    KuiApp app = kui_app_create("hover-except", 200, 200, KUI_APP_HEADLESS);
    for (int i = 0; i < 3; i++) { frame(app); kui_app_tick(app, 16.0); }
    return app;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);

    /* Inside the scope, away from the exception: the group rule holds. */
    KuiApp inside = open_at(120.0, 120.0);
    CHECK(inside != 0);
    if (inside != 0) {
        CHECK(kui_node_is_hovered(inside, "scope"));
        CHECK(kui_node_hover_state(inside, subject_handle));
        kui_app_destroy(inside);
    }

    /* On the exception, the nearer rule wins and the subject's hover is off. */
    KuiApp on_except = open_at(10.0, 10.0);
    CHECK(on_except != 0);
    if (on_except != 0) {
        CHECK(kui_node_is_hovered(on_except, "except"));
        CHECK(!kui_node_hover_state(on_except, subject_handle));
        kui_app_destroy(on_except);
    }

    /* Outside the scope altogether: off, and not because of the exception. */
    KuiApp outside = open_at(190.0, 190.0);
    CHECK(outside != 0);
    if (outside != 0) {
        CHECK(!kui_node_hover_state(outside, subject_handle));
        kui_app_destroy(outside);
    }
    if (failures > 0) fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
