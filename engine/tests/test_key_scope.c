/* A key can name a class of nodes, as a CSS selector does. `kui_node_key_count` and
 * `kui_node_key_at` walk every node that carries it, in tree order, so a rule-scoped animation can
 * start on all of them, and `kui_node_key_focused` answers the `:focus` question for the set. */
#include "kui/kui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiNode box(KuiApp app, KuiNode parent, const char *key) {
    KuiNode node = kui_node(app, KUI_BOX, parent, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, 10.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 10.0);
    kui_node_f32(app, node, KUI_PROP_OPACITY, 1.0);
    return node;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("key scope", 80, 80, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode first = box(app, root, "cell");
    KuiNode second = box(app, root, "cell");
    KuiNode third = box(app, root, "cell");
    KuiNode other = box(app, root, "other");
    /* Focusable, so the focus condition has a node to land on. A box's default role is the
     * accessibility role "group", which is not a focus stop; these carry a message and a role. */
    kui_node_role(app, first, "item");
    kui_node_role(app, second, "item");
    kui_node_role(app, third, "item");
    kui_node_role(app, other, "item");
    kui_node_msg(app, first, 1);
    kui_node_msg(app, second, 1);
    kui_node_msg(app, third, 1);
    kui_node_msg(app, other, 1);

    /* The set, in tree order; a key no node carries is empty, and so is the empty key. */
    CHECK(kui_node_key_count(app, "cell") == 3);
    CHECK(kui_node_key_at(app, "cell", 0) == first);
    CHECK(kui_node_key_at(app, "cell", 1) == second);
    CHECK(kui_node_key_at(app, "cell", 2) == third);
    CHECK(kui_node_key_at(app, "cell", 3) == 0);
    CHECK(kui_node_key_count(app, "missing") == 0);
    CHECK(kui_node_key_count(app, "") == 0);
    /* `kui_node_find` stays the unique-key accessor, so a shared key is ambiguous there. */
    CHECK(kui_node_find(app, "cell") == 0);
    CHECK(kui_node_find(app, "other") == other);

    /* One declaration, started on every node of the set, runs on all of them at once with its own
     * delay: this is the rule-scoped animation a stagger of nth-child rules needs. */
    const double values[2] = {1.0, 0.0};
    const double timing[5] = {0.0, 1.0, 0.0, 0.0, 0.0};
    for (int i = 0; i < kui_node_key_count(app, "cell"); i++)
        kui_node_keyframes_timed(app, kui_node_key_at(app, "cell", i), KUI_PROP_OPACITY, values, 2,
                                 1000.0, timing, 5);
    kui_app_tick(app, 250.0);
    kui_frame_end(app);
    CHECK(fabs(kui_node_get_f32(app, first, KUI_PROP_OPACITY) - 0.75) < 0.01);
    CHECK(fabs(kui_node_get_f32(app, second, KUI_PROP_OPACITY) - 0.75) < 0.01);
    CHECK(fabs(kui_node_get_f32(app, third, KUI_PROP_OPACITY) - 0.75) < 0.01);
    CHECK(fabs(kui_node_get_f32(app, other, KUI_PROP_OPACITY) - 1.0) < 0.001);

    /* The focus condition: any node of the set holding focus answers true, and only that set. */
    kui_focus(app, second);
    CHECK(kui_node_key_focused(app, "cell"));
    CHECK(!kui_node_key_focused(app, "other"));
    kui_focus(app, other);
    CHECK(!kui_node_key_focused(app, "cell"));
    CHECK(kui_node_key_focused(app, "other"));
    kui_focus(app, first);
    CHECK(kui_node_key_focused(app, "cell"));

    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d key scope check(s) failed\n", failures);
        return 1;
    }
    printf("key scope tests passed\n");
    return 0;
}
