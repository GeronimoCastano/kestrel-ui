/* Cut, Copy, Paste and Select all without a keyboard. The app draws the menu; the engine says what the text under
 * it allows and where the selection is, and does the work. A field gets the keys that a keyboard would send, so
 * every editor takes part. A selection that a finger made has two handles, which move its ends. */
#include "../internal.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>

/* The knob of a handle, and how far from it a finger may land. */
#define KUI_HANDLE_KNOB 12.0
#define KUI_HANDLE_REACH 24.0

static bool is_field(const KuiAppRec *app, int index) {
    return index >= 0 && index < app->node_count && app->nodes[index].kind == KUI_INPUT;
}

/* The text that the menu is about: the field with the keyboard, or text that can only be selected. */
static int edit_target(const KuiAppRec *app) {
    if (is_field(app, app->focused)) return app->focused;
    return app->text_sel_node < app->node_count ? app->text_sel_node : -1;
}

static bool selected_range(const KuiAppRec *app, int index, int *from, int *to) {
    int start = 0, end = 0;
    if (index < 0 || !kui_text_selection_range(app, &app->nodes[index], &start, &end)) return false;
    *from = start < end ? start : end;
    *to = start < end ? end : start;
    return *from != *to;
}

/* Text on a button or a link belongs to the press. */
static bool pressable(const KuiAppRec *app, int index) {
    for (int i = index; i >= 0 && i < app->node_count; i = app->nodes[i].parent)
        if (app->nodes[i].kind == KUI_BUTTON || app->nodes[i].msg != 0) return true;
    return false;
}

/* A finger rests somewhere. What it had selected in another text goes. */
void kui_edit_leave(KuiAppRec *app, double x, double y) {
    int under = kui_hover_test(app, x, y);
    if (under == edit_target(app)) return;
    app->edit_handles = false;
    if (under != app->text_sel_node) kui_text_selection_clear(app);
}

void kui_native_text(KuiApp handle, bool on) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app != NULL) app->native_text = on;
}

bool kui_native_text_edits(KuiApp handle) {
#if defined(SDL_PLATFORM_IOS)
    KuiAppRec *app = kui_internal_app(handle);
    return app != NULL && app->focused >= 0 && kui_uikit_text_holds(app, &app->nodes[app->focused]);
#else
    (void)handle;
    return false;
#endif
}

bool kui_edit_at(KuiApp handle, double x, double y, bool finger) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    x = kui_mirror_to_window(app, NULL, x);
    int hit = kui_hit_test(app, x, y);
    if (is_field(app, hit)) {
        if (!kui_focus_allowed(app, hit)) return false;
#if defined(SDL_PLATFORM_IOS)
        if (kui_uikit_text_holds(app, &app->nodes[hit])) { kui_uikit_text_menu(app); return false; }
#endif
        kui_text_selection_clear(app);
        if (app->focused != hit) kui_press_focus(app, hit);
        app->edit_handles = finger;
        return true;
    }
    int index = kui_hover_test(app, x, y);
    if (!kui_text_selectable(app, index) || pressable(app, hit)) return false;
    if (app->focused >= 0) kui_press_focus(app, -1);
    app->edit_handles = finger;
    KuiNodeRec *node = &app->nodes[index];
    double local_x = x, local_y = y;
    int from = 0, to = 0;
    if (app->text_sel_node == index && selected_range(app, index, &from, &to) &&
        kui_transform_inverse(node->transform, &local_x, &local_y)) {
        int at = kui_text_node_index(app, node, local_x, local_y);
        if (at >= from && at <= to) return true;
    }
#if defined(SDL_PLATFORM_MACOS)
    bool word = true;
#else
    bool word = finger;
#endif
    kui_text_selection_pointer_down(app, x, y, word ? 2 : 1, 0);
    app->text_sel_dragging = false;
    return true;
}

int kui_edit_actions(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    int index = app != NULL ? edit_target(app) : -1;
    if (index < 0) return 0;
    const KuiNodeRec *node = &app->nodes[index];
    bool field = node->kind == KUI_INPUT;
    int length = (int)strlen(node->text), from = 0, to = 0, actions = 0;
    if (selected_range(app, index, &from, &to) && !node->secure) actions |= KUI_EDIT_COPY | (field ? KUI_EDIT_CUT : 0);
    if (field && kui_clipboard_holds_text(app)) actions |= KUI_EDIT_PASTE;
    if (length > 0 && to - from < length) actions |= KUI_EDIT_ALL;
    if (app->edit_drag != 0) actions |= KUI_EDIT_MOVING;
    uint32_t ink = node->style.text_color;
    double light = 0.299 * (ink >> 24) + 0.587 * ((ink >> 16) & 0xFF) + 0.114 * ((ink >> 8) & 0xFF);
    if (light > 140.0) actions |= KUI_EDIT_DARK;
    return actions;
}

