#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void check(bool ok, const char *message) {
    if (!ok) {
        fprintf(stderr, "transition bezier: %s\n", message);
        failures++;
    }
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    KuiNodeRec *nodes = calloc(1, sizeof(*nodes));
    check(app != NULL && nodes != NULL, "allocation");
    if (app == NULL || nodes == NULL) return 1;
    app->nodes = nodes;
    app->node_count = 1;
    app->root = 0;
    app->hovered = 0;
    app->press_node = -1;
    app->focused = -1;
    app->width = 200;
    app->height = 200;

    KuiNodeRec *node = &nodes[0];
    node->used = true;
    node->kind = KUI_BOX;
    node->parent = node->first_child = node->last_child = node->next_sibling = -1;
    node->x = 50;
    node->y = 50;
    node->w = 100;
    node->h = 100;
    node->style.opacity = 1.0;
    node->style.hover_opacity = 0.5;
    node->style.has_hover_opacity = true;
    node->style.transition_ms = 100.0;
    node->style.transition_opacity = true;
    node->style.transition_easing = 8;
    node->style.transition_bezier[0] = 0.8f;
    node->style.transition_bezier[1] = 0.0f;
    node->style.transition_bezier[2] = 1.0f;
    node->style.transition_bezier[3] = 1.0f;

    app->time_ms = 0.0;
    kui_render_collect(app);
    check(fabs((double)kui_node_state(app, 0)->opacity_value - 1.0) < 0.01, "rest opacity");

    app->time_ms = 25.0;
    kui_render_collect(app);
    double early = kui_node_state(app, 0)->opacity_value;
    check(early > 0.95, "slow-start bezier stays near rest early");

    app->time_ms = 50.0;
    kui_render_collect(app);
    double middle = kui_node_state(app, 0)->opacity_value;
    check(middle < early && middle > 0.5, "bezier progresses monotonically");

    app->time_ms = 150.0;
    kui_render_collect(app);
    check(fabs(kui_node_state(app, 0)->opacity_value - 0.5) < 0.01, "end opacity");

    kui_app_destroy((KuiApp)app);
    return failures ? 1 : 0;
}
