#include <math.h>
#include "internal.h"
#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_REDUCED_MOTION", "1", 1);
    KuiApp app = kui_app_create("motion", 400, 300, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    KuiAppRec *record = kui_internal_app(app);
    CHECK(kui_app_reduced_motion(app));
    kui_frame_begin(app);
    KuiNode box = kui_node(app, KUI_BOX, 0, "box");
    int box_index = (int)(box & 0xffffffffLL) - 1;
    KuiNodeRec *node = &record->nodes[box_index];
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100.0);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 80.0);
    kui_node_f32(app, box, KUI_PROP_OPACITY, 0.0);
    kui_node_animate(app, box, KUI_PROP_WIDTH, 100.0, 300.0, 1000.0, KUI_ANIM_ONCE);
    kui_node_animate(app, box, KUI_PROP_OPACITY, 0.0, 1.0, 1000.0, KUI_ANIM_ONCE);
    kui_frame_end(app);
    kui_app_tick(app, 500.0);
    CHECK(node->style.width == 300.0);
    CHECK(node->style.opacity > 0.4 && node->style.opacity < 1.0);
    kui_app_tick(app, 600.0);
    CHECK(node->style.opacity == 1.0);
    kui_app_set_reduced_motion(app, false);
    kui_node_animate(app, box, KUI_PROP_WIDTH, 300.0, 500.0, 1000.0, KUI_ANIM_ONCE);
    kui_app_tick(app, 500.0);
    CHECK(node->style.width > 300.0 && node->style.width < 500.0);
    /* CSS-style transition: linear midpoint, retarget from the visible value,
     * and cancellation leaves the current value in place. */
    kui_app_set_reduced_motion(app, false);
    kui_node_cancel_animation(app, box, KUI_PROP_WIDTH);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100.0);
    kui_node_transition(app, box, KUI_PROP_WIDTH, 300.0, 1000.0, KUI_EASE_LINEAR);
    CHECK(kui_node_animating(app, box, KUI_PROP_WIDTH));
    kui_app_tick(app, 500.0);
    CHECK(fabs(node->style.width - 200.0) < 0.01);
    kui_node_transition(app, box, KUI_PROP_WIDTH, 500.0, 1000.0, KUI_EASE_LINEAR);
    kui_app_tick(app, 250.0);
    CHECK(node->style.width > 200.0 && node->style.width < 300.0);
    double interrupted = node->style.width;
    kui_node_cancel_animation(app, box, KUI_PROP_WIDTH);
    CHECK(!kui_node_animating(app, box, KUI_PROP_WIDTH));
    CHECK(fabs(node->style.width - interrupted) < 0.01);
    kui_app_tick(app, 500.0);
    CHECK(fabs(node->style.width - interrupted) < 0.01);
    /* Keyframe stops interpolate linearly across the timeline and finish at
     * the last stop without an extra wrap. */
    kui_node_cancel_animation(app, box, KUI_PROP_WIDTH);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 0.0);
    double stops[3] = {0.0, 100.0, 50.0};
    kui_node_keyframes(app, box, KUI_PROP_WIDTH, stops, 3, 1000.0, KUI_ANIM_ONCE, KUI_EASE_LINEAR);
    kui_app_tick(app, 500.0);
    CHECK(fabs(node->style.width - 100.0) < 0.01);
    kui_app_tick(app, 250.0);
    CHECK(fabs(node->style.width - 75.0) < 0.01);
    kui_app_tick(app, 300.0);
    CHECK(fabs(node->style.width - 50.0) < 0.01);
    kui_app_destroy(app);
    if (failures != 0) return 1;
    printf("motion tests passed\n");
    return 0;
}