static void primary_key(KuiAppRec *app, int key) {
#ifdef __APPLE__
    int mods = SDL_KMOD_LGUI;
#else
    int mods = SDL_KMOD_LCTRL;
#endif
    const char *kinds[] = {"key", "key_up"};
    for (int i = 0; i < 2; i++) {
        char line[96];
        SDL_snprintf(line, sizeof(line), "{\"type\":\"%s\",\"key\":%d,\"mods\":%d}", kinds[i], key, mods);
        kui_test_event(app->handle, line);
    }
}

void kui_edit_run(KuiApp handle, int action) {
    KuiAppRec *app = kui_internal_app(handle);
    int index = app != NULL ? edit_target(app) : -1;
    if (index < 0) return;
    if (app->nodes[index].kind == KUI_INPUT) {
        primary_key(app, action == KUI_EDIT_CUT ? SDLK_X : action == KUI_EDIT_COPY ? SDLK_C
                       : action == KUI_EDIT_PASTE ? SDLK_V : SDLK_A);
    } else if (action == KUI_EDIT_COPY) {
        kui_text_selection_key(app, SDLK_C, true);
    } else if (action == KUI_EDIT_ALL) {
        app->text_sel_unit = 0;
        app->text_sel_anchor = 0;
        app->text_sel_caret = (int)strlen(app->nodes[index].text);
    }
}

/* The box around the selection or the caret, as x, y, width and height. */
double kui_edit_box(KuiApp handle, int side) {
    KuiAppRec *app = kui_internal_app(handle);
    int index = app != NULL ? edit_target(app) : -1;
    if (index < 0) return 0.0;
    KuiNodeRec *node = &app->nodes[index];
    double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
    int from = 0, to = 0;
    int count = selected_range(app, index, &from, &to) ? kui_text_node_ranges(app, node, from, to) : 0;
    for (int i = 0; i < count; i++) {
        const float *rect = app->range_rects[i];
        left = i == 0 ? rect[0] : fmin(left, rect[0]);
        top = i == 0 ? rect[1] : fmin(top, rect[1]);
        right = i == 0 ? rect[0] + rect[2] : fmax(right, rect[0] + rect[2]);
        bottom = i == 0 ? rect[1] + rect[3] : fmax(bottom, rect[1] + rect[3]);
    }
    if (count == 0) {
        double height = 0.0;
        kui_text_node_caret(app, node, node->kind == KUI_INPUT ? node->caret_index : app->text_sel_caret, &left, &top, &height);
        right = left;
        bottom = top + height;
    }
    left = fmin(fmax(left, node->x), node->x + node->w);
    right = fmin(fmax(right, node->x), node->x + node->w);
    top = fmin(fmax(top, node->y), node->y + node->h);
    bottom = fmin(fmax(bottom, node->y), node->y + node->h);
    kui_transform_point(node->transform, &left, &top);
    kui_transform_point(node->transform, &right, &bottom);
    return side == 0 ? kui_mirror_from_window(app, node, left, right - left) : side == 1 ? top
         : side == 2 ? right - left : bottom - top;
}

/* The line at one end of the selection. False when it is out of sight. */
static bool handle_line(KuiAppRec *app, bool last, double *x, double *y, double *height) {
    int index = app->edit_handles ? edit_target(app) : -1, from = 0, to = 0;
    if (index < 0 || !selected_range(app, index, &from, &to)) return false;
    KuiNodeRec *node = &app->nodes[index];
    kui_text_node_caret(app, node, last ? to : from, x, y, height);
    double low = *y + *height;
    kui_transform_point(node->transform, x, y);
    double unused = *x;
    kui_transform_point(node->transform, &unused, &low);
    *height = low - *y;
    return *x >= -1.0 && *x <= app->width + 1.0 && *y + *height > 0.0 && *y < app->height;
}

