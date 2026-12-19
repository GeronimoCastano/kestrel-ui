#include "kui/kui.h"
#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("gesture", 400, 300, KUI_APP_HEADLESS);
    CHECK(app != 0);
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode button = kui_node(app, KUI_BUTTON, root, "press");
    kui_node_text(app, button, "Press");
    kui_node_msg(app, button, 7);
    kui_node_f32(app, button, KUI_PROP_WIDTH, 160.0);
    kui_node_f32(app, button, KUI_PROP_HEIGHT, 48.0);
    kui_frame_end(app);

    kui_app_touch_down(app, 20.0, 20.0);
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_DOWN));
    kui_app_touch_move(app, 80.0, 20.0);
    CHECK(kui_event_is(app, KUI_EVENT_PAN));
    CHECK(kui_event_dx(app) == 60.0);
    kui_app_touch_up(app, 200.0, 20.0);
    CHECK(kui_event_is(app, KUI_EVENT_SWIPE));
    CHECK(kui_event_dx(app) == 180.0);

    kui_app_touch_down(app, 20.0, 20.0);
    kui_app_touch_up(app, 20.0, 20.0);
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP));
    CHECK(kui_event_msg(app) == 7);

    kui_app_touch_down(app, 30.0, 30.0);
    SDL_Delay(600);
    CHECK(kui_event_poll(app, 1.0));
    CHECK(kui_event_is(app, KUI_EVENT_LONG_PRESS));
    kui_app_touch_up(app, 30.0, 30.0);

    /* The node at (20, 20) carries message 7. Holding it long must not activate it on release. */
    kui_app_touch_down(app, 20.0, 20.0);
    SDL_Delay(600);
    CHECK(kui_event_poll(app, 1.0));
    CHECK(kui_event_is(app, KUI_EVENT_LONG_PRESS));
    kui_app_touch_up(app, 20.0, 20.0);
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP));
    CHECK(kui_event_msg(app) == 0);

    kui_app_touch_down(app, 100.0, 100.0);
    kui_app_touch2_down(app, 200.0, 100.0);
    kui_app_touch2_move(app, 300.0, 100.0);
    CHECK(kui_event_is(app, KUI_EVENT_PINCH));
    CHECK(kui_event_scale(app) > 1.9 && kui_event_scale(app) < 2.1);
    kui_app_touch2_up(app, 300.0, 100.0);
    CHECK(kui_event_is(app, KUI_EVENT_PINCH_END));
    kui_app_touch_up(app, 100.0, 100.0);

    kui_app_destroy(app);
    if (failures == 0) {
        printf("gesture tests passed\n");
        return 0;
    }
    return 1;
}
