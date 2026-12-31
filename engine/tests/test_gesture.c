#include "kui/kui.h"
#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

/* SDL ends each round of polling with an empty answer, which can come before the event. */
static bool deliver(KuiApp app, SDL_Event *event) {
    return SDL_PushEvent(event) && (kui_event_poll(app, 0.0) || kui_event_poll(app, 0.0));
}

static bool finger(KuiApp app, Uint32 type, SDL_FingerID id, float x, float y) {
    SDL_Event event;
    SDL_zero(event);
    event.type = type;
    event.tfinger.fingerID = id;
    event.tfinger.x = x / 400.0f;
    event.tfinger.y = y / 300.0f;
    return deliver(app, &event);
}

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

    /* A tap that a slow frame kept waiting is still a tap. */
    while (kui_event_poll(app, 0.0)) {}
    CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 5, 20.0f, 20.0f));
    SDL_Event left;
    SDL_zero(left);
    left.type = SDL_EVENT_FINGER_UP;
    left.tfinger.fingerID = 5;
    left.tfinger.x = 20.0f / 400.0f;
    left.tfinger.y = 20.0f / 300.0f;
    CHECK(SDL_PushEvent(&left));
    SDL_Delay(600);
    CHECK(kui_event_poll(app, 1.0) || kui_event_poll(app, 1.0));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP) && kui_event_msg(app) == 7);

    kui_app_touch_down(app, 100.0, 100.0);
    kui_app_touch2_down(app, 200.0, 100.0);
    kui_app_touch2_move(app, 300.0, 100.0);
    CHECK(kui_event_is(app, KUI_EVENT_PINCH));
    CHECK(kui_event_scale(app) > 1.9 && kui_event_scale(app) < 2.1);
    kui_app_touch2_up(app, 300.0, 100.0);
    CHECK(kui_event_is(app, KUI_EVENT_PINCH_END));
    kui_app_touch_up(app, 100.0, 100.0);

    /* Either finger of a pinch may be the one that moves. */
    while (kui_event_poll(app, 0.0)) {}
    CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 11, 200.0f, 200.0f));
    CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 12, 300.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH) && kui_event_scale(app) == 1.0 && kui_event_dx(app) > 99.0);
    CHECK(finger(app, SDL_EVENT_FINGER_MOTION, 11, 100.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH));
    CHECK(kui_event_scale(app) > 1.99 && kui_event_scale(app) < 2.01);
    CHECK(kui_event_x(app) - kui_event_dx(app) / 2.0 > 199.0 && kui_event_x(app) - kui_event_dx(app) / 2.0 < 201.0);
    CHECK(finger(app, SDL_EVENT_FINGER_MOTION, 12, 200.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH));
    CHECK(kui_event_scale(app) > 0.99 && kui_event_scale(app) < 1.01);
    CHECK(finger(app, SDL_EVENT_FINGER_UP, 12, 200.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH_END));
    CHECK(finger(app, SDL_EVENT_FINGER_UP, 11, 100.0f, 200.0f));

    /* The first finger may leave a pinch first. The other one goes on alone, and lifting it is no tap. */
    CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 21, 200.0f, 200.0f));
    CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 22, 300.0f, 200.0f));
    CHECK(finger(app, SDL_EVENT_FINGER_UP, 21, 200.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH_END));
    CHECK(finger(app, SDL_EVENT_FINGER_MOTION, 22, 320.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_PAN) && kui_event_dx(app) > 19.0 && kui_event_dx(app) < 21.0);
    CHECK(finger(app, SDL_EVENT_FINGER_UP, 22, 320.0f, 200.0f));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP) && !kui_event_activated(app));

    /* Taps in a row count as clicks do. One at another spot starts again. */
    for (int tap = 1; tap <= 2; tap++) {
        CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 31, 20.0f, 20.0f));
        CHECK(finger(app, SDL_EVENT_FINGER_UP, 31, 24.0f, 20.0f));
        CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP) && kui_event_clicks(app) == tap);
    }
    CHECK(finger(app, SDL_EVENT_FINGER_DOWN, 31, 200.0f, 200.0f));
    CHECK(finger(app, SDL_EVENT_FINGER_UP, 31, 200.0f, 200.0f));
    CHECK(kui_event_clicks(app) == 1);

#if SDL_VERSION_ATLEAST(3, 4, 0)
    /* A trackpad tells the change since the last event, and an app hears the whole of it. */
    SDL_Event pinch;
    SDL_zero(pinch);
    pinch.type = SDL_EVENT_PINCH_BEGIN;
    pinch.pinch.scale = 1.0f;
    CHECK(deliver(app, &pinch));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH) && kui_event_scale(app) == 1.0);
    pinch.type = SDL_EVENT_PINCH_UPDATE;
    pinch.pinch.scale = 1.5f;
    CHECK(deliver(app, &pinch));
    CHECK(deliver(app, &pinch));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH) && kui_event_scale(app) == 2.25);
    CHECK(kui_event_dx(app) == 0.0 && kui_event_dy(app) == 0.0);
    pinch.type = SDL_EVENT_PINCH_END;
    CHECK(deliver(app, &pinch));
    CHECK(kui_event_is(app, KUI_EVENT_PINCH_END));
#endif

    kui_app_destroy(app);
    if (failures == 0) {
        printf("gesture tests passed\n");
        return 0;
    }
    return 1;
}