/* Nothing covers that end, and its list has not scrolled it away. The selected side depends on the writing. */
static bool in_sight(KuiAppRec *app, double x, double y, double height) {
    int target = edit_target(app);
    for (double side = -1.0; side <= 1.0; side += 2.0)
        for (int seen = kui_hover_test(app, x + side, y + height * 0.5); seen >= 0; seen = app->nodes[seen].parent)
            if (seen == target) return true;
    return false;
}

static void quad_at(KuiAppRec *app, double x, double y, double w, double h, double radius) {
    const float clip[4] = {0.0f, 0.0f, (float)app->width, (float)app->height};
    KuiQuad *quad = kui_next_quad(app, clip);
    if (quad == NULL) return;
    uint32_t rgba = kui_platform_selection_color(app);
    quad->x = (float)x;
    quad->y = (float)y;
    quad->w = (float)w;
    quad->h = (float)h;
    for (int i = 0; i < 4; i++) quad->radii[i] = (float)radius;
    quad->color[0] = (float)(rgba >> 24) / 255.0f;
    quad->color[1] = (float)((rgba >> 16) & 0xFF) / 255.0f;
    quad->color[2] = (float)((rgba >> 8) & 0xFF) / 255.0f;
    quad->color[3] = 1.0f;
}

/* The handles are above everything, since their knobs reach out of a field. */
void kui_edit_draw(KuiAppRec *app) {
    for (int last = 0; last < 2; last++) {
        double x, y, height;
        if (!handle_line(app, last != 0, &x, &y, &height) || !in_sight(app, x, y, height)) continue;
        quad_at(app, x - 1.0, y, 2.0, height, 0.0);
        quad_at(app, x - KUI_HANDLE_KNOB * 0.5, last ? y + height - 2.0 : y - KUI_HANDLE_KNOB + 2.0,
                KUI_HANDLE_KNOB, KUI_HANDLE_KNOB, KUI_HANDLE_KNOB * 0.5);
    }
}

/* A finger lands. On a handle it takes that end: the press goes to the other end, and the moves that follow select
 * from there. True when a handle took it; `x` and `y` are then where the text gets the press. */
bool kui_edit_grab(KuiAppRec *app, double *x, double *y) {
    app->edit_drag = 0;
    double best = KUI_HANDLE_REACH;
    for (int last = 0; last < 2; last++) {
        double at_x, at_y, height;
        if (!handle_line(app, last != 0, &at_x, &at_y, &height) || !in_sight(app, at_x, at_y, height)) continue;
        double knob = last ? at_y + height + KUI_HANDLE_KNOB * 0.5 : at_y - KUI_HANDLE_KNOB * 0.5;
        double away = hypot(*x - at_x, *y - knob);
        if (away >= best) continue;
        best = away;
        app->edit_drag = last ? 2 : 1;
        app->edit_grab_x = *x - at_x;
        app->edit_grab_y = *y - (at_y + height * 0.5);
        app->edit_at_x = at_x;
        app->edit_at_y = at_y + height * 0.5;
    }
    if (app->edit_drag == 0) return false;
    app->edit_follows = true;
    double height = 0.0;
    handle_line(app, app->edit_drag == 1, x, y, &height);
    *y += height * 0.5;
    int index = edit_target(app), from = 0, to = 0;
    if (app->nodes[index].kind != KUI_INPUT && selected_range(app, index, &from, &to)) {
        app->text_sel_unit = 0;
        app->text_sel_anchor = app->edit_drag == 1 ? to : from;
        app->text_sel_caret = app->edit_drag == 1 ? from : to;
        app->text_sel_dragging = true;
    }
    return true;
}

/* What a field gets while a finger moves a handle. The engine moves the selection of other text by itself. */
void kui_edit_event(KuiAppRec *app, int kind, double x, double y) {
    int target = edit_target(app);
    bool field = is_field(app, target);
    app->event_kind = field ? kind : KUI_EVENT_NONE;
    app->event_node = field ? target : -1;
    app->event_msg = 0;
    app->event_activated = false;
    app->event_mods = 0;
    app->event_clicks = 1;
    app->event_pointer_id = 1;
    app->event_x = x;
    app->event_y = y;
}

/* A press on a handle selects from the other end. The end under the finger follows with the next event, so the
 * selection does not vanish until the finger moves. */
bool kui_edit_follow(KuiAppRec *app) {
    if (!app->edit_follows) return false;
    app->edit_follows = false;
    if (app->edit_drag == 0) return false;
    kui_edit_event(app, KUI_EVENT_PAN, app->edit_at_x, app->edit_at_y);
    return app->event_kind != KUI_EVENT_NONE;
}
