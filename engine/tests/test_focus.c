#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("focus test", 480, 320, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) {
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode one = kui_node(app, KUI_BUTTON, root, "one");
    kui_node_text(app, one, "One");
    KuiNode two = kui_node(app, KUI_BUTTON, root, "two");
    kui_node_text(app, two, "Two");
    KuiNode input = kui_node(app, KUI_INPUT, root, "input");
    kui_node_text(app, input, "Field");
    kui_frame_end(app);

    CHECK(kui_focused(app) == 0);
    CHECK(kui_focus_next(app, 1) == one);
    CHECK(kui_node_is_focused(app, one));
    CHECK(kui_focus_next(app, 1) == two);
    CHECK(kui_node_is_focused(app, two));
    CHECK(!kui_node_is_focused(app, one));
    CHECK(kui_focus_next(app, 1) == input);
    CHECK(kui_focus_next(app, 1) == one);
    CHECK(kui_focus_next(app, -1) == input);
    kui_focus(app, two);
    CHECK(kui_focused(app) == two);
    kui_node_flag(app, two, KUI_FLAG_HIDDEN, true);
    CHECK(kui_focused(app) == 0);
    CHECK(kui_focus_next(app, 1) == one);
    kui_node_flag(app, two, KUI_FLAG_HIDDEN, false);
    kui_focus(app, two);
    CHECK(kui_focused(app) == two);
    kui_focus(app, 0);
    CHECK(kui_focused(app) == two);

    kui_clear_focus(app);
    CHECK(kui_focused(app) == 0);
    CHECK(kui_focus_next(app, 1) == input);
    kui_clear_focus(app);
    CHECK(kui_focus_next(app, -1) == two);
    kui_app_destroy(app);
    if (failures == 0) {
        printf("focus tests passed\n");
        return 0;
    }
    return 1;
}
