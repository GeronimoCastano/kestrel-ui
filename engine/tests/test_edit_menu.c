/* The menu over a text: what it offers, the handles that a finger moves, and when a rest counts as a long press. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static KuiApp app;
static KuiAppRec *state;
static KuiNode field, words;
static const char *value = "one two three";
/* The selection that the app keeps for its field. */
static int anchor = 4, caret = 7;

static void frame(void) {
    kui_app_tick(app, 1000.0 / 60.0);
    kui_frame_begin(app);
    KuiNode page = kui_node(app, KUI_COLUMN, 0, "page");
    kui_node_f32(app, page, KUI_PROP_WIDTH, 300);
    kui_node_f32(app, page, KUI_PROP_HEIGHT, 400);
    kui_node_f32(app, page, KUI_PROP_PADDING_TOP, 60);
    field = kui_node(app, KUI_INPUT, page, "field");
    kui_node_text(app, field, value);
    kui_node_f32(app, field, KUI_PROP_WIDTH, 280);
    kui_node_f32(app, field, KUI_PROP_HEIGHT, 40);
    kui_node_selection(app, field, anchor, caret);
    kui_node_caret(app, field, caret, true);
    words = kui_node(app, KUI_TEXT, page, "words");
    kui_node_text(app, words, "four five six");
    kui_node_flag(app, words, KUI_FLAG_SELECTABLE, true);
    kui_frame_end(app);
}

static bool touch(const char *type, double x, double y) {
    char line[160];
    snprintf(line, sizeof(line), "{\"type\":\"%s\",\"x\":%f,\"y\":%f,\"finger\":1}", type, x, y);
    CHECK(kui_script_line(state, line));
    return kui_event_poll(app, 0.0);
}

/* The way an editor follows a press and the moves after it. */
static void edit(void) {
    int at = kui_text_index_at(app, field, kui_event_x(app), kui_event_y(app));
    if (kui_event_is(app, KUI_EVENT_POINTER_DOWN)) anchor = caret = at;
    else if (kui_event_is(app, KUI_EVENT_POINTER_MOVE) || kui_event_is(app, KUI_EVENT_POINTER_UP)) caret = at;
}

static double knob_x(int index) { return kui_text_caret_x(app, field, index); }
static double line_top(int index) { return kui_text_caret_y(app, field, index); }

