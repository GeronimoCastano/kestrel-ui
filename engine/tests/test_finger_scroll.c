/* A finger scrolls a list: the content follows it, glides on after a flick, and stops under the next touch.
 * Buttons let go when a list takes the drag, and a control or a sideways swipe keeps its own. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static KuiApp app;
static KuiAppRec *state;
static KuiNode list, inner, across;
static double app_offset; /* what the app itself sets on the list */

/* A list of 200 rows with a button in each, a list in the list, and one that scrolls sideways. */
static void frame(void) {
    kui_app_tick(app, 1000.0 / 60.0);
    kui_frame_begin(app);
    list = kui_node(app, KUI_SCROLL, 0, "list");
    kui_node_f32(app, list, KUI_PROP_WIDTH, 300);
    kui_node_f32(app, list, KUI_PROP_HEIGHT, 400);
    kui_node_f32(app, list, KUI_PROP_SCROLL_Y, app_offset);
    across = kui_node(app, KUI_SCROLL, list, "across");
    kui_node_f32(app, across, KUI_PROP_HEIGHT, 100);
    kui_node_f32(app, across, KUI_PROP_FLEX_SHRINK, 0);
    KuiNode wide = kui_node(app, KUI_ROW, across, "wide");
    kui_node_f32(app, wide, KUI_PROP_WIDTH, 900);
    kui_node_f32(app, wide, KUI_PROP_HEIGHT, 100);
    inner = kui_node(app, KUI_SCROLL, list, "inner");
    kui_node_f32(app, inner, KUI_PROP_HEIGHT, 100);
    KuiNode tall = kui_node(app, KUI_COLUMN, inner, "tall");
    kui_node_f32(app, tall, KUI_PROP_HEIGHT, 160);
    for (int i = 0; i < 200; i++) {
        char key[32];
        snprintf(key, sizeof(key), "row%d", i);
        KuiNode row = kui_node(app, KUI_BUTTON, list, key);
        kui_node_f32(app, row, KUI_PROP_HEIGHT, 50);
        kui_node_msg(app, row, i + 1);
    }
    kui_frame_end(app);
}

static bool touch(const char *type, double x, double y) {
    char line[160];
    snprintf(line, sizeof(line), "{\"type\":\"%s\",\"x\":%f,\"y\":%f,\"finger\":1}", type, x, y);
    CHECK(kui_script_line(state, line));
    return kui_event_poll(app, 0.0);
}

static double at(KuiNode node) { return kui_node_scroll_y(app, node); }
static double shown(KuiNode node) { return state->nodes[(int)(node & 0xffffffffLL) - 1].style.scroll_y; }

/* Moves the finger by `by` points in steps of one frame each. */
static void slide(double x, double *y, double by, int steps) {
    for (int i = 0; i < steps; i++) {
        *y += by / steps;
        touch("pointer_move", x, *y);
        frame();
    }
}

static void settle(void) {
    for (int i = 0; i < 400; i++) {
        while (kui_event_poll(app, 0.0)) {}
        frame();
    }
}

/* Slides from `x` sideways by `way`, rests for some frames and lets go. Whether that went back. */
static bool edge_swipe(double x, int side, double way, int rests) {
    touch("pointer_down", x, 350);
    for (int i = 1; i <= 8; i++) {
        bool told = touch("pointer_move", x + side * way * i / 8.0, 350);
        CHECK(!told || !kui_event_is(app, KUI_EVENT_BACK));
        frame();
    }
    for (int i = 0; i < rests; i++) frame();
    bool goes = touch("pointer_up", x + side * way, 350) && kui_event_is(app, KUI_EVENT_BACK);
    while (kui_event_poll(app, 0.0)) {}
    frame();
    return goes;
}

