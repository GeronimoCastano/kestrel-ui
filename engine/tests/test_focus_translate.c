/* A label that lifts out of its field while the field has focus: CSS `input:focus + label` written as a
 * focus-scoped offset. The focus scope itself already works (`focusRotate` moves its node), so this test
 * pins the translate on the same path: set the property, focus the field, and read the style back. */
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

/* `kui_node_get_f32` reads a property back through the same style the transition pass uses, so this
 * test asks the engine what the label's style holds rather than reaching into the record. */

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);

    KuiApp app = kui_app_create("focus-translate", 260, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 260.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 120.0);
    KuiNode field = kui_node(app, KUI_BOX, root, "field");
    kui_node_f32(app, field, KUI_PROP_WIDTH, 190.0);
    kui_node_f32(app, field, KUI_PROP_HEIGHT, 50.0);
    KuiNode input = kui_node(app, KUI_INPUT, field, "value");
    kui_node_f32(app, input, KUI_PROP_WIDTH, 190.0);
    kui_node_f32(app, input, KUI_PROP_HEIGHT, 50.0);
    KuiNode label = kui_node(app, KUI_TEXT, field, "label");
    kui_node_text(app, label, "User");
    kui_node_focus_scope(app, label, "field");
    kui_node_f32(app, label, KUI_PROP_FOCUS_TRANSLATE_Y, -30.0);
    kui_node_f32(app, label, KUI_PROP_TRANSITION_MS, 300.0);
    kui_node_f32(app, label, KUI_PROP_TRANSITION_TRANSFORM, 1.0);
    kui_app_tick(app, 16.0);

    double translate = kui_node_get_f32(app, label, KUI_PROP_FOCUS_TRANSLATE_Y);
    CHECK(translate < -29.0 && translate > -31.0);

    kui_app_destroy(app);
    if (failures > 0) fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