int main(void) {
    app = kui_app_create_with_font("edit menu", 300, 400, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    if (app == 0) return 77;
    state = kui_internal_app(app);
    kui_event_routing(app, true);
    frame();
    frame();

    /* The field under the pointer gets the keyboard, and its text decides what there is to do. */
    kui_clipboard_put(state, "");
    CHECK(kui_edit_at(app, knob_x(5), line_top(5) + 5, true));
    CHECK(kui_node_is_focused(app, field));
    CHECK((kui_edit_actions(app) & 15) == (KUI_EDIT_CUT | KUI_EDIT_COPY | KUI_EDIT_ALL));
    kui_clipboard_put(state, "x");
    CHECK((kui_edit_actions(app) & 15) == 15);
    CHECK(fabs(kui_edit_box(app, 0) - knob_x(4)) < 1.0 && fabs(kui_edit_box(app, 2) - (knob_x(7) - knob_x(4))) < 1.5);
    CHECK(!kui_edit_at(app, 150, 390, true));
    CHECK(kui_edit_at(app, knob_x(5), line_top(5) + 5, true));

    /* The end handle moves the end. The selection never collapses on the way. */
    double x = knob_x(7), y = line_top(7) + kui_text_caret_h(app, field, 7) + 6;
    double from = x, mid = y;
    CHECK(touch("pointer_down", x, y));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_DOWN) && kui_event_node(app) == field && !kui_event_activated(app));
    CHECK((kui_edit_actions(app) & KUI_EDIT_MOVING) != 0);
    edit();
    CHECK(anchor == 4);
    CHECK(kui_event_poll(app, 0.0));
    edit();
    CHECK(anchor == 4 && caret == 7);
    frame();
    x = knob_x(13);
    CHECK(touch("pointer_move", x, y));
    edit();
    CHECK(anchor == 4 && caret == 13);
    frame();
    CHECK(touch("pointer_up", x, y));
    CHECK(kui_event_is(app, KUI_EVENT_POINTER_UP) && !kui_event_activated(app));
    edit();
    CHECK(anchor == 4 && caret == 13 && (kui_edit_actions(app) & KUI_EDIT_MOVING) == 0);
    frame();

    /* The start handle moves the start, past the end as well. */
    touch("pointer_down", knob_x(4), line_top(4) - 6);
    edit();
    CHECK(anchor == 13);
    /* The finger moves at once, so two events arrive: where the end was, and where it goes. */
    touch("pointer_move", knob_x(0), line_top(0) - 6);
    edit();
    CHECK(anchor == 13 && caret == 4);
    CHECK(kui_event_poll(app, 0.0));
    edit();
    CHECK(anchor == 13 && caret == 0);
    touch("pointer_up", knob_x(0), line_top(0) - 6);
    edit();
    frame();
    CHECK((kui_edit_actions(app) & KUI_EDIT_ALL) == 0);

    /* A mouse has no handles: a press where one was is a plain press. */
    anchor = 4; caret = 7;
    frame();
    kui_edit_at(app, knob_x(5), line_top(5) + 5, false);
    touch("pointer_down", from, mid);
    CHECK(state->edit_drag == 0);
    touch("pointer_up", from, mid);
    frame();

    /* Selectable text: the engine keeps the selection, and tells the app nothing about the handles. */
    const KuiNodeRec *text = &state->nodes[(int)(words & 0xffffffffLL) - 1];
    double at_x = kui_text_caret_x(app, words, 6), at_y = kui_text_caret_y(app, words, 6) + 5;
    CHECK(kui_edit_at(app, at_x, at_y, true));
    CHECK(!kui_node_is_focused(app, field));
    int start = 0, end = 0;
    CHECK(kui_text_selection_range(state, text, &start, &end) && start == 5 && end == 9);
    CHECK((kui_edit_actions(app) & 15) == (KUI_EDIT_COPY | KUI_EDIT_ALL));
    frame();
    double low = kui_text_caret_y(app, words, 9) + kui_text_caret_h(app, words, 9) + 6;
    touch("pointer_down", kui_text_caret_x(app, words, 9), low);
    CHECK(kui_event_is(app, KUI_EVENT_NONE));
    touch("pointer_move", kui_text_caret_x(app, words, 13), low);
    touch("pointer_up", kui_text_caret_x(app, words, 13), low);
    text = &state->nodes[(int)(words & 0xffffffffLL) - 1];
    CHECK(kui_text_selection_range(state, text, &start, &end) && start == 5 && end == 13);
    kui_edit_run(app, KUI_EDIT_COPY);
    char *copied = kui_clipboard_take(state);
    CHECK(strcmp(copied, "five six") == 0);
    SDL_free(copied);
    kui_edit_run(app, KUI_EDIT_ALL);
    CHECK(kui_text_selection_range(state, text, &start, &end) && start == 0 && end == 13);
    /* A tap elsewhere takes it away, and so does a finger that rests there. One that rests on it does not. */
    for (int rests = 0; rests < 3; rests++) {
        kui_edit_at(app, at_x, at_y, true);
        double down_x = rests == 2 ? at_x : 150, down_y = rests == 2 ? at_y : 350;
        touch("pointer_down", down_x, down_y);
        for (Uint64 now = SDL_GetTicks(); rests && SDL_GetTicks() - now < 700;)
            if (kui_event_poll(app, 20.0) && kui_event_is(app, KUI_EVENT_LONG_PRESS)) break;
        bool kept = kui_text_selection_range(state, text, &start, &end) && state->edit_handles;
        CHECK(!rests || kept == (rests == 2));
        touch("pointer_up", down_x, down_y);
        kept = kui_text_selection_range(state, text, &start, &end) && state->edit_handles;
        CHECK(kept == (rests == 2));
        for (int i = 0; i < 3; i++) { kui_app_tick(app, 200.0); frame(); }
        text = &state->nodes[(int)(words & 0xffffffffLL) - 1];
    }

    /* A finger that has moved away drags, however long it takes. One that wobbles still rests. */
    for (int away = 0; away < 2; away++) {
        for (int i = 0; i < 3; i++) { kui_app_tick(app, 200.0); frame(); }
        touch("pointer_down", 150, 300);
        touch("pointer_move", 150 + (away ? 20 : 3), 300);
        bool rested = false;
        for (Uint64 now = SDL_GetTicks(); !rested && SDL_GetTicks() - now < 700;)
            rested = kui_event_poll(app, 20.0) && kui_event_is(app, KUI_EVENT_LONG_PRESS);
        CHECK(rested == !away);
        touch("pointer_up", 150 + (away ? 20 : 3), 300);
    }

    kui_app_destroy(app);
    if (failures == 0) printf("edit menu ok\n");
    return failures != 0;
}