int main(void) {
    app = kui_app_create_with_font("finger scroll", 300, 400, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    if (app == 0) return 77;
    state = kui_internal_app(app);
    frame();
    frame();

    /* A tap that wobbles presses the button. */
    CHECK(touch("pointer_down", 150, 310));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_DOWN) && state->press_node >= 0);
    touch("pointer_move", 152, 314);
    CHECK(touch("pointer_up", 152, 314));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP) && kui_event_activated(app) && kui_event_msg(app) == 3);
    CHECK(at(list) == 0.0);

    /* A drag lets go of the button, and then the content follows point by point. */
    double y = 350;
    touch("pointer_down", 150, y);
    y -= 10;
    CHECK(touch("pointer_move", 150, y));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_CANCEL) && state->press_node < 0);
    frame();
    CHECK(at(list) == 0.0);
    y -= 25;
    CHECK(touch("pointer_move", 150, y));
    CHECK(kui_event_is(app, KUI_EVENT_SCROLL) && kui_event_scroll_py(app) == -27.0 && kui_event_scroll_phase(app) == 1);
    frame();
    CHECK(at(list) == 27.0);
    slide(150, &y, -75, 5);
    CHECK(fabs(at(list) - 102.0) < 1e-6);
    CHECK(kui_event_scroll_phase(app) == 2);

    /* A finger that rests before it leaves throws nothing, and nothing gets pressed. */
    for (int i = 0; i < 10; i++) frame();
    CHECK(touch("pointer_up", 150, y));
    CHECK(kui_event_is(app, KUI_EVENT_SCROLL) && kui_event_scroll_phase(app) == 3 && !kui_event_activated(app));
    settle();
    CHECK(fabs(at(list) - 102.0) < 1e-6);

    /* A slow finger takes the list along and leaves it where it is, as on iOS: 200 points a second throw nothing, and
     * 320 do. */
    for (int quick = 0; quick < 2; quick++) {
        y = 350;
        touch("pointer_down", 150, y);
        slide(150, &y, quick ? -5.33 * 20 : -3.33 * 20, 20);
        touch("pointer_up", 150, y);
        frame();
        double left = shown(list);
        for (int i = 0; i < 30; i++) frame();
        CHECK(quick ? shown(list) > left + 40.0 : shown(list) == left);
        settle();
    }

    /* A flick glides on: ever slower, never back, and then the app rests. */
    y = 350;
    touch("pointer_down", 150, y);
    slide(150, &y, -200, 10);
    touch("pointer_up", 150, y);
    double before = at(list), step = 1e9;
    frame();
    CHECK(kui_app_animating(app));
    for (int i = 0; i < 60; i++) {
        double was = shown(list);
        frame();
        double moved = shown(list) - was;
        if (i > 0 && (moved < 0.0 || moved > step + 1e-3)) {
            fprintf(stderr, "FAIL: step %d moved %.3f after %.3f\n", i, moved, step);
            failures++;
            break;
        }
        step = moved;
    }
    CHECK(at(list) > before + 200.0);

    /* The next touch stops it, and that touch is no press. */
    y = 350;
    CHECK(touch("pointer_down", 150, y));
    CHECK(!kui_event_is(app, KUI_EVENT_POINTER_DOWN) && state->press_node < 0);
    frame();
    double held = at(list);
    for (int i = 0; i < 20; i++) frame();
    CHECK(at(list) == held);
    CHECK(touch("pointer_up", 150, y));
    CHECK(!kui_event_activated(app));
    settle();
    CHECK(at(list) == held);
    CHECK(!kui_app_animating(app));

    /* A flick so fast that all of it arrives at once still moves the list as far, and glides. */
    before = at(list);
    touch("pointer_down", 150, 350);
    frame();
    touch("pointer_move", 150, 150);
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_CANCEL));
    touch("pointer_up", 150, 150);
    frame();
    CHECK(at(list) == before + 192.0);
    settle();
    CHECK(at(list) > before + 400.0);

    /* A flick towards the start ends at the edge. */
    for (int k = 0; k < 8; k++) {
        y = 50;
        touch("pointer_down", 150, y);
        slide(150, &y, 300, 6);
        touch("pointer_up", 150, y);
        settle();
    }
    CHECK(at(list) == 0.0 && shown(list) == 0.0);

    /* The inner list moves first. The drag stays with it at its end, and the next one moves the outer list. */
    y = 190;
    touch("pointer_down", 150, y);
    slide(150, &y, -100, 10);
    CHECK(at(inner) == 60.0 && at(list) == 0.0);
    for (int i = 0; i < 10; i++) frame();
    touch("pointer_up", 150, y);
    settle();
    y = 190;
    touch("pointer_down", 150, y);
    slide(150, &y, -60, 6);
    CHECK(at(inner) == 60.0 && at(list) > 40.0);
    for (int i = 0; i < 10; i++) frame();
    touch("pointer_up", 150, y);
    y = 250;
    touch("pointer_down", 150, y);
    slide(150, &y, 140, 10);
    for (int i = 0; i < 10; i++) frame();
    touch("pointer_up", 150, y);
    settle();

    /* A sideways drag moves the list that scrolls sideways, and over the rows it stays with the app. */
    kui_event_poll(app, 0.0);
    double x = 250;
    touch("pointer_down", x, 50);
    for (int i = 0; i < 5; i++) {
        x -= 20;
        touch("pointer_move", x, 50);
        frame();
    }
    CHECK(kui_event_is(app, KUI_EVENT_SCROLL) && kui_event_scroll_px(app) == -20.0);
    CHECK(state->nodes[(int)(across & 0xffffffffLL) - 1].style.scroll_x == 92.0);
    touch("pointer_up", x, 50);
    settle();
    touch("pointer_down", 100, 310);
    touch("pointer_move", 160, 312);
    CHECK(kui_event_is(app, KUI_EVENT_PAN) && kui_event_is(app, KUI_EVENT_POINTER_MOVE));
    touch("pointer_move", 160, 200);
    CHECK(kui_event_is(app, KUI_EVENT_PAN));
    touch("pointer_up", 180, 312);
    CHECK(kui_event_is(app, KUI_EVENT_SWIPE) && kui_event_is(app, KUI_EVENT_POINTER_UP) && !kui_event_activated(app));

    /* A control that holds the drag gets all of it. One that holds sideways drags leaves the rest to the list. */
    before = at(list);
    y = 350;
    touch("pointer_down", 150, y);
    kui_touch_hold(app, true, true);
    slide(150, &y, -100, 5);
    CHECK(kui_event_is(app, KUI_EVENT_PAN) && at(list) == before);
    touch("pointer_up", 150, y);
    y = 350;
    touch("pointer_down", 150, y);
    kui_touch_hold(app, true, false);
    slide(150, &y, -100, 5);
    CHECK(at(list) > before);
    touch("pointer_up", 150, y);
    settle();

    /* On iOS a pull past the edge shows less and less, and springs back. */
    state->finger_bounces = true;
    for (int k = 0; k < 6; k++) {
        y = 250;
        touch("pointer_down", 150, y);
        slide(150, &y, 140, 5);
        touch("pointer_up", 150, y);
        settle();
    }
    y = 250;
    touch("pointer_down", 150, y);
    slide(150, &y, 100, 5);
    double first = -shown(list);
    slide(150, &y, 100, 5);
    double second = -shown(list) - first;
    /* The first 8 points went into deciding. */
    CHECK(first > 30.0 && first < 50.0 && second > 20.0 && second / 100.0 < first / 92.0);
    CHECK(at(list) == 0.0);
    touch("pointer_up", 150, y);
    frame();
    /* The finger was still on its way, so the list goes a little further with it, turns once and comes to rest. */
    double turned = 0.0;
    for (int i = 0; i < 120; i++) {
        double was = -shown(list);
        frame();
        if (-shown(list) < was - 1e-6) turned = fmax(turned, was);
        CHECK(shown(list) <= 0.0 && (turned == 0.0 || -shown(list) <= was + 1e-6));
    }
    CHECK(turned > first + second && turned < 250.0);
    CHECK(shown(list) == 0.0 && !kui_app_animating(app));
    /* So does a flick that meets the edge. */
    y = 350;
    touch("pointer_down", 150, y);
    slide(150, &y, -110, 5);
    for (int i = 0; i < 10; i++) frame();
    touch("pointer_up", 150, y);
    y = 250;
    touch("pointer_down", 150, y);
    slide(150, &y, 60, 3);
    touch("pointer_up", 150, y);
    double furthest = 0.0;
    for (int i = 0; i < 200; i++) {
        frame();
        furthest = fmin(furthest, shown(list));
    }
    CHECK(furthest < -5.0 && shown(list) == 0.0);
    state->finger_bounces = false;

    /* A finger that rests makes a long press. The list still follows it afterwards, unless the app
     * takes the drag, for example to move a row. */
    for (int holds = 0; holds < 2; holds++) {
        settle();
        double before = at(list);
        y = 300;
        touch("pointer_down", 150, y);
        bool pressed = false;
        for (Uint64 start = SDL_GetTicks(); !pressed && SDL_GetTicks() - start < 3000;)
            pressed = kui_event_poll(app, 20.0) && kui_event_is(app, KUI_EVENT_LONG_PRESS);
        CHECK(pressed);
        if (holds) kui_touch_hold(app, true, true);
        slide(150, &y, -80, 8);
        CHECK(holds ? at(list) == before : at(list) > before + 60.0);
        touch("pointer_up", 150, y);
    }
    settle();

    /* A list that the app moves itself gets the same drag and glide as events. */
    app_offset = 1000;
    frame();
    y = 350;
    touch("pointer_down", 150, y);
    double told = 0.0;
    for (int i = 0; i < 10; i++) {
        y -= 20;
        if (touch("pointer_move", 150, y) && kui_event_is(app, KUI_EVENT_SCROLL)) told -= kui_event_scroll_py(app);
        frame();
    }
    CHECK(told == 192.0 && at(list) == 1000.0);
    touch("pointer_up", 150, y);
    double glided = 0.0;
    int last = 0;
    for (int i = 0; i < 400; i++) {
        frame();
        while (kui_event_poll(app, 0.0)) {
            if (!kui_event_is(app, KUI_EVENT_SCROLL)) continue;
            glided -= kui_event_scroll_py(app);
            last = kui_event_scroll_momentum(app);
        }
    }
    CHECK(glided > 200.0 && last == 3);

    /* A swipe from the edge goes back when the app has a page to go back to, and only then. */
    app_offset = 0;
    settle();
    state->finger_edge_back = true;
    CHECK(!edge_swipe(5, 1, 200, 0));
    kui_back_ready(app, true);
    CHECK(edge_swipe(5, 1, 200, 0));
    CHECK(state->press_node < 0);
    /* A short flick is enough. A short drag that rests is not, nor one that starts further in or goes down. */
    CHECK(edge_swipe(5, 1, 60, 0));
    CHECK(!edge_swipe(5, 1, 60, 10));
    CHECK(!edge_swipe(60, 1, 200, 0));
    y = 350;
    touch("pointer_down", 5, y);
    slide(5, &y, -90, 6);
    CHECK(at(list) > 60.0);
    touch("pointer_up", 5, y);
    settle();
    /* A window from right to left has its edge at the right. */
    state->mirrored = true;
    CHECK(!edge_swipe(5, 1, 200, 0));
    state->mirrored = true;
    CHECK(edge_swipe(295, -1, 200, 0));
    state->mirrored = false;
    settle();

    /* A page with a name follows the finger, over a picture of what it covered. */
    KuiSlide *aside = &state->slide;
    kui_back_page(app, "", false, 0.0, 0);
    frame();
    kui_back_page(app, "mail", true, 0.0, 0);
    frame();
    /* It slides in by itself. */
    CHECK(aside->phase == KUI_SLIDE_RETURNS && aside->way > 200.0);
    for (int i = 0; i < 40; i++) { kui_back_page(app, "mail", true, 0.0, 0); frame(); }
    CHECK(aside->phase == KUI_SLIDE_NONE && aside->way == 0.0);
    /* A button goes back, and the page slides out over the one before. */
    kui_back_page(app, "", false, 0.0, 0);
    CHECK(aside->phase == KUI_SLIDE_LEAVES && !kui_picture_empty(&aside->leaving));
    for (int i = 0; i < 40; i++) { kui_back_page(app, "", false, 0.0, 0); frame(); }
    CHECK(aside->phase == KUI_SLIDE_NONE && aside->depth == 0);
    /* A sheet with pages moves itself, and only its pages slide, below its edge. */
    kui_back_page(app, "sheet", true, 50.0, 1);
    frame();
    CHECK(aside->phase == KUI_SLIDE_NONE && aside->depth == 1);
    kui_back_page(app, "sheet/file", true, 50.0, 1);
    frame();
    CHECK(aside->phase == KUI_SLIDE_RETURNS && aside->top == 50.0);
    kui_back_page(app, "", false, 0.0, 0);
    CHECK(aside->phase == KUI_SLIDE_NONE && aside->depth == 0);
    frame();
    kui_back_page(app, "mail", true, 0.0, 0);
    for (int i = 0; i < 40; i++) frame();
    CHECK(aside->depth == 1);
    CHECK(!kui_picture_empty(&aside->below[0]));
    touch("pointer_down", 5, 350);
    touch("pointer_move", 105, 350);
    frame();
    CHECK(aside->phase == KUI_SLIDE_FOLLOWS && fabs(aside->way - 92.0) < 0.5);
    CHECK(kui_app_animating(app));
    /* A finger that rests near the edge lets the page come back in. */
    touch("pointer_move", 65, 350);
    for (int i = 0; i < 10; i++) frame();
    CHECK(!touch("pointer_up", 65, 350) || !kui_event_is(app, KUI_EVENT_BACK));
    CHECK(aside->phase == KUI_SLIDE_RETURNS);
    for (int i = 0; i < 40; i++) frame();
    CHECK(aside->phase == KUI_SLIDE_NONE && aside->way == 0.0 && aside->live == NULL);
    /* The app goes back: its page leaves while the one before is drawn below. */
    CHECK(edge_swipe(5, 1, 200, 0));
    kui_back_page(app, "", false, 0.0, 0);
    CHECK(aside->depth == 0 && aside->phase == KUI_SLIDE_LEAVES && !kui_picture_empty(&aside->leaving));
    for (int i = 0; i < 40; i++) frame();
    CHECK(aside->phase == KUI_SLIDE_NONE && kui_picture_empty(&aside->leaving) && aside->live == NULL);
    /* The page goes on as fast as the finger that let go of it, from the first frame, and never turns around. */
    kui_back_page(app, "mail", true, 0.0, 0);
    for (int i = 0; i < 40; i++) frame();
    CHECK(edge_swipe(5, 1, 150, 0));
    double let_go = aside->way, speed = aside->speed, since = state->time_ms, last_way = let_go;
    CHECK(speed > 0.3);
    kui_back_page(app, "", false, 0.0, 0);
    frame();
    CHECK(aside->way - let_go > 0.8 * speed * fmin(state->time_ms - since, 17.0));
    for (int i = 0; i < 40 && aside->phase == KUI_SLIDE_LEAVES; i++) {
        CHECK(aside->way >= last_way);
        last_way = aside->way;
        frame();
    }
    CHECK(aside->phase == KUI_SLIDE_NONE && last_way > 280.0);
    /* The app stays, such as to ask first. */
    kui_back_page(app, "form", true, 0.0, 0);
    for (int i = 0; i < 40; i++) frame();
    CHECK(edge_swipe(5, 1, 200, 0));
    kui_back_page(app, "form", false, 0.0, 0);
    CHECK(aside->phase == KUI_SLIDE_RETURNS && kui_picture_empty(&aside->leaving));
    for (int i = 0; i < 40; i++) frame();
    CHECK(aside->phase == KUI_SLIDE_NONE);
    /* A deep stack keeps the last pages, and a name from before drops those above it. */
    const char *deep[] = {"form", "a", "b", "c", "d", "e", "f"};
    for (int i = 0; i < 7; i++) {
        kui_back_page(app, deep[i], true, 0.0, 0);
        frame();
    }
    CHECK(aside->depth == KUI_SLIDE_PAGES);
    kui_back_page(app, "e", true, 0.0, 0);
    CHECK(aside->depth == KUI_SLIDE_PAGES - 1);
    kui_back_page(app, "", true, 0.0, 0);
    CHECK(aside->depth == 0 && kui_picture_empty(&aside->below[0]));
    for (int i = 0; i < 40; i++) frame();
    /* Without a name it goes back as before, and nothing moves. */
    CHECK(edge_swipe(5, 1, 200, 0) && aside->phase == KUI_SLIDE_NONE);
    settle();

    /* A pull at the top of the list moves the sheet around it, and otherwise the list. */
    app_offset = 0.0;
    kui_pull_ready(app, "list");
    slide(150, &y, 0, 1);
    settle();
    y = 350;
    touch("pointer_down", 150, y);
    slide(150, &y, -200, 10);
    for (int i = 0; i < 10; i++) frame();
    touch("pointer_up", 150, y);
    settle();
    double below = at(list);
    CHECK(below > 100.0 && !kui_finger_pulls(state, 150, 350));
    y = 100;
    touch("pointer_down", 150, y);
    slide(150, &y, 300, 10);
    CHECK(!kui_event_is(app, KUI_EVENT_PULL) && at(list) < below);
    touch("pointer_up", 150, y);
    settle();
    CHECK(at(list) == 0.0);
    touch("pointer_down", 150, 310);
    CHECK(touch("pointer_move", 150, 325) && kui_event_is(app, KUI_EVENT_POINTER_CANCEL) && state->press_node < 0);
    CHECK(touch("pointer_move", 150, 368) && kui_event_is(app, KUI_EVENT_PULL) && kui_event_y(app) == 50.0 && kui_event_x(app) == 0.0);
    CHECK(touch("pointer_up", 150, 368) && kui_event_is(app, KUI_EVENT_PULL) && kui_event_x(app) == 1.0 && !kui_event_activated(app));
    kui_pull_ready(app, "");
    CHECK(!kui_finger_pulls(state, 150, 310));
    settle();

    /* Pulling the list down puts the keyboard of the screen away. Pushing it up, or a real keyboard, leaves the focus. */
    for (int turn = 0; turn < 3; turn++) {
        kui_focus(app, kui_node_find(app, "row3"));
        state->keyboard = turn == 0 ? 0.0 : 200.0;
        y = 300;
        touch("pointer_down", 150, y);
        slide(150, &y, turn == 1 ? -60 : 60, 4);
        CHECK((state->focused < 0) == (turn == 2));
        for (int i = 0; i < 10; i++) frame();
        touch("pointer_up", 150, y);
        settle();
    }
    state->keyboard = 0.0;

    /* A frame that found no surface is drawn again: soon, then less often, and after a while no more. */
    kui_frame_missed(state);
    CHECK(kui_missed_wait_ms(state) > 0.0 && kui_missed_wait_ms(state) <= 8.0);
    SDL_Delay(10);
    CHECK(kui_event_poll(app, 0.0) && kui_event_is(app, KUI_EVENT_NONE));
    CHECK(!kui_event_poll(app, 0.0) && kui_missed_wait_ms(state) < 0.0);
    for (int i = 0; i < 20; i++) kui_frame_missed(state);
    CHECK(kui_missed_wait_ms(state) > 500.0 && kui_missed_wait_ms(state) <= 1000.0);
    state->missed_due_ns = 0;
    kui_frame_missed(state);
    CHECK(kui_missed_wait_ms(state) < 0.0);
    kui_frame_reached(state);
    kui_frame_missed(state);
    CHECK(kui_missed_wait_ms(state) >= 0.0);
    kui_frame_reached(state);

    kui_app_destroy(app);
    if (failures == 0) printf("finger scroll ok\n");
    return failures == 0 ? 0 : 1;
}
