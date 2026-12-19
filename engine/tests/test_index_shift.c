/* Transition state follows the element, not its index. When an earlier sibling's subtree loses a
 * node (a radio's checked dot moving to the next choice), every later node's index drops by one; a
 * transition that starts on that frame must still run rather than snap (radio-4's rotors). */
#include "kui/kui.h"
#include "../src/internal.h"

#include <stdio.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static int index_of_key(KuiApp app, const char *key) {
    return (int)(kui_node_find(app, key) & 0xffffffffLL) - 1;
}

/* Two choices; the checked one carries a dot, and its rotor is at full scale. */
static void frame(KuiApp app, int checked) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 200.0);
    for (int i = 1; i <= 2; i++) {
        char key[32];
        snprintf(key, sizeof(key), "choice-%d", i);
        KuiNode choice = kui_node(app, KUI_BOX, root, key);
        kui_node_f32(app, choice, KUI_PROP_HEIGHT, 50.0);
        snprintf(key, sizeof(key), "rotor-%d", i);
        KuiNode rotor = kui_node(app, KUI_BOX, choice, key);
        kui_node_f32(app, rotor, KUI_PROP_WIDTH, 40.0);
        kui_node_f32(app, rotor, KUI_PROP_HEIGHT, 40.0);
        kui_node_f32(app, rotor, KUI_PROP_SCALE, checked == i ? 1.0 : 0.3);
        kui_node_f32(app, rotor, KUI_PROP_TRANSITION_MS, 300.0);
        kui_node_f32(app, rotor, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
        /* The checked choice's dot follows its rotor, so losing it shifts every later node. */
        if (checked == i) kui_node(app, KUI_BOX, choice, i == 1 ? "dot-1" : "dot-2");
    }
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

int main(void) {
    KuiApp app = kui_app_create("index-shift", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    for (int i = 0; i < 3; i++) frame(app, 1);
    KuiAppRec *rec = kui_internal_app(app);
    int before = index_of_key(app, "rotor-2");
    CHECK(rec->nodes[before].style.visual_scale < 0.31);
    /* Check the second choice: the first loses its dot, so rotor-2 moves down one index. */
    frame(app, 2);
    frame(app, 2);
    int after = index_of_key(app, "rotor-2");
    CHECK(after == before - 1);
    double scale = rec->nodes[after].style.visual_scale;
    CHECK(scale > 0.3 && scale < 0.8);
    /* And the first rotor shrinks from full size, not from where rotor-2 was. */
    double first = rec->nodes[index_of_key(app, "rotor-1")].style.visual_scale;
    CHECK(first < 1.0 && first > 0.5);
    for (int i = 0; i < 30; i++) frame(app, 2);
    CHECK(rec->nodes[index_of_key(app, "rotor-2")].style.visual_scale == 1.0);
    kui_app_destroy(app);
    if (failures > 0) fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
