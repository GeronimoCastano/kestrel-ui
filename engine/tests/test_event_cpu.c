#include "../src/internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    app->script_capacity = 8;
    app->script = calloc((size_t)app->script_capacity, sizeof(KuiScriptEvent));
    if (app == NULL || app->nodes == NULL || app->script == NULL) return 1;
    app->node_count = 1;
    app->focused = 0;
    app->nodes[0].kind = KUI_INPUT;
    app->nodes[0].used = true;
    app->nodes[0].parent = -1;
    app->nodes[0].first_child = app->nodes[0].next_sibling = -1;
    app->nodes[0].msg = 42;
    /* Simulate the idle loop reaching the off phase, with no keyboard or
     * mouse input. Unsigned subtraction also works just after SDL startup. */
    CHECK(kui_caret_blink_wait_ns(app) == UINT64_MAX);
    app->caret_blink_drawn = true;
    app->caret_blink_drawn_on = true;
    app->caret_blink_reset_ns = SDL_GetTicksNS() - UINT64_C(600000000);
    CHECK(kui_caret_blink_due(app));
    CHECK(kui_caret_blink_wait_ns(app) == 0);
    app->caret_blink_drawn_on = false;
    CHECK(!kui_caret_blink_due(app));
    CHECK(kui_caret_blink_wait_ns(app) <= UINT64_C(460000000));
    app->caret_blink_reset_ns = SDL_GetTicksNS() - UINT64_C(1100000000);
    CHECK(kui_caret_blink_due(app));
    app->headless = true;
    CHECK(!kui_caret_blink_due(app));
    CHECK(kui_caret_blink_wait_ns(app) == UINT64_MAX);
    app->headless = app->caret_blink_drawn = false;
    SDL_Event event = {0};
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = "é世界";
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_kind == KUI_EVENT_TEXT);
    CHECK(app->event_node == 0);
    CHECK(app->event_text_len == 8);
    CHECK(strcmp(app->event_text, "é世界") == 0);

    event.type = SDL_EVENT_TEXT_EDITING;
    event.edit.text = "世é界";
    event.edit.start = 2;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_kind == KUI_EVENT_IME_PREEDIT);
    CHECK(app->event_preedit_caret == 5);
    event.edit.start = 999;
    kui_platform_map_event(app, &event);
    CHECK(app->event_preedit_caret == app->event_text_len);
    event.edit.start = -1;
    kui_platform_map_event(app, &event);
    CHECK(app->event_preedit_caret == 0);

    /* A dictated sentence can be far longer than one key press. */
    char long_text[6000];
    memset(long_text, 'a', sizeof(long_text));
    memcpy(long_text + sizeof(long_text) - 4, "界", 4);
    int long_length = (int)sizeof(long_text) - 1;
    event.edit.text = long_text;
    event.edit.start = 9999;
    kui_platform_map_event(app, &event);
    CHECK(app->event_text_len == long_length);
    CHECK(app->event_preedit_caret == long_length);
    CHECK(strcmp(app->event_text, long_text) == 0);

    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_SPACE;
    event.key.mod = SDL_KMOD_SHIFT;
    kui_platform_map_event(app, &event);
    CHECK(app->event_node == 0);
    CHECK(app->event_msg == 0); /* A space types into a field; it never presses it. */
    CHECK(app->event_mods == SDL_KMOD_SHIFT);
    CHECK(app->event_preedit_caret == 0);
    app->nodes[0].kind = KUI_BUTTON;
    kui_platform_map_event(app, &event);
    CHECK(app->event_msg == 42);
    app->nodes[0].disabled = true;
    kui_platform_map_event(app, &event);
    CHECK(app->event_msg == 0);
    event.type = SDL_EVENT_KEY_UP;
    kui_platform_map_event(app, &event);
    CHECK(app->event_kind == KUI_EVENT_KEY_UP);
    CHECK(app->event_msg == 0);
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = "";
    kui_platform_map_event(app, &event);
    CHECK(app->event_text_len == 0 && app->event_mods == 0);
    event.type = SDL_EVENT_USER; /* Native AX/worker wakeups request a redraw. */
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_kind == KUI_EVENT_NONE && app->event_msg == 0);
    CHECK(app->event_node == -1 && app->event_text_len == 0);
    event.type = SDL_EVENT_WINDOW_EXPOSED;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_kind == KUI_EVENT_NONE);
    CHECK(kui_event_preedit_caret(0) == 0);
    CHECK(!kui_event_primary(0));
    CHECK(!kui_event_shift(0));
    CHECK(kui_text_range_rect_count(0, 0, 0, 1) == 0);

    app->root = 0;
    app->width = 400;
    app->height = 200;
    app->nodes[0].kind = KUI_INPUT;
    app->nodes[0].disabled = false;
    app->nodes[0].w = 200;
    app->nodes[0].h = 44;
    app->press_node = -1;
    app->focused = -1;
    memset(&event, 0, sizeof(event));
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 15; event.button.y = 15;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->press_node == 0 && app->focused == 0);
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = 500; event.motion.y = 80;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_node == 0 && app->event_msg == 0);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 500; event.button.y = 80;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_node == 0 && app->event_msg == 0 && app->press_node == -1);
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = 500; event.motion.y = 80;
    kui_platform_map_event(app, &event);
    CHECK(app->event_node == -1);

    memset(&event, 0, sizeof(event));
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 320; event.button.y = 120;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->focused == -1 && app->focus_identity == 0);
    memset(&event, 0, sizeof(event));
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.mouse_x = 15; event.wheel.mouse_y = 15;
    event.wheel.x = 2; event.wheel.y = -3;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->event_kind == KUI_EVENT_SCROLL && app->event_node == 0);
    CHECK(app->event_dx == 2 && app->event_dy == -3);
    /* Natural scrolling arrives FLIPPED with deltas that already follow the setting. */
    event.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    kui_platform_map_event(app, &event);
    CHECK(app->event_dx == 2 && app->event_dy == -3);

    /* Deterministic scripts route through the same capture and focus path. */
    app->frame = 1;
    app->script_count = 3;
    app->script[0] = (KuiScriptEvent){.kind = KUI_EVENT_POINTER_DOWN, .x = 15, .y = 15, .mods = SDL_KMOD_SHIFT};
    app->script[1] = (KuiScriptEvent){.kind = KUI_EVENT_POINTER_MOVE, .x = 500, .y = 80};
    app->script[2] = (KuiScriptEvent){.kind = KUI_EVENT_POINTER_UP, .x = 15, .y = 15};
    CHECK(kui_platform_script(app));
    CHECK(app->event_node == 0 && app->event_mods == SDL_KMOD_SHIFT);
    CHECK(kui_platform_script(app));
    CHECK(app->event_node == 0 && app->event_msg == 0);
    CHECK(kui_platform_script(app));
    CHECK(app->event_node == 0 && app->event_msg == 42 && app->press_node == -1);
    app->script_pos = 0;
    app->script_count = 2;
    app->script[0] = (KuiScriptEvent){.kind = KUI_EVENT_NONE, .key = 2};
    app->script[1] = (KuiScriptEvent){.kind = KUI_EVENT_SCROLL, .x = 15, .y = 15, .dy = -5};
    CHECK(!kui_platform_script(app) && app->script_pos == 1);
    CHECK(!kui_platform_script(app) && app->script_pos == 1);
    app->frame++;
    CHECK(!kui_platform_script(app) && app->script_pos == 1);
    app->frame++;
    CHECK(kui_platform_script(app) && app->event_kind == KUI_EVENT_SCROLL);
    CHECK(app->event_dy == -5 && app->event_node == 0);
    CHECK(app->event_x == 0 && app->event_y == -5 && app->event_dx == 0);
    app->script_pos = 0;
    app->script_count = 1;
    app->script[0] = (KuiScriptEvent){.kind = KUI_EVENT_SCROLL, .x = 15, .y = 15, .dx = 3};
    CHECK(kui_platform_script(app) && app->event_kind == KUI_EVENT_SCROLL);
    CHECK(app->event_x == 3 && app->event_dx == 3 && app->event_dy == 0 && app->event_node == 0);
    app->press_node = 0;
    event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    kui_platform_map_event(app, &event);
    CHECK(app->press_node == -1 && app->event_kind == KUI_EVENT_BLUR);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-script-%llu.jsonl",
             getenv("TMPDIR") != NULL ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    FILE *script = fopen(path, "w");
    CHECK(script != NULL);
    if (script != NULL) {
        fputs("{\"type\":\"key\",\"key\":97,\"mods\":1}\n", script);
        fputs("{\"type\":\"text\",\"text\":\"\\u00e9\\ud83c\\udf0d\\n\\\"click\\\"\"}\n", script);
        fputs("{\"type\":\"pointer_move\",\"x\":42,\"y\":17}\n", script);
        fclose(script);
        app->script_pos = app->script_count = 0;
        CHECK(kui_script_load(app, path) == 3);
        CHECK(app->script[0].key == 97 && app->script[0].mods == 1);
        CHECK(strcmp(app->script[1].text, "é🌍\n\"click\"") == 0);
        CHECK(app->script[2].kind == KUI_EVENT_POINTER_MOVE && app->script[2].x == 42);
        remove(path);
    }
    app->nodes[0].kind = KUI_SCROLL;
    app->nodes[0].msg = 0;
    app->nodes[0].style.scroll_y = 500;
    app->nodes[0].clip = true;
    app->nodes[0].first_child = app->nodes[0].last_child = 1;
    app->nodes[1] = (KuiNodeRec){.kind = KUI_TEXT, .used = true, .parent = 0,
        .first_child = -1, .last_child = -1, .next_sibling = -1, .x = 0, .y = 0, .ancestor_scroll_y = 500, .w = 100, .h = 40};
    app->node_count = 2;
    CHECK(kui_hit_test(app, 15, 15) == 0); /* Non-interactive content targets its scroll pane. */
    CHECK(!kui_focus_allowed(app, 0)); /* A scroll target does not join the tab order. */
    app->nodes[0].disabled = true;
    CHECK(kui_hit_test(app, 15, 15) == -1);
    app->nodes[0].disabled = false;
    app->nodes[1].kind = KUI_BUTTON;
    CHECK(kui_hit_test(app, 15, 15) == 1);
    CHECK(kui_hit_test(app, 15, 150) == -1);
    /* A notch of a line-based wheel is 40 pixels. A trackpad's fractional delta is a tenth of a
     * point, so it moves the content one pixel per point. */
    CHECK(kui_wheel_pixels(-1.0) == -40.0);
    CHECK(kui_wheel_pixels(2.0) == 80.0);
    CHECK(kui_wheel_pixels(-0.25) == -2.5);
    CHECK(kui_wheel_pixels(0.0) == 0.0);
    /* A real SDL session, without a display or an editable node. */
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    app->window = SDL_CreateWindow("composition", 320, 200, SDL_WINDOW_HIDDEN);
    CHECK(app->window != NULL);
    if (app->window) {
        app->focused = -1;
        app->headless = false;
        kui_platform_sync_text_input(app);
        CHECK(!SDL_TextInputActive(app->window));
        app->custom_text_input = true;
        app->custom_caret[0] = 15.5;
        app->custom_caret[1] = 30;
        app->custom_caret[2] = 2;
        app->custom_caret[3] = 24;
        kui_platform_sync_text_input(app);
        CHECK(SDL_TextInputActive(app->window));
        SDL_Rect area;
        int cursor;
        CHECK(SDL_GetTextInputArea(app->window, &area, &cursor));
        CHECK(area.x == 15 && area.y == 30 && area.h == 24);
        app->custom_text_input = false;
        kui_platform_sync_text_input(app);
        CHECK(!SDL_TextInputActive(app->window));
        SDL_DestroyWindow(app->window);
    }
    SDL_Quit();
    free(app);
    if (failures == 0) puts("event CPU tests passed");
    return failures == 0 ? 0 : 1;
}
