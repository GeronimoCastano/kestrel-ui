#include "internal.h"
#include "kui/kui_dom.h"

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#ifndef _WIN32
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#endif
#include <time.h>
#include <limits.h>
#include <string.h>
#include <time.h>

#define KUI_NATIVE_KEY_SLOTS (2 * KUI_MAX_NODES)

static KuiAppRec *g_apps[KUI_MAX_APPS];

double kui_transition_ease(int easing, const float *bezier, int steps, int jump, double t);
static bool side_transitions_running(const KuiAppRec *app);
static double ease_value(int easing, double t);
bool kui_dom_sync_focus(KuiApp app, KuiDom *dom);
static double style_prop(const KuiStyle *style, int prop);
static KuiShadowLayer *node_shadow_layer(KuiAppRec *app, KuiNodeRec *n, int k);

static KuiAppRec *app_from(KuiApp handle) {
    int slot = (int)handle - 1;
    if (handle <= 0 || slot < 0 || slot >= KUI_MAX_APPS) {
        return NULL;
    }
    return g_apps[slot];
}

KuiAppRec *kui_internal_app(KuiApp handle) {
    return app_from(handle);
}

static KuiApp app_store(KuiAppRec *app) {
    for (int i = 0; i < KUI_MAX_APPS; i++) {
        if (g_apps[i] == NULL) {
            g_apps[i] = app;
            return (KuiApp)(i + 1);
        }
    }
    return 0;
}

static KuiNode handle_of(int index) {
    if (index < 0) {
        return 0;
    }
    return ((KuiNode)1 << 32) | (KuiNode)(index + 1);
}

static int index_of(KuiAppRec *app, KuiNode handle) {
    if (app == NULL || handle <= 0) {
        return -1;
    }
    int low = (int)(handle & 0xffffffffLL);
    int index = low - 1;
    if (index < 0 || index >= app->node_count || !app->nodes[index].used) {
        return -1;
    }
    return index;
}

/* The form a node stores its key in. A key too long for the record keeps its start and ends in a hash
 * of the whole, so two long keys that begin alike stay two keys. */
const char *kui_stored_key(const char *key, char buffer[KUI_KEY_CAP]) {
    size_t length = strlen(key);
    if (length < KUI_KEY_CAP) return key;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < length; i++) hash = (hash ^ (unsigned char)key[i]) * UINT64_C(1099511628211);
    size_t kept = SDL_utf8strlcpy(buffer, key, KUI_KEY_CAP - 17);
    snprintf(buffer + kept, KUI_KEY_CAP - kept, "~%016llx", (unsigned long long)hash);
    return buffer;
}

/* The first node with a key: its index plus one, negative when later nodes repeat the key, or 0. The
 * table is filled by the first lookup after nodes are added, so a frame without lookups pays nothing
 * and a frame with many does not walk the whole tree for each. */
static int keyed_node(KuiAppRec *app, const char *key) {
    if (app->native_key_slots == NULL) {
        app->native_key_slots = calloc(KUI_NATIVE_KEY_SLOTS, sizeof(*app->native_key_slots));
        app->native_key_count = 0;
        if (app->native_key_slots == NULL) return 0;
    }
    for (;;) {
        /* Nodes not in the table yet go in first, in order. The last pass looks up the key itself. */
        int adding = app->native_key_count < app->node_count ? app->native_key_count++ : -1;
        const char *wanted = adding >= 0 ? app->nodes[adding].key : key;
        if (adding >= 0 && wanted[0] == '\0') continue;
        uint32_t hash = UINT32_C(2166136261);
        for (const unsigned char *p = (const unsigned char *)wanted; *p; p++)
            hash = (hash ^ *p) * UINT32_C(16777619);
        unsigned int slot = hash & (KUI_NATIVE_KEY_SLOTS - 1);
        while (app->native_key_slots[slot] != 0 &&
               strcmp(app->nodes[abs(app->native_key_slots[slot]) - 1].key, wanted) != 0)
            slot = (slot + 1) & (KUI_NATIVE_KEY_SLOTS - 1);
        int16_t *entry = &app->native_key_slots[slot];
        if (adding < 0) return *entry;
        *entry = *entry == 0 ? (int16_t)(adding + 1) : (int16_t)-abs(*entry);
    }
}

static bool transition_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

/* True when a computed transition list names `word` as a whole property, so "flex" does not match
 * "flex-grow". */
static bool transition_names(const char *list, const char *word) {
    size_t length = strlen(word);
    for (const char *hit = strstr(list, word); hit != NULL; hit = strstr(hit + 1, word)) {
        bool starts = hit == list || !transition_name_char(hit[-1]);
        bool ends = !transition_name_char(hit[length]);
        if (starts && ends) return true;
    }
    return false;
}

static void style_defaults(KuiStyle *style) {
    memset(style, 0, sizeof(*style));
    style->left = NAN;
    style->top = NAN;
    style->right = NAN;
    style->bottom = NAN;
    style->left_percent = NAN;
    style->top_percent = NAN;
    style->opacity = 1.0;
    style->flex_basis = -1.0;
    style->transition_fill = true;
    style->transition_opacity = true;
    style->transition_radius = true;
    style->transition_layout = true;
    style->transition_shadow = true;
    style->transition_transform = true;
    style->transition_basis = true;
    style->transform_origin_x = 0.5;
    style->transform_origin_y = 0.5;
    /* NaN is unset: a pixel origin may be negative, as an SVG pivot outside the shape is. */
    style->transform_origin_x_px = NAN;
    style->transform_origin_y_px = NAN;
    style->hover_opacity = -1.0;
    style->active_opacity = -1.0;
    style->hover_radius = -1.0;
    style->active_radius = -1.0;
    style->has_hover_opacity = false;
    style->has_active_opacity = false;
    style->has_hover_radius = false;
    style->has_active_radius = false;
    style->hover_width = -1.0;
    style->active_width = -1.0;
    style->hover_height = -1.0;
    style->active_height = -1.0;
    style->hover_padding = -1.0;
    style->active_padding = -1.0;
    style->hover_margin = -1.0;
    style->active_margin = -1.0;
    style->has_hover_width = false;
    style->has_active_width = false;
    style->has_hover_height = false;
    style->has_active_height = false;
    style->has_hover_padding = false;
    style->has_active_padding = false;
    style->has_hover_margin = false;
    style->has_active_margin = false;
    style->hover_translate_x = 0.0;
    style->active_translate_x = 0.0;
    style->hover_translate_y = 0.0;
    style->active_translate_y = 0.0;
    style->has_hover_translate_x = false;
    style->has_active_translate_x = false;
    style->has_hover_translate_y = false;
    style->has_active_translate_y = false;
    style->hover_rotate = 0.0;
    style->active_rotate = 0.0;
    style->hover_visual_scale = 1.0;
    style->active_visual_scale = 1.0;
    style->has_hover_rotate = false;
    style->has_active_rotate = false;
    style->has_hover_visual_scale = false;
    style->start_opacity = 1.0;
    style->start_visual_scale = 1.0;
    style->start_dx = 0.0;
    style->start_dy = 0.0;
    style->has_start_opacity = false;
    style->has_start_visual_scale = false;
    style->has_active_visual_scale = false;
    style->hover_flex_basis = -1.0;
    style->active_flex_basis = -1.0;
    style->has_hover_flex_basis = false;
    style->has_active_flex_basis = false;
    style->hover_min_width = -1.0;
    style->active_min_width = -1.0;
    style->hover_min_height = -1.0;
    style->active_min_height = -1.0;
    style->hover_max_width = -1.0;
    style->active_max_width = -1.0;
    style->hover_max_height = -1.0;
    style->active_max_height = -1.0;
    style->has_hover_min_width = false;
    style->has_active_min_width = false;
    style->has_hover_min_height = false;
    style->has_active_min_height = false;
    style->has_hover_max_width = false;
    style->has_active_max_width = false;
    style->has_hover_max_height = false;
    style->has_active_max_height = false;
    style->hover_shadow_color = 0;
    style->hover_scope_plus_one = 0;
    style->hover_except_plus_one = 0;
    style->focus_scope_plus_one = 0;
    style->image_brightness = 1.0;
    style->visual_scale = 1.0;
    style->scale_x = 1.0;
    style->scale_y = 1.0;
    style->hover_scale_x = 1.0;
    style->hover_scale_y = 1.0;
    style->active_scale_x = 1.0;
    style->active_scale_y = 1.0;
    style->active_scope_plus_one = 0;
    style->active_shadow_color = 0;
    style->hover_shadow_x = 0.0;
    style->active_shadow_x = 0.0;
    style->hover_shadow_y = 0.0;
    style->active_shadow_y = 0.0;
    style->hover_shadow_blur = 0.0;
    style->active_shadow_blur = 0.0;
    style->hover_shadow_spread = 0.0;
    style->active_shadow_spread = 0.0;
    style->has_hover_shadow = false;
    style->has_active_shadow = false;
    style->hover_border_color = 0;
    style->hover_text_color = 0;
    style->has_hover_border_color = false;
    style->has_hover_text_color = false;
    style->active_border_color = 0;
    style->active_text_color = 0;
    style->has_active_border_color = false;
    style->has_active_text_color = false;
    for (int i = 0; i < 4; i++) {
        style->hover_border_side_color[i] = 0;
        style->active_border_side_color[i] = 0;
        style->has_hover_border_side[i] = false;
        style->has_active_border_side[i] = false;
    }
    for (int i = 0; i < 4; i++) {
        style->hover_padding_side[i] = 0.0;
        style->active_padding_side[i] = 0.0;
        style->hover_margin_side[i] = 0.0;
        style->active_margin_side[i] = 0.0;
        style->has_hover_padding_side[i] = false;
        style->has_active_padding_side[i] = false;
        style->has_hover_margin_side[i] = false;
        style->has_active_margin_side[i] = false;
    }
    style->font_size = 16.0;
    style->font_weight = 400;
    style->line_height = 0.0;
    style->text_color = 0xE8EAF0FFu;
    style->align_content = 4;
    style->border_color = 0x00000000u;
    style->border_style = 0;
    for (int i = 0; i < 4; i++) style->border_side_style[i] = -1;
    style->fill = 0x00000000u;
    style->shadow_color = 0x00000000u;
    style->gradient_a = 0x00000000u;
    style->gradient_b = 0x00000000u;
    style->gradient_c = 0x00000000u;
    style->gradient_d = 0x00000000u;
    style->focus_fill = 0x00000000u;
    style->focus_border_color = 0x00000000u;
    style->placeholder_color = 0x00000000u;
    style->gutter_width = 0.0;
    style->gutter_fill = 0x00000000u;
    style->gutter_text = 0x00000000u;
    style->focus_radius = -1.0;
    style->focus_visible_fill = 0;
    style->focus_visible_border_color = 0;
    style->focus_visible_radius = -1.0;
    memset(style->matrix, 0, sizeof(style->matrix));
    style->shadow_first = 0;
    style->shadow_count = 0;
    style->shadow_page = 0;
    style->gradient_c_pos = 0.0;
    style->gradient_d_pos = 0.0;
    style->gradient_center_x = 0.5;
    style->gradient_center_y = 0.5;
    style->gradient_mode = 0;
    style->gradient_angle = 0.0;
    style->gradient_period = 0.0;
    style->transition_ms = 0.0;
    style->transition_delay_ms = 0.0;
    style->transition_easing = KUI_EASE_OUT;
    style->image_fit = 0;
    style->image_position_x = 0.5;
    style->image_position_y = 0.5;
    style->image_repeat = 0;
    style->image_tile_width = 0.0;
    style->image_tile_height = 0.0;
    style->image_offset_x = 0.0;
    style->image_offset_y = 0.0;
}

static void default_role(int kind, char *role) {
    switch (kind) {
    case KUI_BUTTON:
        SDL_strlcpy(role, "button", KUI_ROLE_CAP);
        break;
    case KUI_TEXT:
        SDL_strlcpy(role, "text", KUI_ROLE_CAP);
        break;
    case KUI_IMAGE:
        SDL_strlcpy(role, "image", KUI_ROLE_CAP);
        break;
    case KUI_INPUT:
        SDL_strlcpy(role, "text field", KUI_ROLE_CAP);
        break;
    case KUI_SCROLL:
        SDL_strlcpy(role, "scroll", KUI_ROLE_CAP);
        break;
    default:
        SDL_strlcpy(role, "group", KUI_ROLE_CAP);
        break;
    }
}

KuiApp kui_app_create(const char *title, int width, int height, int flags) {
    return kui_app_create_with_font(title, width, height, flags, NULL);
}

KuiApp kui_app_create_agent(const char *name) {
    return kui_app_create_with_font(name != NULL ? name : "kestrel-agent", 1, 1, KUI_APP_AGENT, NULL);
}

static void app_memory_free(KuiAppRec *app);

KuiApp kui_app_from_value(int64_t value) { return (KuiApp)value; }
KuiNode kui_node_from_value(int64_t value) { return (KuiNode)value; }
KuiDb kui_db_from_value(int64_t value) { return (KuiDb)value; }
int64_t kui_db_value(KuiDb db) { return (int64_t)db; }
int64_t kui_node_value(KuiNode node) { return (int64_t)node; }

/* Hot reload. A development build (kestrel build --hot) runs with KESTREL_HOT_WINDOW set to a file.
 * The window opens where that file says, at the size it says; when the window closes, its position
 * and size are written back to the file. Without the variable none of this runs. */
static bool hot_window_read(const char *path, int *x, int *y, int *width, int *height) {
    FILE *file = fopen(path, "r");
    if (file == NULL) return false;
    char text[256];
    size_t length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[length] = '\0';
    const char *fx = strstr(text, "\"x\":");
    const char *fy = strstr(text, "\"y\":");
    const char *fw = strstr(text, "\"width\":");
    const char *fh = strstr(text, "\"height\":");
    if (fx == NULL || fy == NULL || fw == NULL || fh == NULL) return false;
    *x = atoi(fx + 4);
    *y = atoi(fy + 4);
    *width = atoi(fw + 8);
    *height = atoi(fh + 9);
    return *width > 0 && *height > 0 && *width <= 100000 && *height <= 100000;
}

/* The window's own position and size, as SDL reports them, so a resize by the user counts and the
 * render scale (KUI_WINDOW_SCALE) does not compound from one session to the next. */
static void hot_window_write(KuiAppRec *app) {
    int x = 0, y = 0, width = 0, height = 0;
    if (!SDL_GetWindowPosition(app->window, &x, &y) || !SDL_GetWindowSize(app->window, &width, &height)) return;
    if (width <= 0 || height <= 0) return;
    FILE *file = fopen(app->hot_window_path, "w");
    if (file == NULL) return;
    fprintf(file, "{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}\n", x, y, width, height);
    fclose(file);
}

/* Ctrl+C or kill ends an app as its window's close button does, so it can save or ask first. An app
 * that waits for its next event must wake for that, and a signal handler may do almost nothing, so it
 * writes a byte to a pipe and a thread does the rest. A second signal ends the app at once. While a
 * hot build runs, the session ends without a question: the state is written and comes back. */
#if !defined(_WIN32)
static int stop_pipe[2] = {-1, -1};
static KuiApp stop_app = 0;
static bool stop_hot = false;

static void stop_signal(int signal_number) {
    (void)signal_number;
    char byte = 1;
    ssize_t written = write(stop_pipe[1], &byte, 1);
    (void)written;
}

static int stop_watch(void *data) {
    (void)data;
    char byte = 0;
    while (read(stop_pipe[0], &byte, 1) == 1) {
        if (stop_app == 0) continue;
        if (stop_hot) {
            kui_app_stop(stop_app);
            kui_wake(stop_app);
        } else {
            SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_QUIT});
        }
    }
    return 0;
}

static void stop_forget(KuiApp handle) {
    if (handle != stop_app) return;
    stop_app = 0;
    /* What the program does after its window belongs to the program. */
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
}

static void stop_install(KuiApp handle, bool hot) {
    if (stop_pipe[0] < 0) {
        if (pipe(stop_pipe) != 0) return;
        SDL_Thread *thread = SDL_CreateThread(stop_watch, "kui-stop", NULL);
        if (thread != NULL) SDL_DetachThread(thread);
    }
    stop_app = handle;
    stop_hot = hot;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop_signal;
    action.sa_flags = SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
}
#else
static void stop_install(KuiApp handle, bool hot) { (void)handle; (void)hot; }
static void stop_forget(KuiApp handle) { (void)handle; }
#endif

KuiAppRec *kui_window_first(KuiAppRec *app) {
    KuiAppRec *owner = app->owner != 0 ? app_from(app->owner) : NULL;
    return owner != NULL ? owner : app;
}

KuiAppRec *kui_window_owned(const KuiAppRec *owner, const KuiAppRec *last) {
    bool past = last == NULL;
    for (int i = 0; owner->handle != 0 && i < KUI_MAX_APPS; i++) {
        if (g_apps[i] == NULL) continue;
        if (past && g_apps[i]->owner == owner->handle) return g_apps[i];
        past = past || g_apps[i] == last;
    }
    return NULL;
}

static KuiApp create(const char *title, int width, int height, int flags, const char *font, const KuiAppRec *owner);

KuiApp kui_app_create_with_font(const char *title, int width, int height, int flags, const char *font) {
    return create(title, width, height, flags, font, NULL);
}

/* The fonts and look of its owner, for a window or a sheet. */
static void share_look(KuiAppRec *app, const KuiAppRec *owner) {
    app->plain_glyphs = owner->plain_glyphs;
    app->light_theme = owner->light_theme;
    app->light_adapt = owner->light_adapt;
    for (int i = 0; i < KUI_FONT_SLOT_COUNT; i++) {
        if (owner->loaded_fonts[i].path != NULL)
            kui_text_font_load(app, KUI_FONT_SLOT_FIRST + i, owner->loaded_fonts[i].path, owner->loaded_fonts[i].weight,
                               owner->loaded_fonts[i].italic);
    }
}

KuiApp kui_sheet_open(KuiApp owner_handle, const char *title, int width, int height) {
    KuiAppRec *owner = app_from(owner_handle);
    if (owner == NULL || owner->agent) return 0;
    KuiApp handle = create(title, width, height, KUI_APP_HEADLESS | KUI_APP_SHEET, owner->font_path, owner);
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    share_look(app, owner);
    /* Boxes snap to pixels, which on paper are a quarter of a unit. Nothing on paper moves. */
    app->render_scale = 4.0;
    app->reduced_motion = app->reduced_motion_set = true;
    return handle;
}

KuiApp kui_window_open(KuiApp owner_handle, const char *key, const char *title, int width, int height, int flags) {
    KuiAppRec *owner = app_from(owner_handle);
    if (owner == NULL || owner->agent || owner->live != NULL) return 0;
    KuiApp handle = create(title, width, height, flags & KUI_APP_RESIZABLE, owner->font_path, owner);
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    app->window_key = strdup(key != NULL ? key : "");
    app->close_guarded = true;
    /* A title bar of the system's own, which names the window. */
    app->titlebar_style = KUI_TITLEBAR_STANDARD;
    kui_app_set_chrome(handle, true, owner->bar_color, owner->bar_text_color);
    share_look(app, owner);
    return handle;
}

KuiApp kui_event_window(KuiApp owner) {
    KuiAppRec *app = app_from(owner);
    return app == NULL ? 0 : app->event_window != 0 && app_from(app->event_window) != NULL ? app->event_window : owner;
}

KuiApp kui_window_named(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL) return 0;
    if (app->owner != 0) app = app_from(app->owner);
    if (key[0] == '\0') return app->handle;
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w))
        if (w->window_key != NULL && strcmp(w->window_key, key) == 0) return w->handle;
    return 0;
}

void kui_window_title(KuiApp handle, const char *title) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL && app->window != NULL && title != NULL) SDL_SetWindowTitle(app->window, title);
}

/* The KUI_ variables that place, size, script or record a run are about the app's first window. */
static const char *first_window(const KuiAppRec *owner, const char *name) { return owner == NULL ? getenv(name) : NULL; }

static KuiApp create(const char *title, int width, int height, int flags, const char *font, const KuiAppRec *owner) {
    if (width <= 0 || height <= 0) {
        return 0;
    }
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (app == NULL) {
        return 0;
    }
    app->shadow_layer_alpha = 1.0;
    /* Records grow by doubling in kui_node: a small window keeps a small table. */
    app->node_capacity = 32;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app->nodes == NULL) {
        free(app);
        return 0;
    }
    app->width = width;
    if (font != NULL) SDL_strlcpy(app->font_path, font, sizeof(app->font_path));
    const char *font_override = getenv("KUI_FONT");
    if (font_override != NULL && font_override[0] != '\0') {
        SDL_strlcpy(app->font_path, font_override, sizeof(app->font_path));
    }
    app->height = height;
    app->owner = owner != NULL ? owner->handle : 0;
    const char *window_width = first_window(owner, "KUI_WINDOW_WIDTH");
    const char *window_height = first_window(owner, "KUI_WINDOW_HEIGHT");
    if (window_width != NULL && atoi(window_width) > 0) app->width = atoi(window_width);
    if (window_height != NULL && atoi(window_height) > 0) app->height = atoi(window_height);
    const char *window_scale = getenv("KUI_WINDOW_SCALE");
    if (window_scale != NULL) {
        double parsed = atof(window_scale);
        if (parsed >= 1.0 && parsed <= 4.0) {
            app->width = (int)SDL_lround((double)app->width * parsed);
            app->height = (int)SDL_lround((double)app->height * parsed);
        }
    }
    const char *target_hz = getenv("KUI_TARGET_HZ");
    if (target_hz != NULL && atoi(target_hz) > 0) app->target_hz = atoi(target_hz);
    const char *fullscreen = first_window(owner, "KUI_FULLSCREEN");
    if (fullscreen != NULL && atoi(fullscreen) != 0) flags |= KUI_APP_FULLSCREEN;
    app->focused = -1;
    app->focus_keyboard = false;
    app->hovered = -1;
    app->hovered_link = false;
    app->text_sel_node = -1;
    app->press_node = -1;
    app->post_lock = SDL_CreateMutex();
    app->scale = 1.0;
    const char *reduced = getenv("KUI_REDUCED_MOTION");
    app->reduced_motion = reduced != NULL && atoi(reduced) != 0;
    app->reduced_motion_set = reduced != NULL;
    app->render_scale = 1.0;
    const char *render_scale = getenv("KUI_SCALE");
    if (render_scale != NULL) {
        double parsed = atof(render_scale);
        if (parsed >= 1.0 && parsed <= 4.0) {
            app->render_scale = parsed;
        }
    }
    app->running = true;
    app->headless = (flags & KUI_APP_HEADLESS) != 0 || (owner != NULL && owner->headless);
#if defined(SDL_PLATFORM_IOS)
    app->finger_bounces = true;
    app->finger_edge_back = true;
#endif
    /* KUI_BOUNCE=1 tries the lists of iOS, which a finger pulls past their edges, in the same way. */
    const char *bounce = getenv("KUI_BOUNCE");
    if (bounce != NULL) app->finger_bounces = atoi(bounce) != 0;
    /* KUI_EDGE_BACK=1 tries the swipe back of iOS on a computer with a touch screen or a script. */
    const char *edge_back = getenv("KUI_EDGE_BACK");
    if (edge_back != NULL) app->finger_edge_back = atoi(edge_back) != 0;
    app->agent = (flags & KUI_APP_AGENT) != 0;
    const char *light = getenv("KUI_LIGHT");
    app->light_theme = light != NULL && strcmp(light, "0") != 0;
    app->light_adapt = true;
    const char *headless = getenv("KUI_HEADLESS");
    if (headless != NULL && headless[0] != '\0' && strcmp(headless, "0") != 0) {
        app->headless = true;
    }
    const char *live = first_window(owner, "KUI_LIVE");
    if (app->headless && live != NULL && atoi(live) > 0 && !kui_live_open(app, atoi(live))) {
        SDL_DestroyMutex(app->post_lock);
        app_memory_free(app);
        free(app);
        return 0;
    }
    kui_reduced_motion_refresh(app);
    const char *hot_window = first_window(owner, "KESTREL_HOT_WINDOW");
    if (hot_window != NULL && hot_window[0] != '\0' && !app->agent) {
        SDL_strlcpy(app->hot_window_path, hot_window, sizeof(app->hot_window_path));
        int hot_width = 0, hot_height = 0;
        /* A headless run has no place to restore. It still stops on a signal, so tests can check that. */
        if (!app->headless && hot_window_read(hot_window, &app->hot_x, &app->hot_y, &hot_width, &hot_height)) {
            app->hot_place = true;
            app->width = hot_width;
            app->height = hot_height;
        }
    }
    double phase_start = (double)SDL_GetTicksNS() / 1e6;
    if ((flags & KUI_APP_SHEET) != 0 && !kui_pdf_begin(app, owner, title)) app->running = false;
    if (!app->running || !kui_platform_open(app, title, app->width, app->height, flags)) {
        kui_pdf_free(app);
        kui_live_close(app);
        kui_platform_close(app);
        SDL_DestroyMutex(app->post_lock);
        app_memory_free(app);
        free(app);
        return 0;
    }
    if (app->hot_place) {
        /* The saved place applies only while a display still holds the window. */
        SDL_Rect frame = {app->hot_x, app->hot_y, app->width, app->height};
        if (SDL_GetDisplayForRect(&frame) != 0) SDL_SetWindowPosition(app->window, app->hot_x, app->hot_y);
    }
    if (getenv("KUI_START_TRACE") != NULL)
        fprintf(stderr, "start: platform %.1f ms\n", (double)SDL_GetTicksNS() / 1e6 - phase_start);
    phase_start = (double)SDL_GetTicksNS() / 1e6;
    if (!app->agent && !kui_text_init(app)) {
        SDL_Log("kui: no usable text font (bundled assets/fonts/InterVariable.ttf or a system sans)");
        kui_text_shutdown(app);
        kui_live_close(app);
        kui_platform_close(app);
        SDL_DestroyMutex(app->post_lock);
        app_memory_free(app);
        free(app);
        return 0;
    }
    if (getenv("KUI_START_TRACE") != NULL) {
        if (app->agent) fprintf(stderr, "start:   fonts skipped (agent)\n");
        else fprintf(stderr, "start: text %.1f ms\n", (double)SDL_GetTicksNS() / 1e6 - phase_start);
    }
    app->headless_frames = app->live != NULL || owner != NULL ? 0 : 1;
    const char *frames = first_window(owner, "KUI_FRAMES");
    if (frames != NULL) {
        int parsed = atoi(frames);
        if (parsed > 0) app->headless_frames = parsed;
        else fprintf(stderr, "kui: KUI_FRAMES needs a number of frames above 0, not \"%s\"\n", frames);
    }
    if (app->headless) {
        const char *pointer = first_window(owner, "KUI_POINTER");
        if (pointer != NULL) {
            double px = 0.0, py = 0.0;
            if (sscanf(pointer, "%lf,%lf", &px, &py) == 2) {
                app->pointer_x = px;
                app->pointer_y = py;
                app->pointer_present = true;
                const char *pointer_delay = getenv("KUI_POINTER_DELAY");
                if (pointer_delay != NULL && atoi(pointer_delay) > 0) {
                    app->pointer_delay_frames = atoi(pointer_delay);
                    app->pointer_present = false;
                }
            }
        }
    }
    const char *script = first_window(owner, "KUI_SCRIPT");
    if (script != NULL && script[0] != '\0') {
        kui_script_load(app, script);
        if (app->script_count > 0 && getenv("KUI_FRAMES") == NULL) {
            app->headless_frames = 2;
        }
    }
    KuiApp handle = app_store(app);
    app->handle = handle;
    if (handle == 0) {
        kui_live_close(app);
        kui_platform_close(app);
        kui_text_shutdown(app);
        SDL_DestroyMutex(app->post_lock);
        app_memory_free(app);
        free(app);
        return 0;
    }
    if (owner != NULL) return handle;
    bool hot = app->hot_window_path[0] != '\0';
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    if (hot) stop_install(handle, true);
#else
    if (hot || !app->headless) stop_install(handle, hot);
#endif
    return handle;
}

static double ease_value(int easing, double t) {
    /* Keyframe motion uses the transition curves: linear, the CSS named curves
     * and the legacy shapes, all evaluated by kui_transition_ease. */
    return kui_transition_ease(easing, NULL, 0, 0, t);
}

/* A node index's state before any frame touched it: fully opaque, with no opacity target yet. */
static void node_state_defaults(KuiNodeState *state) {
    memset(state, 0, sizeof(*state));
    state->opacity_target = -1.0;
    state->opacity_value = 1.0;
    state->opacity_anim_ms = -1.0;
    state->svg_dash_anim_ms = -1.0;
}

KuiNodeState *kui_node_state_grow(KuiAppRec *app, int index) {
    static KuiNodeState scratch;
    if (index < 0) {
        node_state_defaults(&scratch);
        return &scratch;
    }
    if (index < app->node_state_capacity) return &app->node_state[index];
    int capacity = app->node_state_capacity > 0 ? app->node_state_capacity : 32;
    while (capacity <= index) capacity *= 2;
    KuiNodeState *grown = realloc(app->node_state, (size_t)capacity * sizeof(*grown));
    if (grown == NULL) {
        node_state_defaults(&scratch);
        return &scratch;
    }
    for (int i = app->node_state_capacity; i < capacity; i++) node_state_defaults(&grown[i]);
    app->node_state = grown;
    app->node_state_capacity = capacity;
    return &app->node_state[index];
}

KuiBoxTransition *kui_node_box(KuiAppRec *app, int index) {
    KuiNodeState *state = kui_node_state(app, index);
    if (state->box_transition == NULL && index >= 0 && index < app->node_state_capacity)
        state->box_transition = calloc(KUI_BOX_TRANSITION_SLOTS, sizeof(KuiBoxTransition));
    return state->box_transition;
}

bool kui_node_box_active(const KuiAppRec *app, int index) {
    if (index < 0 || index >= app->node_state_capacity) return false;
    const KuiBoxTransition *slots = app->node_state[index].box_transition;
    if (slots == NULL) return false;
    for (int slot = 0; slot < KUI_BOX_TRANSITION_SLOTS; slot++)
        if (slots[slot].active) return true;
    return false;
}

void kui_node_box_release(KuiAppRec *app, int index) {
    if (index < 0 || index >= app->node_state_capacity) return;
    KuiNodeState *state = &app->node_state[index];
    free(state->box_transition);
    state->box_transition = NULL;
    state->entered = false;
}

/* The texts of one frame's nodes, in blocks that never move. The next frame starts over in one block that
 * holds what this one used. */
struct KuiTextStore {
    KuiTextStore *next;
    size_t size;
    size_t used;
    char bytes[];
};
#define KUI_TEXT_STORE_FIRST ((size_t)4096)

/* Room for `length` bytes and a NUL, holding `text` when there is one. */
static char *node_text_store(KuiAppRec *app, const char *text, size_t length) {
    KuiTextStore *store = app->node_texts;
    if (store == NULL || store->size - store->used <= length) {
        size_t size = store != NULL ? store->size : KUI_TEXT_STORE_FIRST;
        if (size <= length) size = length + 1;
        KuiTextStore *added = malloc(sizeof(*added) + size);
        if (added == NULL) return NULL;
        *added = (KuiTextStore){.next = store, .size = size};
        app->node_texts = store = added;
    }
    char *out = store->bytes + store->used;
    if (text != NULL) memcpy(out, text, length);
    out[length] = '\0';
    store->used += length + 1;
    return out;
}

static void node_texts_free(KuiAppRec *app) {
    while (app->node_texts != NULL) {
        KuiTextStore *next = app->node_texts->next;
        free(app->node_texts);
        app->node_texts = next;
    }
}

static void node_texts_reset(KuiAppRec *app) {
    KuiTextStore *store = app->node_texts;
    if (store == NULL) return;
    size_t used = 0;
    for (const KuiTextStore *each = store; each != NULL; each = each->next) used += each->used;
    size_t size = KUI_TEXT_STORE_FIRST;
    while (size < used) size += size / 2;
    if (store->next == NULL && store->size <= size * 4) {
        store->used = 0;
        return;
    }
    node_texts_free(app);
    store = malloc(sizeof(*store) + size);
    if (store == NULL) return;
    *store = (KuiTextStore){.size = size};
    app->node_texts = store;
}

static void app_memory_free(KuiAppRec *app) {
    free(app->nodes);
    app->nodes = NULL;
    node_texts_free(app);
    free(app->event_text);
    app->event_text = NULL;
    app->event_text_len = 0;
    app->event_text_size = 0;
    free(app->clipboard);
    app->clipboard = NULL;
    app->clipboard_len = 0;
    free(app->text_sel_copied);
    app->text_sel_copied = NULL;
}

size_t kui_app_footprint(const KuiAppRec *app) {
    if (app == NULL) return 0;
    size_t bytes = sizeof(*app);
    bytes += (size_t)app->node_capacity * sizeof(KuiNodeRec);
    bytes += (size_t)app->node_state_capacity * sizeof(KuiNodeState);
    for (int i = 0; i < app->node_state_capacity; i++)
        if (app->node_state[i].box_transition != NULL)
            bytes += KUI_BOX_TRANSITION_SLOTS * sizeof(KuiBoxTransition);
    bytes += (size_t)app->anim_capacity * sizeof(KuiAnim);
    for (int i = 0; i < app->anim_capacity; i++)
        bytes += (size_t)app->anims[i].stop_capacity * (2 * sizeof(double) + sizeof(KuiSegmentEase) + sizeof(uint32_t));
    bytes += (size_t)app->side_capacity * sizeof(*app->side_tr);
    bytes += (size_t)app->space3d_capacity * sizeof(*app->space3d);
    bytes += (size_t)app->text_span_arena_capacity * sizeof(KuiTextSpan);
    bytes += (size_t)app->shadow_arena_capacity * sizeof(KuiShadowLayer);
    bytes += (size_t)app->pending_scope_capacity * sizeof(KuiPendingScope);
    bytes += (size_t)app->path_capacity * sizeof(KuiPathLine);
    bytes += (size_t)app->shape_data_capacity * sizeof(float);
    bytes += (size_t)app->dom_binding_capacity * sizeof(KuiDomTextBinding);
    bytes += (size_t)app->dom_style_binding_capacity * sizeof(KuiDomStyleBinding);
    bytes += (size_t)app->measure_capacity * (sizeof(KuiMeasureCache) + sizeof(uint64_t));
    for (int i = 0; i < app->measure_capacity; i++) bytes += app->measure_cache[i].text_capacity;
    bytes += (size_t)app->paragraph_buckets * sizeof(*app->paragraphs) + app->paragraph_bytes;
    bytes += (size_t)app->text_emit_capacity * sizeof(KuiTextEmitCache);
    for (const KuiTextStore *store = app->node_texts; store != NULL; store = store->next)
        bytes += sizeof(*store) + store->size;
    return bytes;
}

/* Grows a table of `size`-byte records to hold at least `need`, doubling from `first` and never
 * past `limit`. Returns false, leaving the table as it was, when it cannot. */
static bool grow_table(void **table, int *capacity, int need, int first, int limit, size_t size) {
    if (need <= *capacity) return true;
    if (need > limit) return false;
    int next = *capacity > 0 ? *capacity : first;
    while (next < need) next *= 2;
    if (next > limit) next = limit;
    void *grown = realloc(*table, (size_t)next * size);
    if (grown == NULL) return false;
    *table = grown;
    *capacity = next;
    return true;
}

/* A free animation slot, growing the store when every slot is taken. Slots past anim_count are
 * free, so a scan never walks more than the animations an app actually runs. */
static KuiAnim *anim_free_slot(KuiAppRec *app) {
    for (int i = 0; i < app->anim_count; i++) {
        if (!app->anims[i].active && !app->anims[i].held_identity) return &app->anims[i];
    }
    if (app->anim_count == app->anim_capacity) {
        int capacity = app->anim_capacity > 0 ? app->anim_capacity * 2 : 16;
        KuiAnim *grown = realloc(app->anims, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return NULL;
        /* New slots start empty, so a stop block is only ever one the slot allocated. */
        memset(grown + app->anim_capacity, 0, (size_t)(capacity - app->anim_capacity) * sizeof(*grown));
        app->anims = grown;
        app->anim_capacity = capacity;
    }
    return &app->anims[app->anim_count++];
}

/* A cleared slot with room for `count` stops. The slot keeps its stop block between animations and
 * grows it only for a longer track. */
static KuiAnim *anim_slot_for(KuiAppRec *app, int count) {
    KuiAnim *anim = anim_free_slot(app);
    if (anim == NULL) return NULL;
    void *block = anim->stop_block;
    int capacity = anim->stop_capacity;
    if (count > capacity) {
        size_t each = 2 * sizeof(double) + sizeof(KuiSegmentEase) + sizeof(uint32_t);
        void *grown = realloc(block, (size_t)count * each);
        if (grown == NULL) {
            /* Leave the slot free with its old block, so nothing leaks. */
            anim->active = false;
            anim->held_identity = 0;
            return NULL;
        }
        block = grown;
        capacity = count;
    }
    memset(anim, 0, sizeof(*anim));
    anim->stop_block = block;
    anim->stop_capacity = capacity;
    if (block != NULL) {
        unsigned char *at = block;
        anim->stops = (double *)at;
        anim->offsets = (double *)(at + (size_t)capacity * sizeof(double));
        anim->segments = (KuiSegmentEase *)(at + (size_t)capacity * 2 * sizeof(double));
        anim->color_stops = (uint32_t *)(at + (size_t)capacity * (2 * sizeof(double) + sizeof(KuiSegmentEase)));
    }
    return anim;
}

static void anim_release(KuiAppRec *app) {
    for (int i = 0; i < app->anim_capacity; i++) free(app->anims[i].stop_block);
    free(app->anims);
    app->anims = NULL;
    app->anim_capacity = 0;
    app->anim_count = 0;
}

/* Drops finished slots from the end, so scans shrink when animations stop. */
static void anim_trim(KuiAppRec *app) {
    while (app->anim_count > 0 && !app->anims[app->anim_count - 1].active &&
           !app->anims[app->anim_count - 1].held_identity) {
        app->anim_count--;
    }
    /* Keep a small pool warm, but release large one-shot bursts once idle. */
    if (app->anim_count == 0 && app->anim_capacity > 64) anim_release(app);
}

static double style_prop(const KuiStyle *style, int prop) {
    switch (prop) {
    case KUI_PROP_WIDTH: return style->width;
    case KUI_PROP_WIDTH_PERCENT: return style->has_width_percent ? style->width_percent : -1.0;
    case KUI_PROP_HEIGHT: return style->height;
    case KUI_PROP_HEIGHT_PERCENT: return style->has_height_percent ? style->height_percent : -1.0;
    case KUI_PROP_MIN_WIDTH: return style->min_width;
    case KUI_PROP_MIN_WIDTH_PERCENT: return style->has_min_width_percent ? style->min_width_percent : -1.0;
    case KUI_PROP_MIN_HEIGHT: return style->min_height;
    case KUI_PROP_MIN_HEIGHT_PERCENT: return style->has_min_height_percent ? style->min_height_percent : -1.0;
    case KUI_PROP_MAX_WIDTH: return style->max_width;
    case KUI_PROP_MAX_WIDTH_PERCENT: return style->has_max_width_percent ? style->max_width_percent : -1.0;
    case KUI_PROP_MAX_HEIGHT: return style->max_height;
    case KUI_PROP_MAX_HEIGHT_PERCENT: return style->has_max_height_percent ? style->max_height_percent : -1.0;
    case KUI_PROP_OPACITY: return style->opacity;
    case KUI_PROP_PAINT_SHIFT_X: return style->paint_shift_x;
    case KUI_PROP_PAINT_SHIFT_Y: return style->paint_shift_y;
    case KUI_PROP_SKEW_X: return style->skew_x;
    case KUI_PROP_HOVER_OPACITY: return style->hover_opacity;
    case KUI_PROP_ACTIVE_OPACITY: return style->active_opacity;
    case KUI_PROP_HOVER_RADIUS: return style->hover_radius;
    case KUI_PROP_ACTIVE_RADIUS: return style->active_radius;
    case KUI_PROP_HOVER_WIDTH_PERCENT: return style->hover_width_percent;
    case KUI_PROP_HOVER_WIDTH: return style->hover_width;
    case KUI_PROP_HOVER_LETTER_SPACING: return style->hover_letter_spacing;
    case KUI_PROP_ACTIVE_WIDTH: return style->active_width;
    case KUI_PROP_HOVER_HEIGHT: return style->hover_height;
    case KUI_PROP_ACTIVE_HEIGHT: return style->active_height;
    case KUI_PROP_HOVER_PADDING: return style->hover_padding;
    case KUI_PROP_ACTIVE_PADDING: return style->active_padding;
    case KUI_PROP_HOVER_MARGIN: return style->hover_margin;
    case KUI_PROP_ACTIVE_MARGIN: return style->active_margin;
    case KUI_PROP_FONT_FAMILY: return style->font_family;
    case KUI_PROP_HOVER_SHADOW_COLOR: return style->hover_shadow_color;
    case KUI_PROP_ACTIVE_SHADOW_COLOR: return style->active_shadow_color;
    case KUI_PROP_HOVER_SHADOW_X: return style->hover_shadow_x;
    case KUI_PROP_ACTIVE_SHADOW_X: return style->active_shadow_x;
    case KUI_PROP_HOVER_SHADOW_Y: return style->hover_shadow_y;
    case KUI_PROP_ACTIVE_SHADOW_Y: return style->active_shadow_y;
    case KUI_PROP_HOVER_SHADOW_BLUR: return style->hover_shadow_blur;
    case KUI_PROP_ACTIVE_SHADOW_BLUR: return style->active_shadow_blur;
    case KUI_PROP_HOVER_SHADOW_SPREAD: return style->hover_shadow_spread;
    case KUI_PROP_ACTIVE_SHADOW_SPREAD: return style->active_shadow_spread;
    case KUI_PROP_HOVER_MIN_WIDTH: return style->hover_min_width;
    case KUI_PROP_ACTIVE_MIN_WIDTH: return style->active_min_width;
    case KUI_PROP_HOVER_MIN_HEIGHT: return style->hover_min_height;
    case KUI_PROP_ACTIVE_MIN_HEIGHT: return style->active_min_height;
    case KUI_PROP_HOVER_MAX_WIDTH: return style->hover_max_width;
    case KUI_PROP_ACTIVE_MAX_WIDTH: return style->active_max_width;
    case KUI_PROP_HOVER_MAX_HEIGHT: return style->hover_max_height;
    case KUI_PROP_ACTIVE_MAX_HEIGHT: return style->active_max_height;
    case KUI_PROP_HOVER_PADDING_LEFT: return style->hover_padding_side[0];
    case KUI_PROP_HOVER_PADDING_TOP: return style->hover_padding_side[1];
    case KUI_PROP_HOVER_PADDING_RIGHT: return style->hover_padding_side[2];
    case KUI_PROP_HOVER_PADDING_BOTTOM: return style->hover_padding_side[3];
    case KUI_PROP_ACTIVE_PADDING_LEFT: return style->active_padding_side[0];
    case KUI_PROP_ACTIVE_PADDING_TOP: return style->active_padding_side[1];
    case KUI_PROP_ACTIVE_PADDING_RIGHT: return style->active_padding_side[2];
    case KUI_PROP_ACTIVE_PADDING_BOTTOM: return style->active_padding_side[3];
    case KUI_PROP_HOVER_MARGIN_LEFT: return style->hover_margin_side[0];
    case KUI_PROP_HOVER_MARGIN_TOP: return style->hover_margin_side[1];
    case KUI_PROP_HOVER_MARGIN_RIGHT: return style->hover_margin_side[2];
    case KUI_PROP_HOVER_MARGIN_BOTTOM: return style->hover_margin_side[3];
    case KUI_PROP_ACTIVE_MARGIN_LEFT: return style->active_margin_side[0];
    case KUI_PROP_ACTIVE_MARGIN_TOP: return style->active_margin_side[1];
    case KUI_PROP_ACTIVE_MARGIN_RIGHT: return style->active_margin_side[2];
    case KUI_PROP_ACTIVE_MARGIN_BOTTOM: return style->active_margin_side[3];
    case KUI_PROP_HOVER_TRANSLATE_X: return style->hover_translate_x;
    case KUI_PROP_ACTIVE_TRANSLATE_X: return style->active_translate_x;
    case KUI_PROP_HOVER_TRANSLATE_Y: return style->hover_translate_y;
    case KUI_PROP_ACTIVE_TRANSLATE_Y: return style->active_translate_y;
    case KUI_PROP_HOVER_ROTATE: return style->hover_rotate;
    case KUI_PROP_FOCUS_ROTATE: return style->focus_rotate;
    case KUI_PROP_FOCUS_TRANSLATE_X: return style->focus_translate_x;
    case KUI_PROP_FOCUS_TRANSLATE_Y: return style->focus_translate_y;
    case KUI_PROP_FOCUS_SCALE: return style->focus_scale;
    case KUI_PROP_FOCUS_MS: return style->focus_ms;
    case KUI_PROP_FOCUS_EASING: return (double)style->focus_easing;
    case KUI_PROP_ACTIVE_ROTATE: return style->active_rotate;
    case KUI_PROP_HOVER_SCALE: return style->hover_visual_scale > 0.0 ? style->hover_visual_scale : 1.0;
    case KUI_PROP_ACTIVE_SCALE: return style->active_visual_scale > 0.0 ? style->active_visual_scale : 1.0;
    case KUI_PROP_HOVER_FLEX_BASIS: return style->hover_flex_basis;
    case KUI_PROP_ACTIVE_FLEX_BASIS: return style->active_flex_basis;
    case KUI_PROP_GAP: return style->gap;
    case KUI_PROP_FLEX_GROW: return style->flex_grow;
    case KUI_PROP_FLEX_SHRINK: return style->flex_shrink;
    case KUI_PROP_FLEX_BASIS: return style->flex_basis;
    case KUI_PROP_PADDING_LEFT: return style->padding[0];
    case KUI_PROP_PADDING_TOP: return style->padding[1];
    case KUI_PROP_PADDING_RIGHT: return style->padding[2];
    case KUI_PROP_PADDING_BOTTOM: return style->padding[3];
    case KUI_PROP_MARGIN_LEFT: return style->margin[0];
    case KUI_PROP_MARGIN_TOP: return style->margin[1];
    case KUI_PROP_MARGIN_RIGHT: return style->margin[2];
    case KUI_PROP_MARGIN_BOTTOM: return style->margin[3];
    case KUI_PROP_LEFT: return style->left;
    case KUI_PROP_TOP: return style->top;
    case KUI_PROP_SCALE: return style->visual_scale;
    case KUI_PROP_SVG_DASH_PHASE: return style->svg_dash_phase;
    case KUI_PROP_SVG_DASH_OFFSET: return style->svg_dash[4];
    case KUI_PROP_IMAGE_BRIGHTNESS: return style->image_brightness;
    case KUI_PROP_SCALE_X: return style->scale_x;
    case KUI_PROP_SCALE_Y: return style->scale_y;
    case KUI_PROP_HOVER_SCALE_X: return style->hover_scale_x;
    case KUI_PROP_HOVER_SCALE_Y: return style->hover_scale_y;
    case KUI_PROP_CURSOR: return style->cursor;
    case KUI_PROP_ACTIVE_CURSOR: return style->active_cursor;
    case KUI_PROP_DRAG_CURSOR: return style->drag_cursor;
    case KUI_PROP_ACTIVE_SCALE_X: return style->active_scale_x;
    case KUI_PROP_ACTIVE_SCALE_Y: return style->active_scale_y;
    case KUI_PROP_ROTATE: return style->rotate;
    case KUI_PROP_ROTATE_Y: return style->rotate_y;
    case KUI_PROP_TEXT_PAINT_X: return style->text_paint_x;
    case KUI_PROP_ROTATE_X: return style->rotate_x;
    case KUI_PROP_TRANSLATE_Z: return style->translate_z;
    case KUI_PROP_TRANSLATE_X: return style->translate_x;
    case KUI_PROP_TRANSLATE_Y: return style->translate_y;
    case KUI_PROP_RIGHT: return style->right;
    case KUI_PROP_BOTTOM: return style->bottom;
    case KUI_PROP_LEFT_PERCENT: return style->left_percent;
    case KUI_PROP_TOP_PERCENT: return style->top_percent;
    case KUI_PROP_TRANSLATE_X_PERCENT: return style->translate_x_percent;
    case KUI_PROP_TRANSLATE_Y_PERCENT: return style->translate_y_percent;
    case KUI_PROP_BLOCK_FLOW: return style->block_flow ? 1.0 : 0.0;
    case KUI_PROP_STRUT_SIZE: return style->strut_size;
    case KUI_PROP_STRUT_LINE_HEIGHT: return style->strut_line_height;
    case KUI_PROP_SCROLL_X: return style->scroll_x;
    case KUI_PROP_SCROLL_Y: return style->scroll_y;
    case KUI_PROP_FONT_SIZE: return style->font_size;
    case KUI_PROP_LINE_HEIGHT: return style->line_height;
    case KUI_PROP_TABULAR_NUMS: return style->tabular_nums;
    case KUI_PROP_LETTER_SPACING: return style->letter_spacing;
    case KUI_PROP_SHADOW_Y: return style->shadow_y;
    case KUI_PROP_SHADOW_X: return style->shadow_x;
    case KUI_PROP_SHADOW_SPREAD: return style->shadow_spread;
    case KUI_PROP_SHADOW_BLUR: return style->shadow_blur;
    case KUI_PROP_TRANSITION_MS: return style->transition_ms;
    case KUI_PROP_HOVER_TRANSITION_DELAY_MS: return style->hover_transition_delay_ms;
    case KUI_PROP_TRANSITION_FILL_MS: return style->fill_transition_ms;
    case KUI_PROP_TRANSITION_DELAY_MS: return style->transition_delay_ms;
    case KUI_PROP_TRANSITION_EASING: return style->transition_easing;
    case KUI_PROP_CLIP_INSET_TOP: return style->clip_inset[0];
    case KUI_PROP_CLIP_INSET_RIGHT: return style->clip_inset[1];
    case KUI_PROP_CLIP_INSET_BOTTOM: return style->clip_inset[2];
    case KUI_PROP_CLIP_INSET_LEFT: return style->clip_inset[3];
    case KUI_PROP_CLIP_CIRCLE_X: return style->clip_circle[0];
    case KUI_PROP_CLIP_CIRCLE_Y: return style->clip_circle[1];
    case KUI_PROP_CLIP_CIRCLE_RADIUS: return style->clip_circle[2];
    case KUI_PROP_BORDER_LEFT_COLOR: return style->border_side_color[0];
    case KUI_PROP_BORDER_TOP_COLOR: return style->border_side_color[1];
    case KUI_PROP_BORDER_RIGHT_COLOR: return style->border_side_color[2];
    case KUI_PROP_BORDER_BOTTOM_COLOR: return style->border_side_color[3];
    default: return 0.0;
    }
}

void kui_node_animate_eased(KuiApp handle, KuiNode node_handle, int prop, double from, double to,
                            double duration_ms, int repeat, int easing) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || duration_ms <= 0.0) {
        return;
    }
    KuiAnim *anim = anim_slot_for(app, 0);
    if (anim == NULL) return;
    anim->active = true;
    anim->node = index;
    anim->prop = prop;
    anim->from = from;
    anim->to = to;
    anim->start = app->time_ms;
    anim->duration = duration_ms;
    anim->repeat = repeat;
    anim->easing = easing;
}

void kui_node_animate(KuiApp handle, KuiNode node_handle, int prop, double from, double to,
                      double duration_ms, int repeat) {
    kui_node_animate_eased(handle, node_handle, prop, from, to, duration_ms, repeat, KUI_EASE_OUT);
}

static double anim_progress(const KuiAnim *anim, double now, bool *finished) {
    double t = (now - anim->start) / anim->duration;
    *finished = false;
    if (t >= 1.0) {
        if (anim->repeat == KUI_ANIM_LOOP) {
            t = fmod(t, 1.0);
        } else if (anim->repeat == KUI_ANIM_PINGPONG) {
            double cycle = fmod(t, 2.0);
            t = cycle <= 1.0 ? cycle : 2.0 - cycle;
        } else {
            t = 1.0;
            *finished = true;
        }
    }
    if (t < 0.0) t = 0.0;
    return ease_value(anim->easing, t);
}

static uint32_t color_lerp(uint32_t a, uint32_t b, double t) {
    double aa = (double)(a & 0xFFu), ba = (double)(b & 0xFFu);
    double out_a = aa + (ba - aa) * t;
    if (out_a <= 0.001) return 0;
    double channels[3];
    for (int i = 0; i < 3; i++) {
        int shift = 24 - i * 8;
        double ca = (double)((a >> shift) & 0xFFu) * aa;
        double cb = (double)((b >> shift) & 0xFFu) * ba;
        channels[i] = (ca + (cb - ca) * t) / out_a;
    }
    return ((uint32_t)llround(channels[0]) << 24) | ((uint32_t)llround(channels[1]) << 16) |
           ((uint32_t)llround(channels[2]) << 8) | (uint32_t)llround(out_a);
}

static bool anim_color_at(const KuiAnim *anim, double now, uint32_t *color, bool *finished) {
    double eased = anim_progress(anim, now, finished);
    double position = eased * (double)(anim->stop_count - 1);
    int segment = (int)floor(position);
    if (segment >= anim->stop_count - 1) segment = anim->stop_count - 2;
    if (segment < 0) segment = 0;
    *color = color_lerp(anim->color_stops[segment], anim->color_stops[segment + 1],
                        position - (double)segment);
    return true;
}

static bool anim_value_at(const KuiAnim *anim, double now, double *value, bool *finished) {
    double eased = anim_progress(anim, now, finished);
    if (anim->stop_count >= 2) {
        double position = eased * (double)(anim->stop_count - 1);
        int segment = (int)floor(position);
        if (segment >= anim->stop_count - 1) segment = anim->stop_count - 2;
        double local = position - (double)segment;
        *value = anim->stops[segment] + (anim->stops[segment + 1] - anim->stops[segment]) * local;
    } else {
        *value = anim->from + (anim->to - anim->from) * eased;
    }
    return true;
}

bool kui_node_animating(KuiApp handle, KuiNode node_handle, int prop) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0) return false;
    for (int i = 0; i < app->anim_count; i++) {
        if (app->anims[i].active && app->anims[i].node == index && app->anims[i].prop == prop) {
            return true;
        }
    }
    return false;
}

void kui_node_transition(KuiApp handle, KuiNode node_handle, int prop, double to,
                         double duration_ms, int easing) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || duration_ms <= 0.0) return;
    double from = style_prop(&app->nodes[index].style, prop);
    double current = from;
    for (int i = 0; i < app->anim_count; i++) {
        KuiAnim *anim = &app->anims[i];
        if (anim->active && anim->node == index && anim->prop == prop) {
            double value = from;
            bool finished = false;
            anim_value_at(anim, app->time_ms, &value, &finished);
            current = value;
            anim->active = false;
        }
    }
    kui_node_animate_eased(handle, node_handle, prop, current, to, duration_ms, KUI_ANIM_ONCE, easing);
}

void kui_node_keyframes(KuiApp handle, KuiNode node_handle, int prop, const double *values,
                        int count, double duration_ms, int repeat, int easing) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || values == NULL || count < 2 || duration_ms <= 0.0) return;
    KuiAnim *anim = anim_slot_for(app, count);
    if (anim == NULL) return;
    anim->active = true;
    anim->node = index;
    anim->prop = prop;
    anim->from = values[0];
    anim->to = values[count - 1];
    anim->start = app->time_ms;
    anim->duration = duration_ms;
    anim->repeat = repeat;
    anim->easing = easing;
    anim->stop_count = count;
    for (int s = 0; s < count; s++) anim->stops[s] = values[s];
}

void kui_node_keyframes_color(KuiApp handle, KuiNode node_handle, int prop, const double *values,
                              int count, double duration_ms, int repeat, int easing) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || values == NULL || count < 2 || duration_ms <= 0.0) return;
    KuiAnim *anim = anim_slot_for(app, count);
    if (anim == NULL) return;
    anim->active = true;
    anim->node = index;
    anim->prop = prop;
    anim->start = app->time_ms;
    anim->duration = duration_ms;
    anim->repeat = repeat;
    anim->easing = easing;
    anim->stop_count = count;
    anim->color_anim = true;
    for (int s = 0; s < count; s++) anim->color_stops[s] = (uint32_t)llround(values[s]);
}

/* CSS timing: a timed animation keeps its own clock. The delay, iteration count, direction, fill mode
 * and play state choose the iteration and position at each time, and every keyframe segment eases with
 * its own timing function. The classic entry points above keep their behaviour. */
enum { KUI_TIMED_BEFORE = -1, KUI_TIMED_ACTIVE = 0, KUI_TIMED_AFTER = 1 };

static uint32_t style_color_prop(const KuiStyle *style, int prop) {
    switch (prop) {
    case KUI_PROP_FILL: return style->fill;
    case KUI_PROP_TEXT_COLOR: return style->text_color;
    case KUI_PROP_BORDER_COLOR: return style->border_color;
    case KUI_PROP_BORDER_LEFT_COLOR: return style->border_side_color[0];
    case KUI_PROP_BORDER_TOP_COLOR: return style->border_side_color[1];
    case KUI_PROP_BORDER_RIGHT_COLOR: return style->border_side_color[2];
    case KUI_PROP_BORDER_BOTTOM_COLOR: return style->border_side_color[3];
    default: return 0;
    }
}

static double timed_position_in_iteration(const KuiAnim *anim, double iteration, double fraction) {
    bool reversed = (anim->direction & KUI_DIRECTION_REVERSE) != 0;
    if ((anim->direction & KUI_DIRECTION_ALTERNATE) != 0 && fmod(iteration, 2.0) == 1.0) {
        reversed = !reversed;
    }
    return reversed ? 1.0 - fraction : fraction;
}

/* The position along one iteration, from 0 to 1, and the phase of the run at `now`. */
static int timed_position(const KuiAnim *anim, double now, double *position) {
    double elapsed = anim->paused ? -anim->delay : now - anim->start - anim->delay;
    if (elapsed < 0.0) {
        *position = timed_position_in_iteration(anim, 0.0, 0.0);
        return KUI_TIMED_BEFORE;
    }
    double total = elapsed / anim->duration;
    if (anim->iterations >= 0.0 && total >= anim->iterations) {
        /* The run ends where the count does: a whole count ends the last iteration, a fraction ends mid-cycle. */
        double last = floor(anim->iterations);
        double fraction = anim->iterations - last;
        if (fraction == 0.0) {
            last -= 1.0;
            fraction = 1.0;
        }
        if (last < 0.0) {
            last = 0.0;
            fraction = 0.0;
        }
        *position = timed_position_in_iteration(anim, last, fraction);
        return KUI_TIMED_AFTER;
    }
    double index = floor(total);
    *position = timed_position_in_iteration(anim, index, total - index);
    return KUI_TIMED_ACTIVE;
}

/* The keyframe segment that holds a position, and the eased progress inside that segment. */
static void timed_segment(const KuiAnim *anim, double position, int *segment, double *eased) {
    int last = anim->stop_count - 2;
    int s = 0;
    while (s < last && position >= anim->offsets[s + 1]) s++;
    double span = anim->offsets[s + 1] - anim->offsets[s];
    double local = span > 0.0 ? (position - anim->offsets[s]) / span : 1.0;
    if (local < 0.0) local = 0.0;
    if (local > 1.0) local = 1.0;
    *segment = s;
    *eased = kui_transition_ease(anim->segments[s].easing, anim->segments[s].bezier,
                                 anim->segments[s].steps, anim->segments[s].jump, local);
}

/* Writes a timed animation's property for the current time. Outside its applying phases the run
 * writes nothing, except that a run ending without forwards fill hands back the base value. */
enum { ANIM_TX = 1, ANIM_TY = 2, ANIM_ROTATE = 4, ANIM_SCALE = 8 };

static void timed_write(KuiAppRec *app, KuiApp handle, KuiAnim *anim) {
    double position = 0.0;
    int phase = timed_position(anim, app->time_ms, &position);
    bool applies = phase == KUI_TIMED_ACTIVE
                   || (phase == KUI_TIMED_BEFORE && (anim->fill & KUI_FILL_BACKWARDS) != 0)
                   || (phase == KUI_TIMED_AFTER && (anim->fill & KUI_FILL_FORWARDS) != 0);
    KuiNode node = (KuiNode)(anim->node + 1);
    /* An animated value is not a style change, so it starts no transition: the box transition
     * takes an opacity the animation wrote this frame as it is (render.c). */
    if (anim->prop == KUI_PROP_OPACITY && (applies || phase == KUI_TIMED_AFTER))
        kui_node_state(app, anim->node)->opacity_anim_ms = app->time_ms;
    if (applies && anim->prop >= KUI_PROP_SVG_DASH_BASE && anim->prop <= KUI_PROP_SVG_DASH_OFFSET)
        kui_node_state(app, anim->node)->svg_dash_anim_ms = app->time_ms;
    /* Keyframes supply the eased value, which the box transitions show as it is. Each transform
     * component keeps its own transition clock beneath, from the author's value set this frame
     * before the animation writes over it (the first animation of a component records it), so a
     * transition on another component, or one this animation hides, still runs. */
    if (applies && anim->node >= 0 && anim->node < app->node_count) {
        KuiStyle *s = &app->nodes[anim->node].style;
        {
            switch (anim->prop) {
            case KUI_PROP_TRANSLATE_X:
                if (!(s->animation_applies & ANIM_TX)) s->anim_rest[0] = s->translate_x;
                s->animation_applies |= ANIM_TX;
                break;
            case KUI_PROP_TRANSLATE_Y:
                if (!(s->animation_applies & ANIM_TY)) s->anim_rest[1] = s->translate_y;
                s->animation_applies |= ANIM_TY;
                break;
            case KUI_PROP_ROTATE:
                if (!(s->animation_applies & ANIM_ROTATE)) s->anim_rest[2] = s->rotate;
                s->animation_applies |= ANIM_ROTATE;
                break;
            case KUI_PROP_SCALE:
                if (!(s->animation_applies & ANIM_SCALE)) s->anim_rest[3] = s->visual_scale;
                s->animation_applies |= ANIM_SCALE;
                break;
            }
        }
    }
    if (phase == KUI_TIMED_AFTER) {
        anim->active = false;
        anim->held_identity = applies ? kui_node_identity(app, anim->node) : 0;
    }
    if (!applies) {
        if (phase == KUI_TIMED_AFTER) {
            if (anim->color_anim) {
                kui_node_color(handle, node, anim->prop, (uint32_t)llround(anim->base));
            } else {
                kui_node_f32(handle, node, anim->prop, anim->base);
            }
        }
        return;
    }
    int segment = 0;
    double eased = 0.0;
    timed_segment(anim, position, &segment, &eased);
    if (anim->color_anim) {
        uint32_t color = color_lerp(anim->color_stops[segment], anim->color_stops[segment + 1], eased);
        if (app->reduced_motion) color = anim->color_stops[anim->stop_count - 1];
        kui_node_color(handle, node, anim->prop, color);
    } else {
        double from = anim->stops[segment];
        double value = from + (anim->stops[segment + 1] - from) * eased;
        if (app->reduced_motion && anim->prop != KUI_PROP_OPACITY) value = anim->stops[anim->stop_count - 1];
        kui_node_f32(handle, node, anim->prop, value);
    }
}

#define KUI_TIMING_OR(slot, fallback) ((timing != NULL && (slot) < timing_count) ? timing[slot] : (fallback))

static void start_timed(KuiApp handle, KuiNode node_handle, int prop, const double *values, int count,
                        double duration_ms, const double *timing, int timing_count, bool color) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || values == NULL || count < 2 || duration_ms <= 0.0) return;
    for (int i = 0; i < app->anim_count; i++) {
        KuiAnim *old = &app->anims[i];
        if (old->node == index && old->prop == prop) old->held_identity = 0;
    }
    KuiAnim *anim = anim_slot_for(app, count);
    if (anim == NULL) return;
    /* A long track's segments follow its offsets, one slot per stop. */
    int segments_at = KUI_TIMING_OFFSETS + (count > KUI_TIMING_OFFSET_SLOTS ? count : KUI_TIMING_OFFSET_SLOTS);
    anim->active = true;
    anim->node = index;
    anim->prop = prop;
    anim->start = app->time_ms;
    anim->duration = duration_ms;
    anim->stop_count = count;
    anim->color_anim = color;
    anim->timed = true;
    anim->base = color ? (double)style_color_prop(&app->nodes[index].style, prop)
                       : style_prop(&app->nodes[index].style, prop);
    anim->delay = KUI_TIMING_OR(KUI_TIMING_DELAY, 0.0);
    double iterations = KUI_TIMING_OR(KUI_TIMING_ITERATIONS, 1.0);
    anim->iterations = isnan(iterations) ? 1.0 : iterations;
    anim->direction = (int)KUI_TIMING_OR(KUI_TIMING_DIRECTION, 0.0) & 3;
    anim->fill = (int)KUI_TIMING_OR(KUI_TIMING_FILL, 0.0) & 3;
    anim->paused = KUI_TIMING_OR(KUI_TIMING_PAUSED, 0.0) != 0.0;
    for (int s = 0; s < count; s++) {
        double even = count > 1 ? (double)s / (double)(count - 1) : 0.0;
        double offset = KUI_TIMING_OR(KUI_TIMING_OFFSETS + s, even);
        if (!(offset >= 0.0)) offset = 0.0;
        if (offset > 1.0) offset = 1.0;
        if (s > 0 && offset < anim->offsets[s - 1]) offset = anim->offsets[s - 1];
        anim->offsets[s] = offset;
        if (color) {
            anim->color_stops[s] = (uint32_t)llround(values[s]);
        } else {
            anim->stops[s] = values[s];
        }
    }
    for (int s = 0; s + 1 < count; s++) {
        int slot = segments_at + s * 7;
        KuiSegmentEase *segment = &anim->segments[s];
        segment->easing = (int)KUI_TIMING_OR(slot, 0.0);
        segment->steps = (int)KUI_TIMING_OR(slot + 1, 1.0);
        segment->jump = (int)KUI_TIMING_OR(slot + 2, 0.0);
        for (int k = 0; k < 4; k++) {
            segment->bezier[k] = (float)KUI_TIMING_OR(slot + 3 + k, 0.0);
        }
    }
}

#undef KUI_TIMING_OR

void kui_node_keyframes_timed(KuiApp handle, KuiNode node_handle, int prop, const double *values, int count,
                              double duration_ms, const double *timing, int timing_count) {
    start_timed(handle, node_handle, prop, values, count, duration_ms, timing, timing_count, false);
}

void kui_node_keyframes_color_timed(KuiApp handle, KuiNode node_handle, int prop, const double *values, int count,
                                    double duration_ms, const double *timing, int timing_count) {
    start_timed(handle, node_handle, prop, values, count, duration_ms, timing, timing_count, true);
}

void kui_node_cancel_animation(KuiApp handle, KuiNode node_handle, int prop) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0) return;
    for (int i = 0; i < app->anim_count; i++) {
        if (app->anims[i].node == index && app->anims[i].prop == prop)
            app->anims[i].held_identity = 0;
        if (app->anims[i].active && app->anims[i].node == index && app->anims[i].prop == prop) {
            if (app->anims[i].timed) {
                /* Removing a CSS animation shows the underlying value at once. Mid-frame the
                 * view has just declared it; between frames it is the value the run began from. */
                if (!app->in_frame) {
                    if (app->anims[i].color_anim)
                        kui_node_color(handle, node_handle, prop, (uint32_t)llround(app->anims[i].base));
                    else
                        kui_node_f32(handle, node_handle, prop, app->anims[i].base);
                }
                app->anims[i].held_identity = 0;
                app->anims[i].active = false;
                continue;
            }
            if (app->anims[i].color_anim) {
                uint32_t color = 0;
                bool finished = false;
                anim_color_at(&app->anims[i], app->time_ms, &color, &finished);
                kui_node_color(handle, node_handle, prop, color);
            } else {
                double value = 0.0;
                bool finished = false;
                anim_value_at(&app->anims[i], app->time_ms, &value, &finished);
                kui_node_f32(handle, node_handle, prop, value);
            }
            app->anims[i].active = false;
        }
    }
}

static int present_mode_of(int mode) {
    switch (mode) {
    case KUI_PRESENT_IMMEDIATE:
        return SDL_GPU_PRESENTMODE_IMMEDIATE;
    case KUI_PRESENT_MAILBOX:
        return SDL_GPU_PRESENTMODE_MAILBOX;
    default:
        return SDL_GPU_PRESENTMODE_VSYNC;
    }
}

static void native_error(KuiAppRec *app, const char *message) {
    if (app != NULL) SDL_strlcpy(app->native_error, message, sizeof(app->native_error));
}

bool kui_native_control_available(KuiApp handle, int control) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->headless) return false;
    return kui_native_platform_available(app, control);
}

int kui_native_color(KuiApp handle, unsigned int initial) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return -1;
    if (app->headless) {
        native_error(app, "native color chooser is unavailable in headless mode");
        return -1;
    }
    int result = kui_native_platform_color(app, initial);
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native color chooser is unavailable on this platform");
    }
    return result;
}

/* Headless runs answer a menu or an alert from the script: the label that matches the next queued
 * answer, or -1 (dismissed) when none is queued. */
static int scripted_answer(KuiAppRec *app, const char *labels, char separator, const char *unavailable) {
    KuiAppRec *first = kui_window_first(app);
    if (first->menu_answer_next >= first->menu_answer_count) {
        native_error(app, unavailable);
        return -1;
    }
    const char *wanted = first->menu_answers[first->menu_answer_next++];
    int index = 0;
    for (const char *line = labels; ; index++) {
        const char *end = strchr(line, separator);
        size_t length = end != NULL ? (size_t)(end - line) : strlen(line);
        if (length == strlen(wanted) && strncmp(line, wanted, length) == 0) return index;
        if (end == NULL) return -1;
        line = end + 1;
    }
}

int kui_native_popup_menu(KuiApp handle, const char *items, int x, int y) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || items == NULL) return -1;
    if (app->headless) {
        /* The menu's items stay readable. */
        SDL_strlcpy(app->last_popup, items, sizeof(app->last_popup));
        return scripted_answer(app, items, '\n', "native popup menu is unavailable in headless mode");
    }
    x = (int)SDL_lround(kui_mirror_to_window(app, NULL, x));
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    /* A phone's list has no lines between its items: they are left out here and counted in the answer. */
    char *kept = SDL_malloc(strlen(items) + 1);
    if (kept == NULL) return -1;
    int place[256], shown = 0, line = 0;
    size_t used = 0;
    for (const char *at = items; at != NULL && shown < 256; line++) {
        const char *end = strchr(at, '\n');
        size_t length = end != NULL ? (size_t)(end - at) : strlen(at);
        if (length > 0 && !(length == 1 && *at == '-')) {
            if (used > 0) kept[used++] = '\n';
            memcpy(kept + used, at, length);
            used += length;
            place[shown++] = line;
        }
        at = end != NULL ? end + 1 : NULL;
    }
    kept[used] = '\0';
    int result = shown > 0 ? kui_native_platform_popup(app, kept, x, y) : -1;
    SDL_free(kept);
    if (result >= 0) result = result < shown ? place[result] : -1;
#else
    int result = kui_native_platform_popup(app, items, x, y);
#endif
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native popup menu is unavailable on this platform");
    }
    return result;
}

int kui_native_alert(KuiApp handle, const char *title, const char *message, const char *buttons) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return -1;
    if (app->headless)
        return scripted_answer(app, buttons != NULL ? buttons : "OK", '|', "native alert is unavailable in headless mode");
    int result = kui_native_platform_alert(app, title, message, buttons);
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native alert is unavailable on this platform");
    }
    return result;
}

int kui_choose_file(KuiApp handle, const char *name, const char *extensions, bool save) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return -1;
    SDL_free(app->chosen_file);
    app->chosen_file = NULL;
    KuiAppRec *first = kui_window_first(app);
    if (!app->headless) {
        app->chosen_file = kui_platform_choose_file(app, name != NULL ? name : "", extensions != NULL ? extensions : "", save);
    } else if (first->menu_answer_next < first->menu_answer_count) {
        /* A script's answer is the path. */
        app->chosen_file = SDL_strdup(first->menu_answers[first->menu_answer_next++]);
    }
    return app->chosen_file != NULL && app->chosen_file[0] != '\0' ? (int)strlen(app->chosen_file) : -1;
}

int kui_chosen_byte(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->chosen_file == NULL || index < 0 || (size_t)index >= strlen(app->chosen_file)) return 0;
    return (unsigned char)app->chosen_file[index];
}

int kui_native_picker(KuiApp handle, const char *title, const char *items, int initial) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || items == NULL) return -1;
    if (app->headless) {
        native_error(app, "native picker is unavailable in headless mode");
        return -1;
    }
    int result = kui_native_platform_picker(app, title, items, initial);
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native picker is unavailable on this platform");
    }
    return result;
}

int kui_native_toggle(KuiApp handle, const char *title, const char *message, int initial) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return -1;
    if (app->headless) {
        native_error(app, "native toggle is unavailable in headless mode");
        return -1;
    }
    int result = kui_native_platform_toggle(app, title, message, initial);
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native toggle is unavailable on this platform");
    }
    return result;
}

int kui_native_list(KuiApp handle, const char *title, const char *items, int initial) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || items == NULL) return -1;
    if (app->headless) {
        native_error(app, "native list is unavailable in headless mode");
        return -1;
    }
    int result = kui_native_platform_list(app, title, items, initial);
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native list is unavailable on this platform");
    }
    return result;
}

int kui_native_tabs(KuiApp handle, const char *title, const char *items, int initial) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || items == NULL) return -1;
    if (app->headless) {
        native_error(app, "native tab bar is unavailable in headless mode");
        return -1;
    }
    int result = kui_native_platform_tabs(app, title, items, initial);
    if (result < 0 && app->native_error[0] == '\0') {
        native_error(app, "native tab bar is unavailable on this platform");
    }
    return result;
}

bool kui_native_sheet(KuiApp handle, const char *title, const char *body) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    if (app->headless) {
        native_error(app, "native sheet is unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_sheet(app, title, body)) {
        if (app->native_error[0] == '\0') native_error(app, "native sheet is unavailable on this platform");
        return false;
    }
    return true;
}

bool kui_native_glass_styled(KuiApp handle, const char *title, const char *body,
                             int style, uint32_t tint, double corner_radius, bool interactive) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    if (app->headless) {
        native_error(app, "native glass is unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_glass_styled(app, title, body, style, tint, corner_radius, interactive)) {
        if (app->native_error[0] == '\0') native_error(app, "native glass is unavailable on this platform");
        return false;
    }
    return true;
}

int kui_native_glass_selection(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->native_glass_selection : -1;
}

bool kui_native_window_material(KuiApp handle, int material) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    if (app->live != NULL) return true; /* No window to paint behind, and nothing the app should handle. */
    if (app->headless) {
        native_error(app, "native window material is unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_window_material(app, material)) {
        if (app->native_error[0] == '\0') native_error(app, "native window material is unavailable on this platform");
        return false;
    }
    return true;
}

bool kui_native_glass_cluster(KuiApp handle, const char *first, const char *second,
                              int style, uint32_t tint, double corner_radius, double spacing) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    app->native_glass_selection = -1;
    if (app->headless) {
        native_error(app, "native glass is unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_glass_cluster(app, first, second, style, tint, corner_radius, spacing)) {
        if (app->native_error[0] == '\0') native_error(app, "native glass cluster is unavailable on this platform");
        return false;
    }
    return true;
}

bool kui_native_glass(KuiApp handle, const char *title, const char *body) {
    return kui_native_glass_styled(handle, title, body, 0, 0, 28.0, true);
}

bool kui_native_tabbar_show(KuiApp handle, const char *items, int selected) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || items == NULL) return false;
    if (app->headless) {
        native_error(app, "native tab bar is unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_tabbar_show(app, items, selected)) {
        if (app->native_error[0] == '\0') native_error(app, "native tab bar is unavailable on this platform");
        return false;
    }
    return true;
}

void kui_native_tabbar_hide(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL && !app->headless) kui_native_platform_tabbar_hide(app);
}

int kui_native_tabbar_height(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && !app->headless ? kui_native_platform_tabbar_height(app) : 0;
}

bool kui_native_button(KuiApp handle, const char *key, const char *symbol, const char *label,
                       int style, uint32_t tint, int msg) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0' || symbol == NULL) return false;
    if (app->headless) return false;
    return kui_native_platform_button(app, key, symbol, label != NULL ? label : "", style, tint, msg);
}

double kui_event_time_ms(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0.0;
    if (app->headless || app->event_ticks_ns == 0) return kui_frame_time_ms(handle);
    return (double)app->event_ticks_ns / 1e6;
}

double kui_frame_time_ms(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0.0;
    /* The editor's preview has no window, but a person looks at it in real time. */
    if (app->headless && !kui_live_paced(app)) return app->time_ms;
    return (double)SDL_GetTicksNS() / 1e6;
}

bool kui_native_scroll(KuiApp handle, const char *key, int flags) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->headless || key == NULL || key[0] == '\0') return false;
    if (getenv("KUI_NATIVE_SCROLL") != NULL && strcmp(getenv("KUI_NATIVE_SCROLL"), "0") == 0) return false;
    return kui_native_platform_scroll(app, key, flags);
}

double kui_native_scroll_offset(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    double y = 0.0;
    if (app == NULL || app->headless || !kui_native_platform_scroll_offset(app, key, &y)) return 0.0;
    return y;
}

bool kui_native_button_group(KuiApp handle, const char *key, const char *symbols,
                             const char *labels, uint32_t tint, int first_msg, int step) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->headless || key == NULL || key[0] == '\0' ||
        symbols == NULL || labels == NULL || step <= 0 || step > 1024 || first_msg <= 0 || first_msg > INT_MAX - 7 * step) return false;
#if defined(SDL_PLATFORM_MACOS) || defined(SDL_PLATFORM_IOS)
    return kui_native_platform_button_group(app, key, symbols, labels, tint, first_msg, step);
#else
    (void)tint;
    return false;
#endif
}

bool kui_native_menu(KuiApp handle, const char *key, const char *items) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->headless || key == NULL || key[0] == '\0' || items == NULL || items[0] == '\0') return false;
#if defined(SDL_PLATFORM_IOS)
    return kui_uikit_menu(app, key, items);
#else
    return false;
#endif
}

bool kui_native_menu_open(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->headless || key == NULL) return false;
#if defined(SDL_PLATFORM_IOS)
    return kui_uikit_menu_open(app, key);
#else
    return false;
#endif
}

bool kui_native_question(KuiApp handle, const char *key, const char *title, const char *about, bool field,
                         const char *value, const char *hint, const char *buttons) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->headless || key == NULL || key[0] == '\0' || title == NULL || about == NULL || value == NULL ||
        hint == NULL || buttons == NULL || buttons[0] == '\0') return false;
#if defined(SDL_PLATFORM_IOS)
    return kui_uikit_question(app, key, title, about, field, value, hint, buttons);
#else
    (void)field;
    return false;
#endif
}

const char *kui_native_question_text(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
#if defined(SDL_PLATFORM_IOS)
    return app != NULL ? kui_uikit_question_text(app) : "";
#else
    (void)app;
    return "";
#endif
}

int kui_native_question_length(KuiApp handle) { return (int)strlen(kui_native_question_text(handle)); }

int kui_native_question_byte(KuiApp handle, int index) {
    const char *text = kui_native_question_text(handle);
    return index >= 0 && index < (int)strlen(text) ? (unsigned char)text[index] : 0;
}

#if defined(SDL_PLATFORM_IOS)
bool kui_native_place(KuiAppRec *app, const char *key, double rect[4], bool *covered) {
    int index = kui_node_index(app, key);
    if (index < 0) return false;
    const KuiNodeRec *node = &app->nodes[index];
    for (int i = index; i >= 0; i = app->nodes[i].parent)
        if (app->nodes[i].hidden || app->nodes[i].inert || app->nodes[i].style.opacity <= 0.0) return false;
    rect[0] = node->x;
    rect[1] = node->y;
    rect[2] = node->w;
    rect[3] = node->h;
    kui_transform_rect(node->transform, rect);
    /* A sheet, a dialog or the edge of a list over its middle. */
    int hit = kui_hover_test(app, rect[0] + rect[2] * 0.5, rect[1] + rect[3] * 0.5);
    bool inside = false;
    for (int i = hit; i >= 0 && !inside; i = app->nodes[i].parent) inside = i == index;
    for (int i = index; i >= 0 && !inside; i = app->nodes[i].parent) inside = i == hit;
    *covered = !inside;
    if (app->slide.phase != KUI_SLIDE_NONE) {
        KuiSlidePlace place = kui_slide_place(app);
        rect[0] += place.leaves ? place.lower : place.upper;
    }
    return true;
}
#endif

/* Date parts are yyyymmdd and time parts are hhmm, plain integers, so no string crosses the boundary. */
static bool kui_date_part_valid(int date) {
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int year = date / 10000;
    int month = (date / 100) % 100;
    int day = date % 100;
    if (date <= 0 || year < 1 || year > 9999 || month < 1 || month > 12 || day < 1) return false;
    int limit = days[month - 1];
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) limit = 29;
    return day <= limit;
}

static bool kui_time_part_valid(int time) {
    return time >= 0 && time <= 2359 && time / 100 <= 23 && time % 100 <= 59;
}

bool kui_native_date_picker(KuiApp handle, const char *key, int mode, int date, int time, int msg) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0') return false;
    app->native_error[0] = '\0';
    if (mode != KUI_DATE_PICKER_DATE && mode != KUI_DATE_PICKER_TIME && mode != KUI_DATE_PICKER_DATE_TIME) {
        native_error(app, "native date picker mode is unknown");
        return false;
    }
    if (mode != KUI_DATE_PICKER_TIME && !kui_date_part_valid(date)) {
        native_error(app, "native date picker needs a valid yyyymmdd date");
        return false;
    }
    if (mode != KUI_DATE_PICKER_DATE && !kui_time_part_valid(time)) {
        native_error(app, "native date picker needs a valid hhmm time");
        return false;
    }
    if (kui_node_find(handle, key) == 0) {
        char message[256];
        snprintf(message, sizeof(message), "native date picker \"%s\" has no node with that key in this frame", key);
        native_error(app, message);
        return false;
    }
    if (app->headless) {
        native_error(app, "native date pickers are unavailable in headless mode");
        return false;
    }
    if (mode == KUI_DATE_PICKER_DATE) time = 0;
    if (mode == KUI_DATE_PICKER_TIME) date = 0;
    if (!kui_native_platform_date_picker(app, key, mode, date, time, msg)) {
        if (app->native_error[0] == '\0') native_error(app, "native date pickers are unavailable on this platform");
        return false;
    }
    return true;
}

bool kui_native_switch(KuiApp handle, const char *key, bool on, uint32_t tint, int msg) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0') return false;
    app->native_error[0] = '\0';
    if (kui_node_find(handle, key) == 0) {
        char message[256];
        snprintf(message, sizeof(message), "native switch \"%s\" has no node with that key in this frame", key);
        native_error(app, message);
        return false;
    }
    if (app->headless) {
        native_error(app, "native switches are unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_switch(app, key, on, tint, msg)) {
        if (app->native_error[0] == '\0') native_error(app, "native switches are unavailable on this platform");
        return false;
    }
    return true;
}

int kui_native_date_value(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0' || app->headless) return -1;
    return kui_native_platform_date_value(app, key);
}

int kui_native_time_value(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0' || app->headless) return -1;
    return kui_native_platform_time_value(app, key);
}

bool kui_native_haptic(KuiApp handle, int style) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    if (app->headless) {
        native_error(app, "native haptics are unavailable in headless mode");
        return false;
    }
    if (!kui_native_platform_haptic(app, style)) {
        if (app->native_error[0] == '\0') native_error(app, "native haptics are unavailable on this platform");
        return false;
    }
    return true;
}

const char *kui_native_error(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->native_error : "";
}

int kui_native_error_length(KuiApp handle) { return (int)strlen(kui_native_error(handle)); }

int kui_native_error_byte(KuiApp handle, int index) {
    if (index < 0 || index >= kui_native_error_length(handle)) return 0;
    return (unsigned char)kui_native_error(handle)[index];
}

bool kui_app_set_fullscreen(KuiApp handle, bool fullscreen) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    return kui_platform_set_fullscreen(app, fullscreen);
}

bool kui_app_set_present_mode(KuiApp handle, int mode) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->gpu == NULL || !app->gpu_window_claimed) {
        return false;
    }
    SDL_GPUPresentMode present = (SDL_GPUPresentMode)present_mode_of(mode);
    if (!SDL_WindowSupportsGPUPresentMode(app->gpu, app->window, present)) {
        return false;
    }
    if (!SDL_SetGPUSwapchainParameters(app->gpu, app->window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, present)) {
        return false;
    }
    app->present_mode = mode;
    return true;
}

int kui_app_present_mode(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->present_mode : KUI_PRESENT_VSYNC;
}

int kui_app_refresh_rate(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->refresh_rate > 0 ? app->refresh_rate : 60;
}

double kui_app_frame_interval(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    int hz = app != NULL && app->target_hz > 0 ? app->target_hz : kui_app_refresh_rate(handle);
    return 1000.0 / (double)hz;
}

void kui_app_set_line_height_rounding(KuiApp handle, bool enabled) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) app->round_line_height = enabled;
}

void kui_app_set_font_smoothing(KuiApp handle, bool enabled) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return;
    app->plain_glyphs = !enabled;
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w)) w->plain_glyphs = !enabled;
}

bool kui_app_set_target_hz(KuiApp handle, int hz) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || hz < 24 || hz > kui_app_refresh_rate(handle)) {
        return false;
    }
    app->target_hz = hz;
    return true;
}

int kui_app_target_hz(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->target_hz > 0 ? app->target_hz : kui_app_refresh_rate(handle);
}

/* The clock of a loop that never calls kui_app_tick. It moves by the real time since the previous wait, so
 * transitions run at their own speed. A longer gap, such as an idle loop or a stall, counts as this maximum step,
 * so a transition that starts after a pause does not run to its end at once. */
static const double clock_max_step_ms = 100.0;

static void kui_clock_advance(KuiAppRec *app) {
    const char *fixed_frame = getenv("KUI_FRAME_MS");
    double fixed = fixed_frame != NULL ? atof(fixed_frame) : 0.0;
    if (fixed > 0.0) {
        app->time_ms = (double)app->frame * fixed;
        return;
    }
    if (app->headless && !kui_live_paced(app)) {
        /* A hidden run does not sleep between frames, so a wall-clock step would be zero. It
         * advances by one display frame per wait, as a visible 60 Hz loop would. */
        app->time_ms += 1000.0 / 60.0;
        return;
    }
    Uint64 now = SDL_GetPerformanceCounter();
    if (app->clock_counter != 0 && now > app->clock_counter) {
        double elapsed = (double)(now - app->clock_counter) * 1000.0 / (double)SDL_GetPerformanceFrequency();
        app->time_ms += elapsed < clock_max_step_ms ? elapsed : clock_max_step_ms;
    }
    app->clock_counter = now;
}

void kui_app_wait_frame(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->frame_start_counter == 0) {
        return;
    }
    /* A visible window is paced by its presenter and the display; a hidden run draws its frames
     * as fast as the test asks, and the clock below still advances by its fixed step. */
    if (!app->headless || kui_live_paced(app)) {
        double interval = kui_app_frame_interval(handle) / 1000.0;
        int refresh = kui_app_refresh_rate(handle);
        double period = refresh > 0 ? 1.0 / (double)refresh : interval;
        /* Under vsync the swapchain already holds the loop to the display. Sleeping a full
         * interval from a frame start that trails vsync overshot every other vsync, which turned
         * a 120 Hz panel's frames into alternating 8 and 17 ms. So a loop at the display rate does
         * not sleep, and a lower cap sleeps to half a display period short of its deadline and
         * lets the swapchain wait out the rest on a vsync. */
#if defined(SDL_PLATFORM_IOS)
        /* Display-paced drawables arrive at the target rate, so waiting for one is the pacing. */
        if (app->present_mode == KUI_PRESENT_VSYNC && kui_uikit_wait_vsync(app)) interval = 0.0;
#endif
        if (app->present_mode == KUI_PRESENT_VSYNC) {
            /* A frame that matched the screen was not presented, so nothing held the loop. Sleep a
             * little under one display period: the next drawn frame then waits for its own vsync. */
            if (app->frame_kept) interval -= period * 0.1;
            else if (interval <= period * 1.05) interval = 0.0;
            else interval -= period * 0.5;
        }
        Uint64 deadline = app->frame_start_counter +
                          (Uint64)(interval * (double)SDL_GetPerformanceFrequency());
        Uint64 now = SDL_GetPerformanceCounter();
        if (now < deadline) {
            SDL_DelayPrecise((Uint64)((double)(deadline - now) * 1000000000.0 /
                                      (double)SDL_GetPerformanceFrequency()));
        }
    }
    /* A fixed frame step stays authoritative even after the app ticks the clock itself:
     * otherwise the frame clock freezes and a hidden run sees a zero delta. */
    const char *fixed_frame = getenv("KUI_FRAME_MS");
    if ((fixed_frame != NULL && atof(fixed_frame) > 0.0) || !app->clock_explicit) kui_clock_advance(app);
}

void kui_app_tick(KuiApp handle, double dt_ms) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || dt_ms < 0.0) {
        return;
    }
    app->clock_explicit = true;
    kui_platform_keyboard_step(app);
    /* A fixed frame step makes the clock a function of the frame index: frame n reads
       n * step, so animations and transitions that start before frame 0 and those that start
       on frame 0 count elapsed time from the same origin, as a browser capture does. */
    const char *fixed_frame = getenv("KUI_FRAME_MS");
    double fixed = fixed_frame != NULL ? atof(fixed_frame) : 0.0;
    if (fixed > 0.0) {
        app->time_ms = (double)app->frame * fixed;
    } else {
        app->time_ms += dt_ms;
    }
    for (int i = 0; i < app->anim_count; i++) {
        KuiAnim *anim = &app->anims[i];
        if (!anim->active) {
            if (anim->held_identity) {
                if (anim->held_identity == kui_node_identity(app, anim->node))
                    timed_write(app, handle, anim);
                else anim->held_identity = 0;
            }
            continue;
        }
        if (anim->timed) {
            timed_write(app, handle, anim);
            continue;
        }
        bool finished = false;
        if (anim->color_anim) {
            uint32_t color = 0;
            anim_color_at(anim, app->time_ms, &color, &finished);
            if (finished) anim->active = false;
            if (app->reduced_motion && anim->stop_count >= 2) {
                color = anim->color_stops[anim->stop_count - 1];
            }
            kui_node_color(handle, (KuiNode)(anim->node + 1), anim->prop, color);
            continue;
        }
        double value = anim->to;
        anim_value_at(anim, app->time_ms, &value, &finished);
        if (finished) {
            anim->active = false;
        }
        if (app->reduced_motion && anim->prop != KUI_PROP_OPACITY) {
            value = anim->stop_count >= 2 ? anim->stops[anim->stop_count - 1] : anim->to;
        }
        kui_node_f32(handle, (KuiNode)(anim->node + 1), anim->prop, value);
    }
    anim_trim(app);
}

bool kui_app_reduced_motion(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->reduced_motion;
}

void kui_app_set_reduced_motion(KuiApp handle, bool enabled) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) {
        app->reduced_motion = enabled;
        app->reduced_motion_set = true;
    }
}

/* Follows the system setting. A headless run keeps its own, so its frames do not depend on the machine. */
void kui_reduced_motion_refresh(KuiAppRec *app) {
    if (!app->reduced_motion_set && !app->headless) app->reduced_motion = kui_platform_reduced_motion();
}

bool kui_app_animating(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return false;
    }
    static int trace = -1;
    if (trace < 0) trace = getenv("KUI_ANIM_TRACE") != NULL;
    if (trace) {
        static Uint64 last;
        Uint64 now = SDL_GetTicks();
        if (now - last > 1000 || app->headless) {
            last = now;
            if (app->headless) fprintf(stderr, "frame %.0f\n", app->time_ms);
            for (int i = 0; i < app->anim_count; i++) if (app->anims[i].active) fprintf(stderr, "anim slot %d\n", i);
            for (int i = 0; i < app->node_count; i++) {
                bool box = kui_node_box_active(app, i);
                if (kui_node_state(app, i)->transition_active || kui_node_state(app, i)->opacity_active || kui_node_state(app, i)->radius_active || box || kui_node_state(app, i)->shadow_color_active)
                    fprintf(stderr, "animating node %d %s t%d o%d r%d b%d s%d\n", i, app->nodes[i].key, kui_node_state(app, i)->transition_active,
                            kui_node_state(app, i)->opacity_active, kui_node_state(app, i)->radius_active, box, kui_node_state(app, i)->shadow_color_active);
            }
        }
    }
    if (kui_platform_keyboard_moves(app)) return true;
    for (int i = 0; i < app->anim_count; i++) {
        if (app->anims[i].active) {
            return true;
        }
    }
    /* Only the nodes this frame built can hold a transition; a node that never stepped a box
     * transition has no slots to scan. */
    for (int i = 0; i < app->node_count; i++) {
        if (kui_node_state(app, i)->transition_active) return true;
        if (kui_node_state(app, i)->text_tr.active || kui_node_state(app, i)->border_tr.active) return true;
        if (kui_node_state(app, i)->opacity_active) return true;
        if (kui_node_state(app, i)->radius_active) return true;
        if (kui_node_box_active(app, i)) return true;
        if (kui_node_state(app, i)->shadow_color_active) return true;
    }
    if (side_transitions_running(app) || app->scroll_gliding || app->text_moving || app->finger.coasting || app->slide.phase != KUI_SLIDE_NONE || kui_player_due(app) || kui_camera_due(app) || kui_web_due(app)) return true;
    return kui_caret_blink_due(app);
}

double kui_app_time(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? (double)SDL_GetTicksNS() / 1000000.0 : 0.0;
}

/* Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm). */
static long long kui_days_from_civil(long long year, int month, int day) {
    long long y = year - (month <= 2 ? 1 : 0);
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static long long kui_wall_seconds(const struct tm *fields) {
    return kui_days_from_civil((long long)fields->tm_year + 1900, fields->tm_mon + 1, fields->tm_mday) * 86400LL +
           fields->tm_hour * 3600LL + fields->tm_min * 60LL + fields->tm_sec;
}

int kui_local_utc_offset(void) {
    time_t now = time(NULL);
    struct tm local;
    struct tm utc;
#if defined(_WIN32)
    if (localtime_s(&local, &now) != 0 || gmtime_s(&utc, &now) != 0) return 0;
#else
    if (localtime_r(&now, &local) == NULL || gmtime_r(&now, &utc) == NULL) return 0;
#endif
    return (int)(kui_wall_seconds(&local) - kui_wall_seconds(&utc));
}

static void headless_dump(KuiAppRec *app) {
    const char *snapshot = app->owner == 0 ? getenv("KUI_SNAPSHOT") : NULL;
    const char *tree = app->owner == 0 ? getenv("KUI_TREE") : NULL;
    if (snapshot != NULL && snapshot[0] != '\0') kui_write_snapshot(app, snapshot);
    if (tree != NULL && tree[0] != '\0') kui_write_tree(app, tree);
    app->headless_dump_pending = false;
}

void kui_app_destroy(KuiApp handle) {
    kui_child_stop(handle);
    kui_record_abandon(handle);
    kui_player_abandon(handle);
    kui_camera_abandon(handle);
    kui_web_abandon(handle);
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return;
    }
    kui_keep_awake(handle, false);
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, NULL)) kui_app_destroy(w->handle);
    for (int i = 0; i < KUI_FONT_SLOT_COUNT; i++) free(app->loaded_fonts[i].path);
    free(app->window_key);
    kui_pdf_free(app);
    if (app->headless && app->headless_dump_pending) headless_dump(app);
    if (app->hot_window_path[0] != '\0') {
        if (!app->headless && app->window != NULL) hot_window_write(app);
        stop_forget(handle);
    }
    kui_live_close(app);
    kui_http_shutdown(handle);
    kui_socket_shutdown(handle);
    const char *metrics_path = getenv("KUI_INPUT_METRICS");
    if (metrics_path != NULL && app->input_latency_count > 0) {
        double sorted[1024];
        int count = app->input_latency_count;
        memcpy(sorted, app->input_latency_ms, (size_t)count * sizeof(double));
        for (int i = 1; i < count; i++) {
            double value = sorted[i];
            int j = i - 1;
            while (j >= 0 && sorted[j] > value) { sorted[j + 1] = sorted[j]; j--; }
            sorted[j + 1] = value;
        }
        FILE *out = fopen(metrics_path, "w");
        if (out != NULL) {
            fprintf(out, "{\"samples\": [");
            for (int i = 0; i < count; i++) fprintf(out, "%s%.3f", i ? ", " : "", sorted[i]);
            fprintf(out, "], \"p50_ms\": %.3f, \"p95_ms\": %.3f, \"count\": %d}\n",
                    sorted[count / 2], sorted[(int)(count * 0.95) < count ? (int)(count * 0.95) : count - 1], count);
            fclose(out);
        }
    }
    if (app->native_tabbar != NULL) kui_native_platform_tabbar_hide(app);
    if (app->native_buttons != NULL) kui_native_platform_buttons_clear(app);
    if (app->native_scrolls != NULL) kui_native_platform_scroll_clear(app);
    if (app->native_date_pickers != NULL) kui_native_platform_date_pickers_clear(app);
    if (app->native_switches != NULL) kui_native_platform_switches_clear(app);
#if defined(SDL_PLATFORM_IOS)
    kui_uikit_question_clear(app);
#endif
    kui_native_menu_clear(handle);
    kui_accessibility_shutdown(app);
    kui_layout_shutdown(app);
    kui_text_shutdown(app);
    kui_image_shutdown(app);
    kui_remote_shutdown(app);
    kui_paint_shutdown(app);
    kui_svg_filter_shutdown(app);
    free(app->text_file);
    SDL_free(app->chosen_file);
    kui_platform_close(app);
    free(app->script);
    app->script = NULL;
    free(app->scroll_store);
    app->scroll_store = NULL;
    app->scroll_store_capacity = 0;
    app_memory_free(app);
    free(app->native_key_slots);
    free(app->glyphs);
    app->glyphs = NULL;
    app->atlas_pixels = NULL;
    free(app->quads);
    app->quads = NULL;
    free(app->clip_chains);
    app->clip_chains = NULL;
    SDL_DestroyMutex(app->post_lock);
    app->post_lock = NULL;
    anim_release(app);
    free(app->space3d);
    app->space3d = NULL;
    free(app->side_tr);
    app->side_tr = NULL;
    for (int i = 0; i < app->node_state_capacity; i++) free(app->node_state[i].box_transition);
    free(app->node_state);
    app->node_state = NULL;
    app->node_state_capacity = 0;
    free(app->text_span_arena);
    app->text_span_arena = NULL;
    free(app->shadow_arena);
    app->shadow_arena = NULL;
    free(app->pending_scopes);
    app->pending_scopes = NULL;
    free(app->shape_data);
    app->shape_data = NULL;
    free(app->path_lines);
    app->path_lines = NULL;
    free(app->label_fors);
    free(app->dom_bindings);
    app->dom_bindings = NULL;
    free(app->dom_style_bindings);
    app->dom_style_bindings = NULL;
    for (int i = 0; i < KUI_MAX_APPS; i++) {
        if (g_apps[i] == app) {
            g_apps[i] = NULL;
        }
    }
    free(app);
}

void kui_app_set_window_buttons(KuiApp app_handle, double first_x, double center_y, double spacing) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->chrome_buttons_placed = true;
    app->chrome_button_x = first_x;
    app->chrome_button_y = center_y;
    app->chrome_button_gap = spacing;
    kui_platform_apply_chrome(app);
}

void kui_app_set_chrome(KuiApp app_handle, int titlebar_visible, uint32_t bar_color, uint32_t text_color) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->titlebar_visible = titlebar_visible;
    app->bar_color = bar_color;
    app->bar_text_color = text_color;
    kui_platform_apply_chrome(app);
}

static double luma_of(uint32_t rgba) {
    return (0.2126 * ((rgba >> 24) & 0xFF) + 0.7152 * ((rgba >> 16) & 0xFF) + 0.0722 * ((rgba >> 8) & 0xFF)) / 255.0;
}

/* An app that chose no color gets the color of its page, so a light page has a light bar with dark
 * text, and both change together when the page does. */
void kui_bar_colors(const KuiAppRec *app, uint32_t *bar, uint32_t *text) {
    if (app->bar_color != 0 || app->page_color == 0) {
        *bar = app->bar_color != 0 ? app->bar_color : 0x0B0D12FF;
        *text = app->bar_color != 0 && app->bar_text_color != 0 ? app->bar_text_color : 0xFFFFFFFF;
        return;
    }
    *bar = app->page_color;
    *text = luma_of(*bar) > 0.55 ? 0x1B1C1FFF : 0xFFFFFFFF;
}

bool kui_bar_is_dark(const KuiAppRec *app) {
    uint32_t bar, text;
    kui_bar_colors(app, &bar, &text);
    return luma_of(text) > 0.5;
}

void kui_app_set_titlebar_style(KuiApp app_handle, int style) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->titlebar_style = style == KUI_TITLEBAR_STANDARD ? KUI_TITLEBAR_STANDARD : KUI_TITLEBAR_OVERLAY;
    kui_platform_apply_chrome(app);
}

int kui_app_titlebar_style(KuiApp app_handle) {
    KuiAppRec *app = app_from(app_handle);
    return app != NULL ? app->titlebar_style : KUI_TITLEBAR_OVERLAY;
}

void kui_app_set_light_theme(KuiApp app_handle, bool enabled) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->light_theme = enabled;
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w)) w->light_theme = enabled;
}

int kui_app_system_theme(KuiApp app_handle) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return 0;
    if (app->pdf != NULL) return 1; /* paper is white */
    if (app->owner != 0) return kui_app_system_theme(app->owner);
    if (app->theme_given != 0) return app->theme_given;
    /* KUI_SYSTEM_THEME=light|dark stands in for the system setting, for tests and headless runs. */
    const char *forced = getenv("KUI_SYSTEM_THEME");
    if (forced != NULL && strcmp(forced, "light") == 0) return 1;
    if (forced != NULL && strcmp(forced, "dark") == 0) return 2;
    if (app->headless) return 2;
    SDL_SystemTheme theme = SDL_GetSystemTheme();
    return theme == SDL_SYSTEM_THEME_LIGHT ? 1 : theme == SDL_SYSTEM_THEME_DARK ? 2 : 0;
}

void kui_app_system_theme_set(KuiApp app_handle, int theme) {
    KuiAppRec *app = app_from(app_handle);
    if (app != NULL) app->theme_given = theme == 1 || theme == 2 ? theme : 0;
}

void kui_app_bounces(KuiApp handle, bool on) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) app->finger_bounces = on;
}

static const char *languages(KuiAppRec *app) {
    if (app == NULL) return "";
    if (app->owner != 0) return languages(app_from(app->owner));
    if (app->languages_known) return app->languages;
    app->languages_known = true;
    app->languages[0] = '\0';
    /* KUI_LANGUAGES=de-CH,en stands in for the system's list, for tests and headless runs. */
    const char *forced = getenv("KUI_LANGUAGES");
    if (forced != NULL || app->headless) {
        SDL_strlcpy(app->languages, forced != NULL ? forced : "en-US", sizeof(app->languages));
        return app->languages;
    }
    SDL_Locale **found = SDL_GetPreferredLocales(NULL);
    for (int i = 0; found != NULL && found[i] != NULL; ++i) {
        char tag[64];
        const char *country = found[i]->country;
        if (found[i]->language == NULL) continue;
        SDL_snprintf(tag, sizeof(tag), "%s%s%s%s", app->languages[0] != '\0' ? "," : "", found[i]->language,
                     country != NULL ? "-" : "", country != NULL ? country : "");
        /* A list without room for a whole tag ends before it. */
        if (strlen(app->languages) + strlen(tag) >= sizeof(app->languages)) break;
        SDL_strlcat(app->languages, tag, sizeof(app->languages));
    }
    SDL_free(found);
    return app->languages;
}

int kui_languages_length(KuiApp app) { return (int)strlen(languages(app_from(app))); }

int kui_languages_byte(KuiApp app, int index) {
    const char *text = languages(app_from(app));
    return index < 0 || index >= (int)strlen(text) ? 0 : (unsigned char)text[index];
}

void kui_languages_set(KuiApp app_handle, const char *text) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->languages_given = app->languages_known = text != NULL && text[0] != '\0';
    SDL_strlcpy(app->languages, text != NULL ? text : "", sizeof(app->languages));
}

static const char *region(KuiAppRec *app) {
    if (app == NULL) return "";
    if (app->owner != 0) return region(app_from(app->owner));
    if (app->region_known) return app->region;
    app->region_known = true;
    /* KUI_REGION="DE 0 24" stands in for the system's, for tests and headless runs. */
    const char *forced = getenv("KUI_REGION");
    if (forced != NULL || app->headless) SDL_strlcpy(app->region, forced != NULL ? forced : "US 6 12", sizeof(app->region));
    else if (!kui_system_region(app->region, sizeof(app->region))) SDL_strlcpy(app->region, " 0 24", sizeof(app->region));
    return app->region;
}

int kui_region_length(KuiApp app) { return (int)strlen(region(app_from(app))); }

int kui_region_byte(KuiApp app, int index) {
    const char *text = region(app_from(app));
    return index < 0 || index >= (int)strlen(text) ? 0 : (unsigned char)text[index];
}

void kui_region_set(KuiApp app_handle, const char *text) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->region_given = app->region_known = text != NULL && text[0] != '\0';
    SDL_strlcpy(app->region, text != NULL ? text : "", sizeof(app->region));
}

void kui_keep_awake(KuiApp app_handle, bool awake) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL || app->awake == awake) return;
    app->awake = awake;
    bool any = false;
    for (KuiApp each = 1; each <= KUI_MAX_APPS && !any; each++) {
        KuiAppRec *other = app_from(each);
        any = other != NULL && other->awake && !other->headless;
    }
    if (app->headless || any != SDL_ScreenSaverEnabled()) return;
    if (any) SDL_DisableScreenSaver();
    else SDL_EnableScreenSaver();
}

void kui_status_bar(KuiApp app_handle, bool shown) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL || app->bar_hidden == !shown) return;
    app->bar_hidden = !shown;
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    if (!app->headless) kui_platform_status_bar(app, shown);
#endif
}

bool kui_status_bar_shown(KuiApp app) { return app_from(app) == NULL || !app_from(app)->bar_hidden; }

void kui_font_default(KuiApp app_handle, int family) {
    KuiAppRec *app = app_from(app_handle);
    if (app != NULL && family >= 0) app->default_family = family;
}

bool kui_kept_awake(KuiApp app) { return app_from(app) != NULL && app_from(app)->awake; }

bool kui_platform_apple_keys(void) {
#if defined(__APPLE__)
    return true;
#else
    return false;
#endif
}

int kui_resolve_mods(int mods) {
    if ((mods & KUI_MOD_PRIMARY) == 0) return mods;
    mods &= ~KUI_MOD_PRIMARY;
#if defined(__APPLE__)
    return mods | KUI_MOD_GUI;
#else
    return mods | KUI_MOD_CTRL;
#endif
}

void kui_app_set_light_adapt(KuiApp app_handle, bool enabled) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->light_adapt = enabled;
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w)) w->light_adapt = enabled;
}

void kui_app_set_app_icon(KuiApp app_handle, const char *path) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    SDL_strlcpy(app->app_icon_path, path != NULL ? path : "", sizeof(app->app_icon_path));
    kui_platform_apply_chrome(app);
}

bool kui_app_running(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->running;
}

void kui_app_stop(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) {
        app->running = false;
        /* stop may come from a worker while an agent is blocked waiting for work. */
        if (app->agent) kui_wake(handle);
    }
}

static void post_queued(KuiApp handle, int msg, void *data, int kind, int step, uint64_t node);

void kui_app_guard_close(KuiApp handle, bool guarded) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->close_guarded == guarded) return;
    app->close_guarded = guarded;
#if defined(SDL_PLATFORM_MACOS)
    kui_native_platform_document_edited(app, guarded);
#endif
}

void kui_app_request_close(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || kui_window_close(app)) return;
    if (app->close_guarded) post_queued(handle, 0, NULL, KUI_EVENT_CLOSE, 0, 0);
    else kui_app_stop(handle);
}

void kui_app_post_open(KuiApp handle) { post_queued(handle, 0, NULL, KUI_EVENT_OPEN, 0, 0); }

void kui_app_post_agent(KuiApp handle) { post_queued(handle, 0, NULL, KUI_EVENT_AGENT, 0, 0); }

void kui_app_post_answer(KuiApp handle) { post_queued(handle, 0, NULL, KUI_EVENT_ANSWER, 0, 0); }

void kui_app_post_command(KuiApp handle, int index) { post_queued(handle, index, NULL, KUI_EVENT_COMMAND, 0, 0); }

bool kui_simulated_time;

/* Timers follow the wall clock, except under kui.testing, where time passes only as frames do. */
static double timer_clock(const KuiAppRec *app) {
    return kui_simulated_time ? app->time_ms : (double)SDL_GetTicksNS() / 1000000.0;
}

int kui_app_timer_every(KuiApp handle, double interval_ms, int msg) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || !isfinite(interval_ms) || interval_ms <= 0.0) return 0;
    for (int i = 0; i < 32; i++) {
        if (app->timers[i].active) continue;
        int id = ++app->next_timer_id;
        if (id <= 0) id = app->next_timer_id = 1;
        app->timers[i].id = id;
        app->timers[i].msg = msg;
        app->timers[i].interval_ms = interval_ms;
        app->timers[i].due_ms = timer_clock(app) + interval_ms;
        app->timers[i].active = true;
        return id;
    }
    return 0;
}

void kui_app_timer_cancel(KuiApp handle, int timer_id) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || timer_id <= 0) return;
    for (int i = 0; i < 32; i++)
        if (app->timers[i].active && app->timers[i].id == timer_id) app->timers[i].active = false;
}

bool kui_app_headless(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->headless && app->live == NULL;
}

bool kui_app_is_agent(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->agent;
}

int kui_app_width(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->width : 0;
}

void *kui_app_native_window(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->window : NULL;
}

int kui_app_height(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->height : 0;
}

double kui_app_scale(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->scale : 1.0;
}

#ifdef __APPLE__
/* The app's loop runs outside AppKit's and UIKit's run loops, which drain the autorelease pool
 * once per event. Without a pool of its own, every autoreleased object a native call makes
 * (images, strings, colors) lives until exit, and a window that redraws at 120 Hz grows by
 * gigabytes an hour. One pool spans each frame, from kui_frame_begin to the end of
 * kui_frame_end, so it nests inside any pool the caller holds around the frame. */
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *pool);
static void frame_pool_open(KuiAppRec *app) {
    if (app->frame_pool == NULL) app->frame_pool = objc_autoreleasePoolPush();
}
static void frame_pool_close(KuiAppRec *app) {
    if (app->frame_pool != NULL) objc_autoreleasePoolPop(app->frame_pool);
    app->frame_pool = NULL;
}
#else
static void frame_pool_open(KuiAppRec *app) { (void)app; }
static void frame_pool_close(KuiAppRec *app) { (void)app; }
#endif

/* Zeroes a record except its style, which style_defaults fills. A string buffer needs only its first
 * byte: every reader stops at the terminator, and the buffers are most of the record. */
static void clear_node_record(KuiNodeRec *node) {
    char *base = (char *)node;
#define SKIP(field) {offsetof(KuiNodeRec, field) + 1, offsetof(KuiNodeRec, field) + sizeof(node->field)}
    static const struct { size_t from, to; } skipped[] = {
        SKIP(key), SKIP(tooltip), SKIP(role), SKIP(hint), SKIP(image_path),
        {offsetof(KuiNodeRec, style), offsetof(KuiNodeRec, style) + sizeof(KuiStyle)}, SKIP(preedit),
    };
#undef SKIP
    /* The ranges have to come in the order of the record. */
    _Static_assert(offsetof(KuiNodeRec, key) < offsetof(KuiNodeRec, tooltip) &&
                   offsetof(KuiNodeRec, tooltip) < offsetof(KuiNodeRec, role) &&
                   offsetof(KuiNodeRec, role) < offsetof(KuiNodeRec, hint) &&
                   offsetof(KuiNodeRec, hint) < offsetof(KuiNodeRec, image_path) &&
                   offsetof(KuiNodeRec, image_path) < offsetof(KuiNodeRec, style) &&
                   offsetof(KuiNodeRec, style) < offsetof(KuiNodeRec, preedit), "clear_node_record");
    size_t at = 0;
    for (size_t i = 0; i < sizeof(skipped) / sizeof(skipped[0]); i++) {
        memset(base + at, 0, skipped[i].from - at);
        at = skipped[i].to;
    }
    memset(base + at, 0, sizeof(*node) - at);
}

static void speak_messages(KuiAppRec *app);

void kui_frame_begin(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->in_frame) {
        return;
    }
    frame_pool_open(app);
    app->frame_start_counter = SDL_GetPerformanceCounter();
    app->in_frame = true;
    kui_remote_take(app);
    kui_focus_frame_begin(app);
    /* Keep only the label links the last frame declared; this frame redeclares its own. */
    int kept = 0;
    for (int i = 0; i < app->label_for_count; i++)
        if (app->label_fors[i].frame + 1 >= app->frame) app->label_fors[kept++] = app->label_fors[i];
    app->label_for_count = kept;
    /* The pointer may have moved since the last frame ended: test it against that frame's finished
     * tree, as CSS :hover does, so a view asking mid-frame sees where the pointer is now. */
    if (app->root >= 0) app->hovered = app->pointer_present ? kui_hover_test(app, app->pointer_x, app->pointer_y) : -1;
    /* The old tree has had its last hit test. Drop oversized storage without
     * copying it. Keep headroom for small fluctuations and leave persistent
     * Yoga, focus and animation state in their separate tables. */
    bool sparse = app->node_capacity >= 256 && app->node_count <= app->node_capacity / 4;
    if (sparse && app->was_sparse) {
        int capacity = 64;
        while (capacity < app->node_count * 2) capacity *= 2;
        KuiNodeRec *smaller = malloc((size_t)capacity * sizeof(*smaller));
        if (smaller != NULL) {
            free(app->nodes);
            app->nodes = smaller;
            app->node_capacity = capacity;
        }
    }
    app->was_sparse = sparse;
    app->node_count = 0;
    node_texts_reset(app);
    app->path_count = 0;
    app->shape_data_count = 0;
    app->text_span_arena_count = 0;
    app->shadow_arena_count = 0;
    app->pending_scope_count = 0;
    app->root = -1;
    app->press_node = -1;
    if (app->native_key_count > 0)
        memset(app->native_key_slots, 0, KUI_NATIVE_KEY_SLOTS * sizeof(*app->native_key_slots));
    app->native_key_count = 0;
}

/* `last_link` is the link before this one in the text `parent`, or -1, and -2 for a node that is no link. */
static KuiNode add_node(KuiAppRec *app, int kind, KuiNode parent, const char *key, int last_link) {
    if (app == NULL || !app->in_frame || app->node_count >= KUI_MAX_NODES) {
        return 0;
    }
    if (app->node_count >= app->node_capacity) {
        /* A record is several kilobytes: doubling a large table would hold megabytes of empty ones. */
        int next = app->node_capacity < 256 ? app->node_capacity * 2 : app->node_capacity + 128;
        if (next > KUI_MAX_NODES) next = KUI_MAX_NODES;
        KuiNodeRec *grown = realloc(app->nodes, (size_t)next * sizeof(KuiNodeRec));
        if (grown == NULL) return 0;
        app->nodes = grown;
        app->node_capacity = next;
    }
    int index = app->node_count;
    /* The index's state record exists from here on, so layout and paint never grow the table. */
    if (index >= app->node_state_capacity) {
        const KuiNodeState *grown = kui_node_state_grow(app, index);
        if (index >= app->node_state_capacity || grown != &app->node_state[index]) return 0;
    }
    KuiNodeRec *node = &app->nodes[index];
    /* Initialize only records this frame uses, immediately before filling them. */
    clear_node_record(node);
    node->text = "";
    node->label = "";
    node->used = true;
    node->generation = 1;
    node->kind = kind;
    node->parent = -1;
    node->first_child = -1;
    node->last_child = -1;
    node->next_sibling = -1;
    node->transform = (KuiTransform){1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    style_defaults(&node->style);
    default_role(kind, node->role);
    if (key != NULL) {
        char shortened[KUI_KEY_CAP];
        const char *stored = kui_stored_key(key, shortened);
        SDL_strlcpy(node->key, stored, sizeof(node->key));
        /* The app reads back the key it gave. */
        node->long_key = stored != key ? node_text_store(app, key, strlen(key)) : NULL;
    }

    if (kind == KUI_SCROLL) {
        node->clip = true;
    }
    if (parent == 0) {
        if (app->root >= 0) {
            return 0;
        }
        app->root = index;
    } else {
        int p = index_of(app, parent);
        if (p < 0 || app->root < 0) {
            node->used = false;
            return 0;
        }
        node->parent = p;
        KuiNodeRec *parent_node = &app->nodes[p];
        if (last_link != -2) {
            node->sibling_ordinal = last_link < 0 ? 1 : app->nodes[last_link].sibling_ordinal + 1;
            if (last_link < 0) parent_node->first_link = index;
            else app->nodes[last_link].next_sibling = index;
        } else if (parent_node->last_child >= 0) {
            app->nodes[parent_node->last_child].next_sibling = index;
        } else {
            parent_node->first_child = index;
        }
        if (last_link == -2) {
            node->sibling_ordinal = kui_next_ordinal(parent_node, kind);
            parent_node->last_child = index;
        }
    }
    app->node_count++;
    kui_focus_node_built(app, index);
    return handle_of(index);
}

KuiNode kui_node(KuiApp handle, int kind, KuiNode parent, const char *key) {
    return add_node(app_from(handle), kind, parent, key, -2);
}

bool kui_is_link(const KuiNodeRec *node) { return node->link_end > 0; }

/* Makes the node of a link in the text `at`. Spans that touch and send one message are one link, such as
 * the bold and the plain half of a title. */
static void add_link(KuiAppRec *app, int at, const KuiTextSpan *span) {
    if (app->dom != NULL || span->message == 0 || span->start < 0 || span->end <= span->start) return;
    int last = -1;
    for (int link = app->nodes[at].first_link; link > 0; link = app->nodes[link].next_sibling) last = link;
    if (last >= 0 && app->nodes[last].msg == span->message && app->nodes[last].link_end == span->start) {
        app->nodes[last].link_end = span->end;
        return;
    }
    char key[KUI_KEY_CAP + 16] = "";
    if (app->nodes[at].key[0] != '\0')
        SDL_snprintf(key, sizeof(key), "%s/%d", app->nodes[at].key, last < 0 ? 1 : app->nodes[last].sibling_ordinal + 1);
    int index = index_of(app, add_node(app, KUI_BOX, handle_of(at), key, last));
    if (index < 0) return;
    KuiNodeRec *link = &app->nodes[index];
    link->msg = span->message;
    link->link_start = span->start;
    link->link_end = span->end;
    SDL_strlcpy(link->role, "link", sizeof(link->role));
}

/* The place is the widest line of the link: a link that wraps has other words in the box around it, and
 * a press on the middle must reach it. */
void kui_link_place(KuiAppRec *app, int index) {
    KuiNodeRec *link = &app->nodes[index];
    const KuiNodeRec *text = &app->nodes[link->parent];
    int length = (int)strlen(text->text);
    int start = link->link_start < length ? link->link_start : length;
    int end = link->link_end < length ? link->link_end : length;
    if (link->label[0] == '\0' && end > start) {
        const char *label = node_text_store(app, text->text + start, (size_t)(end - start));
        if (label != NULL) link->label = label;
    }
    KuiNodeState *state = kui_node_state(app, index);
    unsigned long long hash = kui_hash_bytes(kui_node_state(app, link->parent)->node_hash, &text->w, sizeof(text->w));
    hash = kui_hash_bytes(hash, &link->link_start, sizeof(link->link_start));
    hash = kui_hash_bytes(hash, &link->link_end, sizeof(link->link_end)) | 1;
    if (hash != state->link_hash) {
        state->link_hash = hash;
        memset(state->link_rect, 0, sizeof(state->link_rect));
        int lines = kui_text_node_ranges(app, text, start, end);
        for (int i = 0; i < lines; i++) {
            const float *line = app->range_rects[i];
            if (line[2] <= state->link_rect[2]) continue;
            state->link_rect[0] = line[0] - text->x;
            state->link_rect[1] = line[1] - text->y;
            state->link_rect[2] = line[2];
            state->link_rect[3] = line[3];
        }
    }
    link->x = text->x + state->link_rect[0];
    link->y = text->y + state->link_rect[1];
    link->w = state->link_rect[2];
    link->h = state->link_rect[3];
    link->transform = text->transform;
    link->ancestor_scroll_x = text->ancestor_scroll_x;
    link->ancestor_scroll_y = text->ancestor_scroll_y;
    kui_mirror_link(app, text, link);
}

void kui_links_place(KuiAppRec *app) {
    for (int i = 0; i < app->node_count; i++)
        if (app->nodes[i].used && kui_is_link(&app->nodes[i])) kui_link_place(app, i);
}

bool kui_nodes_full(KuiApp handle) {
    const KuiAppRec *app = app_from(handle);
    return app != NULL && app->node_count >= KUI_MAX_NODES;
}

KuiNode kui_node_find(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0') return 0;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    int found = keyed_node(app, key);
    return found > 0 ? handle_of(found - 1) : 0;
}

int kui_node_index(KuiAppRec *app, const char *key) { return index_of(app, kui_node_find(app->handle, key)); }

/* A key as a set. The key index keeps only the first node for a repeated key (and marks it
 * ambiguous), so a rule-scoped lookup walks the tree: CSS selectors resolve against the whole
 * document, and an animation declared for a class of elements starts on every one of them. */
int kui_node_key_count(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0') return 0;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    int count = 0;
    for (int i = 0; i < app->node_count; i++) {
        if (app->nodes[i].used && strcmp(app->nodes[i].key, key) == 0) count++;
    }
    return count;
}

KuiNode kui_node_key_at(KuiApp handle, const char *key, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || key[0] == '\0' || index < 0) return 0;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    for (int i = 0; i < app->node_count; i++) {
        if (!app->nodes[i].used || strcmp(app->nodes[i].key, key) != 0) continue;
        if (index-- == 0) return handle_of(i);
    }
    return 0;
}

bool kui_node_key_focused(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && kui_focus_key_held(app, key);
}

void kui_node_cursor_image(KuiApp handle, KuiNode node_handle, const char *path,
                           double hotspot_x, double hotspot_y) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) return;
    KuiStyle *style = &app->nodes[index].style;
    snprintf(style->cursor_image, sizeof(style->cursor_image), "%s", path != NULL ? path : "");
    style->cursor_hotspot_x = hotspot_x;
    style->cursor_hotspot_y = hotspot_y;
}

KuiNode kui_node_parent(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? handle_of(app->nodes[index].parent) : 0;
}

bool kui_node_reparent(KuiApp handle, KuiNode child_handle, KuiNode parent_handle) {
    KuiAppRec *app = app_from(handle);
    int child = index_of(app, child_handle);
    int new_parent = index_of(app, parent_handle);
    if (app == NULL || child < 0 || new_parent < 0 || child == new_parent || child == app->root) {
        return false;
    }
    for (int p = new_parent; p >= 0; p = app->nodes[p].parent) {
        if (p == child) return false;
    }
    int old_parent = app->nodes[child].parent;
    if (old_parent == new_parent && app->nodes[old_parent].last_child == child) return true;
    if (old_parent >= 0) {
        KuiNodeRec *old = &app->nodes[old_parent];
        int previous = -1;
        for (int c = old->first_child; c >= 0; c = app->nodes[c].next_sibling) {
            if (c == child) break;
            previous = c;
        }
        if (old->first_child == child) old->first_child = app->nodes[child].next_sibling;
        if (previous >= 0) app->nodes[previous].next_sibling = app->nodes[child].next_sibling;
        if (old->last_child == child) old->last_child = previous;
    }
    KuiNodeRec *node = &app->nodes[child];
    KuiNodeRec *parent = &app->nodes[new_parent];
    node->parent = new_parent;
    node->next_sibling = -1;
    node->sibling_ordinal = kui_next_ordinal(parent, node->kind);
    if (parent->last_child >= 0) app->nodes[parent->last_child].next_sibling = child;
    else parent->first_child = child;
    parent->last_child = child;
    kui_node_invalidate_identity(app, child);
    return true;
}

double kui_node_get_f32(KuiApp handle, KuiNode node_handle, int prop) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) return 0.0;
    return style_prop(&app->nodes[index].style, prop);
}

void kui_node_f32(KuiApp handle, KuiNode node_handle, int prop, double value) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    KuiStyle *s = &app->nodes[index].style;
    if (prop >= KUI_PROP_LINEAR_STOP_BASE && prop < KUI_PROP_LINEAR_STOP_BASE + 48) {
        int at = prop - KUI_PROP_LINEAR_STOP_BASE;
        s->linear_stops[at] = isfinite(value) ? (float)value : 0;
        if (at + 1 > s->linear_count) s->linear_count = at + 1;
        return;
    }
    if (prop >= KUI_PROP_SHADOW_LAYER_BASE && prop < KUI_PROP_SHADOW_LAYER_BASE + 6 * 16) {
        if ((prop - KUI_PROP_SHADOW_LAYER_BASE) % 6 == 0) return;
        KuiShadowLayer *layer = node_shadow_layer(app, &app->nodes[index], s->shadow_page + (prop - KUI_PROP_SHADOW_LAYER_BASE) / 6);
        if (layer == NULL) return;
        double finite = isfinite(value) ? value : 0.0;
        switch ((prop - KUI_PROP_SHADOW_LAYER_BASE) % 6) {
        case 1: layer->x = finite; break;
        case 2: layer->y = finite; break;
        case 3: layer->blur = finite; break;
        case 4: layer->spread = finite; break;
        case 5: {
            int flags = isfinite(value) && value > 0.0 ? (int)value : 0;
            layer->inset = (flags & 1) != 0;
            layer->when = flags >> 1;
            break;
        }
        default: break;
        }
        return;
    }
    if (prop >= KUI_PROP_SVG_DASH_BASE && prop < KUI_PROP_SVG_DASH_BASE + 4) {
        s->svg_dash[prop - KUI_PROP_SVG_DASH_BASE] = isfinite(value) && value >= 0.0 ? value : 0.0;
        return;
    }
    if (prop >= KUI_PROP_BACKDROP_MATRIX_BASE && prop < KUI_PROP_BACKDROP_MATRIX_BASE + 12) {
        s->backdrop_matrix[prop - KUI_PROP_BACKDROP_MATRIX_BASE] = isfinite(value) ? value : 0.0;
        s->has_backdrop_matrix = true;
        return;
    }
    switch (prop) {
    case KUI_PROP_TRANSITION_FILL:
        s->transition_fill = value != 0.0;
        break;
    case KUI_PROP_TRANSITION_OPACITY:
        s->transition_opacity = value != 0.0;
        break;
    case KUI_PROP_TRANSITION_RADIUS:
        s->transition_radius = value != 0.0;
        break;
    case KUI_PROP_TRANSITION_LAYOUT:
        s->transition_layout = value != 0.0;
        break;
    case KUI_PROP_TRANSITION_SHADOW:
        s->transition_shadow = value != 0.0;
        break;
    case KUI_PROP_TRANSITION_TRANSFORM:
        s->transition_transform = value != 0.0;
        break;
    case KUI_PROP_TRANSITION_BASIS:
        s->transition_basis = value != 0.0;
        break;
    case KUI_PROP_POINTER_EVENTS:
        s->no_pointer_events = value > 0.0;
        s->pointer_events_auto = value < 0.0;
        break;
    case KUI_PROP_HOVER_POINTER_EVENTS:
        s->hover_pointer_events = value != 0.0;
        break;
    case KUI_PROP_VISIBILITY_HIDDEN: s->visibility_hidden = value != 0.0; break;
    case KUI_PROP_HOVER_VISIBLE: s->hover_visible = value != 0.0; break;
    case KUI_PROP_SVG_CSS_TRANSFORM: s->svg_css_transform = value != 0.0; break;
    case KUI_PROP_FOCUS_PADDING_LEFT:
    case KUI_PROP_FOCUS_PADDING_TOP:
    case KUI_PROP_FOCUS_PADDING_RIGHT:
    case KUI_PROP_FOCUS_PADDING_BOTTOM:
        s->focus_padding_side[prop - KUI_PROP_FOCUS_PADDING_LEFT] = isfinite(value) ? value : 0.0;
        s->has_focus_padding_side[prop - KUI_PROP_FOCUS_PADDING_LEFT] = true;
        break;
    case KUI_PROP_FOCUS_TRANSLATE_Y_PERCENT:
        s->focus_translate_y_percent = isfinite(value) ? value : 0.0;
        s->has_focus_translate_y_percent = true;
        break;
    case KUI_PROP_HOVER_Z_INDEX:
        s->hover_z_index = (int)value;
        s->has_hover_z_index = true;
        break;
    case KUI_PROP_HOVER_ELSEWHERE:
        s->hover_elsewhere = value != 0.0;
        break;
    case KUI_PROP_HOVER_ELSEWHERE_SCALE:
        s->hover_elsewhere_scale = isfinite(value) && value > 0.0 ? value : 0.0;
        break;
    case KUI_PROP_HOVER_FILTER_BLUR:
        s->hover_filter_blur = fmax(0.0, value);
        s->has_hover_filter_blur = true;
        break;
    case KUI_PROP_HOVER_ELSEWHERE_BLUR:
        s->hover_elsewhere_blur = isfinite(value) && value >= 0.0 ? value : 0.0;
        break;
    case KUI_PROP_TRANSFORM_ORIGIN_X:
        s->transform_origin_x = value;
        break;
    case KUI_PROP_TRANSFORM_ORIGIN_Y:
        s->transform_origin_y = value;
        break;
    case KUI_PROP_GUTTER_WIDTH:
        s->gutter_width = isfinite(value) && value > 0.0 ? value : 0.0;
        break;
    case KUI_PROP_TRANSFORM_ORIGIN_X_PX:
        s->transform_origin_x_px = value;
        break;
    case KUI_PROP_TRANSFORM_ORIGIN_Y_PX:
        s->transform_origin_y_px = value;
        break;
    case KUI_PROP_WIDTH:
        s->width = value;
        s->has_width_percent = false;
        break;
    case KUI_PROP_WIDTH_PERCENT:
        if (isfinite(value) && value >= 0.0) {
            s->width_percent = value;
            s->has_width_percent = true;
            s->width = 0.0;
        } else {
            s->has_width_percent = false;
        }
        break;
    case KUI_PROP_HEIGHT:
        s->height = value;
        s->has_height_percent = false;
        break;
    case KUI_PROP_HEIGHT_PERCENT:
        if (isfinite(value) && value >= 0.0) {
            s->height_percent = value;
            s->has_height_percent = true;
            s->height = 0.0;
        } else {
            s->has_height_percent = false;
        }
        break;
    case KUI_PROP_MIN_WIDTH:
        s->min_width = value;
        s->has_min_width_percent = false;
        break;
    case KUI_PROP_MIN_WIDTH_PERCENT:
        if (isfinite(value) && value >= 0.0) {
            s->min_width_percent = value;
            s->has_min_width_percent = true;
            s->min_width = 0.0;
        } else {
            s->has_min_width_percent = false;
        }
        break;
    case KUI_PROP_MIN_HEIGHT:
        s->min_height = value;
        s->has_min_height_percent = false;
        break;
    case KUI_PROP_MIN_HEIGHT_PERCENT:
        if (isfinite(value) && value >= 0.0) {
            s->min_height_percent = value;
            s->has_min_height_percent = true;
            s->min_height = 0.0;
        } else {
            s->has_min_height_percent = false;
        }
        break;
    case KUI_PROP_MAX_WIDTH:
        s->max_width = value;
        s->has_max_width_percent = false;
        break;
    case KUI_PROP_MAX_WIDTH_PERCENT:
        if (isfinite(value) && value >= 0.0) {
            s->max_width_percent = value;
            s->has_max_width_percent = true;
            s->max_width = 0.0;
        } else {
            s->has_max_width_percent = false;
        }
        break;
    case KUI_PROP_MAX_HEIGHT:
        s->max_height = value;
        s->has_max_height_percent = false;
        break;
    case KUI_PROP_MAX_HEIGHT_PERCENT:
        if (isfinite(value) && value >= 0.0) {
            s->max_height_percent = value;
            s->has_max_height_percent = true;
            s->max_height = 0.0;
        } else {
            s->has_max_height_percent = false;
        }
        break;
    case KUI_PROP_PADDING_LEFT:
        s->explicit_left = true;
        s->padding[0] = value;
        break;
    case KUI_PROP_PADDING_TOP:
        s->padding[1] = value;
        break;
    case KUI_PROP_PADDING_RIGHT:
        s->explicit_right = true;
        s->padding[2] = value;
        break;
    case KUI_PROP_PADDING_BOTTOM:
        s->padding[3] = value;
        break;
    case KUI_PROP_MARGIN_LEFT:
        s->margin[0] = value;
        break;
    case KUI_PROP_MARGIN_TOP:
        s->margin[1] = value;
        break;
    case KUI_PROP_MARGIN_RIGHT:
        s->margin[2] = value;
        break;
    case KUI_PROP_MARGIN_BOTTOM:
        s->margin[3] = value;
        break;
    case KUI_PROP_GAP:
        s->gap = value;
        s->row_gap = value;
        s->column_gap = value;
        break;
    case KUI_PROP_ROW_GAP:
        s->row_gap = value;
        break;
    case KUI_PROP_COLUMN_GAP:
        s->column_gap = value;
        break;
    case KUI_PROP_FLEX_GROW:
        s->flex_grow = value;
        break;
    case KUI_PROP_FLEX_SHRINK:
        s->flex_shrink = value;
        break;
    case KUI_PROP_FLEX_BASIS:
        s->flex_basis = value;
        break;
    case KUI_PROP_BORDER_LEFT:
        s->border[0] = value;
        break;
    case KUI_PROP_BORDER_TOP:
        s->border[1] = value;
        break;
    case KUI_PROP_BORDER_RIGHT:
        s->border[2] = value;
        break;
    case KUI_PROP_BORDER_BOTTOM:
        s->border[3] = value;
        break;
    case KUI_PROP_RADIUS_TL:
        s->radius[0] = value;
        break;
    case KUI_PROP_RADIUS_TR:
        s->radius[1] = value;
        break;
    case KUI_PROP_RADIUS_BL:
        s->radius[2] = value;
        break;
    case KUI_PROP_RADIUS_BR:
        s->radius[3] = value;
        break;
    case KUI_PROP_OPACITY:
        s->opacity = value;
        break;
    case KUI_PROP_HOVER_OPACITY:
        s->hover_opacity = value;
        s->has_hover_opacity = true;
        break;
    case KUI_PROP_ACTIVE_OPACITY:
        s->active_opacity = value;
        s->has_active_opacity = true;
        break;
    case KUI_PROP_HOVER_RADIUS:
        s->hover_radius = value;
        s->has_hover_radius = true;
        break;
    case KUI_PROP_ACTIVE_RADIUS:
        s->active_radius = value;
        s->has_active_radius = true;
        break;
    case KUI_PROP_HOVER_WIDTH_PERCENT:
        s->hover_width_percent = value;
        s->has_hover_width_percent = isfinite(value) && value >= 0;
        break;
    case KUI_PROP_HOVER_WIDTH:
        s->hover_width = value;
        s->has_hover_width = true;
        break;
    case KUI_PROP_HOVER_LETTER_SPACING:
        s->hover_letter_spacing = value;
        s->has_hover_letter_spacing = isfinite(value);
        break;
    case KUI_PROP_ACTIVE_WIDTH:
        s->active_width = value;
        s->has_active_width = true;
        break;
    case KUI_PROP_HOVER_HEIGHT:
        s->hover_height = value;
        s->has_hover_height = true;
        break;
    case KUI_PROP_ACTIVE_HEIGHT:
        s->active_height = value;
        s->has_active_height = true;
        break;
    case KUI_PROP_HOVER_PADDING:
        s->hover_padding = value;
        s->has_hover_padding = true;
        break;
    case KUI_PROP_ACTIVE_PADDING:
        s->active_padding = value;
        s->has_active_padding = true;
        break;
    case KUI_PROP_HOVER_MARGIN:
        s->hover_margin = value;
        s->has_hover_margin = true;
        break;
    case KUI_PROP_ACTIVE_MARGIN:
        s->active_margin = value;
        s->has_active_margin = true;
        break;
    case KUI_PROP_FONT_FAMILY:
        s->font_family = (int)value; break;
    case KUI_PROP_HOVER_SHADOW_COLOR:
        s->hover_shadow_color = (uint32_t)value; s->has_hover_shadow = true; break;
    case KUI_PROP_ACTIVE_SHADOW_COLOR:
        s->active_shadow_color = (uint32_t)value; s->has_active_shadow = true; break;
    case KUI_PROP_HOVER_SHADOW_X:
        s->hover_shadow_x = value; s->has_hover_shadow = true; break;
    case KUI_PROP_ACTIVE_SHADOW_X:
        s->active_shadow_x = value; s->has_active_shadow = true; break;
    case KUI_PROP_HOVER_SHADOW_Y:
        s->hover_shadow_y = value; s->has_hover_shadow = true; break;
    case KUI_PROP_ACTIVE_SHADOW_Y:
        s->active_shadow_y = value; s->has_active_shadow = true; break;
    case KUI_PROP_HOVER_SHADOW_BLUR:
        s->hover_shadow_blur = value; s->has_hover_shadow = true; break;
    case KUI_PROP_ACTIVE_SHADOW_BLUR:
        s->active_shadow_blur = value; s->has_active_shadow = true; break;
    case KUI_PROP_HOVER_SHADOW_SPREAD:
        s->hover_shadow_spread = value; s->has_hover_shadow = true; break;
    case KUI_PROP_ACTIVE_SHADOW_SPREAD:
        s->active_shadow_spread = value; s->has_active_shadow = true; break;
    case KUI_PROP_HOVER_MIN_WIDTH:
        s->hover_min_width = value; s->has_hover_min_width = true; break;
    case KUI_PROP_ACTIVE_MIN_WIDTH:
        s->active_min_width = value; s->has_active_min_width = true; break;
    case KUI_PROP_HOVER_MIN_HEIGHT:
        s->hover_min_height = value; s->has_hover_min_height = true; break;
    case KUI_PROP_ACTIVE_MIN_HEIGHT:
        s->active_min_height = value; s->has_active_min_height = true; break;
    case KUI_PROP_HOVER_MAX_WIDTH:
        s->hover_max_width = value; s->has_hover_max_width = true; break;
    case KUI_PROP_ACTIVE_MAX_WIDTH:
        s->active_max_width = value; s->has_active_max_width = true; break;
    case KUI_PROP_HOVER_MAX_HEIGHT:
        s->hover_max_height = value; s->has_hover_max_height = true; break;
    case KUI_PROP_ACTIVE_MAX_HEIGHT:
        s->active_max_height = value; s->has_active_max_height = true; break;
    case KUI_PROP_HOVER_PADDING_LEFT:
        s->hover_padding_side[0] = value; s->has_hover_padding_side[0] = true; break;
    case KUI_PROP_HOVER_PADDING_TOP:
        s->hover_padding_side[1] = value; s->has_hover_padding_side[1] = true; break;
    case KUI_PROP_HOVER_PADDING_RIGHT:
        s->hover_padding_side[2] = value; s->has_hover_padding_side[2] = true; break;
    case KUI_PROP_HOVER_PADDING_BOTTOM:
        s->hover_padding_side[3] = value; s->has_hover_padding_side[3] = true; break;
    case KUI_PROP_ACTIVE_PADDING_LEFT:
        s->active_padding_side[0] = value; s->has_active_padding_side[0] = true; break;
    case KUI_PROP_ACTIVE_PADDING_TOP:
        s->active_padding_side[1] = value; s->has_active_padding_side[1] = true; break;
    case KUI_PROP_ACTIVE_PADDING_RIGHT:
        s->active_padding_side[2] = value; s->has_active_padding_side[2] = true; break;
    case KUI_PROP_ACTIVE_PADDING_BOTTOM:
        s->active_padding_side[3] = value; s->has_active_padding_side[3] = true; break;
    case KUI_PROP_HOVER_MARGIN_LEFT:
        s->hover_margin_side[0] = value; s->has_hover_margin_side[0] = true; break;
    case KUI_PROP_HOVER_MARGIN_TOP:
        s->hover_margin_side[1] = value; s->has_hover_margin_side[1] = true; break;
    case KUI_PROP_HOVER_MARGIN_RIGHT:
        s->hover_margin_side[2] = value; s->has_hover_margin_side[2] = true; break;
    case KUI_PROP_HOVER_MARGIN_BOTTOM:
        s->hover_margin_side[3] = value; s->has_hover_margin_side[3] = true; break;
    case KUI_PROP_ACTIVE_MARGIN_LEFT:
        s->active_margin_side[0] = value; s->has_active_margin_side[0] = true; break;
    case KUI_PROP_ACTIVE_MARGIN_TOP:
        s->active_margin_side[1] = value; s->has_active_margin_side[1] = true; break;
    case KUI_PROP_ACTIVE_MARGIN_RIGHT:
        s->active_margin_side[2] = value; s->has_active_margin_side[2] = true; break;
    case KUI_PROP_ACTIVE_MARGIN_BOTTOM:
        s->active_margin_side[3] = value; s->has_active_margin_side[3] = true; break;
    case KUI_PROP_HOVER_TRANSLATE_X:
        s->hover_translate_x = value;
        s->has_hover_translate_x = true;
        break;
    case KUI_PROP_ACTIVE_TRANSLATE_X:
        s->active_translate_x = value;
        s->has_active_translate_x = true;
        break;
    case KUI_PROP_HOVER_TRANSLATE_Y:
        s->hover_translate_y = value;
        s->has_hover_translate_y = true;
        break;
    case KUI_PROP_ACTIVE_TRANSLATE_Y:
        s->active_translate_y = value;
        s->has_active_translate_y = true;
        break;
    case KUI_PROP_SHADOW_Y:
        s->shadow_y = value;
        break;
    case KUI_PROP_SHADOW_X:
        s->shadow_x = value;
        break;
    case KUI_PROP_SHADOW_SPREAD:
        s->shadow_spread = value;
        break;
    case KUI_PROP_SHADOW2_X:
        s->shadow2_x = value;
        break;
    case KUI_PROP_SHADOW2_Y:
        s->shadow2_y = value;
        break;
    case KUI_PROP_SHADOW2_BLUR:
        s->shadow2_blur = value;
        break;
    case KUI_PROP_SHADOW2_SPREAD:
        s->shadow2_spread = value;
        break;
    case KUI_PROP_SHADOW_INSET:
        s->shadow_inset = value != 0.0;
        break;
    case KUI_PROP_SHADOW2_INSET:
        s->shadow2_inset = value != 0.0;
        break;
    case KUI_PROP_SHADOW3_X:
        s->shadow3_x = value;
        break;
    case KUI_PROP_SHADOW3_Y:
        s->shadow3_y = value;
        break;
    case KUI_PROP_SHADOW3_BLUR:
        s->shadow3_blur = value;
        break;
    case KUI_PROP_SHADOW3_SPREAD:
        s->shadow3_spread = value;
        break;
    case KUI_PROP_SHADOW3_INSET:
        s->shadow3_inset = value != 0.0;
        break;
    case KUI_PROP_HOVER_ROTATE:
        s->hover_rotate = isfinite(value) ? value : 0.0;
        s->has_hover_rotate = true;
        break;
    case KUI_PROP_ACTIVE_ROTATE:
        s->active_rotate = isfinite(value) ? value : 0.0;
        s->has_active_rotate = true;
        break;
    case KUI_PROP_FOCUS_ROTATE:
        s->focus_rotate = isfinite(value) ? value : 0.0;
        s->has_focus_rotate = true;
        break;
    case KUI_PROP_FOCUS_TRANSLATE_X:
        s->focus_translate_x = isfinite(value) ? value : 0.0;
        s->has_focus_translate_x = true;
        break;
    case KUI_PROP_FOCUS_TRANSLATE_Y:
        s->focus_translate_y = isfinite(value) ? value : 0.0;
        s->has_focus_translate_y = true;
        break;
    case KUI_PROP_FOCUS_OPACITY:
        s->has_focus_opacity = isfinite(value);
        s->focus_opacity = (float)fmax(0.0, fmin(value, 1.0));
        break;
    case KUI_PROP_FOCUS_SCALE:
        s->focus_scale = isfinite(value) && value > 0.0 ? value : 0.0;
        s->has_focus_scale = true;
        break;
    case KUI_PROP_FOCUS_MS:
        s->focus_ms = isfinite(value) && value > 0.0 ? value : 0.0;
        break;
    case KUI_PROP_FOCUS_EASING:
        s->focus_easing = (int)value;
        break;
    case KUI_PROP_START_OPACITY:
        s->start_opacity = isfinite(value) ? fmin(1.0, fmax(0.0, value)) : 1.0;
        s->has_start_opacity = isfinite(value);
        break;
    case KUI_PROP_START_SCALE:
        s->start_visual_scale = isfinite(value) && value > 0.0 ? value : 1.0;
        s->has_start_visual_scale = isfinite(value) && value > 0.0;
        break;
    case KUI_PROP_START_DX:
        s->start_dx = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_START_DY:
        s->start_dy = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_HOVER_SCALE:
        s->hover_visual_scale = isfinite(value) && value > 0.0 ? value : 1.0;
        s->has_hover_visual_scale = true;
        break;
    case KUI_PROP_ACTIVE_SCALE:
        s->active_visual_scale = isfinite(value) && value > 0.0 ? value : 1.0;
        s->has_active_visual_scale = true;
        break;
    case KUI_PROP_SVG_DASH_PHASE: s->svg_dash_phase = isfinite(value) ? value - floor(value) : 0; break;
    case KUI_PROP_IMAGE_BRIGHTNESS: s->image_brightness = fmax(0, value); break;
    case KUI_PROP_ROTATE_Y: s->rotate_y = value; break;
    case KUI_PROP_PERSPECTIVE: s->perspective = isfinite(value) && value > 0.0 ? value : 0.0; break;
    case KUI_PROP_HOVER_ROTATE_X:
        s->has_hover_rotate_x = isfinite(value);
        s->hover_rotate_x = (float)value;
        break;
    case KUI_PROP_LOCAL_TRANSLATE_X: s->local_translate_x = value != 0; break;
    case KUI_PROP_SCALED_TRANSLATION: s->scaled_translation = value != 0; break;
    case KUI_PROP_HOVER_BRIGHTNESS: s->has_hover_brightness = value >= 0; s->hover_brightness = (float)value; break;
    case KUI_PROP_ACTIVE_BRIGHTNESS: s->has_active_brightness = value >= 0; s->active_brightness = (float)value; break;
    case KUI_PROP_MIX_BLEND_MODE: s->mix_blend_mode = value >= 1.0 && value <= 15.0 ? (int)(value + 0.5) : 0; break;
    case KUI_PROP_ANIMATION_REPLACES_TRANSFORM: s->animation_replaces_transform = value != 0; break;
    case KUI_PROP_FILE_PICKER: s->file_picker = value != 0; break;
    case KUI_PROP_VERTICAL_LR: s->vertical_lr = value != 0; break;
    case KUI_PROP_TEXT_PAINT_X: s->text_paint_x = isfinite(value) ? (float)value : 0; break;
    case KUI_PROP_TEXT_STROKE_WIDTH: s->text_stroke_width = isfinite(value) ? (float)fmax(0, value) : 0; break;
    case KUI_PROP_FOCUS_BORDER_WIDTH: s->focus_border_width = value; s->has_focus_border_width = true; break;
    case KUI_PROP_FOCUS_WIDTH: s->focus_width = value; s->has_focus_width = true; break;
    case KUI_PROP_HOVER_TRANSLATE_Z: s->hover_translate_z = (float)value; s->has_hover_translate_z = isfinite(value); break;
    case KUI_PROP_ACTIVE_TRANSLATE_Z: s->active_translate_z = (float)value; s->has_active_translate_z = isfinite(value); break;
    case KUI_PROP_ACTIVE_ROTATE_X: s->active_rotate_x = (float)value; s->has_active_rotate_x = isfinite(value); break;
    case KUI_PROP_TRANSLATE_Z_FIRST: s->translate_z_first = value != 0; break;
    case KUI_PROP_ROTATE_X_FIRST: s->rotate_x_first = value != 0; break;
    case KUI_PROP_ROTATE_X: s->has_3d_transform = true; s->base_rotate_x = s->rotate_x = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSLATE_Z: s->has_3d_transform = true; s->base_translate_z = s->translate_z = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_PRESERVE_3D: s->preserve_3d = value != 0.0; break;
    case KUI_PROP_SVG_DASH_COUNT: s->svg_dash_count = value >= 1.0 && value <= 4.0 ? (int)value : 0; break;
    case KUI_PROP_SVG_DASH_OFFSET: s->svg_offset_set = true; s->svg_dash[4] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSITION_ON_HOVER: s->transition_on_hover = value != 0.0; break;
    case KUI_PROP_TRANSITION_ON_PRESS: s->transition_on_press = value != 0.0; break;
    case KUI_PROP_SHADOW_LAYER_PAGE: s->shadow_page = value >= 0.0 && value <= INT_MAX - 16 ? (int)value : 0; break;
    case KUI_PROP_TRANSITION_FILTER: s->transition_filter = value != 0.0; break;
    case KUI_PROP_ACCENT: s->accent_paint = isfinite(value) ? (int)value & 3 : 0; break;
    case KUI_PROP_FILTER_GRAYSCALE: s->grayscale = isfinite(value) ? fmin(1.0, fmax(0.0, value)) : 0.0; break;
    case KUI_PROP_HOVER_ROTATE_Y: s->hover_rotate_y = value; s->has_hover_rotate_y = true; break;
    case KUI_PROP_SKEW_X: s->base_skew_x = s->skew_x = value; break;
    case KUI_PROP_HOVER_SKEW_X: s->hover_skew_x = value; s->has_hover_skew_x = true; break;
    case KUI_PROP_FOCUS_OR_FILLED: s->focus_or_filled = value != 0; break;
    case KUI_PROP_SHADOW_OUTSIDE: s->shadow_outside = value != 0; break;
    case KUI_PROP_BACKFACE_HIDDEN: s->backface_hidden = value != 0; break;
    case KUI_PROP_HOVER_TEXT_DECORATION: s->hover_decoration = (int)value; break;
    case KUI_PROP_TEXT_TRANSFORM: s->text_transform = (int)value; break;
    case KUI_PROP_SCALE_X:
        s->scale_x = isfinite(value) ? value : 1.0;
        break;
    case KUI_PROP_SCALE_Y:
        s->scale_y = isfinite(value) ? value : 1.0;
        break;
    case KUI_PROP_HOVER_SCALE_X:
        s->hover_scale_x = isfinite(value) ? value : 1.0;
        s->has_hover_scale_x = true;
        break;
    case KUI_PROP_HOVER_SCALE_Y:
        s->hover_scale_y = isfinite(value) ? value : 1.0;
        s->has_hover_scale_y = true;
        break;
    case KUI_PROP_ACTIVE_SCALE_X:
        s->active_scale_x = isfinite(value) ? value : 1.0;
        s->has_active_scale_x = true;
        break;
    case KUI_PROP_ACTIVE_SCALE_Y:
        s->active_scale_y = isfinite(value) ? value : 1.0;
        s->has_active_scale_y = true;
        break;
    /* A negative basis is auto, the sentinel flex_basis already uses. */
    case KUI_PROP_HOVER_FLEX_BASIS:
        if (isfinite(value)) {
            s->hover_flex_basis = value < 0.0 ? -1.0 : value;
            s->has_hover_flex_basis = true;
        }
        break;
    case KUI_PROP_ACTIVE_FLEX_BASIS:
        if (isfinite(value)) {
            s->active_flex_basis = value < 0.0 ? -1.0 : value;
            s->has_active_flex_basis = true;
        }
        break;
    case KUI_PROP_TRANSITION_MS:
        s->transition_ms = value;
        break;
    case KUI_PROP_TRANSITION_FILL_MS:
        s->fill_transition_ms = value;
        s->has_fill_transition_ms = isfinite(value) && value >= 0;
        break;
    case KUI_PROP_HOVER_TRANSITION_DELAY_MS:
        s->hover_transition_delay_ms = value;
        s->has_hover_transition_delay = true;
        break;
    case KUI_PROP_TRANSITION_DELAY_MS:
        s->transition_delay_ms = value;
        break;
    case KUI_PROP_TRANSITION_EASING:
        s->transition_easing = (int)value;
        break;
    case KUI_PROP_BORDER_LEFT_COLOR:
        s->border_side_color[0] = (uint32_t)value;
        break;
    case KUI_PROP_BORDER_TOP_COLOR:
        s->border_side_color[1] = (uint32_t)value;
        break;
    case KUI_PROP_BORDER_RIGHT_COLOR:
        s->border_side_color[2] = (uint32_t)value;
        break;
    case KUI_PROP_BORDER_BOTTOM_COLOR:
        s->border_side_color[3] = (uint32_t)value;
        break;
    case KUI_PROP_SHADOW_BLUR:
        s->shadow_blur = value;
        break;
    case KUI_PROP_FONT_SIZE:
        s->font_size = value;
        break;
    case KUI_PROP_FONT_WEIGHT:
        s->font_weight = isfinite(value) && value > 0.0 ? (int)fmax(1.0, fmin(1000.0, value)) : 400;
        break;
    case KUI_PROP_LINE_HEIGHT:
        s->line_height = value;
        break;
    case KUI_PROP_WHITE_SPACE:
        s->white_space = value >= 0.0 && value <= KUI_WHITE_SPACE_BREAK_SPACES ? (int)value : 0;
        break;
    case KUI_PROP_LINE_LIMIT:
        s->line_limit = value > 0.0 ? (int)fmin(value, 1e6) : 0;
        break;
    case KUI_PROP_TEXT_OVERFLOW:
        s->text_overflow = value == KUI_TEXT_OVERFLOW_ELLIPSIS ? KUI_TEXT_OVERFLOW_ELLIPSIS
                                                              : KUI_TEXT_OVERFLOW_CLIP;
        break;
    case KUI_PROP_TABULAR_NUMS:
        s->tabular_nums = value != 0;
        break;
    case KUI_PROP_LETTER_SPACING:
        s->letter_spacing = value;
        break;
    case KUI_PROP_WORD_SPACING:
        s->word_spacing = value;
        break;
    case KUI_PROP_BORDER_STYLE:
        s->border_style = (int)value;
        break;
    case KUI_PROP_ALIGN_CONTENT:
        s->align_content = (int)value;
        break;
    case KUI_PROP_BOX_SIZING:
        s->box_sizing = (int)value;
        break;
    case KUI_PROP_ITALIC:
        s->italic = value != 0.0f;
        break;
    case KUI_PROP_TRANSITION_BEZIER_X1:
        s->transition_bezier[0] = value;
        break;
    case KUI_PROP_TRANSITION_BEZIER_Y1:
        s->transition_bezier[1] = value;
        break;
    case KUI_PROP_TRANSITION_BEZIER_X2:
        s->transition_bezier[2] = value;
        break;
    case KUI_PROP_TRANSITION_BEZIER_Y2:
        s->transition_bezier[3] = value;
        break;
    case KUI_PROP_TRANSITION_FILL_BEZIER_X1:
    case KUI_PROP_TRANSITION_FILL_BEZIER_Y1:
    case KUI_PROP_TRANSITION_FILL_BEZIER_X2:
    case KUI_PROP_TRANSITION_FILL_BEZIER_Y2:
        s->fill_bezier[prop - KUI_PROP_TRANSITION_FILL_BEZIER_X1] = value;
        s->has_fill_bezier = true;
        break;
    case KUI_PROP_TRANSITION_STEPS:
        s->transition_steps = (int)value;
        break;
    case KUI_PROP_TRANSITION_STEPS_JUMP:
        s->transition_steps_jump = (int)value;
        break;
    case KUI_PROP_TEXT_SHADOW_X:
        s->text_shadow_x = value;
        break;
    case KUI_PROP_TEXT_SHADOW_Y:
        s->text_shadow_y = value;
        break;
    case KUI_PROP_TEXT_SHADOW_BLUR:
        s->text_shadow_blur = value;
        break;
    case KUI_PROP_TEXT_SHADOW2_X:
        s->text_shadow2_x = value;
        break;
    case KUI_PROP_TEXT_SHADOW2_Y:
        s->text_shadow2_y = value;
        break;
    case KUI_PROP_TEXT_SHADOW2_BLUR:
        s->text_shadow2_blur = value;
        break;
    case KUI_PROP_WRAP_LEFT:
        s->wrap.left = (float)value;
        break;
    case KUI_PROP_WRAP_LEFT_BOTTOM:
        s->wrap.left_bottom = (float)value;
        break;
    case KUI_PROP_WRAP_RIGHT:
        s->wrap.right = (float)value;
        break;
    case KUI_PROP_WRAP_RIGHT_BOTTOM:
        s->wrap.right_bottom = (float)value;
        break;
    case KUI_PROP_BACKDROP_BLUR:
        s->backdrop_blur = isfinite(value) && value > 0.0 ? value : 0.0;
        break;
    case KUI_PROP_FILTER_BLUR:
        s->filter_blur = isfinite(value) && value > 0.0 ? value : 0.0;
        s->filter_blur_base = s->filter_blur;
        s->has_filter_blur_base = true;
        break;
    case KUI_PROP_INPUT_TYPE:
        s->input_type = (int)value;
        break;
    case KUI_PROP_INPUT_CAPITALIZATION:
        s->input_capitalization = (int)value;
        break;
    case KUI_PROP_INPUT_AUTOCORRECT:
        s->input_autocorrect = value != 0.0;
        break;
    case KUI_PROP_INPUT_ANDROID_TYPE:
        s->input_android_type = (int)value;
        break;
    case KUI_PROP_FILTER_SHADOW2_X:
        s->filter_shadow2_x = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_FILTER_SHADOW2_Y:
        s->filter_shadow2_y = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_FILTER_SHADOW2_BLUR:
        s->filter_shadow2_blur = isfinite(value) && value > 0.0 ? value : 0.0;
        break;
    case KUI_PROP_FILTER_SHADOW_X:
        s->filter_shadow_x = isfinite(value) ? value : 0.0;
        s->filter_shadow_base_x = s->filter_shadow_x;
        break;
    case KUI_PROP_FILTER_SHADOW_Y:
        s->filter_shadow_y = isfinite(value) ? value : 0.0;
        s->filter_shadow_base_y = s->filter_shadow_y;
        break;
    case KUI_PROP_HOVER_FILTER_SHADOW_X:
        s->hover_filter_shadow_x = isfinite(value) ? value : 0.0;
        s->has_hover_filter_shadow = true;
        break;
    case KUI_PROP_HOVER_FILTER_SHADOW_Y:
        s->hover_filter_shadow_y = isfinite(value) ? value : 0.0;
        s->has_hover_filter_shadow = true;
        break;
    case KUI_PROP_PAINT_SHIFT_X:
        s->paint_shift_x = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_PAINT_SHIFT_Y:
        s->paint_shift_y = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_FILTER_SHADOW_BLUR:
        s->filter_shadow_blur = isfinite(value) && value > 0.0 ? value : 0.0;
        break;
    case KUI_PROP_BACKDROP_SATURATE:
        s->backdrop_saturate = isfinite(value) && value >= 0.0 ? value : 1.0;
        s->has_backdrop_saturate = true;
        break;
    case KUI_PROP_TRANSFORM_MATRIX_A: s->matrix[0] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_B: s->matrix[1] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_C: s->matrix[2] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_D: s->matrix[3] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_E: s->matrix[4] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_F: s->matrix[5] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_PX: s->matrix[6] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_TRANSFORM_MATRIX_PY: s->matrix[7] = isfinite(value) ? value : 0.0; break;
    case KUI_PROP_FLEX_DIRECTION:
        s->flex_direction = (int)value;
        break;
    case KUI_PROP_RADIUS_PERCENT_X:
        s->radius_percent_x = (float)value;
        break;
    case KUI_PROP_RADIUS_PERCENT_Y:
        s->radius_percent_y = (float)value;
        break;
    case KUI_PROP_GRADIENT_RADIAL_ELLIPSE:
        s->gradient_radial_ellipse = (int)value;
        break;
    case KUI_PROP_GRADIENT_RADIAL_SIZE:
        s->gradient_radial_size = (int)value;
        break;
    case KUI_PROP_BORDER_LEFT_STYLE:
        s->border_side_style[0] = (int)value;
        break;
    case KUI_PROP_BORDER_TOP_STYLE:
        s->border_side_style[1] = (int)value;
        break;
    case KUI_PROP_BORDER_RIGHT_STYLE:
        s->border_side_style[2] = (int)value;
        break;
    case KUI_PROP_BORDER_BOTTOM_STYLE:
        s->border_side_style[3] = (int)value;
        break;
    case KUI_PROP_TEXT_INDENT:
        s->text_indent = value;
        break;
    case KUI_PROP_TEXT_END_RESERVE:
        s->text_end_reserve = value < 0.0 ? 0.0 : value;
        break;
    case KUI_PROP_OUTLINE_WIDTH:
        s->outline_width = value;
        break;
    case KUI_PROP_OUTLINE_OFFSET:
        s->outline_offset = value;
        break;
    case KUI_PROP_OUTLINE_STYLE:
        s->outline_style = (int)value;
        break;
    case KUI_PROP_GRADIENT_MODE:
        s->gradient_mode = (int)value;
        break;
    case KUI_PROP_GRADIENT_ANGLE:
        s->gradient_angle = value;
        break;
    case KUI_PROP_GRADIENT_REPEAT:
        s->gradient_period = value;
        break;
    case KUI_PROP_MASK_MODE:
        s->mask_mode = (int)value;
        break;
    case KUI_PROP_MASK_ANGLE:
        s->mask_angle = value;
        break;
    case KUI_PROP_MASK_START:
        s->mask_start = value;
        break;
    case KUI_PROP_MASK_PEAK:
        s->mask_peak = value;
        break;
    case KUI_PROP_MASK_END:
        s->mask_end = value;
        break;
    case KUI_PROP_GRADIENT_C_POS:
        s->gradient_c_pos = value;
        break;
    case KUI_PROP_GRADIENT_D_POS:
        s->gradient_d_pos = value;
        break;
    case KUI_PROP_GRADIENT_CENTER_X:
        s->gradient_center_x = value;
        break;
    case KUI_PROP_GRADIENT_CENTER_Y:
        s->gradient_center_y = value;
        break;
    case KUI_PROP_FOCUS_RADIUS:
        s->focus_radius = value;
        break;
    case KUI_PROP_FOCUS_VISIBLE_RADIUS:
        s->focus_visible_radius = value;
        break;
    case KUI_PROP_IMAGE_FIT:
        s->image_fit = (int)value;
        break;
    case KUI_PROP_IMAGE_POSITION_X:
        s->image_position_x = value;
        break;
    case KUI_PROP_IMAGE_POSITION_Y:
        s->image_position_y = value;
        break;
    case KUI_PROP_IMAGE_REPEAT:
        s->image_repeat = (int)value;
        break;
    case KUI_PROP_IMAGE_TILE_WIDTH:
        s->image_tile_width = value;
        break;
    case KUI_PROP_IMAGE_TILE_HEIGHT:
        s->image_tile_height = value;
        break;
    case KUI_PROP_IMAGE_OFFSET_X:
        s->image_offset_x = value;
        break;
    case KUI_PROP_IMAGE_OFFSET_Y:
        s->image_offset_y = value;
        break;
    case KUI_PROP_CLIP_INSET_TOP:
        s->clip_inset[0] = value;
        s->has_clip_inset = true;
        break;
    case KUI_PROP_CLIP_INSET_RIGHT:
        s->clip_inset[1] = value;
        s->has_clip_inset = true;
        break;
    case KUI_PROP_CLIP_INSET_BOTTOM:
        s->clip_inset[2] = value;
        s->has_clip_inset = true;
        break;
    case KUI_PROP_CLIP_INSET_LEFT:
        s->clip_inset[3] = value;
        s->has_clip_inset = true;
        break;
    case KUI_PROP_CLIP_CIRCLE_X:
        s->clip_circle[0] = value;
        break;
    case KUI_PROP_CLIP_CIRCLE_Y:
        s->clip_circle[1] = value;
        break;
    case KUI_PROP_CLIP_CIRCLE_RADIUS:
        s->clip_circle[2] = value;
        s->has_clip_circle = value >= 0.0;
        break;
    case KUI_PROP_CLIP_PATH_CLIP:
        s->clip_path_clip = value != 0.0;
        break;
    case KUI_PROP_FLEX_WRAP:
        s->flex_wrap = (int)value;
        break;
    case KUI_PROP_POSITION:
        s->position = (int)value;
        break;
    case KUI_PROP_CURSOR:
        s->cursor = (int)value;
        break;
    case KUI_PROP_DRAG_CURSOR:
        s->drag_cursor = (int)value;
        break;
    case KUI_PROP_ACTIVE_CURSOR:
        s->active_cursor = (int)value;
        break;
    case KUI_PROP_Z_INDEX:
        s->z_index = (int)value;
        break;
    case KUI_PROP_OVERFLOW_WRAP:
        s->overflow_wrap = (int)value;
        break;
    case KUI_PROP_SCROLLBAR:
        s->scrollbar = (int)value;
        break;
    case KUI_PROP_WORD_BREAK:
        s->word_break = (int)value;
        break;
    case KUI_PROP_TEXT_DECORATION:
        s->text_decoration = (int)value;
        break;
    case KUI_PROP_DECORATION_THICKNESS:
        s->decoration_thickness = value;
        break;
    case KUI_PROP_DECORATION_OFFSET:
        s->decoration_offset = value;
        break;
    case KUI_PROP_DECORATION_STYLE:
        s->decoration_style = (int)value;
        break;
    case KUI_PROP_LEFT:
        s->left = value;
        break;
    case KUI_PROP_TOP:
        s->top = value;
        break;
    case KUI_PROP_SCALE:
        s->visual_scale = isfinite(value) && value >= 0.0 ? value : 1.0;
        break;
    case KUI_PROP_ROTATE:
        s->rotate = isfinite(value) ? value : 0.0;
        break;
    case KUI_PROP_TRANSLATE_X:
        s->translate_x = value;
        break;
    case KUI_PROP_TRANSLATE_Y:
        s->translate_y = value;
        break;
    case KUI_PROP_LEFT_PERCENT:
        s->left_percent = value;
        break;
    case KUI_PROP_TOP_PERCENT:
        s->top_percent = value;
        break;
    case KUI_PROP_TRANSLATE_X_PERCENT:
        s->translate_x_percent = value;
        break;
    case KUI_PROP_TRANSLATE_Y_PERCENT:
        s->translate_y_percent = value;
        break;
    case KUI_PROP_BLOCK_FLOW:
        s->block_flow = value != 0.0;
        break;
    case KUI_PROP_STRUT_SIZE:
        s->strut_size = value;
        break;
    case KUI_PROP_STRUT_LINE_HEIGHT:
        s->strut_line_height = value;
        break;
    case KUI_PROP_RIGHT:
        s->right = value;
        break;
    case KUI_PROP_BOTTOM:
        s->bottom = value;
        break;
    case KUI_PROP_ALIGN_ITEMS:
        s->align_items = (int)value;
        break;
    case KUI_PROP_JUSTIFY_CONTENT:
        s->justify_content = (int)value;
        break;
    case KUI_PROP_TEXT_ALIGN:
        s->text_align = (int)value;
        break;
    case KUI_PROP_ALIGN_SELF:
        s->align_self = (int)value;
        break;
    case KUI_PROP_JUSTIFY_SELF:
        s->justify_self = (int)value;
        break;
    case KUI_PROP_ASPECT_RATIO:
        s->aspect_ratio = value;
        break;
    case KUI_PROP_SCROLL_X:
        s->scroll_x = value;
        break;
    case KUI_PROP_SCROLL_Y:
        s->scroll_y = value;
        break;
    case KUI_PROP_SCROLL_TO_Y:
        s->scroll_to_y = value;
        s->scroll_to_set = true;
        break;
    case KUI_PROP_SCROLL_MS:
        s->scroll_ms = value;
        break;
    case KUI_PROP_SCROLL_BEZIER_X1:
    case KUI_PROP_SCROLL_BEZIER_Y1:
    case KUI_PROP_SCROLL_BEZIER_X2:
    case KUI_PROP_SCROLL_BEZIER_Y2:
        s->scroll_curve[prop - KUI_PROP_SCROLL_BEZIER_X1] = (float)value;
        break;
    case KUI_PROP_SCROLL_HOME:
        s->scroll_home = (int)value;
        break;
    case KUI_PROP_SETTLE_MS:
        s->settle_ms = value;
        break;
    case KUI_PROP_MIRROR:
        s->mirror = (int)value;
        break;
    default:
        break;
    }
}

void kui_node_i32(KuiApp handle, KuiNode node, int prop, int value) {
    kui_node_f32(handle, node, prop, (double)value);
}

/* Layer k of a node's box shadow layers past the third, adding empty layers up to it. A node's
 * layers stay contiguous: a block that is no longer at the arena's end moves there first. */
static KuiShadowLayer *node_shadow_layer(KuiAppRec *app, KuiNodeRec *n, int k) {
    KuiStyle *s = &n->style;
    if (k < 0 || k >= INT_MAX / 2 - app->shadow_arena_count) return NULL;
    if (k < s->shadow_count) return &app->shadow_arena[s->shadow_first + k];
    bool at_end = s->shadow_count == 0 || s->shadow_first + s->shadow_count == app->shadow_arena_count;
    int need = app->shadow_arena_count + (at_end ? k + 1 - s->shadow_count : k + 1);
    if (!grow_table((void **)&app->shadow_arena, &app->shadow_arena_capacity, need, 16, INT_MAX / 2,
                    sizeof(KuiShadowLayer)))
        return NULL;
    if (!at_end) {
        memmove(&app->shadow_arena[app->shadow_arena_count], &app->shadow_arena[s->shadow_first],
                (size_t)s->shadow_count * sizeof(KuiShadowLayer));
        s->shadow_first = app->shadow_arena_count;
        app->shadow_arena_count += s->shadow_count;
    }
    if (s->shadow_count == 0) s->shadow_first = app->shadow_arena_count;
    int added = k + 1 - s->shadow_count;
    memset(&app->shadow_arena[app->shadow_arena_count], 0, (size_t)added * sizeof(KuiShadowLayer));
    app->shadow_arena_count += added;
    s->shadow_count = k + 1;
    return &app->shadow_arena[s->shadow_first + k];
}

void kui_node_color(KuiApp handle, KuiNode node_handle, int prop, uint32_t rgba) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    if (prop >= KUI_PROP_SHADOW_LAYER_BASE && prop < KUI_PROP_SHADOW_LAYER_BASE + 6 * 16) {
        if ((prop - KUI_PROP_SHADOW_LAYER_BASE) % 6 == 0) {
            KuiNodeRec *n = &app->nodes[index];
            KuiShadowLayer *layer = node_shadow_layer(app, n, n->style.shadow_page + (prop - KUI_PROP_SHADOW_LAYER_BASE) / 6);
            if (layer != NULL) layer->color = rgba;
        }
        return;
    }
    switch (prop) {
    case KUI_PROP_FILL:
        app->nodes[index].style.fill = rgba;
        break;
    case KUI_PROP_HOVER_FILL:
        if (app->dom != NULL && !app->dom_style_sync) break;
        app->nodes[index].style.hover_fill = rgba;
        break;
    case KUI_PROP_HOVER_SELF_FILL:
        app->nodes[index].style.hover_self_fill = rgba;
        break;
    case KUI_PROP_HOVER_SELF_BORDER:
        app->nodes[index].style.hover_self_border = rgba;
        break;
    case KUI_PROP_HOVER_BORDER_COLOR:
        app->nodes[index].style.hover_border_color = rgba;
        app->nodes[index].style.has_hover_border_color = true;
        break;
    case KUI_PROP_FOCUS_TEXT_COLOR: app->nodes[index].style.focus_text_color = rgba; break;
    case KUI_PROP_FOCUS_PLACEHOLDER_COLOR:
        app->nodes[index].style.focus_placeholder_color = rgba;
        app->nodes[index].style.has_focus_placeholder_color = true;
        break;
    case KUI_PROP_HOVER_TEXT_COLOR:
        app->nodes[index].style.hover_text_color = rgba;
        app->nodes[index].style.has_hover_text_color = true;
        break;
    case KUI_PROP_ACTIVE_FILL:
        app->nodes[index].style.active_fill = rgba;
        break;
    case KUI_PROP_ACTIVE_BORDER_COLOR:
        app->nodes[index].style.active_border_color = rgba;
        app->nodes[index].style.has_active_border_color = true;
        break;
    case KUI_PROP_ACTIVE_TEXT_COLOR:
        app->nodes[index].style.active_text_color = rgba;
        app->nodes[index].style.has_active_text_color = true;
        break;
    case KUI_PROP_HOVER_BORDER_LEFT_COLOR:
        app->nodes[index].style.hover_border_side_color[0] = rgba;
        app->nodes[index].style.has_hover_border_side[0] = true;
        break;
    case KUI_PROP_HOVER_BORDER_TOP_COLOR:
        app->nodes[index].style.hover_border_side_color[1] = rgba;
        app->nodes[index].style.has_hover_border_side[1] = true;
        break;
    case KUI_PROP_HOVER_BORDER_RIGHT_COLOR:
        app->nodes[index].style.hover_border_side_color[2] = rgba;
        app->nodes[index].style.has_hover_border_side[2] = true;
        break;
    case KUI_PROP_HOVER_BORDER_BOTTOM_COLOR:
        app->nodes[index].style.hover_border_side_color[3] = rgba;
        app->nodes[index].style.has_hover_border_side[3] = true;
        break;
    case KUI_PROP_ACTIVE_BORDER_LEFT_COLOR:
        app->nodes[index].style.active_border_side_color[0] = rgba;
        app->nodes[index].style.has_active_border_side[0] = true;
        break;
    case KUI_PROP_ACTIVE_BORDER_TOP_COLOR:
        app->nodes[index].style.active_border_side_color[1] = rgba;
        app->nodes[index].style.has_active_border_side[1] = true;
        break;
    case KUI_PROP_ACTIVE_BORDER_RIGHT_COLOR:
        app->nodes[index].style.active_border_side_color[2] = rgba;
        app->nodes[index].style.has_active_border_side[2] = true;
        break;
    case KUI_PROP_ACTIVE_BORDER_BOTTOM_COLOR:
        app->nodes[index].style.active_border_side_color[3] = rgba;
        app->nodes[index].style.has_active_border_side[3] = true;
        break;
    case KUI_PROP_BORDER_LEFT_COLOR:
        app->nodes[index].style.border_side_color[0] = rgba;
        break;
    case KUI_PROP_BORDER_TOP_COLOR:
        app->nodes[index].style.border_side_color[1] = rgba;
        break;
    case KUI_PROP_BORDER_RIGHT_COLOR:
        app->nodes[index].style.border_side_color[2] = rgba;
        break;
    case KUI_PROP_BORDER_BOTTOM_COLOR:
        app->nodes[index].style.border_side_color[3] = rgba;
        break;
    case KUI_PROP_TEXT_COLOR:
        app->nodes[index].style.text_color = rgba;
        break;
    case KUI_PROP_BORDER_COLOR:
        app->nodes[index].style.svg_stroke_set = true;
        app->nodes[index].style.border_color = rgba;
        break;
    case KUI_PROP_SCROLLBAR_COLOR:
        app->nodes[index].style.scrollbar_color = rgba;
        break;
    case KUI_PROP_SHADOW_COLOR:
        app->nodes[index].style.shadow_color = rgba;
        break;
    case KUI_PROP_FILTER_SHADOW_COLOR:
        app->nodes[index].style.filter_shadow_color = rgba;
        break;
    case KUI_PROP_FILTER_SHADOW2_COLOR:
        app->nodes[index].style.filter_shadow2_color = rgba;
        break;
    case KUI_PROP_TEXT_SHADOW_COLOR:
        app->nodes[index].style.text_shadow_color = rgba;
        break;
    case KUI_PROP_TEXT_SHADOW2_COLOR:
        app->nodes[index].style.text_shadow2_color = rgba;
        break;
    case KUI_PROP_SHADOW2_COLOR:
        app->nodes[index].style.shadow2_color = rgba;
        break;
    case KUI_PROP_SHADOW3_COLOR:
        app->nodes[index].style.shadow3_color = rgba;
        break;
    case KUI_PROP_DECORATION_COLOR:
        app->nodes[index].style.decoration_color = rgba;
        break;
    case KUI_PROP_OUTLINE_COLOR:
        app->nodes[index].style.outline_color = rgba;
        app->nodes[index].style.outline_color_base = rgba;
        break;
    case KUI_PROP_FOCUS_VISIBLE_OUTLINE_COLOR:
        app->nodes[index].style.focus_visible_outline_color = rgba;
        break;
    case KUI_PROP_ACTIVE_OUTLINE_COLOR:
        app->nodes[index].style.active_outline_color = rgba;
        break;
    case KUI_PROP_GRADIENT_A:
        app->nodes[index].style.gradient_a = rgba;
        break;
    case KUI_PROP_GRADIENT_B:
        app->nodes[index].style.gradient_b = rgba;
        break;
    case KUI_PROP_GRADIENT_C:
        app->nodes[index].style.gradient_c = rgba;
        break;
    case KUI_PROP_GRADIENT_D:
        app->nodes[index].style.gradient_d = rgba;
        break;
    case KUI_PROP_FOCUS_FILL:
        app->nodes[index].style.focus_fill = rgba;
        break;
    case KUI_PROP_FOCUS_BORDER_COLOR:
        app->nodes[index].style.focus_border_color = rgba;
        break;
    case KUI_PROP_FOCUS_VISIBLE_FILL:
        app->nodes[index].style.focus_visible_fill = rgba;
        break;
    case KUI_PROP_FOCUS_VISIBLE_BORDER_COLOR:
        app->nodes[index].style.focus_visible_border_color = rgba;
        break;
    case KUI_PROP_PLACEHOLDER_COLOR:
        app->nodes[index].style.placeholder_color = rgba;
        break;
    case KUI_PROP_GUTTER_FILL:
        app->nodes[index].style.gutter_fill = rgba;
        break;
    case KUI_PROP_GUTTER_TEXT:
        app->nodes[index].style.gutter_text = rgba;
        break;
    case KUI_PROP_HOVER_SHADOW_COLOR:
        app->nodes[index].style.hover_shadow_color = rgba;
        app->nodes[index].style.has_hover_shadow = true;
        break;
    case KUI_PROP_ACTIVE_SHADOW_COLOR:
        app->nodes[index].style.active_shadow_color = rgba;
        app->nodes[index].style.has_active_shadow = true;
        break;
    default:
        break;
    }
}

/* Copies a text that a node has a fixed room for, on whole characters. Text past the room for it is dropped, and the
 * first few times the developer hears which node lost its end. */
static void copy_node_text(const KuiNodeRec *node, const char *what, char *out, size_t size, const char *text) {
    size_t kept = SDL_utf8strlcpy(out, text, size);
    if (text[kept] == '\0') return;
    static int reported;
    if (reported >= 8) return;
    reported++;
    fprintf(stderr, "kui: the %s of node \"%s\" is %zu bytes long and is cut to %zu\n", what, node->key, strlen(text), kept);
}

void kui_node_text(KuiApp handle, KuiNode node_handle, const char *utf8) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || utf8 == NULL) {
        return;
    }
    KuiNodeRec *n = &app->nodes[index];
    /* Editing hands a field its own text on every event, so a text it already holds stays where it is. */
    if (n->kind == KUI_INPUT && strcmp(n->text, utf8) == 0) return;
    char *text = node_text_store(app, utf8, strlen(utf8));
    n->text = text != NULL ? text : "";
    if (text != NULL && n->kind == KUI_TEXT && n->style.text_transform) {
        bool initial = true;
        for (char *p = text; *p; p++) {
            unsigned char c = (unsigned char)*p;
            if (c < 128) {
                if (n->style.text_transform == 1 || (n->style.text_transform == 3 && initial))
                    *p = (char)SDL_toupper(c);
                else if (n->style.text_transform == 2) *p = (char)SDL_tolower(c);
            }
            initial = SDL_isspace(c);
        }
    }
    n->span_count = 0;
    /* The text names the node. One too long for the label is read from the node's text instead. */
    size_t length = strlen(utf8);
    if (n->label[0] == '\0' && length > 0 && length < KUI_LABEL_CAP) {
        const char *label = node_text_store(app, utf8, length);
        if (label != NULL) n->label = label;
    }
}

void kui_node_text_span(KuiApp handle, KuiNode node_handle, const KuiTextSpan *span) {
    KuiAppRec *app = app_from(handle);
    int at = index_of(app, node_handle);
    if (at < 0 || span == NULL) return;
    KuiNodeRec *n = &app->nodes[at];
    if (n->span_count >= KUI_TEXT_SPAN_CAP) return;
    /* Shaping reads a node's spans as one array, so they stay contiguous in the arena. A node whose
     * block is no longer at the end moves it there before the append. */
    if (n->span_count > 0 && n->span_first + n->span_count != app->text_span_arena_count) {
        if (app->text_span_arena_count + n->span_count > KUI_TEXT_SPAN_ARENA_CAP) return;
        if (!grow_table((void **)&app->text_span_arena, &app->text_span_arena_capacity,
                        app->text_span_arena_count + n->span_count, 64, KUI_TEXT_SPAN_ARENA_CAP,
                        sizeof(KuiTextSpan)))
            return;
        memmove(&app->text_span_arena[app->text_span_arena_count], &app->text_span_arena[n->span_first],
                (size_t)n->span_count * sizeof(KuiTextSpan));
        n->span_first = app->text_span_arena_count;
        app->text_span_arena_count += n->span_count;
    }
    if (n->span_count == 0) n->span_first = app->text_span_arena_count;
    if (app->text_span_arena_count >= KUI_TEXT_SPAN_ARENA_CAP) return;
    if (!grow_table((void **)&app->text_span_arena, &app->text_span_arena_capacity,
                    app->text_span_arena_count + 1, 64, KUI_TEXT_SPAN_ARENA_CAP, sizeof(KuiTextSpan)))
        return;
    app->text_span_arena[app->text_span_arena_count++] = *span;
    n->span_count++;
    add_link(app, at, span);
}

void kui_node_hint(KuiApp handle, KuiNode node_handle, const char *hint) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || hint == NULL) return;
    SDL_strlcpy(app->nodes[index].hint, hint, sizeof(app->nodes[index].hint));
}

/* A 64-bit hash of a document, so the same markup registered twice costs one parse. */
static uint64_t document_hash(const char *text) {
    uint64_t hash = kui_hash_bytes(1469598103934665603ull, text, text != NULL ? strlen(text) : 0);
    return hash != 0 ? hash : 1;
}

bool kui_node_image_key(const KuiNodeRec *node, char *out, size_t size) {
    if (node == NULL || out == NULL || size == 0) return false;
    if (node->image_document != 0) {
        SDL_snprintf(out, size, "inline-svg:%016llx", (unsigned long long)node->image_document);
        return true;
    }
    SDL_strlcpy(out, node->image_path, size);
    return out[0] != '\0';
}


/* ---------- tinted inline SVG ---------- */

/* Replace every `currentColor` with `#rrggbbaa`. Returns a fresh string. */
static char *tint_markup(const char *markup, unsigned int color) {
    static const char *token = "currentColor";
    size_t token_length = strlen(token);
    char replacement[10];
    snprintf(replacement, sizeof(replacement), "#%08x", color);
    size_t replacement_length = strlen(replacement);
    size_t count = 0;
    const char *scan = markup;
    while ((scan = strstr(scan, token)) != NULL) {
        count++;
        scan += token_length;
    }
    size_t length = strlen(markup);
    char *out = malloc(length + count * (replacement_length > token_length
                                             ? replacement_length - token_length : 0) + 1);
    if (out == NULL) return NULL;
    char *write = out;
    const char *read = markup;
    while (true) {
        const char *found = strstr(read, token);
        if (found == NULL) break;
        size_t chunk = (size_t)(found - read);
        memcpy(write, read, chunk);
        write += chunk;
        memcpy(write, replacement, replacement_length);
        write += replacement_length;
        read = found + token_length;
    }
    strcpy(write, read);
    return out;
}

#define KUI_TINTED_KEPT 1024

void kui_node_svg_color(KuiApp handle, KuiNode node_handle, const char *markup, unsigned int color,
                        int fit) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || markup == NULL || markup[0] == '\0') return;
    uint64_t markup_hash = document_hash(markup);
    uint64_t key = markup_hash ^ ((uint64_t)color << 1);
    for (int i = 0; i < app->tinted_count; i++) {
        if (app->tinted_markups[i].key != key) continue;
        kui_node_svg(handle, node_handle, app->tinted_markups[i].markup, fit);
        return;
    }
    char *tinted = tint_markup(markup, color);
    if (tinted == NULL) return;
    /* A drawing that changes each frame makes a new entry each time, so the oldest gives its place. */
    if (app->tinted_count == KUI_TINTED_KEPT) {
        KuiTintedMarkupRec *oldest = &app->tinted_markups[app->tinted_next++ % KUI_TINTED_KEPT];
        free(oldest->markup);
        *oldest = (KuiTintedMarkupRec){key, tinted};
        kui_node_svg(handle, node_handle, tinted, fit);
        return;
    }
    if (app->tinted_count == app->tinted_capacity) {
        int capacity = app->tinted_capacity > 0 ? app->tinted_capacity * 2 : 16;
        KuiTintedMarkupRec *grown = realloc(app->tinted_markups, (size_t)capacity * sizeof(KuiTintedMarkupRec));
        if (grown == NULL) {
            free(tinted);
            return;
        }
        app->tinted_markups = grown;
        app->tinted_capacity = capacity;
    }
    app->tinted_markups[app->tinted_count].key = key;
    app->tinted_markups[app->tinted_count].markup = tinted;
    app->tinted_count++;
    kui_node_svg(handle, node_handle, tinted, fit);
}

void kui_node_svg(KuiApp handle, KuiNode node_handle, const char *markup, int fit) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || markup == NULL || markup[0] == '\0') return;
    uint64_t hash = document_hash(markup);
    if (kui_svg_document_register(app, hash, markup) == NULL) return;
    KuiNodeRec *node = &app->nodes[index];
    node->kind = KUI_IMAGE;
    node->image_path[0] = '\0';
    node->image_document = hash;
    node->style.image_fit = fit;
}

void kui_node_paint(KuiApp handle, KuiNode node_handle, const char *spec) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || spec == NULL || spec[0] == '\0') return;
    uint64_t hash = document_hash(spec);
    if (kui_paint_register(app, hash, spec) == NULL) return;
    app->nodes[index].paint = hash;
}

void kui_node_svg_filter(KuiApp handle, KuiNode node_handle, const char *markup) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || markup == NULL || markup[0] == '\0') return;
    int id = kui_svg_filter_register(app, document_hash(markup), markup);
    if (id > 0) app->nodes[index].svg_filter = id;
}

void kui_node_image(KuiApp handle, KuiNode node_handle, const char *path, int fit) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || path == NULL) {
        return;
    }
    app->nodes[index].kind = KUI_IMAGE;
    if (!kui_web_address(path) || !kui_remote_key(app, path, app->nodes[index].image_path, sizeof(app->nodes[index].image_path)))
        copy_node_text(&app->nodes[index], "image path", app->nodes[index].image_path, sizeof(app->nodes[index].image_path), path);
    app->nodes[index].style.image_fit = fit;
}

void kui_node_vector(KuiApp handle, KuiNode node_handle, double x0, double y0, double x1,
                     double y1, double radius) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    KuiNodeRec *node = &app->nodes[index];
    kui_node_change_kind(app, index, KUI_VECTOR);
    node->vector_kind = 1;
    node->vector_points[0] = x0;
    node->vector_points[1] = y0;
    node->vector_points[2] = x1;
    node->vector_points[3] = y1;
    node->vector_points[4] = radius;
    double min_x = (x0 < x1 ? x0 : x1) - radius;
    double min_y = (y0 < y1 ? y0 : y1) - radius;
    double max_x = (x0 > x1 ? x0 : x1) + radius;
    double max_y = (y0 > y1 ? y0 : y1) + radius;
    node->style.width = max_x - min_x;
    node->style.height = max_y - min_y;
}

bool kui_node_path_line(KuiApp handle, KuiNode node_handle, double x0, double y0,
                       double x1, double y1, double radius) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || app->nodes[index].kind != KUI_PATH || app->path_count >= KUI_MAX_PATH_LINES ||
        !isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1) ||
        !isfinite(radius) || radius <= 0 || fabs(x0) > 1e6 || fabs(y0) > 1e6 ||
        fabs(x1) > 1e6 || fabs(y1) > 1e6 || radius > 1e6) return false;
    if (!grow_table((void **)&app->path_lines, &app->path_capacity, app->path_count + 1, 16,
                    KUI_MAX_PATH_LINES, sizeof(KuiPathLine)))
        return false;
    KuiNodeRec *node = &app->nodes[index];
    int line = app->path_count++;
    app->path_lines[line] = (KuiPathLine){{(float)x0, (float)y0, (float)x1, (float)y1, (float)radius}, -1};
    if (node->path_count == 0) node->path_first = line;
    else app->path_lines[node->path_last].next = line;
    node->path_last = line;
    node->path_count++;
    return true;
}

bool kui_node_shape(KuiApp handle, KuiNode node_handle, const char *data, double stroke_width) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || data == NULL || app->nodes[index].kind != KUI_PATH || !isfinite(stroke_width)) return false;
    KuiNodeRec *node = &app->nodes[index];
    node->shape_count = 0;
    node->shape_family = 0;
    char first = data[strspn(data, " \t\r\n")];
    if (first == '\0') return true;
    if (first != 'M' && first != 'm') return false;
    int count = 0;
    float *shape = NULL;
    if (!kui_shape_parse(data, &shape, &count)) return false;
    if (count == 0) return true; /* only moves: nothing to draw yet */
    bool fits = grow_table((void **)&app->shape_data, &app->shape_data_capacity, app->shape_data_count + count, 256,
                           KUI_MAX_SHAPE_DATA, sizeof(float));
    if (fits) {
        memcpy(app->shape_data + app->shape_data_count, shape, sizeof(float) * (size_t)count);
        node->shape_first = app->shape_data_count;
        node->shape_count = count;
        node->shape_stroke = fmax(stroke_width, 0.0);
        app->shape_data_count += count;
    }
    free(shape);
    return fits;
}

/* Gives a KUI_PATH node the formula that kui_math_keep took, with its size. False when nobody has set it yet. */
bool kui_node_formula(KuiApp handle, KuiNode node_handle, const char *tex, double size, int family, bool display) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || tex == NULL || app->nodes[index].kind != KUI_PATH) return false;
    const KuiFormula *made = kui_math_known(tex, family, display);
    if (made == NULL) return false;
    if (!grow_table((void **)&app->shape_data, &app->shape_data_capacity, app->shape_data_count + made->count, 256,
                    KUI_MAX_SHAPE_DATA, sizeof(float))) return true;
    float *into = app->shape_data + app->shape_data_count;
    for (int i = 0; i < made->count; i++) into[i] = i % 5 == 0 || (i % 5 == 1 && ((int)made->marks[i - 1] & 3) != 2) ? made->marks[i] : made->marks[i] * (float)size;
    KuiNodeRec *node = &app->nodes[index];
    node->shape_first = app->shape_data_count;
    node->shape_count = made->count;
    node->shape_family = kui_math_family(family);
    node->shape_up = made->up * size;
    node->style.width = fmax(made->width * size, 0.01);
    node->style.height = fmax((made->up + made->down) * size, 0.01);
    app->shape_data_count += made->count;
    return true;
}

void kui_node_triangle(KuiApp handle, KuiNode node_handle, double x0, double y0, double x1,
                       double y1, double x2, double y2) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    KuiNodeRec *node = &app->nodes[index];
    kui_node_change_kind(app, index, KUI_TRIANGLE);
    node->vector_kind = 2;
    node->vector_points[0] = x0;
    node->vector_points[1] = y0;
    node->vector_points[2] = x1;
    node->vector_points[3] = y1;
    node->vector_points[4] = x2;
    node->vector_points[5] = y2;
    double min_x = x0 < x1 ? x0 : x1;
    min_x = min_x < x2 ? min_x : x2;
    double min_y = y0 < y1 ? y0 : y1;
    min_y = min_y < y2 ? min_y : y2;
    double max_x = x0 > x1 ? x0 : x1;
    max_x = max_x > x2 ? max_x : x2;
    double max_y = y0 > y1 ? y0 : y1;
    max_y = max_y > y2 ? max_y : y2;
    node->style.width = max_x - min_x;
    node->style.height = max_y - min_y;
}

int kui_node_message(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? app->nodes[index].msg : 0;
}

void kui_node_msg(KuiApp handle, KuiNode node_handle, int msg_id) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0) {
        app->nodes[index].msg = msg_id;
    }
}

KuiNode kui_node_at(KuiApp handle, double x, double y) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    int index = kui_hit_test(app, kui_mirror_to_window(app, NULL, x), y);
    return index >= 0 ? ((KuiNode)app->nodes[index].generation << 32) | (KuiNode)(index + 1) : 0;
}

KuiNode kui_node_under(KuiApp handle, double x, double y) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    int index = kui_hover_test(app, kui_mirror_to_window(app, NULL, x), y);
    return index >= 0 ? ((KuiNode)app->nodes[index].generation << 32) | (KuiNode)(index + 1) : 0;
}

/* One node's own box, under the same transform rule the hit walk uses. */
static bool node_box_contains(const KuiNodeRec *node, double x, double y) {
    double lx = x, ly = y;
    return kui_transform_inverse(node->transform, &lx, &ly) &&
           lx >= node->x && lx < node->x + node->w &&
           ly >= node->y && ly < node->y + node->h;
}

/* Geometry, not interactivity. A hidden node is never inside, and a clipping ancestor cuts off a point
 * outside its box, which matches what the hit walk can reach. */
bool kui_node_contains(KuiApp handle, KuiNode node_handle, double x, double y) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) return false;
    x = kui_mirror_to_window(app, &app->nodes[index], x);
    for (int i = index; i >= 0; i = app->nodes[i].parent) {
        const KuiNodeRec *node = &app->nodes[i];
        if (node->hidden || node->inert) return false;
        if ((i == index || node->clip) && !node_box_contains(node, x, y)) return false;
    }
    return true;
}

/* Whether a box transition still moves the node. The answer is the state after the last transition pass, so a caller
 * that asks during a frame sees the motion of the frame before. */
bool kui_node_transitioning(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    int index = index_of(app, node_handle);
    if (index < 0 || index >= app->node_count) return false;
    return kui_node_box_active(app, index);
}

bool kui_node_key_is(KuiApp handle, KuiNode node_handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    char shortened[KUI_KEY_CAP];
    return index >= 0 && key != NULL && strcmp(app->nodes[index].key, kui_stored_key(key, shortened)) == 0;
}

const char *kui_node_key_text(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) return "";
    return app->nodes[index].long_key != NULL ? app->nodes[index].long_key : app->nodes[index].key;
}

void kui_node_font_features(KuiApp handle, KuiNode node_handle, const char *features) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0) app->nodes[index].style.font_features = kui_font_features(features);
}

void kui_node_role(KuiApp handle, KuiNode node_handle, const char *role) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0 && role != NULL) {
        SDL_strlcpy(app->nodes[index].role, role, sizeof(app->nodes[index].role));
    }
}

int kui_node_kind(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return -1;
    int index = index_of(app, node_handle);
    if (index < 0) return -1;
    return app->nodes[index].kind;
}

void kui_node_label(KuiApp handle, KuiNode node_handle, const char *label) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0 && label != NULL) {
        const char *kept = node_text_store(app, label, strlen(label));
        if (kept != NULL) app->nodes[index].label = kept;
    }
}

void kui_node_value_text(KuiApp handle, KuiNode node_handle, const char *value) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0 && value != NULL) {
        KuiNodeRec *node = &app->nodes[index];
        copy_node_text(node, "value text", node->value_text, sizeof(node->value_text), value);
    }
}

void kui_node_class(KuiApp handle, KuiNode node_handle, int class_id) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0) {
        app->nodes[index].class_id = class_id;
    }
}

void kui_node_flag(KuiApp handle, KuiNode node_handle, int flag, bool on) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    KuiNodeRec *n = &app->nodes[index];
    switch (flag) {
    case KUI_FLAG_MULTILINE:
        n->multiline = on;
        break;
    case KUI_FLAG_PLACEHOLDER:
        n->placeholder = on;
        break;
    case KUI_FLAG_NO_FOCUS_RING:
        n->no_focus_ring = on;
        break;
    case KUI_FLAG_DRAGS_WINDOW:
        n->drags_window = on;
        if (on && !app->window_drags) {
            app->window_drags = true;
            kui_platform_window_drags(app);
        }
        break;
    case KUI_FLAG_ALLOW_DISCRETE:
        n->allow_discrete = on;
        break;
    case KUI_FLAG_SELECTABLE:
        n->selectable = on;
        break;
    case KUI_FLAG_DISABLED:
        n->disabled = on;
        break;
    case KUI_FLAG_HIDDEN:
        n->hidden = on;
        break;
    case KUI_FLAG_FOCUSED:
        n->focused = on;
        if (on) app->focused = (int)(n - app->nodes);
        else if (app->focused == (int)(n - app->nodes)) app->focused = -1;
        break;
    case KUI_FLAG_SELECTED:
        n->selected = on;
        break;
    case KUI_FLAG_CLIP:
        n->clip = on;
        break;
    default:
        break;
    }
}

double kui_node_x(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? kui_mirror_layout_x(&app->nodes[index]) + app->nodes[index].ancestor_scroll_x : 0.0;
}

double kui_node_y(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? app->nodes[index].y + app->nodes[index].ancestor_scroll_y : 0.0;
}

double kui_node_viewport_y(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? app->nodes[index].y : 0.0;
}

double kui_node_w(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? app->nodes[index].w : 0.0;
}

double kui_node_h(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 ? app->nodes[index].h : 0.0;
}

/* Far edges, in layout coordinates, of the boxes that a scroll container's content
 * draws. These are the coordinates that kui_node_x and kui_node_y report, so they do
 * not move when a container scrolls. A fixed box leaves the flow, and a hidden box
 * draws nothing. A nested scroll or clipping box shows only what lies inside its own
 * border, so it adds its own edges but not those of its children. `pinned` sums the
 * sticky shifts of the boxes above a node in the container: a pinned box moves with
 * the offset, so those shifts are taken back and the range stays independent of it. */
static void far_content_edges(const KuiAppRec *app, int index, double pinned, double *far_x, double *far_y) {
    for (int child = app->nodes[index].first_child; child >= 0; child = app->nodes[child].next_sibling) {
        const KuiNodeRec *node = &app->nodes[child];
        if (node->hidden || node->style.position == 4) continue;
        double shift = pinned + node->sticky_dy;
        *far_x = fmax(*far_x, kui_mirror_layout_x(node) + node->ancestor_scroll_x + node->w);
        *far_y = fmax(*far_y, node->y + node->ancestor_scroll_y - shift + node->h);
        /* Overflow clipping hides the children of a box. A clip-path circle sets `clip` too,
         * but it paints over its children without moving their boxes, so they still count. */
        bool clips_children = node->kind == KUI_SCROLL || (node->clip && !node->style.clip_path_clip);
        if (!clips_children) far_content_edges(app, child, shift, far_x, far_y);
    }
}

/* How far a container's content can move: the offset at which the far padding meets the
 * far edge of the padding box. The padding box lies inside the border. */
void kui_scroll_ranges(const KuiAppRec *app, int index, double *range_x, double *range_y) {
    const KuiNodeRec *node = &app->nodes[index];
    double left = kui_mirror_layout_x(node) + node->ancestor_scroll_x;
    double top = node->y + node->ancestor_scroll_y;
    /* Drawing asks too, for the scrollbar, and it holds swapped styles. */
    int near = kui_mirror_written_side(node, 0), far = kui_mirror_written_side(node, 2);
    double box_left = left + node->style.border[near];
    double box_top = top + node->style.border[1];
    double box_right = left + node->w - node->style.border[far];
    double box_bottom = top + node->h - node->style.border[3];
    double far_x = box_left, far_y = box_top;
    far_content_edges(app, index, 0.0, &far_x, &far_y);
    *range_x = fmax(0.0, far_x + node->style.padding[far] - box_right);
    *range_y = fmax(0.0, far_y + node->style.padding[3] - box_bottom);
}

/* The largest horizontal offset that a scroll container can take with its current
 * content. Anything that is not a visible scroll container has a range of zero. */
double kui_node_max_scroll_x(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || app->nodes[index].kind != KUI_SCROLL || app->nodes[index].hidden) return 0.0;
    double range_x = 0.0, range_y = 0.0;
    kui_scroll_ranges(app, index, &range_x, &range_y);
    return range_x;
}

/* The largest vertical offset that a scroll container can take with its current content.
 * Anything that is not a visible scroll container has a range of zero. */
double kui_node_max_scroll_y(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || app->nodes[index].kind != KUI_SCROLL || app->nodes[index].hidden) return 0.0;
    double range_x = 0.0, range_y = 0.0;
    kui_scroll_ranges(app, index, &range_x, &range_y);
    return range_y;
}

/* Pixels that one wheel tick scrolls, as Chromium scrolls a mouse wheel on macOS. */
#define KUI_WHEEL_PX_PER_TICK 40.0

KuiScrollEntry *kui_scroll_find(KuiAppRec *app, uint64_t identity) {
    for (int i = 0; i < app->scroll_store_capacity; i++) {
        if (app->scroll_store[i].used && app->scroll_store[i].identity == identity) return &app->scroll_store[i];
    }
    return NULL;
}

/* A container with a key keeps its offset when a box around it moved, as long as one entry has that name
 * and its old place is gone. */
static void scroll_follow(KuiAppRec *app, int index, uint64_t identity) {
    uint64_t name = kui_node_name(app, index);
    KuiScrollEntry *moved = NULL;
    if (name == 0 || kui_scroll_find(app, identity) != NULL) return;
    for (int i = 0; i < app->scroll_store_capacity; i++) {
        KuiScrollEntry *entry = &app->scroll_store[i];
        if (!entry->used || entry->name != name || entry->seen + 1 < app->frame) continue;
        if (moved != NULL) return;
        moved = entry;
    }
    if (moved != NULL && kui_node_find_identity(app, moved->identity) < 0 && kui_node_find_name(app, name) == index)
        moved->identity = identity;
}

/* The entry for a container the engine has not seen starts at the offset the app set. A full store
 * gives up the entry that was seen least recently, and grows when every container in it is on
 * screen. The entry stays valid until the next call. */
KuiScrollEntry *kui_scroll_entry(KuiAppRec *app, uint64_t identity, double x, double y) {
    KuiScrollEntry *entry = kui_scroll_find(app, identity);
    if (entry != NULL) return entry;
    KuiScrollEntry *slot = NULL;
    int capacity = app->scroll_store_capacity;
    for (int i = 0; i < capacity && slot == NULL; i++) {
        if (!app->scroll_store[i].used) slot = &app->scroll_store[i];
    }
    if (slot == NULL && capacity >= KUI_SCROLL_STORE_KEEP) {
        for (int i = 0; i < capacity; i++) {
            if (app->scroll_store[i].seen + 1 < app->frame &&
                (slot == NULL || app->scroll_store[i].seen < slot->seen)) slot = &app->scroll_store[i];
        }
    }
    if (slot == NULL) {
        int next = capacity > 0 ? capacity * 2 : 8;
        KuiScrollEntry *grown = realloc(app->scroll_store, (size_t)next * sizeof(*grown));
        if (grown != NULL) {
            memset(grown + capacity, 0, (size_t)(next - capacity) * sizeof(*grown));
            app->scroll_store = grown;
            app->scroll_store_capacity = next;
            slot = &grown[capacity];
        } else {
            slot = &app->scroll_spare;
        }
    }
    memset(slot, 0, sizeof(*slot));
    slot->used = true;
    slot->identity = identity;
    slot->x = slot->app_x = x;
    slot->y = slot->app_y = y;
    slot->seen = app->frame;
    return slot;
}

/* Stops what moves a container along one axis by itself. */
static void rest_x(KuiScrollEntry *entry) {
    entry->glide_x.active = false;
    entry->fling_x = (KuiFling){0};
}

static void rest_y(KuiScrollEntry *entry) {
    entry->glide_y.active = false;
    entry->fling_y = (KuiFling){0};
}

static double clamp_scroll(double value, double range) {
    return value < 0.0 ? 0.0 : (value > range ? range : value);
}

/* Aims at a goal that the app names, in its own time. An app may name it on every frame of the way. */
static void scroll_ease(KuiScrollEntry *entry, const KuiStyle *style, double ms, double now) {
    double goal = clamp_scroll(style->scroll_to_y, entry->range_y);
    KuiGlide *glide = &entry->glide_y;
    entry->fling_y = (KuiFling){0};
    if (kui_glide_follow(glide, goal, now)) return;
    kui_glide_to(glide, entry->y, goal, now);
    if (!glide->active) return;
    glide->y1 *= ms / glide->ms;
    glide->ms = ms;
    glide->curved = style->scroll_curve[2] > 0.0f || style->scroll_curve[0] > 0.0f;
    memcpy(glide->curve, style->scroll_curve, sizeof(glide->curve));
}

/* Quiet scrollbars, as Electron's quiet panels draw them. The track is 11 CSS pixels wide, as tall as the
 * padding box. The thumb is 6 px wide, 3 px in from the track's left edge, and 3 px clear of the track's ends.
 * It is as long as the visible share of the content (at least 12 px), and it moves with the offset. */
#define KUI_SCROLLBAR_TRACK 11.0
#define KUI_SCROLLBAR_THUMB 6.0
#define KUI_SCROLLBAR_INSET 3.0
#define KUI_SCROLLBAR_MIN_THUMB 12.0

bool kui_scrollbar_metrics(KuiAppRec *app, int index, double track[4], double thumb[4], double *range,
                           double *offset, double *travel) {
    if (app == NULL || index < 0 || index >= app->node_count) return false;
    KuiNodeRec *node = &app->nodes[index];
    if (node->kind != KUI_SCROLL || node->hidden || node->style.scrollbar != KUI_SCROLLBAR_QUIET) return false;
    uint64_t identity = kui_node_identity(app, index);
    if (identity == 0) return false;
    /* Screen space: x and y already carry the scroll of the containers above this one, as drawing does. */
    double left = node->x;
    double top = node->y;
    double pad_top = top + node->style.border[1];
    bool turned = kui_mirror_side(node, 0) != 0 || kui_mirror_written_side(node, 0) != 0;
    double right = left + node->w - node->style.border[kui_mirror_side(node, 2)];
    double view = node->h - node->style.border[1] - node->style.border[3];
    double range_x = 0.0, range_y = 0.0;
    kui_scroll_ranges(app, index, &range_x, &range_y);
    if (range_y <= 0.0 || view <= 0.0) return false;
    KuiScrollEntry *entry = kui_scroll_find(app, identity);
    double at = clamp_scroll(entry != NULL ? entry->y : node->style.scroll_y, range_y);
    double usable = view - 2.0 * KUI_SCROLLBAR_INSET;
    double length = fmax(usable * view / (view + range_y), KUI_SCROLLBAR_MIN_THUMB);
    if (length > usable) length = usable;
    double slack = usable - length;
    track[0] = turned ? left + node->style.border[kui_mirror_side(node, 0)] : right - KUI_SCROLLBAR_TRACK;
    track[1] = pad_top;
    track[2] = KUI_SCROLLBAR_TRACK;
    track[3] = view;
    thumb[0] = turned ? track[0] + KUI_SCROLLBAR_TRACK - KUI_SCROLLBAR_INSET - KUI_SCROLLBAR_THUMB : track[0] + KUI_SCROLLBAR_INSET;
    thumb[1] = pad_top + KUI_SCROLLBAR_INSET + slack * (at / range_y);
    thumb[2] = KUI_SCROLLBAR_THUMB;
    thumb[3] = length;
    *range = range_y;
    *offset = at;
    *travel = slack;
    return true;
}

/* A thumb shows while the pointer is over its container, or keyboard focus is inside it. Electron's quiet
 * scrollbars show on hover and on focus within. */
bool kui_scrollbar_shown(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    if (app->pointer_present) {
        double left = node->x;
        double top = node->y;
        if (app->pointer_x >= left && app->pointer_x < left + node->w &&
            app->pointer_y >= top && app->pointer_y < top + node->h) return true;
    }
    for (int i = app->focused; i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        if (i == index) return true;
    }
    return false;
}

/* The thumb is drawn darker while it is hovered or dragged, as Electron's quiet thumb is. */
bool kui_scrollbar_active(KuiAppRec *app, int index) {
    uint64_t identity = kui_node_identity(app, index);
    if (app->scroll_drag != 0 && app->scroll_drag == identity) return true;
    double track[4], thumb[4], range = 0.0, offset = 0.0, travel = 0.0;
    if (!kui_scrollbar_metrics(app, index, track, thumb, &range, &offset, &travel)) return false;
    return app->pointer_present && app->pointer_x >= thumb[0] && app->pointer_x < thumb[0] + thumb[2] &&
           app->pointer_y >= thumb[1] && app->pointer_y < thumb[1] + thumb[3];
}

/* A press on a track takes it, so the content under the track is not pressed. A press on the thumb starts a
 * drag. A press above or below the thumb pages toward the press. Containers whose offset the app sets are left
 * alone, as the wheel leaves them. */
bool kui_scrollbar_press(KuiAppRec *app, double x, double y) {
    for (int index = 0; index < app->node_count; index++) {
        double track[4], thumb[4], range = 0.0, offset = 0.0, travel = 0.0;
        if (!kui_scrollbar_metrics(app, index, track, thumb, &range, &offset, &travel)) continue;
        if (x < track[0] || x >= track[0] + track[2] || y < track[1] || y >= track[1] + track[3]) continue;
        uint64_t identity = kui_node_identity(app, index);
        KuiScrollEntry *entry = kui_scroll_find(app, identity);
        if (entry == NULL || entry->app_y != 0.0) return false;
        if (y >= thumb[1] && y < thumb[1] + thumb[3]) {
            app->scroll_drag = identity;
            app->scroll_drag_y = y;
            app->scroll_drag_offset = offset;
            app->scroll_drag_range = range;
            app->scroll_drag_travel = travel;
        } else {
            double target = y < thumb[1] ? offset - track[3] : offset + track[3];
            entry->y = clamp_scroll(target, range);
        }
        rest_y(entry);
        return true;
    }
    return false;
}

/* While a thumb is dragged, the pointer's travel maps onto the scroll range. True while the drag runs. */
bool kui_scrollbar_drag(KuiAppRec *app, double y) {
    if (app->scroll_drag == 0) return false;
    KuiScrollEntry *entry = kui_scroll_find(app, app->scroll_drag);
    if (entry == NULL) {
        app->scroll_drag = 0;
        return false;
    }
    double at = app->scroll_drag_offset;
    if (app->scroll_drag_travel > 0.0) {
        at += (y - app->scroll_drag_y) * app->scroll_drag_range / app->scroll_drag_travel;
    }
    entry->y = clamp_scroll(at, app->scroll_drag_range);
    return true;
}

void kui_scrollbar_release(KuiAppRec *app) {
    app->scroll_drag = 0;
}

bool kui_node_multiline(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return index >= 0 && app->nodes[index].multiline;
}

double kui_node_scroll_y(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || app->nodes[index].kind != KUI_SCROLL) return 0.0;
    const KuiScrollEntry *entry = kui_scroll_find(app, kui_node_identity(app, index));
    if (entry == NULL) return app->nodes[index].style.scroll_y;
    if (entry->glide_y.active) return kui_glide_at(&entry->glide_y, app->time_ms);
    return fmax(0.0, kui_fling_at(&entry->fling_y, app->time_ms, entry->y));
}

double kui_node_scroll_pull(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0 || app->nodes[index].kind != KUI_SCROLL) return 0.0;
    const KuiScrollEntry *entry = kui_scroll_find(app, kui_node_identity(app, index));
    return entry != NULL ? fmax(0.0, -entry->fling_y.over) : 0.0;
}

static bool scroll_moves(const KuiScrollEntry *entry) {
    return entry->glide_x.active || entry->glide_y.active || entry->fling_x.phase != KUI_FLING_NONE ||
           entry->fling_y.phase != KUI_FLING_NONE;
}

/* Before layout, each scroll container takes the offset the engine holds for it. An offset the
 * app set differently from the last frame replaces the held one. */
static void scroll_apply(KuiAppRec *app) {
    app->scroll_gliding = false;
    for (int index = 0; index < app->node_count; index++) {
        if (app->nodes[index].style.scroll_home != 2) continue;
        uint64_t home = kui_node_name(app, index);
        for (int i = 0; home != 0 && i < app->scroll_store_capacity; i++)
            if (app->scroll_store[i].home == home) app->scroll_store[i].used = false;
    }
    for (int index = 0; index < app->node_count; index++) {
        KuiNodeRec *node = &app->nodes[index];
        uint64_t identity = node->kind == KUI_SCROLL ? kui_node_identity(app, index) : 0;
        if (identity == 0) continue;
        scroll_follow(app, index, identity);
        KuiScrollEntry *entry = kui_scroll_entry(app, identity, node->style.scroll_x, node->style.scroll_y);
        entry->name = kui_node_name(app, index);
        int home = node->parent;
        while (home >= 0 && app->nodes[home].style.scroll_home == 0) home = app->nodes[home].parent;
        entry->home = home >= 0 ? kui_node_name(app, home) : 0;
        if (node->style.scroll_x != entry->app_x || node->style.scroll_y != entry->app_y) {
            entry->x = node->style.scroll_x;
            entry->y = node->style.scroll_y;
            entry->app_x = entry->x;
            entry->app_y = entry->y;
            rest_x(entry);
            rest_y(entry);
        }
        if (node->style.scroll_to_set) {
            double ms = app->reduced_motion ? 0.0 : node->style.scroll_ms;
            if (ms > 0.0 && entry->seen != 0) scroll_ease(entry, &node->style, ms, app->time_ms);
            else {
                entry->y = node->style.scroll_to_y;
                rest_y(entry);
            }
        }
        kui_glide_step(&entry->glide_x, app->time_ms, &entry->x);
        kui_glide_step(&entry->glide_y, app->time_ms, &entry->y);
        kui_fling_step(&entry->fling_x, app->time_ms, &entry->x);
        kui_fling_step(&entry->fling_y, app->time_ms, &entry->y);
        if (scroll_moves(entry)) app->scroll_gliding = true;
        entry->seen = app->frame;
        node->style.scroll_x = entry->x + entry->fling_x.over;
        node->style.scroll_y = entry->y + entry->fling_y.over;
    }
}

/* After layout, each held offset stays within the range its content allows. Returns true when
 * an offset moved, so the caller lays out again with it. */
static bool scroll_clamp(KuiAppRec *app) {
    bool moved = false;
    for (int index = 0; index < app->node_count; index++) {
        KuiNodeRec *node = &app->nodes[index];
        uint64_t identity = node->kind == KUI_SCROLL ? kui_node_identity(app, index) : 0;
        KuiScrollEntry *entry = identity != 0 ? kui_scroll_find(app, identity) : NULL;
        if (entry == NULL) continue;
        double range_x = 0.0, range_y = 0.0;
        kui_scroll_ranges(app, index, &range_x, &range_y);
        entry->range_x = range_x;
        entry->range_y = range_y;
        /* An axis the app sets keeps its value, as the app clamps it. */
        if (entry->app_x == 0.0) kui_fling_bound(app, &entry->fling_x, &entry->x, range_x);
        if (entry->app_y == 0.0) kui_fling_bound(app, &entry->fling_y, &entry->y, range_y);
        double x = entry->x + entry->fling_x.over, y = entry->y + entry->fling_y.over;
        if (node->style.scroll_x != x || node->style.scroll_y != y) moved = true;
        node->style.scroll_x = x;
        node->style.scroll_y = y;
    }
    return moved;
}

/* After layout, each text field decides what it shows of its text. The view moves only when the caret or the
 * text changed, and only as far as the caret needs, so a wheel can look elsewhere and a click does not jump. */
static void scroll_fields(KuiAppRec *app) {
    for (int index = 0; index < app->node_count; index++) {
        KuiNodeRec *node = &app->nodes[index];
        if (node->kind != KUI_INPUT || node->hidden) continue;
        uint64_t identity = kui_node_identity(app, index);
        if (identity == 0) continue;
        KuiFieldView view;
        kui_text_field_view(app, node, &view);
        node->text_scroll_held = true;
        node->text_scroll_x = node->text_scroll_y = 0.0;
        scroll_follow(app, index, identity);
        KuiScrollEntry *entry = kui_scroll_find(app, identity);
        if (view.range_x <= 0.0 && view.range_y <= 0.0) {
            if (entry != NULL) entry->x = entry->y = entry->range_x = entry->range_y = 0.0;
            continue;
        }
        size_t length = strlen(node->text);
        bool fresh = entry == NULL;
        if (fresh) entry = kui_scroll_entry(app, identity, 0.0, 0.0);
        entry->name = kui_node_name(app, index);
        kui_glide_step(&entry->glide_x, app->time_ms, &entry->x);
        kui_glide_step(&entry->glide_y, app->time_ms, &entry->y);
        kui_fling_step(&entry->fling_x, app->time_ms, &entry->x);
        kui_fling_step(&entry->fling_y, app->time_ms, &entry->y);
        if (fresh || entry->field_caret != node->caret_index || entry->field_length != length || node->preedit[0] != '\0') {
            if (view.caret_y + view.caret_h > entry->y + view.view_h) entry->y = view.caret_y + view.caret_h - view.view_h;
            if (view.caret_y < entry->y) entry->y = view.caret_y;
            if (view.caret_x + 1.5 > entry->x + view.view_w) entry->x = view.caret_x + 1.5 - view.view_w;
            if (view.caret_x < entry->x) entry->x = view.caret_x;
            rest_x(entry);
            rest_y(entry);
        }
        /* A one-line field that loses the keyboard shows its start again. */
        if (!node->multiline && !node->caret_visible) entry->x = 0.0;
        if (scroll_moves(entry)) app->scroll_gliding = true;
        entry->range_x = view.range_x;
        entry->range_y = view.range_y;
        kui_fling_bound(app, &entry->fling_x, &entry->x, view.range_x);
        kui_fling_bound(app, &entry->fling_y, &entry->y, view.range_y);
        entry->field_caret = node->caret_index;
        entry->field_length = length;
        entry->seen = app->frame;
        node->text_scroll_x = entry->x;
        node->text_scroll_y = entry->y;
    }
}

/* Moves one axis by a delta. Notches add up: a second one aims past where the first one ends. */
static bool scroll_axis(KuiAppRec *app, KuiScrollEntry *entry, bool across, double delta, double range, bool smooth) {
    double *at = across ? &entry->x : &entry->y;
    KuiGlide *glide = across ? &entry->glide_x : &entry->glide_y;
    double base = smooth && glide->active ? glide->to : *at;
    double goal = clamp_scroll(base + delta, range);
    if (goal == base) return false;
    *(across ? &entry->fling_x : &entry->fling_y) = (KuiFling){0};
    if (smooth) {
        kui_glide_to(glide, *at, goal, app->time_ms);
    } else {
        glide->active = false;
        *at = goal;
    }
    return true;
}

/* A scroll moves the innermost container under the pointer that can take it, so a container at
 * its limit hands the motion to the one around it. An axis the app sets takes no motion: the app
 * scrolls that axis itself. The deltas change the offset in pixels, over a short glide when
 * `smooth` is set. */
static void scroll_chain(KuiAppRec *app, int hit, double dx, double dy, bool smooth) {
    for (int index = hit; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
        KuiNodeRec *node = &app->nodes[index];
        if (node->kind == KUI_INPUT && !node->hidden) {
            /* Only a field whose text does not fit has an entry with a range. */
            KuiScrollEntry *field = kui_scroll_find(app, kui_node_identity(app, index));
            if (field == NULL) continue;
            bool across = scroll_axis(app, field, true, dx, field->range_x, smooth);
            bool down = scroll_axis(app, field, false, dy, field->range_y, smooth);
            if (across || down) return;
            continue;
        }
        uint64_t identity = node->kind == KUI_SCROLL && !node->hidden ? kui_node_identity(app, index) : 0;
        if (identity == 0) continue;
        KuiScrollEntry *entry = kui_scroll_entry(app, identity, node->style.scroll_x, node->style.scroll_y);
        bool own_x = entry->app_x == 0.0, own_y = entry->app_y == 0.0;
        double along = kui_mirror_side(node, 0) == 0 ? dx : -dx;
        if (!own_x && !own_y) return;
        double range_x = 0.0, range_y = 0.0;
        kui_scroll_ranges(app, index, &range_x, &range_y);
        bool moved_x = own_x && scroll_axis(app, entry, true, along, range_x, smooth);
        bool moved_y = own_y && scroll_axis(app, entry, false, dy, range_y, smooth);
        if (moved_x || moved_y) return;
    }
}

/* Pixels for one wheel delta. A trackpad's precise deltas arrive as tenths of a point (SDL scales
 * them by 0.1 on macOS), so a fractional delta moves the content one pixel per point, as the
 * fingers move. A whole tick is a notch of a line-based wheel. */
double kui_wheel_pixels(double ticks) {
    if (ticks != trunc(ticks)) return ticks * 10.0;
    return ticks * KUI_WHEEL_PX_PER_TICK;
}

/* Event deltas count wheel ticks, positive for a roll up. A roll up moves the content down, so
 * the scroll offset falls. */
static void scroll_event(KuiAppRec *app) {
    const KuiWheel *wheel = &app->event_wheel;
    if (wheel->finger) {
        kui_finger_scroll(app);
        return;
    }
    /* A trackpad's own pixels move the content exactly as far as the fingers. Its deltas in ticks
     * do not say that: ten points arrive as 1.0, which reads as a wheel notch. */
    if (wheel->precise && wheel->pixels) {
        scroll_chain(app, app->event_node, -wheel->px, -wheel->py, false);
        return;
    }
    scroll_chain(app, app->event_node, kui_wheel_pixels(app->event_dx), -kui_wheel_pixels(app->event_dy),
                 !wheel->precise && !app->reduced_motion);
}

/* The next node outward whose scrolling moves `index`, or -1. A fixed node, such as the layer of an
 * open menu, stays in the window while the page behind it scrolls. */
static int moved_by(const KuiAppRec *app, int index) {
    return app->nodes[index].style.position == 4 ? -1 : app->nodes[index].parent;
}

/* Brings a node into view as a browser's scrollIntoView(false) does: each scroll container above the
 * node, innermost first, moves so that the node's bottom edge meets the bottom of the container's
 * visible area. The offset is set here, and the next layout clamps it to the container's range. A
 * container whose offset the app sets keeps it, because the app scrolls that container itself. */
void kui_scroll_into_view(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) return;
    double node_bottom = app->nodes[index].y + app->nodes[index].ancestor_scroll_y + app->nodes[index].h;
    for (int ancestor = moved_by(app, index); ancestor >= 0; ancestor = moved_by(app, ancestor)) {
        const KuiNodeRec *container = &app->nodes[ancestor];
        if (container->kind != KUI_SCROLL || container->hidden) continue;
        KuiScrollEntry *entry = kui_scroll_entry(app, kui_node_identity(app, ancestor),
                                             container->style.scroll_x, container->style.scroll_y);
        if (entry->app_y != 0.0) continue;
        /* The visible area, in layout coordinates that do not move with the container's offset. */
        double top = container->y + container->ancestor_scroll_y + container->style.border[1];
        double bottom = container->y + container->ancestor_scroll_y + container->h - container->style.border[3];
        entry->y = (node_bottom - top) - (bottom - top);
        rest_y(entry);
    }
}

/* How far a view from `low` to `high` must scroll to show what lies from `from` to `to`, with some room
 * around it. What is larger than the view shows its start. */
static double reveal_by(double from, double to, double low, double high) {
    double room = fmin(8.0, fmax(0.0, (high - low - (to - from)) * 0.5));
    if (from - room < low) return from - room - low;
    return to + room > high ? fmin(to + room - high, from - room - low) : 0.0;
}

/* Scrolls the views around a node as little as shows it, as a browser does when Tab moves the focus. */
void kui_focus_reveal(KuiAppRec *app, int index) {
    if (index < 0 || index >= app->node_count) return;
    if (kui_is_link(&app->nodes[index])) kui_link_place(app, index);
    const KuiNodeRec *node = &app->nodes[index];
    double frame[4] = {kui_mirror_layout_x(node), node->y, node->w, node->h};
    for (int ancestor = moved_by(app, index); ancestor >= 0; ancestor = moved_by(app, ancestor)) {
        const KuiNodeRec *view = &app->nodes[ancestor];
        if (view->kind != KUI_SCROLL || view->hidden) continue;
        KuiScrollEntry *entry = kui_scroll_entry(app, kui_node_identity(app, ancestor), view->style.scroll_x, view->style.scroll_y);
        const double *border = view->style.border;
        if (entry->app_x == 0.0) {
            double by = reveal_by(frame[0], frame[0] + frame[2], kui_mirror_layout_x(view) + border[0],
                                  kui_mirror_layout_x(view) + view->w - border[2]);
            by = fmax(by, -entry->x);
            if (by != 0.0) rest_x(entry);
            entry->x += by;
            frame[0] -= by;
        }
        if (entry->app_y == 0.0) {
            double by = reveal_by(frame[1], frame[1] + frame[3], view->y + border[1], view->y + view->h - border[3]);
            by = fmax(by, -entry->y);
            if (by != 0.0) rest_y(entry);
            entry->y += by;
            frame[1] -= by;
        }
    }
}

void kui_node_reveal(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) kui_focus_reveal(app, kui_node_index(app, key));
}

uint32_t kui_oklch(double lightness, double chroma, double hue, double alpha) {
    double radians = hue * 3.14159265358979323846 / 180.0;
    double a = chroma * cos(radians);
    double b = chroma * sin(radians);
    double l_ = lightness + 0.3963377774 * a + 0.2158037573 * b;
    double m_ = lightness - 0.1055613458 * a - 0.0638541728 * b;
    double s_ = lightness - 0.0894841775 * a - 1.2914855480 * b;
    double l = l_ * l_ * l_;
    double m = m_ * m_ * m_;
    double s = s_ * s_ * s_;
    double linear_r = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    double linear_g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    double linear_b = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
    double values[3] = {linear_r, linear_g, linear_b};
    unsigned int channels[3];
    for (int i = 0; i < 3; i++) {
        double value = values[i];
        if (value < 0.0) {
            value = 0.0;
        }
        if (value > 1.0) {
            value = 1.0;
        }
        double srgb = value <= 0.0031308 ? 12.92 * value
                                         : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
        channels[i] = (unsigned int)(srgb * 255.0 + 0.5);
    }
    unsigned int a8 = (unsigned int)(alpha * 255.0 + 0.5);
    if (a8 > 255) {
        a8 = 255;
    }
    return (channels[0] << 24) | (channels[1] << 16) | (channels[2] << 8) | a8;
}

void kui_focus(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app != NULL) kui_focus_set_rec(app, index);
}

bool kui_node_focus_visible(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return app && index >= 0 && app->focused == index && kui_focus_allowed(app, index) &&
           kui_focus_visible(app, index);
}

void kui_clear_focus(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (!app || app->focused < 0) return;
    /* Explicit blur removes the ring. Sequential navigation still starts
     * from this control, even if the next frame rebuilds the tree. */
    app->tab_origin = kui_node_identity(app, app->focused);
    app->focused = -1;
    app->focus_identity = 0;
}

KuiNode kui_focused(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || !kui_focus_allowed(app, app->focused)) {
        return 0;
    }
    return handle_of(app->focused);
}

void kui_app_set_safe_area(KuiApp handle, double top, double right, double bottom, double left) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return;
    }
    app->safe_area_override = true;
    app->inset_top = top > 0.0 ? top : 0.0;
    app->inset_right = right > 0.0 ? right : 0.0;
    app->inset_bottom = bottom > 0.0 ? bottom : 0.0;
    app->inset_left = left > 0.0 ? left : 0.0;
}

double kui_app_safe_top(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->inset_top : 0.0;
}

double kui_app_safe_right(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? kui_trail_inset(app) : 0.0;
}

double kui_app_safe_bottom(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->inset_bottom : 0.0;
}

double kui_app_keyboard(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->keyboard : 0.0;
}

double kui_app_safe_left(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? kui_lead_inset(app) : 0.0;
}

void kui_node_selection(KuiApp handle, KuiNode node_handle, int start, int end) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    app->nodes[index].selection_start = start;
    app->nodes[index].selection_end = end;
}

void kui_node_caret(KuiApp handle, KuiNode node_handle, int index, bool visible) {
    KuiAppRec *app = app_from(handle);
    int node_index = index_of(app, node_handle);
    if (node_index < 0) {
        return;
    }
    app->nodes[node_index].caret_index = index;
    app->nodes[node_index].caret_visible = visible;
}

void kui_node_secure(KuiApp handle, KuiNode node_handle, bool secure) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index >= 0) {
        app->nodes[index].secure = secure;
    }
}

void kui_node_preedit(KuiApp handle, KuiNode node_handle, const char *text, int caret) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) {
        return;
    }
    KuiNodeRec *node = &app->nodes[index];
    if (text == NULL) {
        node->preedit[0] = '\0';
    } else {
        SDL_utf8strlcpy(node->preedit, text, sizeof(node->preedit));
    }
    node->preedit_caret = caret;
}

KuiNode kui_hit_test_node(KuiApp handle, double x, double y) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return 0;
    }
    return handle_of(kui_hit_test(app, x, y));
}

bool kui_node_is_focused(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    return app != NULL && index >= 0 && app->focused == index && kui_focus_allowed(app, index);
}

KuiNode kui_focus_next(KuiApp handle, int direction) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return 0;
    }
    /* Stepping the tab order is keyboard navigation, so the next focus is visible even when no
     * key event reached the engine (a scripted or headless run). A pointer press clears it. */
    app->focus_keyboard = true;
    return handle_of(kui_focus_step(app, direction));
}

bool kui_focus_scope_push(KuiApp handle, KuiNode root) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && kui_focus_scope_push_rec(app, index_of(app, root));
}

bool kui_focus_scope_pop(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && kui_focus_scope_pop_rec(app);
}

int kui_focus_scope_depth(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->focus_scope_count : 0;
}

static double dom_px(KuiDom *dom, KuiDomNode *node, const char *property) {
    const char *value = kui_dom_computed(dom, node, property);
    if (value == NULL || value[0] == '\0' || strcmp(value, "auto") == 0) return -1.0;
    char *end = NULL;
    double parsed = strtod(value, &end);
    return end == value ? -1.0 : parsed;
}

static unsigned int dom_hex_color(const char *value) {
    if (value == NULL) return 0;
    while (*value == ' ') value++;
    if (*value != '#') return 0;
    value++;
    size_t length = strlen(value);
    if (length >= 6) {
        char hex[7] = {value[0], value[1], value[2], value[3], value[4], value[5], 0};
        return (unsigned int)strtoul(hex, NULL, 16) << 8 | 0xFFu;
    }
    if (length >= 3) {
        char hex[7] = {value[0], value[0], value[1], value[1], value[2], value[2], 0};
        return (unsigned int)strtoul(hex, NULL, 16) << 8 | 0xFFu;
    }
    return 0;
}

static int dom_kind(KuiDom *dom, KuiDomNode *node) {
    const char *tag = kui_dom_tag(node);
    if (strcmp(tag, "input") == 0 || strcmp(tag, "textarea") == 0) return KUI_INPUT;
    if (strcmp(tag, "button") == 0) return KUI_BUTTON;
    if (strcmp(tag, "p") == 0 || strcmp(tag, "span") == 0 || strcmp(tag, "h1") == 0 ||
        strcmp(tag, "h2") == 0 || strcmp(tag, "h3") == 0 || strcmp(tag, "label") == 0) return KUI_TEXT;
    const char *display = kui_dom_computed(dom, node, "display");
    const char *direction = kui_dom_computed(dom, node, "flex-direction");
    if (display != NULL && strcmp(display, "flex") == 0 && direction != NULL &&
        strcmp(direction, "row") == 0) return KUI_ROW;
    return KUI_BOX;
}

static KuiNode dom_create_native(KuiAppRec *app, KuiDom *dom, KuiDomNode *node,
                                 KuiNode parent, const char *key) {
    KuiNode native = kui_node(app->handle, dom_kind(dom, node), parent, key);
    if (native == 0) return 0;
    double width = dom_px(dom, node, "width");
    double height = dom_px(dom, node, "height");
    double font = dom_px(dom, node, "font-size");
    double weight = dom_px(dom, node, "font-weight");
    if (width > 0.0) kui_node_f32(app->handle, native, KUI_PROP_WIDTH, width);
    if (height > 0.0) kui_node_f32(app->handle, native, KUI_PROP_HEIGHT, height);
    if (font > 0.0) kui_node_f32(app->handle, native, KUI_PROP_FONT_SIZE, font);
    if (weight >= 100.0) kui_node_f32(app->handle, native, KUI_PROP_FONT_WEIGHT, weight);
    const char *position = kui_dom_computed(dom, node, "position");
    if (position != NULL && (strcmp(position, "absolute") == 0 || strcmp(position, "fixed") == 0)) {
        kui_node_i32(app->handle, native, KUI_PROP_POSITION, 1);
        double left = dom_px(dom, node, "left");
        double top = dom_px(dom, node, "top");
        double right = dom_px(dom, node, "right");
        double bottom = dom_px(dom, node, "bottom");
        if (left >= 0.0) kui_node_f32(app->handle, native, KUI_PROP_LEFT, left);
        if (top >= 0.0) kui_node_f32(app->handle, native, KUI_PROP_TOP, top);
        if (right >= 0.0) kui_node_f32(app->handle, native, KUI_PROP_RIGHT, right);
        if (bottom >= 0.0) kui_node_f32(app->handle, native, KUI_PROP_BOTTOM, bottom);
    }
    double gap = dom_px(dom, node, "gap");
    if (gap >= 0.0) kui_node_f32(app->handle, native, KUI_PROP_GAP, gap);
    const char *align = kui_dom_computed(dom, node, "align-items");
    int align_value = align == NULL ? 0 : strcmp(align, "flex-start") == 0 ? 1 :
        strcmp(align, "center") == 0 ? 2 : strcmp(align, "flex-end") == 0 ? 3 :
        strcmp(align, "stretch") == 0 ? 4 : 0;
    if (align_value) kui_node_i32(app->handle, native, KUI_PROP_ALIGN_ITEMS, align_value);
    const char *justify = kui_dom_computed(dom, node, "justify-content");
    int justify_value = justify == NULL ? 0 : strcmp(justify, "flex-start") == 0 ? 1 :
        strcmp(justify, "center") == 0 ? 2 : strcmp(justify, "flex-end") == 0 ? 3 :
        strcmp(justify, "space-between") == 0 ? 4 : strcmp(justify, "space-around") == 0 ? 5 :
        strcmp(justify, "space-evenly") == 0 ? 6 : 0;
    if (justify_value) kui_node_i32(app->handle, native, KUI_PROP_JUSTIFY_CONTENT, justify_value);
    const char *white_space = kui_dom_computed(dom, node, "white-space");
    if (white_space != NULL && strcmp(white_space, "normal") != 0)
        kui_node_i32(app->handle, native, KUI_PROP_WHITE_SPACE, 1);
    const char *text_align = kui_dom_computed(dom, node, "text-align");
    int align_text = text_align == NULL ? 0 : strcmp(text_align, "center") == 0 ? 1 :
        strcmp(text_align, "right") == 0 ? 2 : 0;
    if (align_text) kui_node_i32(app->handle, native, KUI_PROP_TEXT_ALIGN, align_text);
    for (int side = 0; side < 4; side++) {
        static const char *names[4] = {"left", "top", "right", "bottom"};
        char property[32];
        snprintf(property, sizeof(property), "padding-%s", names[side]);
        double padding = dom_px(dom, node, property);
        if (padding < 0.0) padding = dom_px(dom, node, "padding");
        if (padding > 0.0) kui_node_f32(app->handle, native, KUI_PROP_PADDING_LEFT + side, padding);
        snprintf(property, sizeof(property), "margin-%s", names[side]);
        double margin = dom_px(dom, node, property);
        if (margin < 0.0) margin = dom_px(dom, node, "margin");
        if (margin >= 0.0) kui_node_f32(app->handle, native, KUI_PROP_MARGIN_LEFT + side, margin);
    }
    double border = dom_px(dom, node, "border-width");
    if (border < 0.0) border = dom_px(dom, node, "border");
    if (border > 0.0) {
        for (int side = 0; side < 4; side++) {
            kui_node_f32(app->handle, native, KUI_PROP_BORDER_LEFT + side, border);
        }
    }
    double radius = dom_px(dom, node, "border-radius");
    if (radius > 0.0) {
        for (int corner = 0; corner < 4; corner++) {
            kui_node_f32(app->handle, native, KUI_PROP_RADIUS_TL + corner, radius);
        }
    }
    unsigned int fill = dom_hex_color(kui_dom_computed(dom, node, "background-color"));
    if (!fill) fill = dom_hex_color(kui_dom_computed(dom, node, "background"));
    if (fill) kui_node_color(app->handle, native, KUI_PROP_FILL, fill);
    const char *transition = kui_dom_computed(dom, node, "transition");
    bool transition_fill = transition[0] == '\0' ||
        strstr(transition, "all") != NULL || strstr(transition, "background") != NULL;
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_FILL, transition_fill ? 1.0 : 0.0);
    bool transition_opacity = transition[0] == '\0' || strstr(transition, "all") != NULL ||
                              strstr(transition, "opacity") != NULL;
    bool transition_radius = transition[0] == '\0' || strstr(transition, "all") != NULL ||
                             strstr(transition, "radius") != NULL;
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_OPACITY, transition_opacity ? 1.0 : 0.0);
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_RADIUS, transition_radius ? 1.0 : 0.0);
    bool transition_layout = transition[0] == '\0' || strstr(transition, "all") != NULL ||
        strstr(transition, "width") != NULL || strstr(transition, "height") != NULL ||
        strstr(transition, "padding") != NULL || strstr(transition, "margin") != NULL;
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_LAYOUT, transition_layout ? 1.0 : 0.0);
    bool transition_transform = transition[0] == '\0' || strstr(transition, "all") != NULL ||
        transition_names(transition, "transform") || transition_names(transition, "translate") ||
        transition_names(transition, "rotate") || transition_names(transition, "scale");
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_TRANSFORM, transition_transform ? 1.0 : 0.0);
    bool transition_basis = transition[0] == '\0' || strstr(transition, "all") != NULL ||
        transition_names(transition, "flex-basis") || transition_names(transition, "flex");
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_BASIS, transition_basis ? 1.0 : 0.0);
    bool transition_shadow = transition[0] == '\0' || strstr(transition, "all") != NULL ||
                             strstr(transition, "shadow") != NULL;
    kui_node_f32(app->handle, native, KUI_PROP_TRANSITION_SHADOW, transition_shadow ? 1.0 : 0.0);

    bool was_hovered = kui_dom_state(node, "hover");
    kui_dom_set_state(dom, node, "hover", true);
    unsigned int hover_fill = dom_hex_color(kui_dom_computed(dom, node, "background-color"));
    if (!hover_fill) hover_fill = dom_hex_color(kui_dom_computed(dom, node, "background"));
    kui_dom_set_state(dom, node, "hover", was_hovered);
    if (hover_fill) kui_node_color(app->handle, native, KUI_PROP_HOVER_FILL, hover_fill);
    unsigned int color = dom_hex_color(kui_dom_computed(dom, node, "color"));
    if (color) kui_node_color(app->handle, native, KUI_PROP_TEXT_COLOR, color);
    unsigned int border_color = dom_hex_color(kui_dom_computed(dom, node, "border-color"));
    if (border_color) kui_node_color(app->handle, native, KUI_PROP_BORDER_COLOR, border_color);
    const char *placeholder = kui_dom_attribute(node, "placeholder");
    const char *value = kui_dom_attribute(node, "value");
    size_t length = kui_dom_text_length(node);
    char *content = malloc(length + 1);
    if (content != NULL) kui_dom_copy_text(node, content, length + 1);
    const char *text = content != NULL ? content : "";
    if (value != NULL && value[0] != '\0') kui_node_text(app->handle, native, value);
    else if (text[0] != '\0') kui_node_text(app->handle, native, text);
    else if (placeholder != NULL && placeholder[0] != '\0') kui_node_text(app->handle, native, placeholder);
    const char *role = kui_dom_attribute(node, "role");
    if (role != NULL && role[0] != '\0') kui_node_role(app->handle, native, role);
    const char *aria_label = kui_dom_attribute(node, "aria-label");
    if (aria_label != NULL && aria_label[0] != '\0') kui_node_label(app->handle, native, aria_label);
    else if (text[0] != '\0') kui_node_label(app->handle, native, text);
    free(content);
    return native;
}

static void hide_absent_native(KuiAppRec *app, KuiDom *dom) {
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *native = &app->nodes[i];
        if (!native->used || native->key[0] == '\0') continue;
        if (kui_dom_find_key(dom, native->key) == NULL) {
            native->hidden = true;
        }
    }
}

static bool sync_dom_parent(KuiAppRec *app, KuiDom *dom, KuiDomNode *node) {
    bool changed = false;
    const char *key = kui_dom_attribute(node, "data-kui-key");
    KuiDomNode *dom_parent = kui_dom_parent(node);
    if (key != NULL && key[0] != '\0' && dom_parent != NULL) {
        const char *parent_key = kui_dom_attribute(dom_parent, "data-kui-key");
        if (parent_key != NULL && parent_key[0] != '\0') {
            KuiNode native_parent = kui_node_find(app->handle, parent_key);
            KuiNode native = kui_node_find(app->handle, key);
            if (native == 0 && native_parent != 0) {
                native = dom_create_native(app, dom, node, native_parent, key);
                changed = changed || native != 0;
            }
            if (native != 0) {
                if (native_parent != 0 && kui_node_parent(app->handle, native) != native_parent)
                    changed = kui_node_reparent(app->handle, native, native_parent) || changed;
                KuiNodeRec *record = &app->nodes[index_of(app, native)];
                record->hidden = strcmp(kui_dom_computed(dom, node, "display"), "none") == 0;
                record->disabled = kui_dom_has_attribute(node, "disabled");
            }

        }
    }
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL;
         child = kui_dom_next_sibling(child)) {
        changed = sync_dom_parent(app, dom, child) || changed;
    }
    return changed;
}

static bool sync_dom_order(KuiAppRec *app, KuiDom *dom, int parent) {
    KuiNodeRec *record = &app->nodes[parent];
    KuiDomNode *element = kui_dom_find_key(dom, record->key);
    if (element == NULL || record->first_child == record->last_child) return false;

    int ordered[KUI_MAX_NODES], count = 0;
    for (KuiDomNode *child = kui_dom_first_child(element); child != NULL;
         child = kui_dom_next_sibling(child)) {
        const char *key = kui_dom_attribute(child, "data-kui-key");
        if (kui_dom_find_key(dom, key) != child) continue;
        int index = index_of(app, kui_node_find(app->handle, key));
        if (index >= 0 && app->nodes[index].parent == parent) ordered[count++] = index;
    }
    if (count < 2) return false;

    int children[KUI_MAX_NODES], length = 0, matched = 0;
    bool changed = false;
    for (int child = record->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        KuiDomNode *mounted = kui_dom_find_key(dom, app->nodes[child].key);
        /* Presentation-only native children retain their slots. */
        int next = child;
        if (mounted != NULL && kui_dom_parent(mounted) == element) {
            if (matched == count) return false;
            next = ordered[matched++];
        }
        changed |= next != child;
        children[length++] = next;
    }
    if (!changed || matched != count) return false;

    record->first_child = children[0];
    record->last_child = children[length - 1];
    memset(record->kind_counts, 0, sizeof(record->kind_counts));
    for (int i = 0; i < length; i++) {
        KuiNodeRec *child = &app->nodes[children[i]];
        child->next_sibling = i + 1 < length ? children[i + 1] : -1;
        int ordinal = kui_next_ordinal(record, child->kind);
        if (child->key[0] == '\0' && child->sibling_ordinal != ordinal)
            kui_node_invalidate_identity(app, children[i]);
        child->sibling_ordinal = ordinal;
    }
    return true;
}

void kui_dom_focus_from_native(KuiApp handle, KuiDom *dom) {
    if (dom == NULL) return;
    KuiNode focused = kui_focused(handle);
    if (focused == 0) return;
    const char *key = kui_node_key_text(handle, focused);
    KuiDomNode *node = kui_dom_find_key(dom, key);
    if (node != NULL) kui_dom_clear_focus(dom, node);
}

void kui_app_bind_dom(KuiApp handle, KuiDom *dom) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return;
    app->dom = dom;
}

bool kui_dom_sync_native(KuiApp handle, KuiDom *dom) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || dom == NULL) return false;
    hide_absent_native(app, dom);
    bool changed = sync_dom_parent(app, dom, kui_dom_root(dom));
    for (int i = 0; i < app->node_count; i++)
        changed = sync_dom_order(app, dom, i) || changed;
    return changed;
}

static void sync_dom_focus_walk(KuiAppRec *app, KuiDomNode *node) {
    const char *key = kui_dom_attribute(node, "data-kui-key");
    if (key != NULL && key[0] != '\0' && kui_dom_state(node, "focus")) {
        KuiNode native = kui_node_find(app->handle, key);
        if (native != 0 && kui_focused(app->handle) != native) {
            kui_focus(app->handle, native);
        }
    }
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL;
         child = kui_dom_next_sibling(child)) {
        sync_dom_focus_walk(app, child);
    }
}

bool kui_dom_sync_focus(KuiApp handle, KuiDom *dom) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || dom == NULL) return false;
    sync_dom_focus_walk(app, kui_dom_root(dom));
    return true;
}

bool kui_node_bind_dom_text(KuiApp handle, const char *key, KuiDomNode *node) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL || node == NULL) return false;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    for (int i = 0; i < app->dom_binding_count; i++) {
        if (strcmp(app->dom_bindings[i].key, key) == 0) {
            app->dom_bindings[i].node = node;
            return true;
        }
    }
    if (app->dom_binding_count >= KUI_MAX_DOM_BINDINGS) return false;
    if (!grow_table((void **)&app->dom_bindings, &app->dom_binding_capacity, app->dom_binding_count + 1, 8,
                    KUI_MAX_DOM_BINDINGS, sizeof(KuiDomTextBinding)))
        return false;
    KuiDomTextBinding *binding = &app->dom_bindings[app->dom_binding_count++];
    SDL_strlcpy(binding->key, key, sizeof(binding->key));
    binding->node = node;
    return true;
}

bool kui_node_is_hovered(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL) return false;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    for (int index = app->hovered; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
        if (strcmp(app->nodes[index].key, key) == 0) return true;
    }
    return false;
}

bool kui_node_hover_state(KuiApp handle, KuiNode node_handle) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0) return false;
    return kui_hover_target(app, index);
}

void kui_node_tooltip(KuiApp handle, KuiNode node_handle, const char *text) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0) return;
    KuiNodeRec *node = &app->nodes[index];
    copy_node_text(node, "tooltip", node->tooltip, sizeof(node->tooltip), text != NULL ? text : "");
}

/* The scope field a kind names: 0 hover, 1 focus, 2 active. */
static int *scope_field(KuiStyle *s, int kind) {
    return kind == 0 ? &s->hover_scope_plus_one : kind == 1 ? &s->focus_scope_plus_one : &s->active_scope_plus_one;
}

/* The index plus one of the node a scope names. An empty key names the first node without one. */
static int scope_plus_one(KuiAppRec *app, const char *key) {
    if (key[0] != '\0') return abs(keyed_node(app, key));
    for (int i = 0; i < app->node_count; i++)
        if (app->nodes[i].key[0] == '\0') return i + 1;
    return 0;
}

/* Points the node's scope at the node keyed `key`. A key not built yet this frame waits for the
 * frame's end, where the whole tree is known. */
static void set_scope(KuiAppRec *app, int index, const char *key, int kind) {
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    int scope = scope_plus_one(app, key);
    if (scope != 0) {
        *scope_field(&app->nodes[index].style, kind) = scope;
        return;
    }
    if (!grow_table((void **)&app->pending_scopes, &app->pending_scope_capacity, app->pending_scope_count + 1, 8,
                    INT_MAX / 2, sizeof(KuiPendingScope)))
        return;
    KuiPendingScope *pending = &app->pending_scopes[app->pending_scope_count++];
    pending->node = index;
    pending->kind = kind;
    SDL_strlcpy(pending->key, key, sizeof(pending->key));
}

static void resolve_pending_scopes(KuiAppRec *app) {
    for (int i = 0; i < app->pending_scope_count; i++) {
        KuiPendingScope *pending = &app->pending_scopes[i];
        if (pending->node < 0 || pending->node >= app->node_count) continue;
        int scope = scope_plus_one(app, pending->key);
        if (scope != 0) *scope_field(&app->nodes[pending->node].style, pending->kind) = scope;
    }
    app->pending_scope_count = 0;
}

void kui_node_hover_scope(KuiApp handle, KuiNode node_handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || key == NULL) return;
    set_scope(app, index, key, 0);
}

void kui_node_label_for(KuiApp handle, KuiNode node_handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || key == NULL || key[0] == '\0') return;
    struct KuiLabelFor *link = NULL;
    for (int i = 0; i < app->label_for_count && link == NULL; i++)
        if (app->label_fors[i].node == index) link = &app->label_fors[i];
    if (link == NULL) {
        if (app->label_for_count == app->label_for_capacity) {
            int capacity = app->label_for_capacity > 0 ? app->label_for_capacity * 2 : 8;
            struct KuiLabelFor *grown = realloc(app->label_fors, (size_t)capacity * sizeof(*grown));
            if (grown == NULL) return;
            app->label_fors = grown;
            app->label_for_capacity = capacity;
        }
        link = &app->label_fors[app->label_for_count++];
    }
    link->node = index;
    link->identity = app->nodes[index].identity_hash;
    link->frame = app->frame;
    char shortened[KUI_KEY_CAP];
    SDL_strlcpy(link->key, kui_stored_key(key, shortened), sizeof(link->key));
}

/* The node a label at this index points at, or -1. A press arrives after the frame that declared
 * the label ended, so links from the previous frame count. */
int kui_label_target(KuiAppRec *app, int index) {
    for (int i = 0; i < app->label_for_count; i++) {
        const struct KuiLabelFor *link = &app->label_fors[i];
        if (link->node != index || link->identity != app->nodes[index].identity_hash ||
            link->frame + 1 < app->frame) continue;
        for (int target = 0; target < app->node_count; target++)
            if (app->nodes[target].used && strcmp(app->nodes[target].key, link->key) == 0) return target;
    }
    return -1;
}

void kui_node_hover_except(KuiApp handle, KuiNode node_handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || key == NULL) return;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    int scope = scope_plus_one(app, key);
    if (scope != 0) app->nodes[index].style.hover_except_plus_one = scope;
}

void kui_node_focus_scope(KuiApp handle, KuiNode node_handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || key == NULL) return;
    if (getenv("KUI_FOCUS_TRACE") != NULL)
        fprintf(stderr, "focus_scope %s -> %s\n", app->nodes[index].key, key);
    set_scope(app, index, key, 1);
}

void kui_node_active_scope(KuiApp handle, KuiNode node_handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (app == NULL || index < 0 || key == NULL) return;
    set_scope(app, index, key, 2);
}

bool kui_node_is_pressed(KuiApp handle, const char *key) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || key == NULL) return false;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    for (int index = app->press_node; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
        if (strcmp(app->nodes[index].key, key) == 0) return true;
    }
    return false;
}

bool kui_dom_append_event_text(KuiDom *dom, KuiDomNode *node, KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || dom == NULL || node == NULL) return false;
    return kui_dom_append_text(dom, node, app->event_text);
}

bool kui_node_bind_dom_style_transition(KuiApp handle, KuiDom *dom, const char *key,
                                        KuiDomNode *node, const char *css_property,
                                        int property, double duration_ms, int easing) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || dom == NULL || key == NULL || node == NULL || css_property == NULL) return false;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    for (int i = 0; i < app->dom_style_binding_count; i++) {
        KuiDomStyleBinding *binding = &app->dom_style_bindings[i];
        if (strcmp(binding->key, key) == 0 && strcmp(binding->css_property, css_property) == 0 &&
            binding->property == property) {
            if (binding->node != node || binding->dom != dom) binding->initialized = false;
            binding->node = node;
            binding->dom = dom;
            binding->property = property;
            binding->duration_ms = duration_ms;
            binding->easing = easing;
            return true;
        }
    }
    if (app->dom_style_binding_count >= KUI_MAX_DOM_BINDINGS) return false;
    if (!grow_table((void **)&app->dom_style_bindings, &app->dom_style_binding_capacity,
                    app->dom_style_binding_count + 1, 8, KUI_MAX_DOM_BINDINGS, sizeof(KuiDomStyleBinding)))
        return false;
    KuiDomStyleBinding *binding = &app->dom_style_bindings[app->dom_style_binding_count++];
    memset(binding, 0, sizeof(*binding));
    SDL_strlcpy(binding->key, key, sizeof(binding->key));
    SDL_strlcpy(binding->css_property, css_property, sizeof(binding->css_property));
    binding->node = node;
    binding->dom = dom;
    binding->property = property;
    binding->duration_ms = duration_ms;
    binding->easing = easing;
    return true;
}

bool kui_node_bind_dom_style(KuiApp handle, KuiDom *dom, const char *key,
                             KuiDomNode *node, const char *css_property, int property) {
    return kui_node_bind_dom_style_transition(handle, dom, key, node, css_property, property, 0.0, 0);
}

void kui_node_clear_dom_bindings(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) {
        app->dom_binding_count = 0;
        app->dom_style_binding_count = 0;
    }
}

static bool parse_css_color(const char *text, uint32_t *out) {
    while (*text == ' ') text++;
    if (text[0] == '#') {
        char *end = NULL;
        unsigned long value = strtoul(text + 1, &end, 16);
        if (end == NULL || (end - (text + 1) != 6 && end - (text + 1) != 8)) return false;
        if (end - (text + 1) == 6) value = (value << 8) | 0xFF;
        *out = (uint32_t)value;
        return true;
    }
    if (SDL_strncasecmp(text, "rgb(", 4) == 0 || SDL_strncasecmp(text, "rgba(", 5) == 0) {
        int red = 0, green = 0, blue = 0, alpha = 255;
        int offset = text[3] == 'a' || text[3] == 'A' ? 5 : 4;
        int count = SDL_sscanf(text + offset, "%d , %d , %d , %d", &red, &green, &blue, &alpha);
        if (count < 3) return false;
        if (count == 3) alpha = 255;
        *out = (uint32_t)((red & 255) << 24) | (uint32_t)((green & 255) << 16) |
               (uint32_t)((blue & 255) << 8) | (uint32_t)(alpha & 255);
        return true;
    }
    if (SDL_strcasecmp(text, "transparent") == 0) {
        *out = 0;
        return true;
    }
    return false;
}

static bool parse_css_length(const char *text, double *out) {
    while (*text == ' ') text++;
    if (SDL_strncasecmp(text, "auto", 4) == 0) return false;
    char *end = NULL;
    double value = strtod(text, &end);
    if (end == text) return false;
    while (*end == ' ') end++;
    if (*end == '%' || *end == 'e' || *end == 'r' || *end == 'v') return false;
    if (*end == 'p' && end[1] == 'x') end += 2;
    if (*end != '\0' && *end != ' ') return false;
    *out = value;
    return true;
}

static bool parse_css_box(const char *text, double out[4]) {
    char buffer[256];
    snprintf(buffer, sizeof(buffer), "%s", text);
    double values[4] = {0, 0, 0, 0};
    int count = 0;
    char *save = NULL;
    for (char *token = SDL_strtok_r(buffer, " \t", &save); token != NULL && count < 4;
         token = SDL_strtok_r(NULL, " \t", &save)) {
        double number = 0.0;
        if (!parse_css_length(token, &number)) return false;
        values[count++] = number;
    }
    if (count == 1) values[1] = values[2] = values[3] = values[0];
    else if (count == 2) { values[2] = values[0]; values[3] = values[1]; }
    else if (count == 3) values[3] = values[1];
    else if (count != 4) return false;
    out[0] = values[0]; out[1] = values[1]; out[2] = values[2]; out[3] = values[3];
    return true;
}

static bool parse_css_transform(const char *value, double out[4]) {
    if (value == NULL) return false;
    while (*value == ' ' || *value == '\t') value++;
    if (strncmp(value, "none", 4) == 0) {
        out[0] = 0.0; out[1] = 1.0; out[2] = 0.0; out[3] = 0.0;
        return true;
    }
    double a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
    if (sscanf(value, "matrix(%lf, %lf, %lf, %lf, %lf, %lf)", &a, &b, &c, &d, &e, &f) == 6) {
        double scale = hypot(a, b);
        if (scale <= 0.0 || fabs(a - d) > 1e-4 || fabs(b + c) > 1e-4) return false;
        out[0] = atan2(b, a);
        out[1] = scale;
        out[2] = e;
        out[3] = f;
        return true;
    }
    double rotate = 0.0, scale = 1.0, tx = 0.0, ty = 0.0;
    bool found = false;
    const char *cursor = value;
    while ((cursor = strstr(cursor, "rotate(")) != NULL) {
        char *endp = NULL;
        double degrees = strtod(cursor + 7, &endp);
        if (endp == cursor + 7) return false;
        rotate += degrees * 0.017453292519943295;
        found = true;
        cursor = endp;
    }
    cursor = value;
    while ((cursor = strstr(cursor, "scale(")) != NULL) {
        char *endp = NULL;
        double amount = strtod(cursor + 6, &endp);
        if (endp == cursor + 6) return false;
        scale *= amount;
        found = true;
        cursor = endp;
    }
    cursor = value;
    while ((cursor = strstr(cursor, "translateX(")) != NULL) {
        char *endp = NULL;
        double x = strtod(cursor + 11, &endp);
        if (endp == cursor + 11) return false;
        tx += x;
        found = true;
        cursor = endp;
    }
    cursor = value;
    while ((cursor = strstr(cursor, "translateY(")) != NULL) {
        char *endp = NULL;
        double y = strtod(cursor + 11, &endp);
        if (endp == cursor + 11) return false;
        ty += y;
        found = true;
        cursor = endp;
    }
    if (!found) {
        const char *translate = strstr(value, "translate(");
        if (translate != NULL) {
            char body[128];
            const char *open = translate + 10;
            const char *close = strchr(open, ')');
            if (close == NULL || (size_t)(close - open) >= sizeof(body)) return false;
            memcpy(body, open, (size_t)(close - open));
            body[close - open] = '\0';
            char *save = NULL;
            char *token = SDL_strtok_r(body, " ,", &save);
            if (token == NULL) return false;
            char *endp = NULL;
            tx += strtod(token, &endp);
            if (endp == token) return false;
            token = SDL_strtok_r(NULL, " ,", &save);
            if (token != NULL) {
                endp = NULL;
                ty += strtod(token, &endp);
                if (endp == token) return false;
            }
            found = true;
        }
    }
    if (!found) return false;
    out[0] = rotate; out[1] = scale; out[2] = tx; out[3] = ty;
    return true;
}

static bool parse_css_origin(const char *value, double out[2]) {
    if (value == NULL) return false;
    char copy[128];
    snprintf(copy, sizeof(copy), "%s", value);
    int count = 0;
    char *save = NULL;
    for (char *token = SDL_strtok_r(copy, " \t", &save); token != NULL && count < 2;
         token = SDL_strtok_r(NULL, " \t", &save)) {
        double number = 0.0;
        if (!parse_css_length(token, &number)) return false;
        out[count++] = number;
    }
    if (count == 1) out[1] = out[0];
    return count > 0;
}

static bool parse_css_cursor_image(const char *value, char *path, size_t capacity,
                                  double *hotspot_x, double *hotspot_y) {
    if (value == NULL || path == NULL) return false;
    const char *start = strstr(value, "url(");
    if (start == NULL) return false;
    start += 4;
    while (*start == ' ' || *start == '\t') start++;
    char quote = 0;
    if (*start == '\'' || *start == '"') quote = *start++;
    const char *end = quote ? strchr(start, quote) : strchr(start, ')');
    if (end == NULL) end = strchr(start, ')');
    if (end == NULL || (size_t)(end - start) >= capacity) return false;
    memcpy(path, start, (size_t)(end - start));
    path[end - start] = '\0';
    const char *cursor = strchr(end, ')');
    cursor = cursor != NULL ? cursor + 1 : end;
    char *next = NULL;
    *hotspot_x = strtod(cursor, &next);
    if (next == cursor) *hotspot_x = 0.0;
    else cursor = next;
    *hotspot_y = strtod(cursor, &next);
    if (next == cursor) *hotspot_y = 0.0;
    return path[0] != '\0';
}

static int css_cursor_code(const char *value) {
    if (value == NULL) return 0;
    if (strcmp(value, "pointer") == 0) return 1;
    if (strcmp(value, "text") == 0) return 2;
    if (strcmp(value, "crosshair") == 0) return 3;
    if (strcmp(value, "move") == 0) return 4;
    if (strcmp(value, "ns-resize") == 0) return 5;
    if (strcmp(value, "ew-resize") == 0) return 6;
    if (strcmp(value, "not-allowed") == 0) return 7;
    if (strcmp(value, "grab") == 0 || strcmp(value, "grabbing") == 0) return 8;
    if (strcmp(value, "wait") == 0) return 10;
    if (strcmp(value, "progress") == 0) return 11;
    if (strcmp(value, "nwse-resize") == 0) return 12;
    if (strcmp(value, "nesw-resize") == 0) return 13;
    if (strcmp(value, "n-resize") == 0) return 14;
    if (strcmp(value, "e-resize") == 0) return 15;
    if (strcmp(value, "se-resize") == 0) return 16;
    if (strcmp(value, "s-resize") == 0) return 17;
    if (strcmp(value, "sw-resize") == 0) return 18;
    if (strcmp(value, "w-resize") == 0) return 19;
    if (strcmp(value, "row-resize") == 0) return 5;
    if (strcmp(value, "col-resize") == 0) return 6;
    if (strcmp(value, "all-scroll") == 0) return 4;
    if (strcmp(value, "zoom-in") == 0 || strcmp(value, "zoom-out") == 0) return 3;
    if (strcmp(value, "none") == 0) return 20;
    return 9;
}

static void apply_dom_bindings(KuiAppRec *app) {
    for (int b = 0; b < app->dom_style_binding_count; b++) {
        KuiDomStyleBinding *binding = &app->dom_style_bindings[b];
        int first = 0, limit = app->node_count;
        if (app->dom != NULL && binding->dom == app->dom) {
            KuiDomNode *current = kui_dom_find_key(app->dom, binding->key);
            KuiNode native = kui_node_find(app->handle, binding->key);
            first = index_of(app, native);
            if (current == NULL || first < 0) continue;
            limit = first + 1;
            if (current != binding->node) {
                kui_node_cancel_animation(app->handle, native, binding->property);
                binding->node = current;
                binding->initialized = false;
            }
        }
        const char *value = kui_dom_computed(binding->dom, binding->node, binding->css_property);
        if (value == NULL || value[0] == '\0') continue;
        for (int i = first; i < limit; i++) {
            KuiNodeRec *node = &app->nodes[i];
            if (!node->used || strcmp(node->key, binding->key) != 0) continue;
            uint32_t color = 0;
            double number = 0.0;
            if (strcmp(binding->css_property, "box-shadow") == 0) {
                char copy[256];
                snprintf(copy, sizeof(copy), "%s", value);
                double lengths[4] = {0, 0, 0, 0};
                int length_count = 0;
                uint32_t shadow_color = 0;
                char *save = NULL;
                for (char *token = SDL_strtok_r(copy, " \t", &save); token != NULL;
                     token = SDL_strtok_r(NULL, " \t", &save)) {
                    double number = 0.0;
                    if (parse_css_length(token, &number)) {
                        if (length_count < 4) lengths[length_count++] = number;
                    } else if (parse_css_color(token, &shadow_color)) { /* color */ }
                }
                if (length_count >= 2)
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_SHADOW_Y, lengths[1]);
                if (length_count >= 3)
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_SHADOW_BLUR, lengths[2]);
                if (shadow_color != 0)
                    kui_node_color(app->handle, handle_of(i), KUI_PROP_SHADOW_COLOR, shadow_color);
            } else if (strcmp(binding->css_property, "background") == 0) {
                const char *explicit_fill = kui_dom_computed(binding->dom, binding->node, "background-color");
                if (explicit_fill[0] != '\0') continue;
                if (parse_css_color(value, &color))
                    kui_node_color(app->handle, handle_of(i), KUI_PROP_FILL, color);
            } else if (strcmp(binding->css_property, "border") == 0) {
                char copy[256];
                snprintf(copy, sizeof(copy), "%s", value);
                double width = -1.0;
                uint32_t border_color = 0;
                char *save = NULL;
                for (char *token = SDL_strtok_r(copy, " \t", &save); token != NULL;
                     token = SDL_strtok_r(NULL, " \t", &save)) {
                    double number = 0.0;
                    if (parse_css_length(token, &number)) width = number;
                    else if (parse_css_color(token, &border_color)) { /* last color wins */ }
                }
                if (width >= 0.0) {
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_BORDER_LEFT, width);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_BORDER_TOP, width);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_BORDER_RIGHT, width);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_BORDER_BOTTOM, width);
                }
                if (border_color != 0)
                    kui_node_color(app->handle, handle_of(i), KUI_PROP_BORDER_COLOR, border_color);
            } else if (strcmp(binding->css_property, "display") == 0) {
                bool hidden = strcmp(value, "none") == 0;
                kui_node_flag(app->handle, handle_of(i), KUI_FLAG_HIDDEN, hidden);
            } else if (binding->property == KUI_PROP_FILL || binding->property == KUI_PROP_TEXT_COLOR) {
                if (parse_css_color(value, &color)) kui_node_color(app->handle, handle_of(i), binding->property, color);
            } else if (strcmp(binding->css_property, "font-weight") == 0) {
                if (!kui_dom_has_declaration(binding->dom, binding->node, "font-weight")) continue;
                double weight = 0.0;
                if (strcmp(value, "normal") == 0) weight = 400.0;
                else if (strcmp(value, "bold") == 0) weight = 700.0;
                else if (strcmp(value, "bolder") == 0) weight = 700.0;
                else if (strcmp(value, "lighter") == 0) weight = 300.0;
                else if (parse_css_length(value, &weight)) { /* numeric weight */ }
                if (weight > 0.0)
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_FONT_WEIGHT, weight);
            } else if (strcmp(binding->css_property, "line-height") == 0) {
                if (!kui_dom_has_declaration(binding->dom, binding->node, "line-height")) continue;
                double height = 0.0;
                if (parse_css_length(value, &height) && strstr(value, "px") == NULL)
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_LINE_HEIGHT, height);
            } else if (strcmp(binding->css_property, "padding") == 0 ||
                       strcmp(binding->css_property, "margin") == 0 ||
                       strcmp(binding->css_property, "border-width") == 0) {
                double box[4];
                if (parse_css_box(value, box)) {
                    int side = 0;
                    if (binding->property == KUI_PROP_PADDING_LEFT ||
                        binding->property == KUI_PROP_MARGIN_LEFT ||
                        binding->property == KUI_PROP_BORDER_LEFT) side = 3;
                    else if (binding->property == KUI_PROP_PADDING_TOP ||
                             binding->property == KUI_PROP_MARGIN_TOP ||
                             binding->property == KUI_PROP_BORDER_TOP) side = 0;
                    else if (binding->property == KUI_PROP_PADDING_RIGHT ||
                             binding->property == KUI_PROP_MARGIN_RIGHT ||
                             binding->property == KUI_PROP_BORDER_RIGHT) side = 1;
                    else if (binding->property == KUI_PROP_PADDING_BOTTOM ||
                             binding->property == KUI_PROP_MARGIN_BOTTOM ||
                             binding->property == KUI_PROP_BORDER_BOTTOM) side = 2;
                    kui_node_f32(app->handle, handle_of(i), binding->property, box[side]);
                }
            } else if (strcmp(binding->css_property, "cursor") == 0) {
                char path[256];
                double hotspot_x = 0.0, hotspot_y = 0.0;
                if (parse_css_cursor_image(value, path, sizeof(path), &hotspot_x, &hotspot_y)) {
                    kui_node_cursor_image(app->handle, handle_of(i), path, hotspot_x, hotspot_y);
                } else {
                    kui_node_i32(app->handle, handle_of(i), KUI_PROP_CURSOR, css_cursor_code(value));
                }
            } else if (strcmp(binding->css_property, "transform") == 0) {
                double transform[4];
                if (parse_css_transform(value, transform)) {
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_ROTATE, transform[0]);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_SCALE, transform[1]);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_TRANSLATE_X, transform[2]);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_TRANSLATE_Y, transform[3]);
                }
            } else if (strcmp(binding->css_property, "transform-origin") == 0) {
                double origin[2];
                if (parse_css_origin(value, origin)) {
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_TRANSFORM_ORIGIN_X_PX, origin[0]);
                    kui_node_f32(app->handle, handle_of(i), KUI_PROP_TRANSFORM_ORIGIN_Y_PX, origin[1]);
                }
            } else if (parse_css_length(value, &number)) {
                bool animatable = binding->property == KUI_PROP_WIDTH || binding->property == KUI_PROP_HEIGHT ||
                                  binding->property == KUI_PROP_OPACITY || binding->property == KUI_PROP_FONT_SIZE ||
                                  binding->property == KUI_PROP_LINE_HEIGHT ||
                                  (binding->property >= KUI_PROP_PADDING_LEFT && binding->property <= KUI_PROP_PADDING_BOTTOM) ||
                                  (binding->property >= KUI_PROP_MARGIN_LEFT && binding->property <= KUI_PROP_MARGIN_BOTTOM);
                if (animatable && kui_node_animating(app->handle, handle_of(i), binding->property)) {
                    if (binding->initialized && fabs(number - binding->last_number) > 0.001) {
                        double current = style_prop(&app->nodes[i].style, binding->property);
                        kui_node_cancel_animation(app->handle, handle_of(i), binding->property);
                        kui_node_animate_eased(app->handle, handle_of(i), binding->property,
                                               current, number, binding->duration_ms,
                                               KUI_ANIM_ONCE, binding->easing);
                        binding->last_number = number;
                    }
                    continue;
                }
                if (animatable && binding->duration_ms > 0.0 && binding->initialized &&
                    fabs(number - binding->last_number) > 0.001) {
                    kui_node_f32(app->handle, handle_of(i), binding->property, binding->last_number);
                    kui_node_animate_eased(app->handle, handle_of(i), binding->property,
                                           binding->last_number, number,
                                           binding->duration_ms, KUI_ANIM_ONCE, binding->easing);
                } else {
                    kui_node_f32(app->handle, handle_of(i), binding->property, number);
                }
                binding->last_number = number;
                binding->initialized = true;
            }
            break;
        }
    }

    for (int b = 0; b < app->dom_binding_count; b++) {
        KuiDomTextBinding *binding = &app->dom_bindings[b];
        int first = 0, limit = app->node_count;
        if (app->dom != NULL && kui_dom_node_index(app->dom, binding->node) >= 0) {
            KuiDomNode *current = kui_dom_find_key(app->dom, binding->key);
            first = index_of(app, kui_node_find(app->handle, binding->key));
            if (current == NULL || first < 0) continue;
            limit = first + 1;
            binding->node = current;
        }
        for (int i = first; i < limit; i++) {
            KuiNodeRec *node = &app->nodes[i];
            if (!node->used || strcmp(node->key, binding->key) != 0) continue;
            /* A layout can run again without a new frame, so text that did not change keeps its place. */
            size_t length = kui_dom_text_length(binding->node);
            if (length == strlen(node->text) && kui_dom_text_equals(binding->node, node->text)) break;
            char *text = node_text_store(app, NULL, length);
            if (text != NULL) {
                kui_dom_copy_text(binding->node, text, length + 1);
                node->text = text;
            }
            break;
        }
    }
}


static bool box_hover_path(const KuiAppRec *app, int index) {
    for (int hovered = app->hovered; hovered >= 0 && hovered < app->node_count; hovered = app->nodes[hovered].parent) {
        if (index == hovered) return true;
    }
    return false;
}

/* Whether a node's hover state is on. A node with a descendant :hover scope follows the pointer
 * over that ancestor; any other node follows the pointer over itself. */
/* CSS's own `:hover` for the element itself, ignoring any hover scope: the pointer is on this node
 * or on one of its descendants (an icon drawn over a tile still hovers the tile). */
bool kui_pointer_on(const KuiAppRec *app, int index) {
    return box_hover_path(app, index);
}

bool kui_hover_target(const KuiAppRec *app, int index) {
    int scope = index;
    if (app->nodes[index].style.hover_scope_plus_one > 0) scope = app->nodes[index].style.hover_scope_plus_one - 1;
    bool hovered = box_hover_path(app, scope);
    /* `.scope:hover > .node:not(:hover)`: on while the scope is hovered but this node is not. */
    if (app->nodes[index].style.hover_elsewhere && hovered && box_hover_path(app, index)) return false;
    /* `.scope:hover .node` overridden by `.other:hover .node { ... !important }`. */
    int except = app->nodes[index].style.hover_except_plus_one - 1;
    if (hovered && except >= 0 && box_hover_path(app, except)) return false;
    return hovered;
}

/* Whether a node follows a focused scope, as a CSS :focus-within rule does. */
bool kui_focus_target(KuiAppRec *app, int index) {
    int scope = index;
    if (app->nodes[index].style.focus_scope_plus_one > 0)
        scope = app->nodes[index].style.focus_scope_plus_one - 1;
    /* A required text input stays valid after blur while it has a value. */
    if (app->nodes[index].style.focus_or_filled) {
        for (int i = scope; i < app->node_count; i++) {
            if (app->nodes[i].kind != KUI_INPUT || !app->nodes[i].text[0]) continue;
            for (int at = i; at >= 0; at = app->nodes[at].parent)
                if (at == scope) return true;
        }
    }
    /* CSS :focus-within: true when the scope node, or anything inside it, holds focus. */
    for (int at = app->focused; at >= 0 && at < app->node_count; at = app->nodes[at].parent)
        if (at == scope) return true;
    return false;
}

/* Whether the pointer press is on a node or on one of its descendants. */
static bool box_press_path(const KuiAppRec *app, int index) {
    for (int pressed = app->press_node; pressed >= 0 && pressed < app->node_count;
         pressed = app->nodes[pressed].parent) {
        if (index == pressed) return true;
    }
    return false;
}

/* Whether a node's active state is on. A node follows the press over itself, or over its
 * active scope node when the converter named one, as hover follows the pointer. */
bool kui_active_target(KuiAppRec *app, int index) {
    int scope = index;
    if (app->nodes[index].style.active_scope_plus_one > 0) scope = app->nodes[index].style.active_scope_plus_one - 1;
    return box_press_path(app, scope) && kui_pointer_allowed(app, app->press_node);
}

/* Set when a box value this frame differs from the value the app set, such as a settled :hover
 * translate. The layout ran with the app's values, so it runs again with these. */
static bool box_values_held = false;

static double box_ease(const KuiStyle *style, int easing, const float *bezier, int steps, int jump, double t) {
    const float *points = style->linear_stops;
    int n = style->linear_count;
    if (n >= 4 && !(n & 1)) {
        for (int i = 2; i < n; i += 2) {
            if (t >= points[i]) continue;
            double span = points[i] - points[i - 2];
            if (span <= 0) continue;
            return points[i - 1] + (points[i + 1] - points[i - 1]) * (t - points[i - 2]) / span;
        }
        return points[n - 1];
    }
    return kui_transition_ease(easing, bezier, steps, jump, t);
}

/* Zeroes count slots from first; a node without a block has every slot zero already. */
static void slot_clear(KuiBoxTransition *slots, int first, int count) {
    if (slots != NULL) memset(&slots[first], 0, (size_t)count * sizeof(KuiBoxTransition));
}

/* Where a value stands that goes from `from` to `target`. A spring also goes on at the speed it set off with. */
static double box_at(const KuiStyle *style, const KuiBoxTransition *state, double duration, int easing, const float *bezier,
                     int steps, int jump, double t) {
    double at = state->from + (state->target - state->from) * box_ease(style, easing, bezier, steps, jump, t);
    return state->speed != 0.0f ? at + state->speed * duration * kui_spring_carry(bezier[1], t) : at;
}

static double box_step(const KuiStyle *style, KuiBoxTransition *state, double base, double target, double now,
                       double duration, double delay, int easing, const float *bezier,
                       int steps, int jump) {
    if (!state->initialized) {
        state->initialized = true;
        state->duration_factor = 1;
        state->base = base;
        state->value = base;
        state->target = target;
        state->from = base;
        state->start = now;
        state->active = duration > 0.0 && fabs(target - base) > 0.0001;
    } else if (fabs(target - state->target) > 0.0001) {
        /* CSS reversing-shortening factor. Sample the old curve at the interruption
         * time, including the elapsed interval since the last frame. */
        double factor = 1.0, speed = 0.0;
        if (state->active && duration > 0.0 && easing == 8 && bezier != NULL && bezier[0] >= KUI_SPRING_MARK) {
            double t = fmin(1, fmax(0, (now - state->start - delay) / duration)), later = fmin(1, t + 0.001);
            state->value = box_at(style, state, duration, easing, bezier, steps, jump, t);
            if (later > t)
                speed = (box_at(style, state, duration, easing, bezier, steps, jump, later) - state->value) / ((later - t) * duration);
        } else if (state->active && duration > 0 && state->duration_factor > 0 &&
            fabs(target - state->base) < 0.0001) {
            double t = (now - state->start - delay) / (duration * state->duration_factor);
            double p = box_ease(style, easing, bezier, steps, jump, fmin(1, fmax(0, t)));
            state->value = state->from + (state->target - state->from) * p;
            factor = fmin(1, fabs(p * state->duration_factor + 1 - state->duration_factor));
        }
        state->base = state->target;
        state->duration_factor = (float)factor;
        state->speed = (float)speed;
        state->from = state->active ? state->value : state->target;
        state->target = target;
        state->start = now;
        state->active = duration > 0.0 && (fabs(state->target - state->from) > 0.0001 || speed != 0.0);
    }
    if (state->active && state->duration_factor > 0 && duration > 0) {
        duration *= state->duration_factor;
        double elapsed = now - state->start - delay;
        double t = elapsed <= 0.0 ? 0.0 : elapsed / duration;
        if (t >= 1.0) { t = 1.0; state->active = false; }
        state->value = box_at(style, state, duration, easing, bezier, steps, jump, t);
    } else {
        state->value = target;
    }
    if (fabs(state->value - base) > 0.0001) box_values_held = true;
    return state->value;
}

/* CSS @starting-style: on the first frame a node exists, its transition runs from the starting value instead
 * of appearing at its target. */
static void start_from(KuiBoxTransition *state, double from, double target, double now, double duration,
                       bool enabled) {
    if (state->initialized || !enabled || duration <= 0.0) return;
    state->initialized = true;
    state->duration_factor = 1;
    state->base = target;
    state->value = from;
    state->from = from;
    state->target = target;
    state->start = now;
    state->active = fabs(target - from) > 0.0001;
}

/* A node's identity from its parent's. The tree is rebuilt each frame, so a node is the same node when its
 * parent is, and it has the same key and kind. A node without a key is placed by its sibling ordinal. */
static uint64_t identity_under(uint64_t parent, const KuiNodeRec *node) {
    uint64_t hash = kui_hash_mix(parent, (uint32_t)node->kind);
    if (node->key[0] != '\0') return kui_hash_bytes(hash, node->key, strlen(node->key));
    return kui_hash_mix(hash, (uint32_t)node->sibling_ordinal);
}

/* A node's identity across frames. */
uint64_t layout_identity_of(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    return identity_under(node->parent >= 0 ? kui_node_state(app, node->parent)->layout_identity
                                           : 1469598103934665603ull, node);
}

static bool side_transitions_running(const KuiAppRec *app) {
    for (int i = 0; i < app->side_count; i++)
        if (app->side_tr[i].slot.active) return true;
    return false;
}

static bool box_transitions_running(const KuiAppRec *app) {
    for (int index = 0; index < app->node_count; index++) {
        if (kui_node_box_active(app, index)) return true;
    }
    return side_transitions_running(app);
}

/* A value few nodes use eases like any value the app changes, its motion held in the side table by
 * the node's identity and the property. Entries whose node is gone are dropped after the pass. */
/* side_step keys for the state shadow layers' gates, above every KUI_PROP_*. */
#define SHADOW_GATE_KEY 0x10000
/* And those for where a child of a settling container stands, and how far it has faded in. */
#define SETTLE_PLACE_KEY 0x20000
#define SETTLE_FADE_KEY 0x20001

/* The entry of a node's property, or NULL. Nodes ask in the order of the last frame, so the next entry is tried first. */
static struct KuiSideTransition *side_find(KuiAppRec *app, uint64_t identity, int prop) {
    for (int k = 0; k < app->side_count; k++) {
        int i = (app->side_next + k) % app->side_count;
        if (app->side_tr[i].identity != identity || app->side_tr[i].prop != prop) continue;
        app->side_next = i + 1;
        return &app->side_tr[i];
    }
    return NULL;
}

static double side_step(KuiAppRec *app, KuiStyle *s, uint64_t identity, int prop, double target, double now,
                        double ms, double delay, int easing, const float *bezier, int steps, int jump) {
    if (identity == 0) return target;
    struct KuiSideTransition *entry = side_find(app, identity, prop);
    if (entry == NULL) {
        if (app->side_count == app->side_capacity) {
            int capacity = app->side_capacity > 0 ? app->side_capacity * 2 : 8;
            struct KuiSideTransition *grown = realloc(app->side_tr, (size_t)capacity * sizeof(*grown));
            if (grown == NULL) return target;
            app->side_tr = grown;
            app->side_capacity = capacity;
        }
        entry = &app->side_tr[app->side_count++];
        memset(entry, 0, sizeof(*entry));
        entry->identity = identity;
        entry->prop = prop;
        entry->born = app->frame;
    }
    entry->seen = app->frame;
    return box_step(s, &entry->slot, target, target, now, ms, delay, easing, bezier, steps, jump);
}

static void step_side_values(KuiAppRec *app, int index, uint64_t identity, double now, double ms, double delay,
                             int easing, const float *bezier, int steps, int jump) {
    KuiStyle *s = &app->nodes[index].style;
    if (s->svg_dash_count > 0) {
        bool animated = kui_node_state(app, index)->svg_dash_anim_ms == app->time_ms;
        for (int k = 0; k < 5; k++) {
            if (k < 4 && k >= s->svg_dash_count) continue;
            int prop = k < 4 ? KUI_PROP_SVG_DASH_BASE + k : KUI_PROP_SVG_DASH_OFFSET;
            /* A keyframe value owns its channel this frame; a transition on another property on
             * the same node must not wrap the animation's changing target. */
            if (animated) continue;
            s->svg_dash[k] = side_step(app, s, identity, prop, s->svg_dash[k], now, ms, delay, easing, bezier, steps, jump);
        }
    }
    /* Grayscale is listed under `filter`, which the engine groups with transform. */
    bool any = s->grayscale > 0.0;
    for (int i = 0; !any && i < app->side_count; i++)
        any = app->side_tr[i].identity == identity && app->side_tr[i].prop == KUI_PROP_FILTER_GRAYSCALE;
    if (any)
        s->grayscale = side_step(app, s, identity, KUI_PROP_FILTER_GRAYSCALE, s->grayscale, now,
                                 s->transition_transform ? ms : 0.0, delay, easing, bezier, steps, jump);
}

/* A child of a container with settle_ms stands where the layout puts it, and is drawn on its way there from where it
 * stood. The first frame of the container shows all of its children at once. */
static void settle_child(KuiAppRec *app, int index, uint64_t identity, double now) {
    static const float soft[4] = {0.22f, 0.9f, 0.3f, 1.0f};
    KuiNodeRec *node = &app->nodes[index];
    KuiStyle *s = &node->style;
    if (s->settle_ms > 0.0) side_step(app, s, identity, KUI_PROP_SETTLE_MS, 1.0, now, 0.0, 0.0, 0, soft, 0, 0);
    if (node->parent < 0 || node->key[0] == '\0') return;
    const KuiNodeRec *parent = &app->nodes[node->parent];
    if (parent->style.settle_ms <= 0.0) return;
    const struct KuiSideTransition *box = side_find(app, kui_node_state(app, node->parent)->layout_identity, KUI_PROP_SETTLE_MS);
    bool first = box == NULL || box->born == app->frame;
    double ms = app->reduced_motion ? 0.0 : parent->style.settle_ms;
    double place = node->y + node->ancestor_scroll_y - parent->y - parent->ancestor_scroll_y;
    const struct KuiSideTransition *stood = side_find(app, identity, SETTLE_PLACE_KEY);
    bool fresh = stood == NULL;
    /* Scrolling rounds to pixels, so a row that stands still in its list seems to move by up to one. */
    if (!fresh && fabs(place - stood->slot.target) < 1.01) place = stood->slot.target;
    s->translate_y += side_step(app, s, identity, SETTLE_PLACE_KEY, place, now, ms, 0.0, 8, soft, 0, 0) - place;
    if (fresh && !first) side_step(app, s, identity, SETTLE_FADE_KEY, 0.0, now, 0.0, 0.0, 8, soft, 0, 0);
    s->opacity *= side_step(app, s, identity, SETTLE_FADE_KEY, 1.0, now, ms, 0.0, 8, soft, 0, 0);
}

static void prune_side_values(KuiAppRec *app) {
    for (int i = app->side_count - 1; i >= 0; i--) {
        if (app->side_tr[i].seen == app->frame) continue;
        app->side_tr[i] = app->side_tr[--app->side_count];
    }
}

static bool node_moving(const KuiAppRec *app, int index) {
    if (kui_node_box_active(app, index)) return true;
    return kui_node_state(app, index)->opacity_active || kui_node_state(app, index)->transition_active;
}

/* CSS transition-behavior: allow-discrete. A node the app hides that allows it stays drawn while its
 * transitions run toward the hidden style, then goes. Once gone, its transitions start afresh, so
 * showing it again plays its starting style, as display: none to block does in a browser. */
static void hold_exiting_nodes(KuiAppRec *app) {
    for (int index = 0; index < app->node_count; index++) {
        KuiNodeRec *node = &app->nodes[index];
        bool hold = false;
        if (node->hidden && node->allow_discrete && kui_node_state(app, index)->shown_before) {
            /* The first hidden frame starts the transitions, so it holds without asking. */
            hold = !kui_node_state(app, index)->exiting || node_moving(app, index);
        }
        if (hold) {
            node->hidden = false;
            node->inert = true;
            kui_node_state(app, index)->exiting = true;
        } else if (kui_node_state(app, index)->exiting || (node->hidden && kui_node_state(app, index)->shown_before)) {
            kui_node_state(app, index)->exiting = false;
            kui_node_box_release(app, index);
            kui_node_state(app, index)->opacity_active = false;
            kui_node_state(app, index)->transition_active = false;
            kui_node_state(app, index)->text_tr.active = false;
            kui_node_state(app, index)->border_tr.active = false;
        }
        if (!node->hidden && !hold) kui_node_state(app, index)->exiting = false;
        kui_node_state(app, index)->shown_before = !node->hidden;
    }
    for (int index = app->node_count; index < KUI_MAX_NODES && index < app->transition_extent; index++) {
        kui_node_state(app, index)->shown_before = false;
        kui_node_state(app, index)->exiting = false;
    }
}

/* A hover or press value that a layout property takes without a transition still differs from the
 * value the app laid the frame out with, so the layout has to run again with it, on every frame the
 * state lasts and not just the one where it began. */
static void hold_layout_value(double base, double target) {
    if (fabs(target - base) > 0.0001) box_values_held = true;
}

void kui_apply_box_transitions(KuiAppRec *app) {
    if (app == NULL) return;
    static bool rotate_trace_read;
    static const char *rotate_trace;
    if (!rotate_trace_read) rotate_trace = getenv("KUI_ROTATE_TRACE");
    rotate_trace_read = true;
    box_values_held = false;
    app->turned_y = false;
    /* Nodes past the end of this frame's tree left it: they enter again when they come back. */
    for (int index = app->node_count; index < app->transition_extent; index++) {
        kui_node_box_release(app, index);
        kui_node_state(app, index)->layout_identity = 0;
    }
    app->transition_extent = app->node_count;
    for (int index = 0; index < app->node_count; index++) {
        KuiNodeRec *node = &app->nodes[index];
        if (!node->used || node->hidden) {
            /* A node that left the tree, or that display: none took out of it, enters again when it
             * comes back, as an element re-added to a page does. */
            if (kui_node_state(app, index)->layout_identity != 0) {
                kui_node_box_release(app, index);
                kui_node_state(app, index)->layout_identity = 0;
            }
            continue;
        }
        KuiStyle *s = &node->style;
        /* A node that takes an index another node held starts with no transition state, so it never moves with the
         * motion of the node it replaced. */
        uint64_t identity = layout_identity_of(app, index);
        if (kui_node_state(app, index)->layout_identity != identity) {
            kui_node_box_release(app, index);
            kui_node_state(app, index)->has_previous_left = false;
            kui_node_state(app, index)->layout_identity = identity;
        }
        /* A transitioned value moves from the value on screen to the value the app set this frame.
         * The state starts at the app's value, so the first frame never moves; a later frame that
         * changes the value starts a transition from wherever the node is, as CSS does when a
         * style change makes a transition apply. A hover or press value overrides the target while
         * it applies, and the way back eases to the app's value. A property whose group is not
         * listed in the transition snaps to its target, as a CSS property the transition-property
         * list leaves out does. */
        double now = app->time_ms;
        /* A hover- or press-only transition: every reader of the duration this frame (this pass, and
         * the fill, text colour, opacity and radius steps at paint) sees zero unless the scope is
         * hovered or pressed. */
        if (s->transition_on_hover || s->transition_on_press) {
            if (s->transition_ms > 0.0) s->transition_ms_declared = s->transition_ms;
            bool on = (s->transition_on_hover && kui_hover_target(app, index)) ||
                      (s->transition_on_press && kui_active_target(app, index));
            s->transition_ms = on ? s->transition_ms_declared : 0.0;
        }
        if (s->has_hover_transition_delay && kui_hover_target(app, index))
            s->transition_delay_ms = s->hover_transition_delay_ms;
        /* Reduced motion drops movement: sizes, transforms and filters snap. Colour and opacity still fade. */
        double ms = app->reduced_motion ? 0.0 : s->transition_ms;
        double delay = s->transition_delay_ms;
        int easing = s->transition_easing;
        const float *bezier = s->transition_bezier;
        int steps = s->transition_steps;
        int jump = s->transition_steps_jump;
        bool hovered = kui_hover_target(app, index);
        bool pressed = kui_active_target(app, index);
        bool focused = kui_focus_target(app, index);
        if (focused && s->has_focus_border_width) {
            for (int side = 0; side < 4; side++) {
                hold_layout_value(s->border[side], s->focus_border_width);
                s->border[side] = s->focus_border_width;
            }
        }
        bool layout = ms > 0.0 && s->transition_layout;
        bool transform = ms > 0.0 && s->transition_transform;
        bool basis = ms > 0.0 && s->transition_basis;
        /* Every box_step below runs under one of these, so a node without them only clears slots,
         * and a node that never held a block has nothing to clear. */
        bool stepping = layout || transform || basis || (ms > 0.0 && s->has_hover_z_index);
        KuiBoxTransition *slots = stepping ? kui_node_box(app, index) : kui_node_state(app, index)->box_transition;
        KuiBoxTransition fallback[KUI_BOX_TRANSITION_SLOTS];
        if (stepping && slots == NULL) {
            /* Out of memory: the node moves without remembering where it was. */
            memset(fallback, 0, sizeof(fallback));
            slots = fallback;
        }
        step_side_values(app, index, identity, now, ms, delay, easing, bezier, steps, jump);
        /* Percentage radii resolve against each axis separately. Retain the fraction
         * until paint so a simultaneous size transition uses the current box. */
        if (s->has_hover_radius && s->transition_radius && (s->radius_percent_x || s->radius_percent_y)) {
            s->radius_percent_x = (float)side_step(app, s, identity, KUI_PROP_RADIUS_PERCENT_X,
                hovered ? 0 : s->radius_percent_x, now, ms, delay, easing, bezier, steps, jump);
            s->radius_percent_y = (float)side_step(app, s, identity, KUI_PROP_RADIUS_PERCENT_Y,
                hovered ? 0 : s->radius_percent_y, now, ms, delay, easing, bezier, steps, jump);
        }
        /* `:hover` letter-spacing. The text is measured again every layout, so the boxes around it
         * grow with it as the spacing eases, as a CSS letter-spacing transition reflows the line. */
        if (s->has_hover_letter_spacing) {
            double rest = s->letter_spacing;
            s->letter_spacing = side_step(app, s, identity, KUI_PROP_LETTER_SPACING,
                                          hovered ? s->hover_letter_spacing : rest, now,
                                          layout ? ms : 0.0, delay, easing, bezier, steps, jump);
            /* This frame was laid out at the resting spacing; lay it out again at this one. */
            if (fabs(s->letter_spacing - rest) > 0.0001) box_values_held = true;
        }
        /* A `:hover` or `:focus` shadow layer transitions from `none` as CSS interpolates it: the
         * layer's colour fades in while its offsets, blur and spread grow from zero. */
        for (int k = 0; k < s->shadow_count; k++) {
            KuiShadowLayer *layer = kui_shadow_layer(app, s, k);
            if (layer->when == KUI_SHADOW_WHEN_ALWAYS) continue;
            bool on = layer->when == KUI_SHADOW_WHEN_HOVER ? hovered :
                      layer->when == KUI_SHADOW_UNLESS_ACTIVE ? !pressed : app->focused == index || focused;
            layer->gate = (float)side_step(app, s, identity, SHADOW_GATE_KEY + k, on ? 1.0 : 0.0, now,
                                           s->transition_shadow ? ms : 0.0, delay, easing, bezier, steps, jump);
        }
        s->shadow_gates_stepped = true;
        /* Resolve each component from the authored transform even on ticks without a rebuild. */
        if ((transform && s->has_3d_transform) || s->has_hover_rotate_x || s->has_active_rotate_x) {
            double rx = pressed && s->has_active_rotate_x ? s->active_rotate_x :
                        hovered && s->has_hover_rotate_x ? s->hover_rotate_x : s->base_rotate_x;
            s->rotate_x = side_step(app, s, identity, KUI_PROP_ROTATE_X, rx, now,
                                    transform ? ms : 0.0, delay, easing, bezier, steps, jump);
        }
        if ((transform && s->has_3d_transform) || s->has_hover_translate_z || s->has_active_translate_z) {
            double tz = pressed && s->has_active_translate_z ? s->active_translate_z :
                        hovered && s->has_hover_translate_z ? s->hover_translate_z : s->base_translate_z;
            s->translate_z = side_step(app, s, identity, KUI_PROP_TRANSLATE_Z, tz, now,
                                       transform ? ms : 0.0, delay, easing, bezier, steps, jump);
        }

        /* The size. A width or height that changes between frames moves from the size on screen to
         * the new size over the node's transition time, so the boxes after it reflow with it, as a
         * CSS transition does. Slots 2 and 3 hold this state. */
        /* Zero is a real size for an app that sets it, but a hover size has no length to grow
         * from on a box that is auto, so it snaps there. */
        if (s->width >= 0.0) {
            double target = focused && s->has_focus_width ? s->focus_width : s->width;
            bool grow = true;
            if (hovered && s->has_hover_width) { target = s->hover_width; grow = s->width > 0.0; }
            if (pressed && s->has_active_width) { target = s->active_width; grow = s->width > 0.0; }
            if (layout && grow) {
                s->width = box_step(s, &slots[2], s->width, target, now, ms, delay, easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 2, 1);
                hold_layout_value(s->width, target);
                s->width = target;
            }
        } else {
            slot_clear(slots, 2, 1);
        }
        if (s->height >= 0.0) {
            double target = s->height;
            bool grow = true;
            if (hovered && s->has_hover_height) { target = s->hover_height; grow = s->height > 0.0; }
            if (pressed && s->has_active_height) { target = s->active_height; grow = s->height > 0.0; }
            if (layout && grow) {
                s->height = box_step(s, &slots[3], s->height, target, now, ms, delay, easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 3, 1);
                hold_layout_value(s->height, target);
                s->height = target;
            }
        } else {
            slot_clear(slots, 3, 1);
        }
        /* The percentage size resolves against the parent in the layout, so easing it and laying out
         * again animates the used size exactly as a CSS percentage width transition does. Slots 30
         * and 31 hold this state. */
        if (s->has_hover_width_percent && s->width > 0) {
            double t = hovered ? 1 : 0;
            if (layout) t = box_step(s, &slots[30], 0, t, now, ms, delay, easing, bezier, steps, jump);
            else slot_clear(slots, 30, 1);
            s->width *= 1 - t;
            s->mixed_width_percent = t * s->hover_width_percent;
            if (t != 0) box_values_held = true;
        } else if (s->has_width_percent && s->width <= 0.0) {
            if (layout) {
                s->width_percent = box_step(s, &slots[30], s->width_percent, s->width_percent, now, ms, delay,
                                            easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 30, 1);
            }
        } else {
            slot_clear(slots, 30, 1);
        }
        if (s->has_height_percent && s->height <= 0.0) {
            if (layout) {
                s->height_percent = box_step(s, &slots[31], s->height_percent, s->height_percent, now, ms, delay,
                                             easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 31, 1);
            }
        } else {
            slot_clear(slots, 31, 1);
        }
        /* The insets. An absolute box whose top or left changes slides over the transition time, as
         * CSS transitions top and left. Slots 26 to 29 hold this state. */
        /* A transition can first appear in the destination rule. Keep the
         * preceding inset without allocating slots for an idle box. */
        KuiNodeState *state = kui_node_state(app, index);
        if (!isnan(s->left)) {
            double from = state->has_previous_left ? state->previous_left : s->left;
            state->previous_left = (float)s->left;
            state->has_previous_left = true;
            if (layout) s->left = box_step(s, &slots[26], from, s->left, now, ms, delay, easing, bezier, steps, jump);
            else slot_clear(slots, 26, 1);
        } else {
            state->has_previous_left = false;
            slot_clear(slots, 26, 1);
        }
        if (!isnan(s->top)) {
            if (layout) s->top = box_step(s, &slots[27], s->top, s->top, now, ms, delay, easing, bezier, steps, jump);
            else slot_clear(slots, 27, 1);
        } else {
            slot_clear(slots, 27, 1);
        }
        if (!isnan(s->right)) {
            if (layout) s->right = box_step(s, &slots[28], s->right, s->right, now, ms, delay, easing, bezier, steps, jump);
            else slot_clear(slots, 28, 1);
        } else {
            slot_clear(slots, 28, 1);
        }
        if (!isnan(s->bottom)) {
            if (layout) s->bottom = box_step(s, &slots[29], s->bottom, s->bottom, now, ms, delay, easing, bezier, steps, jump);
            else slot_clear(slots, 29, 1);
        } else {
            slot_clear(slots, 29, 1);
        }
        if (!isnan(s->left_percent)) {
            if (layout) {
                s->left_percent = box_step(s, &slots[32], s->left_percent, s->left_percent, now, ms, delay,
                                           easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 32, 1);
            }
        } else {
            slot_clear(slots, 32, 1);
        }
        if (!isnan(s->top_percent)) {
            if (layout) {
                s->top_percent = box_step(s, &slots[33], s->top_percent, s->top_percent, now, ms, delay,
                                          easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 33, 1);
            }
        } else {
            slot_clear(slots, 33, 1);
        }
        /* Padding and margin. Slots 6 to 9 hold the four padding sides and 10 to 13 the margins. */
        for (int side = 0; side < 4; side++) {
            double padding_target = s->padding[side];
            if (hovered) {
                if (s->has_hover_padding_side[side]) padding_target = s->hover_padding_side[side];
                else if (s->has_hover_padding) padding_target = s->hover_padding;
            }
            if (pressed) {
                if (s->has_active_padding_side[side]) padding_target = s->active_padding_side[side];
                else if (s->has_active_padding) padding_target = s->active_padding;
            }
            if (focused && s->has_focus_padding_side[side]) padding_target = s->focus_padding_side[side];
            if (layout) {
                s->padding[side] = box_step(s, &slots[6 + side], s->padding[side], padding_target, now, ms, delay,
                                            easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 6 + side, 1);
                hold_layout_value(s->padding[side], padding_target);
                s->padding[side] = padding_target;
            }
            double margin_target = s->margin[side];
            if (hovered) {
                if (s->has_hover_margin_side[side]) margin_target = s->hover_margin_side[side];
                else if (s->has_hover_margin) margin_target = s->hover_margin;
            }
            if (pressed) {
                if (s->has_active_margin_side[side]) margin_target = s->active_margin_side[side];
                else if (s->has_active_margin) margin_target = s->active_margin;
            }
            if (layout) {
                s->margin[side] = box_step(s, &slots[10 + side], s->margin[side], margin_target, now, ms, delay,
                                           easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 10 + side, 1);
                hold_layout_value(s->margin[side], margin_target);
                s->margin[side] = margin_target;
            }
        }
        /* The min and max sizes. Slots 14 to 17 hold them. */
        {
            double target = s->min_width;
            if (hovered && s->has_hover_min_width) target = s->hover_min_width;
            if (pressed && s->has_active_min_width) target = s->active_min_width;
            if (layout) {
                s->min_width = box_step(s, &slots[14], s->min_width, target, now, ms, delay, easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 14, 1);
                hold_layout_value(s->min_width, target);
                s->min_width = target;
            }
        }
        {
            double target = s->min_height;
            if (hovered && s->has_hover_min_height) target = s->hover_min_height;
            if (pressed && s->has_active_min_height) target = s->active_min_height;
            if (layout) {
                s->min_height = box_step(s, &slots[15], s->min_height, target, now, ms, delay, easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 15, 1);
                hold_layout_value(s->min_height, target);
                s->min_height = target;
            }
        }
        if (s->max_width > 0.0) {
            double target = s->max_width;
            if (hovered && s->has_hover_max_width) target = s->hover_max_width;
            if (pressed && s->has_active_max_width) target = s->active_max_width;
            if (layout) {
                s->max_width = box_step(s, &slots[16], s->max_width, target, now, ms, delay, easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 16, 1);
                hold_layout_value(s->max_width, target);
                s->max_width = target;
            }
        } else {
            slot_clear(slots, 16, 1);
        }
        if (s->max_height > 0.0) {
            double target = s->max_height;
            if (hovered && s->has_hover_max_height) target = s->hover_max_height;
            if (pressed && s->has_active_max_height) target = s->active_max_height;
            if (layout) {
                s->max_height = box_step(s, &slots[17], s->max_height, target, now, ms, delay, easing, bezier, steps, jump);
            } else {
                slot_clear(slots, 17, 1);
                hold_layout_value(s->max_height, target);
                s->max_height = target;
            }
        } else {
            slot_clear(slots, 17, 1);
        }
        /* Flex basis. Auto has no length to interpolate from or to, so a change to or from it is
         * instant. Slot 24 holds this state. */
        {
            double target = s->flex_basis;
            if (hovered && s->has_hover_flex_basis) target = s->hover_flex_basis;
            if (pressed && s->has_active_flex_basis) target = s->active_flex_basis;
            bool interpolate = basis && s->flex_basis >= 0.0 && target >= 0.0;
            if (interpolate) {
                s->flex_basis = box_step(s, &slots[24], s->flex_basis, target, now, ms, delay, easing,
                                         bezier, steps, jump);
            } else {
                slot_clear(slots, 24, 1);
                hold_layout_value(s->flex_basis, target);
                s->flex_basis = target;
            }
        }
        /* The transform: a translate, rotate or scale the app changes between frames moves over the
         * node's transform time, as a CSS transform transition does. The value set this frame is the
         * resting value, so a hover or press target, and the way back to rest, follow the node as it
         * moves. Slots 4 and 5 hold the translate, 22 the rotation, 23 the scale, and 34 and 35 the
         * percentage translate. */
        /* A running animation shows its own value over any state's, while the transition beneath it
         * keeps stepping from the author's value, so it is where CSS has it when the animation ends. */
        /* Independent tracks can coexist with a layout offset. An animation
         * declared as a CSS transform list also masks state changes to the
         * components omitted from its keyframes. */
        bool replace_transform = s->animation_replaces_transform && s->animation_applies;
        bool anim_tx = (s->animation_applies & ANIM_TX) != 0;
        double shown_tx = s->translate_x;
        double rest_tx = anim_tx ? s->anim_rest[0] : s->translate_x;
        double target_tx = rest_tx;
        if (hovered && s->has_hover_translate_x) target_tx = s->hover_translate_x;
        if (pressed && s->has_active_translate_x) target_tx = s->active_translate_x;
        if (focused && s->has_focus_translate_x) target_tx = s->focus_translate_x;
        if (transform) {
            start_from(&slots[4], rest_tx + s->start_dx, target_tx, now, ms, s->start_dx != 0.0);
            s->translate_x = box_step(s, &slots[4], rest_tx, target_tx, now, ms, delay, easing, bezier, steps, jump);
        } else {
            slot_clear(slots, 4, 1);
            s->translate_x = target_tx;
        }
        if (replace_transform || anim_tx) s->translate_x = shown_tx;
        bool anim_ty = (s->animation_applies & ANIM_TY) != 0;
        double shown_ty = s->translate_y;
        double rest_ty = anim_ty ? s->anim_rest[1] : s->translate_y;
        double target_ty = rest_ty;
        if (hovered && s->has_hover_translate_y) target_ty = s->hover_translate_y;
        if (pressed && s->has_active_translate_y) target_ty = s->active_translate_y;
        /* A focus scope is what the CSS `input:focus + label` pair needs: the label moves when its field
         * takes focus. */
        if (focused && s->has_focus_translate_y) target_ty = s->focus_translate_y;
        if (transform) {
            start_from(&slots[5], rest_ty + s->start_dy, target_ty, now, ms, s->start_dy != 0.0);
            s->translate_y = box_step(s, &slots[5], rest_ty, target_ty, now, ms, delay, easing, bezier, steps, jump);
        } else {
            slot_clear(slots, 5, 1);
            s->translate_y = target_ty;
        }
        if (replace_transform || anim_ty) s->translate_y = shown_ty;
        settle_child(app, index, identity, now);
        double target_ty_percent = focused && s->has_focus_translate_y_percent ? s->focus_translate_y_percent
                                                                                 : s->translate_y_percent;
        if (transform) {
            s->translate_x_percent = box_step(s, &slots[34], s->translate_x_percent, s->translate_x_percent,
                                              now, ms, delay, easing, bezier, steps, jump);
            s->translate_y_percent = box_step(s, &slots[35], s->translate_y_percent, target_ty_percent,
                                              now, ms, delay, easing, bezier, steps, jump);
        } else {
            slot_clear(slots, 34, 1);
            slot_clear(slots, 35, 1);
            s->translate_y_percent = target_ty_percent;
        }
        bool anim_rotate = (s->animation_applies & ANIM_ROTATE) != 0;
        double shown_rotate = s->rotate;
        double rest_rotate = anim_rotate ? s->anim_rest[2] : s->rotate;
        double target_rotate = rest_rotate;
        if (hovered && s->has_hover_rotate) target_rotate = s->hover_rotate;
        if (pressed && s->has_active_rotate) target_rotate = s->active_rotate;
        double rotate_ms = ms;
        int rotate_easing = easing;
        if (focused && s->has_focus_rotate) {
            target_rotate = s->focus_rotate;
            if (s->focus_ms > 0.0) rotate_ms = s->focus_ms;
            if (s->focus_easing > 0) rotate_easing = s->focus_easing;
        }
        if (transform) {
            s->rotate = box_step(s, &slots[22], rest_rotate, target_rotate, now, rotate_ms, delay, rotate_easing,
                                 bezier, steps, jump);
            if (rotate_trace != NULL && strcmp(node->key, rotate_trace) == 0)
                fprintf(stderr, "rotate %s rest %.1f target %.1f value %.1f active %d focused %d appfocus %d at %.0f\n",
                        node->key, rest_rotate * 57.2958, target_rotate * 57.2958, s->rotate * 57.2958,
                        slots[22].active ? 1 : 0, focused ? 1 : 0, app->focused, now);
        } else {
            slot_clear(slots, 22, 1);
            s->rotate = target_rotate;
        }
        if (replace_transform || anim_rotate) s->rotate = shown_rotate;
        double ry = hovered && s->has_hover_rotate_y ? s->hover_rotate_y : s->rotate_y;
        double skew = s->has_hover_skew_x ? (hovered ? s->hover_skew_x : s->base_skew_x) : s->skew_x;
        if (transform) {
            ry = box_step(s, &slots[39], s->rotate_y, ry, now, ms, delay, easing, bezier, steps, jump);
            skew = box_step(s, &slots[40], s->skew_x, skew, now, ms, delay, easing, bezier, steps, jump);
        } else slot_clear(slots, 39, 2);
        s->skew_x = skew;
        if (hovered && s->hover_decoration) s->text_decoration = s->hover_decoration;
        if (s->has_hover_z_index) {
            /* CSS interpolates z-index as an integer, so a transition over `all` walks it through
             * the values in between: on leave, buttons-1's label stays under the tiles until it
             * climbs past them. */
            double z = hovered ? s->hover_z_index : s->z_index;
            if (ms > 0.0) {
                z = box_step(s, &slots[41], s->z_index, z, now, ms, delay, easing, bezier, steps, jump);
                z = floor(z + 0.5);
            }
            s->z_index = (int)z;
        }
        if (focused && s->focus_text_color) s->text_color = s->focus_text_color;
        if (focused && s->focus_or_filled && s->focus_border_color) s->border_color = s->focus_border_color;
        if (focused && s->focus_scope_plus_one && s->focus_fill) s->fill = s->focus_fill;
        double rest_sx = s->scale_x;
        double target_sx = rest_sx;
        if (hovered && s->has_hover_scale_x) target_sx = s->hover_scale_x;
        if (pressed && s->has_active_scale_x) target_sx = s->active_scale_x;
        double rest_sy = s->scale_y;
        double target_sy = rest_sy;
        if (hovered && s->has_hover_scale_y) target_sy = s->hover_scale_y;
        if (pressed && s->has_active_scale_y) target_sy = s->active_scale_y;
        if (transform) {
            s->scale_x = box_step(s, &slots[36], rest_sx, target_sx, now, ms, delay, easing, bezier, steps, jump);
            s->scale_y = box_step(s, &slots[37], rest_sy, target_sy, now, ms, delay, easing, bezier, steps, jump);
        } else {
            slot_clear(slots, 36, 1);
            slot_clear(slots, 37, 1);
            s->scale_x = target_sx;
            s->scale_y = target_sy;
        }
        /* Under an ancestor's perspective the turn is projected in layout; without one it is the
         * orthographic projection, a signed squeeze. Keep the untransformed parent as the hit area. */
        s->rotate_y_projected = false;
        /* Inside a 3D context layout composes the turn as a real rotation, so neither the squeeze
         * nor the single-node projection applies. */
        bool in_3d = s->rotate_x != 0.0 || s->translate_z != 0.0 ||
                     (node->parent >= 0 && app->nodes[node->parent].style.preserve_3d);
        if (ry != 0.0 && !in_3d) {
            for (int up = node->parent; up >= 0; up = app->nodes[up].parent) {
                if (app->nodes[up].style.perspective > 0.0) { s->rotate_y_projected = true; break; }
            }
        }
        s->rotate_y_now = ry;
        if (ry != 0.0) app->turned_y = true;
        if (!s->rotate_y_projected && !in_3d) s->scale_x *= cos(ry);
        s->backface_culled = s->backface_hidden && !in_3d && cos(ry) <= 1e-8;
        bool anim_scale = (s->animation_applies & ANIM_SCALE) != 0;
        double shown_scale = s->visual_scale;
        double rest_scale = anim_scale ? s->anim_rest[3] : s->visual_scale;
        double target_scale = rest_scale;
        /* A node whose *sibling* is hovered takes the elsewhere scale, as `:not(:hover)` does. */
        bool elsewhere = s->hover_elsewhere && hovered && !box_hover_path(app, index);
        if (s->has_hover_filter_blur || s->hover_elsewhere_blur > 0.0 || s->transition_filter) {
            /* The blur is a value like any other: it eases from the author's blur to the elsewhere
             * blur, so `filter` transitions over the node's duration as the CSS does. */
            double rest_blur = s->has_filter_blur_base ? s->filter_blur_base : 0.0;
            double target_blur = hovered && s->has_hover_filter_blur ? s->hover_filter_blur : rest_blur;
            if (elsewhere && s->hover_elsewhere_blur > 0) target_blur = s->hover_elsewhere_blur;
            s->filter_blur = (s->transition_filter ? ms > 0.0 : transform)
                ? box_step(s, &slots[38], rest_blur, target_blur, now, ms, delay, easing, bezier, steps, jump)
                : target_blur;
        }
        if (s->has_hover_brightness || s->has_active_brightness) {
            double bright = 1.0;
            if (hovered && s->has_hover_brightness) bright = s->hover_brightness;
            if (pressed && s->has_active_brightness) bright = s->active_brightness;
            s->brightness_delta = (float)side_step(app, s, identity, KUI_PROP_HOVER_BRIGHTNESS,
                bright - 1.0, now, s->transition_filter ? ms : 0, delay, easing, bezier, steps, jump);
        }
        if (s->has_hover_filter_shadow) {
            /* The drop-shadow's offset eases with the filter, as `filter` transitions in CSS. */
            double rest[2] = {s->filter_shadow_base_x, s->filter_shadow_base_y};
            double want[2] = {hovered ? s->hover_filter_shadow_x : rest[0],
                              hovered ? s->hover_filter_shadow_y : rest[1]};
            bool eased = s->transition_filter && ms > 0.0;
            double *out[2] = {&s->filter_shadow_x, &s->filter_shadow_y};
            for (int k = 0; k < 2; k++)
                *out[k] = eased ? box_step(s, &slots[42 + k], rest[k], want[k], now, ms, delay, easing, bezier,
                                           steps, jump)
                                : want[k];
        }
        if (elsewhere && s->hover_elsewhere_scale > 0.0) target_scale = s->hover_elsewhere_scale;
        else if (s->hover_elsewhere && box_hover_path(app, index) && s->has_hover_visual_scale)
            target_scale = s->hover_visual_scale;
        else if (hovered && s->has_hover_visual_scale) target_scale = s->hover_visual_scale;
        if (focused && s->has_focus_scale) target_scale = s->focus_scale;
        if (pressed && s->has_active_visual_scale) target_scale = s->active_visual_scale;
        if (transform) {
            start_from(&slots[23], s->start_visual_scale, target_scale, now, ms, s->has_start_visual_scale);
            s->visual_scale = box_step(s, &slots[23], rest_scale, target_scale, now, ms, delay, easing,
                                       bezier, steps, jump);
        } else {
            slot_clear(slots, 23, 1);
            s->visual_scale = target_scale;
        }
        if (replace_transform || anim_scale) s->visual_scale = shown_scale;
    }
    prune_side_values(app);
}

/* True when the point lies over a span of the node that carries a message, such as a link run. */
static bool span_link_at(KuiAppRec *app, int index, double x, double y) {
    const KuiNodeRec *node = &app->nodes[index];
    if (node->span_count == 0 || node->secure) return false;
    double local_x = x, local_y = y;
    if (!kui_transform_inverse(node->transform, &local_x, &local_y)) return false;
    int at = kui_text_node_index(app, node, local_x, local_y);
    for (int i = 0; i < node->span_count; i++) {
        const KuiTextSpan *span = &app->text_span_arena[node->span_first + i];
        if (span->message != 0 && at >= span->start && at < span->end) return true;
    }
    return false;
}

/* The arena index of the span under the point in node `index`, or -1. The character under the point
 * decides, as span_link_at decides for links. */
static int span_arena_at(KuiAppRec *app, int index, double x, double y) {
    const KuiNodeRec *node = &app->nodes[index];
    if (node->span_count == 0 || node->secure) return -1;
    double local_x = x, local_y = y;
    if (!kui_transform_inverse(node->transform, &local_x, &local_y)) return -1;
    int at = kui_text_node_index(app, node, local_x, local_y);
    for (int i = 0; i < node->span_count; i++) {
        const KuiTextSpan *span = &app->text_span_arena[node->span_first + i];
        if (at >= span->start && at < span->end) return node->span_first + i;
    }
    return -1;
}
static void frame_end(KuiAppRec *app, KuiApp handle);

void kui_frame_end(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || !app->in_frame) {
        return;
    }
    frame_end(app, handle);
    if ((app->frame & 1023) == 0) kui_crash_trim();
    frame_pool_close(app);
    /* A trace for pacing measurements: one timestamp per completed frame. */
    if (getenv("KUI_FRAME_LOG") != NULL) {
        double cpu = (double)(SDL_GetPerformanceCounter() - app->frame_start_counter) * 1000.0 /
                     (double)SDL_GetPerformanceFrequency();
        fprintf(stderr, "frame %llu %llu cpu %.2f acquire %.2f fence %.2f atlas %d\n", app->frame,
                (unsigned long long)SDL_GetTicksNS(), cpu, app->acquire_ms, app->fence_ms, app->atlas_uploads);
        app->atlas_uploads = 0;
    }
}

static void invalidate_hit_subtree(KuiAppRec *app, int index) {
    kui_node_state(app, index)->hit_identity = 0;
    for (int c = app->nodes[index].first_child; c >= 0; c = app->nodes[c].next_sibling)
        invalidate_hit_subtree(app, c);
}

/* A hover size can move across a stationary pointer. Sample the in-flight size
 * before hit testing, without committing another transition or changing the
 * declared style that will be used to resolve the new hover target. */
static void layout_for_pointer(KuiAppRec *app) {
    typedef struct { int index; double width, height, scale; } SavedSize;
    SavedSize local[8], *saved = local;
    int count = 0;
    for (int i = 0; app->pointer_present && i < app->node_count; i++) {
        KuiStyle *s = &app->nodes[i].style;
        KuiNodeState *state = kui_node_state(app, i);
        KuiBoxTransition *slots = state->box_transition;
        if (!slots || (!s->has_hover_width && !s->has_hover_height) ||
            (!slots[2].active && !slots[3].active) || state->hit_identity != layout_identity_of(app, i)) continue;
        if (count == 8) {
            SavedSize *more = malloc(sizeof(*saved) * (size_t)app->node_count);
            if (!more) break;
            memcpy(more, local, sizeof(local));
            saved = more;
        }
        saved[count++] = (SavedSize){i, s->width, s->height, s->visual_scale};
        double *fields[] = {&s->width, &s->height, &s->visual_scale};
        int indices[] = {2, 3, 23};
        for (int j = 0; j < 3; j++) {
            KuiBoxTransition sample = slots[indices[j]];
            if (!sample.initialized) continue;
            *fields[j] = box_step(s, &sample, *fields[j], sample.target, app->time_ms, s->transition_ms,
                s->transition_delay_ms, s->transition_easing, s->transition_bezier, s->transition_steps,
                s->transition_steps_jump);
        }
    }
    kui_layout(app);
    if (scroll_clamp(app)) kui_layout(app);
    for (int j = 0; j < count; j++) {
        int i = saved[j].index;
        KuiNodeRec *n = &app->nodes[i];
        /* Descendants also reflowed. A stale child bounds check would otherwise
         * keep the parent hovered after its edge passed the pointer. */
        invalidate_hit_subtree(app, i);
        n->style.width = saved[j].width;
        n->style.height = saved[j].height;
        n->style.visual_scale = saved[j].scale;
    }
    if (saved != local) free(saved);
}

/* Transition state is kept per node index, but an element keeps its index only while the tree before
 * it keeps its size: a checked mark that moves from one choice to the next shifts every later node by
 * one. Before anything reads the state, move each element's state to the index it has now, found by
 * its identity, as a browser keeps an element's running transitions when its siblings change. The
 * index's own layout cache (its Yoga node and cached box) stays with the index. */
static void migrate_node_state(KuiAppRec *app) {
    int n = app->node_count;
    if (n <= 0 || app->node_state_capacity <= 0) return;
    if (kui_node_state_grow(app, n - 1) != &app->node_state[n - 1]) return;
    uint64_t *now = malloc((size_t)n * sizeof(*now));
    if (now == NULL) return;
    bool shifted = false;
    for (int i = 0; i < n; i++) {
        const KuiNodeRec *node = &app->nodes[i];
        /* layout_identity_of, from this frame's parent identity rather than the stored one. */
        uint64_t hash = node->parent >= 0 && node->parent < i ? now[node->parent] : 1469598103934665603ull;
        now[i] = node->used ? identity_under(hash, node) : 0;
        if (now[i] != 0 && app->node_state[i].layout_identity != 0 && app->node_state[i].layout_identity != now[i])
            shifted = true;
    }
    if (!shifted) {
        free(now);
        return;
    }
    int extent = app->transition_extent > n ? app->transition_extent : n;
    if (extent > app->node_state_capacity) extent = app->node_state_capacity;
    /* Old identity -> old index, open addressing over a power of two at least twice the extent. */
    int buckets = 16;
    while (buckets < extent * 2) buckets *= 2;
    int *table = malloc((size_t)buckets * sizeof(*table));
    int *same = malloc((size_t)extent * sizeof(*same));
    KuiNodeState *next = malloc((size_t)extent * sizeof(*next));
    unsigned char *taken = calloc((size_t)extent, 1), *placed = calloc((size_t)extent, 1);
    if (table == NULL || same == NULL || next == NULL || taken == NULL || placed == NULL) {
        free(now); free(table); free(same); free(next); free(taken); free(placed);
        return;
    }
    for (int b = 0; b < buckets; b++) table[b] = -1;
    /* A bucket holds the first index with its identity, and `same` the next one: a list whose rows share
     * a key would otherwise probe past every row for each row. Filling from the end keeps index order. */
    KuiNodeState *old = app->node_state;
    for (int j = extent - 1; j >= 0; j--) {
        uint64_t id = old[j].layout_identity;
        same[j] = -1;
        if (id == 0) continue;
        int b = (int)(id & (uint64_t)(buckets - 1));
        while (table[b] >= 0 && old[table[b]].layout_identity != id) b = (b + 1) & (buckets - 1);
        same[j] = table[b];
        table[b] = j;
    }
    /* An element still at its index keeps it; a moved one takes its state from where it was. */
    for (int i = 0; i < n; i++) {
        if (now[i] != 0 && old[i].layout_identity == now[i]) {
            next[i] = old[i];
            taken[i] = placed[i] = 1;
        }
    }
    for (int i = 0; i < n; i++) {
        if (placed[i] || now[i] == 0) continue;
        int b = (int)(now[i] & (uint64_t)(buckets - 1));
        while (table[b] >= 0 && old[table[b]].layout_identity != now[i]) b = (b + 1) & (buckets - 1);
        int j = table[b];
        if (j < 0) continue;
        /* Taken indices never become free again, so the list drops them as it is read. The last one
         * stays, so that the bucket keeps its identity. */
        while (taken[j] && same[j] >= 0) j = same[j];
        table[b] = j;
        if (taken[j]) continue;
        next[i] = old[j];
        taken[j] = placed[i] = 1;
    }
    /* What is left keeps its index (a new element there is released by its identity), or starts empty. */
    for (int i = 0; i < extent; i++) {
        if (placed[i]) continue;
        if (!taken[i]) {
            next[i] = old[i];
            taken[i] = 1;
        } else {
            node_state_defaults(&next[i]);
        }
    }
    for (int j = 0; j < extent; j++) {
        if (taken[j]) continue;
        free(old[j].box_transition);
    }
    for (int i = 0; i < extent; i++) {
        /* The layout cache belongs to the index. */
        next[i].yoga_node = old[i].yoga_node;
        next[i].node_hash = old[i].node_hash;
        next[i].layout_scratch = old[i].layout_scratch;
        memcpy(next[i].cached_layout, old[i].cached_layout, sizeof(next[i].cached_layout));
    }
    memcpy(app->node_state, next, (size_t)extent * sizeof(*next));
    free(now); free(table); free(same); free(next); free(taken); free(placed);
}

static const char *pointer_tooltip(const KuiAppRec *app) {
    for (int index = app->hovered; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
        if (app->nodes[index].tooltip[0] != '\0') return app->nodes[index].tooltip;
    }
    return "";
}

int kui_tooltip_len(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? (int)strlen(pointer_tooltip(app)) : 0;
}

int kui_tooltip_byte(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= (int)strlen(pointer_tooltip(app))) return 0;
    return (unsigned char)pointer_tooltip(app)[index];
}

static void frame_end(KuiAppRec *app, KuiApp handle) {
    app->in_frame = false;
    resolve_pending_scopes(app);
    apply_dom_bindings(app);
    kui_focus_frame_end(app);
    /* Text line metrics round to device pixels, so layout needs this
     * frame's backing scale. */
    if (!app->headless && app->window != NULL) {
        int pixels_w = 0, pixels_h = 0;
        if (SDL_GetWindowSizeInPixels(app->window, &pixels_w, &pixels_h) && app->width > 0)
            app->render_scale = fmax(1.0, (double)pixels_w / app->width);
    }
    Uint64 layout_start = SDL_GetPerformanceCounter();
    migrate_node_state(app);
    scroll_apply(app);
    if (!app->headless && app->native_scrolls != NULL) kui_native_platform_scroll_prelayout(app);
    hold_exiting_nodes(app);
    layout_for_pointer(app);
    scroll_fields(app);
    if (app->headless && app->pointer_delay_frames > 0 &&
        app->frame >= (unsigned long long)app->pointer_delay_frames)
        app->pointer_present = true;
    kui_text_selection_resolve(app);
    int previous_hovered = app->hovered;
    int previous_pressed = app->press_node;
    app->hovered = app->pointer_present ? kui_hover_test(app, app->pointer_x, app->pointer_y) : -1;
    if (getenv("KUI_HOVER_TRACE") != NULL && strcmp(getenv("KUI_HOVER_TRACE"), "all") == 0) {
        /* The whole hover path, so a scoped hover can be compared with the browser's element. */
        char path[512];
        path[0] = '\0';
        for (int index = app->hovered; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
            const char *key = app->nodes[index].key;
            if (key[0] == '\0') continue;
            if (path[0] != '\0' && strlen(path) + 1 < sizeof(path)) strcat(path, "^");
            if (strlen(path) + strlen(key) + 1 >= sizeof(path)) break;
            strcat(path, key);
        }
        if (path[0] == '\0') strcpy(path, "-");

        fprintf(stderr, "hoverall %.0f %s %.1f %.1f\n", app->time_ms, path, app->pointer_x, app->pointer_y);
    }
    if (getenv("KUI_HOVER_TRACE") != NULL && app->hovered != previous_hovered) {
        const char *key = app->hovered >= 0 ? app->nodes[app->hovered].key : "-";
        fprintf(stderr, "hover %s at %.0f pointer %.1f %.1f\n", key, app->time_ms,
                app->pointer_x, app->pointer_y);
    }
    app->hovered_link = app->pointer_present && app->hovered >= 0 &&
                        span_link_at(app, app->hovered, app->pointer_x, app->pointer_y);
    if (app->headless && app->pointer_present && getenv("KUI_PRESS") != NULL) {
        int hit = kui_hit_test(app, app->pointer_x, app->pointer_y);
        if (hit >= 0) {
            app->press_node = hit;
            app->press_x = app->pointer_x;
            app->press_y = app->pointer_y;
            app->press_text_identity =
                kui_node_identity(app, kui_hover_test(app, app->pointer_x, app->pointer_y));
        }
        kui_press_focus(app, hit);
    }
    /* A span's hover and active colors follow the character under the pointer and under the press.
     * The press resolves through the node's identity, so it survives the frame's rebuild. */
    app->hover_text_span = app->pointer_present && app->hovered >= 0
                               ? span_arena_at(app, app->hovered, app->pointer_x, app->pointer_y) + 1
                               : 0;
    int press_text = kui_node_find_identity(app, app->press_text_identity);
    app->press_text_span = press_text >= 0
                               ? span_arena_at(app, press_text, app->press_x, app->press_y) + 1
                               : 0;
    /* A transition starts on the frame that first observes its hover or press state, as in a
       browser, so transitions are applied after that state and the layout is then redone with
       the values they produce for this frame. */
    kui_apply_box_transitions(app);
    if (app->hovered != previous_hovered || app->press_node != previous_pressed ||
        box_values_held || box_transitions_running(app) || app->space3d_active || app->turned_y) {
        /* Turned boxes read this frame's rotateY from the step above; the layout itself is cached,
         * so only the transform pass runs again. */
        kui_layout(app);
    }
    /* What this frame paints is what the next frame's pointer is tested against. */
    for (int index = 0; index < app->node_count; index++) {
        const KuiNodeRec *node = &app->nodes[index];
        kui_node_state(app, index)->hit_identity = node->used && !node->hidden ? kui_node_state(app, index)->layout_identity : 0;
        kui_node_state(app, index)->hit_transform = node->transform;
        kui_node_state(app, index)->hit_z = node->style.z_index;
        kui_node_state(app, index)->hit_collapsed = node->transform_collapsed;
        kui_node_state(app, index)->hit_rect[0] = node->x;
        kui_node_state(app, index)->hit_rect[1] = node->y;
        kui_node_state(app, index)->hit_rect[2] = node->w;
        kui_node_state(app, index)->hit_rect[3] = node->h;
    }
    app->hit_extent = app->node_count;
    kui_platform_sync_cursor(app);
    kui_platform_tooltip(app, pointer_tooltip(app));
    Uint64 layout_end = SDL_GetPerformanceCounter();
    app->layout_ms = (double)(layout_end - layout_start) * 1000.0 /
                     (double)SDL_GetPerformanceFrequency();
    if (app->dom != NULL) kui_dom_sync_focus(handle, app->dom);
    /* The native views over a page move with it, so its place comes first. */
    kui_slide_step(app);
    if (!app->headless) kui_native_platform_sync_buttons(app);
    if (!app->headless && app->native_scrolls != NULL) kui_native_platform_scroll_sync(app);
    if (!app->headless) kui_native_platform_sync_date_pickers(app);
    if (!app->headless) kui_native_platform_sync_switches(app);
#if defined(SDL_PLATFORM_IOS)
    if (!app->headless) kui_uikit_question_sync(app);
#endif
    kui_web_place(app);
    Uint64 render_start = SDL_GetPerformanceCounter();
    kui_render(app);
    Uint64 render_end = SDL_GetPerformanceCounter();
    /* Commit after the present: the frame's drawable is presented in the transaction this commit flushes,
       so the drawn frame and the native views change on the same screen refresh. */
    if (!app->headless) kui_native_platform_commit(app);
    if (app->input_pending) {
        Uint64 now = SDL_GetPerformanceCounter();
        double ms = (double)(now - app->input_event_tick) * 1000.0 /
                    (double)SDL_GetPerformanceFrequency();
        if (app->input_latency_count < 1024) app->input_latency_ms[app->input_latency_count++] = ms;
        app->input_pending = false;
    }
    /* Assistive technology reads the tree far less often than the display refreshes, and
     * rebuilding it costs as much as a layout. It follows focus and structure at once and
     * positions ten times a second; on macOS a client's query also refreshes it on demand. */
    {
        Uint64 now = SDL_GetTicksNS();
        if (app->ax_updated_ns == 0 || app->focused != app->ax_focused || app->node_count != app->ax_node_count ||
            now - app->ax_updated_ns >= 100000000ULL) {
            kui_accessibility_update(app);
            app->ax_updated_ns = now;
            app->ax_focused = app->focused;
            app->ax_node_count = app->node_count;
            app->ax_stale = false;
        } else {
            app->ax_stale = kui_accessibility_mark_stale(app) && !app->headless;
        }
        speak_messages(app);
    }
    const char *sample_env = getenv("KUI_FRAME_SAMPLES");
    if (sample_env != NULL && atoi(sample_env) > 1) {
        int samples = atoi(sample_env);
        if (samples > 240) samples = 240;
        double times[240];
        for (int i = 0; i < samples; i++) {
            app->shown_frame = 0;
            Uint64 start = SDL_GetPerformanceCounter();
            kui_render(app);
            Uint64 end = SDL_GetPerformanceCounter();
            times[i] = (double)(end - start) * 1000.0 / (double)SDL_GetPerformanceFrequency();
        }
        for (int i = 1; i < samples; i++) {
            double value = times[i];
            int j = i - 1;
            while (j >= 0 && times[j] > value) {
                times[j + 1] = times[j];
                j--;
            }
            times[j + 1] = value;
        }
        printf("{\"frame_samples\": %d, \"frame_ms_p50\": %.3f, \"frame_ms_p95\": %.3f}\n",
               samples, times[samples / 2], times[(int)((double)(samples - 1) * 0.95)]);
        fflush(stdout);
    }
    app->text_drawn = true;
    kui_platform_sync_text_input(app);
    app->text_drawn = false;
    if (getenv("KUI_FRAME_METRICS") != NULL) {
        Uint64 wait_start = SDL_GetPerformanceCounter();
        bool complete = app->gpu != NULL && SDL_WaitForGPUIdle(app->gpu);
        Uint64 wait_end = SDL_GetPerformanceCounter();
        double elapsed = (double)(SDL_GetPerformanceCounter() - app->frame_start_counter) * 1000.0 /
                         (double)SDL_GetPerformanceFrequency();
        double freq = (double)SDL_GetPerformanceFrequency();
        printf("{\"app_frame_ms\":%.6f,\"layout_ms\":%.6f,\"render_ms\":%.6f,\"gpu_wait_ms\":%.6f,\"nodes\":%d,\"path_strokes\":%d,\"images\":%d,\"gpu_complete\":%s,\"gpu_backend\":\"%s\"}\n",
               elapsed, app->layout_ms,
               (double)(render_end - render_start) * 1000.0 / freq,
               (double)(wait_end - wait_start) * 1000.0 / freq,
               app->node_count, app->path_count, app->image_count, complete ? "true" : "false",
               app->gpu != NULL ? SDL_GetGPUDeviceDriver(app->gpu) : "none");
        fflush(stdout);
    }
    /* A headless run writes its snapshot and tree once, for the last frame (or at exit when the
     * app stops first). Writing them every frame cost a PNG encode and a file per frame. */
    if (app->live != NULL) {
        kui_live_present(app);
    } else if (app->headless) {
        bool last = app->headless_frames <= 0 || app->frame + 1 >= (unsigned long long)app->headless_frames;
        app->headless_dump_pending = !last;
        if (last) headless_dump(app);
        /* KUI_SNAPSHOT_DIR keeps every frame from KUI_SNAPSHOT_FROM on as frame-NNNNN.png, so a run
         * with a fixed KUI_FRAME_MS step records an animation frame by frame. */
        const char *frames_dir = app->owner == 0 ? getenv("KUI_SNAPSHOT_DIR") : NULL;
        const char *from = getenv("KUI_SNAPSHOT_FROM");
        if (frames_dir != NULL && frames_dir[0] != '\0' &&
            app->frame >= (unsigned long long)(from != NULL ? atoll(from) : 0)) {
            char path[1024];
            SDL_snprintf(path, sizeof(path), "%s/frame-%05llu.png", frames_dir, app->frame);
            kui_write_snapshot(app, path);
        }
    }
    kui_platform_present(app);
    if (app->hot_window_path[0] != '\0' && !app->hot_first_frame_reported) {
        /* The development tool times a save from this line to the first frame the window shows. */
        app->hot_first_frame_reported = true;
        fprintf(stderr, "kestrel hot: first frame\n");
        fflush(stderr);
    }
    /* All visible textures have now been marked, including cache hits. */
    if (app->image_budget_pending) kui_image_trim(app, KUI_IMAGE_BUDGET);
    kui_image_loader_drop(app, NULL);
    kui_remote_start(app);
    app->frame_present_counter = SDL_GetPerformanceCounter();
    if (!app->ready_written) {
        const char *ready = getenv("KUI_READY_FILE");
        if (ready != NULL && ready[0] != '\0') {
            FILE *file = fopen(ready, "w");
            if (file != NULL) {
                fputs("ready\n", file);
                fclose(file);
            }
        }
        app->ready_written = true;
    }
    const char *hold = getenv("KUI_HOLD_MS");
    if (hold != NULL && atoi(hold) > 0 && !app->hold_done) {
        SDL_Delay((Uint32)atoi(hold));
        app->hold_done = true;
    }
    app->frame++;
    if (app->headless && app->headless_frames > 0 &&
        app->frame >= (unsigned long long)app->headless_frames) {
        app->running = false;
    }
    /* KUI_EXIT_AFTER_SCRIPT=1 ends a windowed run once its script has played out, so that
     * KUI_INPUT_METRICS is written. Headless runs end by KUI_FRAMES instead. */
    if (!app->headless && app->script_count > 0 && app->script_pos >= app->script_count &&
        app->frame >= app->script_wait_frame && getenv("KUI_EXIT_AFTER_SCRIPT") != NULL) {
        app->running = false;
    }
}

double kui_touch_clock(const KuiAppRec *app) {
    return kui_simulated_time ? app->time_ms : (double)SDL_GetTicks();
}

/* A finger that has moved away from where it landed drags, however long it takes. */
static bool long_press_waits(const KuiAppRec *app) {
    return app->touch_active && !app->touch_long_sent && app->finger.state != KUI_FINGER_LEAVES;
}

/* How long until the finger has rested for a long press. A phone hands over what a finger did during a slow frame in
 * the next moments, not at once, so a loop that comes late to the deadline gives it a few frames. */
static double long_press_wait_ms(KuiAppRec *app) {
    double now = kui_touch_clock(app), left = app->touch_start_ms + 500.0 - now;
    if (left > 0.0) return left;
    if (app->touch_grace_ms == 0.0) app->touch_grace_ms = left < -30.0 && !app->headless ? now + 60.0 : now;
    return fmax(app->touch_grace_ms - now, 0.0);
}

static bool long_press_due(KuiAppRec *app) {
    if (!long_press_waits(app) || long_press_wait_ms(app) > 0.0) return false;
    /* After a slow frame the finger may have left or moved in time, and the queue still holds that. */
    if (!kui_simulated_time && kui_platform_finger_waits(app->touch_start_ms + 500.0)) return false;
    app->touch_long_sent = true;
    kui_edit_leave(app, app->touch_start_x, app->touch_start_y);
    app->event_activated = false;
    app->event_pointer_id = 1;
    app->event_kind = KUI_EVENT_LONG_PRESS;
    app->event_x = app->touch_start_x;
    app->event_y = app->touch_start_y;
    app->event_dx = 0.0;
    app->event_dy = 0.0;
    app->event_node = kui_hit_test(app, app->touch_start_x, app->touch_start_y);
    app->event_msg = app->event_node >= 0 ? app->nodes[app->event_node].msg : 0;
    return true;
}

static bool timer_due(KuiAppRec *app) {
    double now = timer_clock(app);
    int pick = -1;
    for (int i = 0; i < 32; i++) {
        if (!app->timers[i].active || app->timers[i].due_ms > now) continue;
        if (pick < 0 || app->timers[i].due_ms < app->timers[pick].due_ms ||
            (app->timers[i].due_ms == app->timers[pick].due_ms && app->timers[i].id < app->timers[pick].id))
            pick = i;
    }
    if (pick < 0) return false;
    /* One delivery carries all elapsed periods. Keep the original phase without a catch-up burst. */
    double interval = app->timers[pick].interval_ms;
    double next = app->timers[pick].due_ms + interval;
    double missed = 1.0;
    if (next <= now) {
        double skip = floor((now - next) / interval) + 1.0;
        next += skip * interval;
        missed += skip;
    }
    app->timers[pick].due_ms = next;
    app->event_kind = KUI_EVENT_TIMER;
    app->event_node = -1;
    app->event_msg = app->timers[pick].msg;
    app->event_data = NULL;
    app->event_step = 0;
    app->event_timer = app->timers[pick].id;
    app->event_missed = missed > 2147483647.0 ? 2147483647 : (int)missed;
    return true;
}

static double timer_wait_ms(KuiAppRec *app) {
    double wait = -1.0;
    for (int i = 0; i < 32; i++) {
        if (!app->timers[i].active) continue;
        if (wait < 0.0 || app->timers[i].due_ms < wait) wait = app->timers[i].due_ms;
    }
    if (wait < 0.0) return -1.0;
    double now = timer_clock(app);
    return wait > now ? wait - now : 0.0;
}

/* An app may stop drawing right after a frame that left the accessibility tree behind. The wait for the
 * next event then ends once, in time to bring it up to date. */
static double accessibility_wait_ms(KuiAppRec *app) {
    if (!app->ax_stale) return -1.0;
    Uint64 now = SDL_GetTicksNS(), due = app->ax_updated_ns + 100000000ULL;
    if (now < due) return (double)(due - now) / 1e6;
    kui_accessibility_update(app);
    app->ax_updated_ns = now;
    app->ax_stale = false;
    return -1.0;
}

/* A screen reader presses a node, not a place, so the event names the node and stands at its middle. The
 * page can have been built again since the reader saw it, so the message is the one the node has now. */
static void press_node(KuiAppRec *app, uint64_t identity) {
    app->event_node = -1;
    app->event_pointer_id = 0;
    for (int i = 0; i < app->node_count && identity != 0; i++) {
        const KuiNodeRec *node = &app->nodes[i];
        if (!node->used || kui_node_identity(app, i) != identity) continue;
        double frame[4] = {node->x, node->y, node->w, node->h};
        kui_transform_rect(node->transform, frame);
        app->event_node = i;
        if (node->msg != 0) app->event_msg = node->msg;
        app->event_x = frame[0] + frame[2] / 2.0;
        app->event_y = frame[1] + frame[3] / 2.0;
        app->event_dx = app->event_dy = 0.0;
        return;
    }
}

static bool post_due(KuiAppRec *app) {
    if (app->post_lock == NULL) {
        return false;
    }
    SDL_LockMutex(app->post_lock);
    bool due = app->post_count > 0;
    if (due) {
        app->event_kind = app->post_kind[app->post_head];
        app->event_msg = app->post_msg[app->post_head];
        app->event_data = app->post_data[app->post_head];
        app->event_step = app->post_step[app->post_head];
        if (app->event_kind == KUI_EVENT_POINTER_UP || app->event_step != 0) press_node(app, app->post_node[app->post_head]);
        /* Assistive technology and the controls of the system post a pointer-up, and it is a completed click. */
        app->event_activated = app->event_kind == KUI_EVENT_POINTER_UP;
        app->event_timer = 0;
        app->event_missed = 0;
        app->post_head = (app->post_head + 1) % 256;
        app->post_count--;
    }
    SDL_UnlockMutex(app->post_lock);
    return due;
}

/* KUI_MOD_PRIMARY becomes the platform's own modifier. Shortcuts and menu items store
 * the resolved bits, so a key press matches them by exact comparison. */
int kui_resolve_primary_mods(int mods) {
    if ((mods & KUI_MOD_PRIMARY) == 0) {
        return mods;
    }
    mods &= ~KUI_MOD_PRIMARY;
#ifdef __APPLE__
    return mods | KUI_MOD_GUI;
#else
    return mods | KUI_MOD_CTRL;
#endif
}

void kui_app_shortcut(KuiApp handle, int key, int mods, int msg) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->shortcut_count >= 32 || key == 0) {
        return;
    }
    app->shortcuts[app->shortcut_count].key = key;
    app->shortcuts[app->shortcut_count].mods = kui_resolve_primary_mods(mods);
    app->shortcuts[app->shortcut_count].msg = msg;
    app->shortcut_count++;
}

bool kui_shortcut_key(KuiAppRec *app, int key, int mods) {
    if (app == NULL) {
        return false;
    }
    for (int i = 0; i < app->shortcut_count; i++) {
        if (app->shortcuts[i].key == key && app->shortcuts[i].mods == mods) {
            app->event_kind = KUI_EVENT_SHORTCUT;
            app->event_msg = app->shortcuts[i].msg;
            app->event_node = -1;
            app->event_data = NULL;
            return true;
        }
    }
    return false;
}

bool kui_text_file_load(KuiApp handle, const char *path) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    free(app->text_file);
    app->text_file = NULL;
    app->text_file_length = 0;
    if (path == NULL) return false;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return false;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return false; }
    long length = ftell(file);
    if (length < 0 || length > (long)KUI_TEXT_FILE_MAX) { fclose(file); return false; }
    rewind(file);
    char *text = malloc((size_t)length + 1);
    if (text == NULL) { fclose(file); return false; }
    size_t read = fread(text, 1, (size_t)length, file);
    fclose(file);
    text[read] = '\0';
    app->text_file = text;
    app->text_file_length = (int)read;
    return true;
}

bool kui_text_file_save(KuiApp handle, const char *path, const char *text) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || path == NULL || path[0] == '\0' || text == NULL) return false;
    size_t path_length = strlen(path);
    char *temporary = malloc(path_length + 5);
    if (temporary == NULL) return false;
    memcpy(temporary, path, path_length);
    memcpy(temporary + path_length, ".tmp", 5);
    FILE *file = fopen(temporary, "wb");
    if (file == NULL) { free(temporary); return false; }
    size_t length = strlen(text);
    bool written = fwrite(text, 1, length, file) == length;
    bool closed = fclose(file) == 0;
    bool saved = written && closed && SDL_RenamePath(temporary, path);
    if (!saved) remove(temporary);
    free(temporary);
    return saved;
}

int kui_text_file_length(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->text_file_length : 0;
}

int kui_text_file_byte(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->text_file == NULL || index < 0 || index >= app->text_file_length) return -1;
    return (unsigned char)app->text_file[index];
}

bool kui_open_url(KuiApp handle, const char *url) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || url == NULL || url[0] == '\0' || app->headless) return false;
    return SDL_OpenURL(url);
}

void kui_app_set_key_handler(KuiApp handle, KuiKeyHandler handler) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) app->key_handler = handler;
}

void kui_dispatch_key_handler(KuiAppRec *app, int key, int mods) {
    if (app != NULL && app->key_handler != NULL) {
        app->key_handler(app->handle, key, mods);
    }
}

bool kui_app_key(KuiApp handle, int key, int mods) {
    KuiAppRec *app = app_from(handle);
    if (kui_shortcut_key(app, key, mods)) return true;
    if (app != NULL && app->key_handler != NULL) {
        kui_dispatch_key_handler(app, key, mods);
        return true;
    }
    return false;
}

static void post_queued(KuiApp handle, int msg, void *data, int kind, int step, uint64_t node) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->post_lock == NULL) {
        return;
    }
    SDL_LockMutex(app->post_lock);
    if (app->post_count < 256) {
        int slot = (app->post_head + app->post_count) % 256;
        app->post_msg[slot] = msg;
        app->post_kind[slot] = kind;
        app->post_data[slot] = data;
        app->post_node[slot] = node;
        app->post_step[slot] = step;
        app->post_count++;
    }
    SDL_UnlockMutex(app->post_lock);
    /* A post from a worker thread must end an idle wait, or the message waits for the
     * next poll timeout. */
    kui_wake(handle);
}

void kui_app_post(KuiApp handle, int msg, void *data) {
    post_queued(handle, msg, data, KUI_EVENT_WORKER, 0, 0);
}

/* A control of the system does what a press on a node does, so its message reaches the same handlers. */
void kui_app_post_press(KuiApp handle, int msg) { post_queued(handle, msg, NULL, KUI_EVENT_POINTER_UP, 0, 0); }

static const char *name_inside(const KuiAppRec *app, int index) {
    for (int i = app->nodes[index].first_child; i >= 0; i = app->nodes[i].next_sibling) {
        const KuiNodeRec *node = &app->nodes[i];
        if (!node->used || node->hidden || node->inert || node->secure || node->kind == KUI_INPUT) continue;
        const char *name = node->label[0] != '\0' ? node->label : node->text;
        if (name[0] == '\0') name = name_inside(app, i);
        if (name[0] != '\0') return name;
    }
    return "";
}

const char *kui_accessibility_name(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    if (node->secure) return "Secure field";
    if (node->label[0] != '\0') return node->label;
    if (node->text[0] != '\0' || node->msg == 0 || node->kind == KUI_INPUT) return node->text;
    return name_inside(app, index);
}

/* A node with the role `status` or `alert` speaks once it appears and when its text changes. What the first
 * frame shows is the page itself, which people read in their own time. */
static void speak_messages(KuiAppRec *app) {
    bool first = app->spoken_frame == 0;
    unsigned long long frame = ++app->spoken_frame;
    for (int i = 0; i < app->node_count; i++) {
        const KuiNodeRec *node = &app->nodes[i];
        if (node->role[0] != 's' && node->role[0] != 'a') continue;
        bool urgent = strcmp(node->role, "alert") == 0;
        if ((!urgent && strcmp(node->role, "status") != 0) || !kui_accessibility_visible(app, i)) continue;
        const char *name = kui_accessibility_name(app, i);
        if (name[0] == '\0') name = name_inside(app, i);
        uint64_t identity = kui_node_identity(app, i);
        unsigned long long hash = kui_hash_bytes(1469598103934665603ULL, name, strlen(name));
        KuiSpoken *slot = NULL, *oldest = &app->spoken[0];
        for (int j = 0; j < KUI_SPOKEN && slot == NULL; j++) {
            KuiSpoken *each = &app->spoken[j];
            if (each->identity == identity && each->frame + 1 >= frame) slot = each;
            if (each->frame < oldest->frame) oldest = each;
        }
        bool changed = slot == NULL || slot->hash != hash;
        if (slot == NULL) slot = oldest;
        *slot = (KuiSpoken){identity, hash, frame};
        if (!changed || first || name[0] == '\0') continue;
        app->said_count++;
        SDL_utf8strlcpy(app->said, name, sizeof(app->said));
        if (!app->headless) kui_accessibility_say(app, name, urgent);
    }
}

/* What a control holds: the text of a field, or what the app says with valueText. */
const char *kui_accessibility_value(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    return node->secure ? "" : node->kind == KUI_INPUT ? node->text : node->value_text;
}

bool kui_accessibility_visible(const KuiAppRec *app, int index) {
    for (int i = index; i >= 0; i = app->nodes[i].parent) {
        const KuiNodeRec *node = &app->nodes[i];
        if (!node->used || node->hidden || node->inert || node->style.opacity <= 0.01) return false;
    }
    return true;
}

/* A press activates a control, so the app receives the pointer-up event that a click on it produces. A step
 * arrives as a worker message that kui_event_step reads. */
void kui_app_post_assistive(KuiApp handle, int msg, int step, uint64_t node) {
    post_queued(handle, msg, NULL, step == 0 ? KUI_EVENT_POINTER_UP : KUI_EVENT_WORKER, step, node);
}

void kui_app_post_step(KuiApp handle, int msg, int step) {
    kui_app_post_assistive(handle, msg, step, 0);
}

int kui_event_step(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_kind == KUI_EVENT_WORKER ? app->event_step : 0;
}

int kui_event_timer(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_kind == KUI_EVENT_TIMER ? app->event_timer : 0;
}

int kui_event_missed(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_kind == KUI_EVENT_TIMER ? app->event_missed : 0;
}

void *kui_event_data(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_data : NULL;
}

/* The first event of a batch starts the latency clock, so the clock covers the whole batch. */
static void input_delivered(KuiAppRec *app) {
    app->input_batch_open = true;
    /* A script's wait is not input, so it does not start the latency clock. */
    if (app->event_kind == KUI_EVENT_NONE) return;
    if (!app->input_pending) app->input_event_tick = SDL_GetPerformanceCounter();
    app->input_pending = true;
}

/* The window had nothing to draw into. Android takes the surface away while the app is in the background, and the
 * first frame after that only finds out. An app that waits for input would leave the window black, so it wakes to
 * draw again: soon at first, then less often, and in the end not at all. */
void kui_frame_missed(KuiAppRec *app) {
    app->shown_frame = 0;
    if (app->missed_frames >= 12) return;
    Uint64 pause = SDL_min((Uint64)8 << app->missed_frames, 1000);
    app->missed_due_ns = SDL_GetTicksNS() + pause * SDL_NS_PER_MS;
    app->missed_frames++;
}

void kui_frame_reached(KuiAppRec *app) {
    app->missed_due_ns = 0;
    app->missed_frames = 0;
}

double kui_missed_wait_ms(const KuiAppRec *app) {
    if (app->missed_due_ns == 0) return -1.0;
    Uint64 now = SDL_GetTicksNS();
    return app->missed_due_ns > now ? (double)(app->missed_due_ns - now) / 1e6 : 0.0;
}

/* A message, a timer or a held touch, which need no wait. */
static bool event_due(KuiAppRec *app) {
    if (kui_missed_wait_ms(app) == 0.0) {
        app->missed_due_ns = 0;
        app->event_kind = KUI_EVENT_NONE;
        app->event_node = -1;
        app->event_msg = 0;
        app->event_activated = false;
        return true;
    }
    if (post_due(app)) {
        input_delivered(app);
        return true;
    }
    if (kui_finger_coasts(app)) {
        kui_mirror_event(app);
        return true;
    }
    if (timer_due(app)) return true;
#if KUI_ACCESSKIT
    if (kui_accessibility_due(app)) {
        app->event_kind = KUI_EVENT_NONE;
        app->event_node = -1;
        app->event_msg = 0;
        return true;
    }
#endif
    if (kui_edit_follow(app)) {
        kui_mirror_event(app);
        return true;
    }
    if (long_press_due(app)) {
        input_delivered(app);
        return true;
    }
    return false;
}

/* What an event from the platform or a script does before the app reads it. */
static void deliver_event(KuiAppRec *app) {
    kui_mirror_event(app);
    if (app->event_kind == KUI_EVENT_SCROLL) {
        if (app->route_events) app->pending_default = KUI_EVENT_SCROLL;
        else scroll_event(app);
    }
    input_delivered(app);
    app->input_event_tick = SDL_GetPerformanceCounter();
    app->input_pending = true;
}

static void trace_event(const KuiAppRec *at, double timeout_ms) {
    static int event_trace = -1;
    if (event_trace < 0) event_trace = getenv("KUI_ANIM_TRACE") != NULL;
    if (event_trace) fprintf(stderr, "event kind %d msg %d wait %.1f\n", at->event_kind, at->event_msg, timeout_ms);
}

/* The same for the window and the ones it opened. */
static bool any_event_due(KuiAppRec *app) {
    app->event_window = app->handle;
    if (event_due(app)) {
        if (app->event_kind != KUI_EVENT_NONE) trace_event(app, 0.0);
        return true;
    }
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w)) {
        bool due = event_due(w);
        if (!due && w->headless && kui_platform_script(w)) {
            deliver_event(w);
            due = true;
        }
        if (due) {
            app->event_window = w->handle;
            return true;
        }
    }
    return false;
}

/* How long the window can wait for its next event, up to `timeout_ms`. */
static double event_wait_ms(KuiAppRec *app, double timeout_ms) {
    /* A held touch must wake at its long press, so an idle wait ends at that moment. */
    if (long_press_waits(app)) {
        double remaining = long_press_wait_ms(app) + 1.0;
        if (timeout_ms < 0.0 || timeout_ms > remaining) timeout_ms = remaining;
    }
    /* Inside a batch the poll takes only what is already queued. */
    if (app->input_batch_open && (!app->headless || app->live != NULL)) timeout_ms = 0.0;
    /* A native scroll view reports its movement at the display's rate. Wake once per frame while
     * one is moving, so a coalesced notification never leaves the content a frame behind. */
    if (!app->headless && app->native_scroll_active_ns > SDL_GetTicksNS()) {
        /* The frame wait below paces the loop; the poll only drains what is queued. */
        if (timeout_ms < 0.0 || timeout_ms > 0.0) timeout_ms = 0.0;
    }
    /* Wake for the next caret blink, so a loop that waits for input still redraws it. */
    uint64_t blink = kui_caret_blink_wait_ns(app);
    if (blink != UINT64_MAX && (timeout_ms < 0.0 || timeout_ms > blink / 1e6)) timeout_ms = blink / 1e6;
    double timer_ms = timer_wait_ms(app);
    if (timer_ms >= 0.0 && (timeout_ms < 0.0 || timeout_ms > timer_ms)) timeout_ms = timer_ms;
    double player_ms = kui_player_wait_ms(app);
    if (player_ms >= 0.0 && (timeout_ms < 0.0 || timeout_ms > player_ms)) timeout_ms = player_ms;
    double camera_ms = kui_camera_wait_ms(app);
    if (camera_ms >= 0.0 && (timeout_ms < 0.0 || timeout_ms > camera_ms)) timeout_ms = camera_ms;
    double web_ms = kui_web_wait_ms(app);
    if (web_ms >= 0.0 && (timeout_ms < 0.0 || timeout_ms > web_ms)) timeout_ms = web_ms;
    double missed_ms = kui_missed_wait_ms(app);
    if (missed_ms >= 0.0 && (timeout_ms < 0.0 || timeout_ms > missed_ms)) timeout_ms = missed_ms;
    double stale_ms = accessibility_wait_ms(app);
    if (stale_ms >= 0.0 && (timeout_ms < 0.0 || timeout_ms > stale_ms)) timeout_ms = stale_ms;
    return timeout_ms;
}

bool kui_event_poll(KuiApp handle, double timeout_ms) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return false;
    }
    kui_player_step(app);
    kui_camera_step(app);
    kui_web_step(app);
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w)) {
        kui_player_step(w);
        kui_camera_step(w);
        kui_web_step(w);
    }
    if (any_event_due(app)) return true;
    /* The display paces frames that people see. Ten a second keep a hidden window's state going. */
    bool unseen = kui_window_unseen(app);
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL && unseen; w = kui_window_owned(app, w))
        unseen = kui_window_unseen(w);
    if (timeout_ms == 0.0 && unseen) timeout_ms = 100.0;
    timeout_ms = event_wait_ms(app, timeout_ms);
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w))
        timeout_ms = event_wait_ms(w, timeout_ms);
    if (kui_player_away()) timeout_ms = kui_player_away_ms(timeout_ms);
    /* A producer (including a native key handler) may post while the platform
     * fills the current event. Deliver that event before dequeuing the post. */
    if (kui_platform_poll(app, timeout_ms)) {
        KuiAppRec *at = app_from(app->event_window);
        deliver_event(at);
        trace_event(at, timeout_ms);
        return true;
    }
    if (any_event_due(app)) return true;
    /* Nothing more is queued, so the batch ends and the app renders what it has handled. */
    app->input_batch_open = false;
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w)) w->input_batch_open = false;
    return false;
}

bool kui_app_wait_event(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    /* A delivery can end an input batch; that batch boundary is not itself a wakeup. */
    while (app->running) {
        if (kui_event_poll(handle, -1.0)) return true;
    }
    return false;
}

/* The message a click posts: the one of the span under the pointer when it has one, else the node's. */
int kui_click_message(KuiAppRec *app, int hit, double x, double y) {
    if (hit < 0) return 0;
    const KuiNodeRec *node = &app->nodes[hit];
    if (node->span_count > 0) {
        double local_x = x, local_y = y;
        if (kui_transform_inverse(node->transform, &local_x, &local_y)) {
            int index = kui_text_node_index(app, node, local_x, local_y);
            for (int i = 0; i < node->span_count; i++) {
                const KuiTextSpan *span = &app->text_span_arena[node->span_first + i];
                if (span->message != 0 && index >= span->start && index < span->end) return span->message;
            }
        }
    }
    return node->msg;
}

void kui_app_multi_pointer(KuiApp app_handle, bool enabled) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) return;
    app->raw_fingers = enabled;
    app->raw_count = 0;
}

uint32_t kui_app_event_pointer_id(KuiApp app_handle) {
    KuiAppRec *app = app_from(app_handle);
    return app != NULL ? app->event_pointer_id : 0u;
}

void kui_app_touch_down(KuiApp app_handle, double x, double y) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) {
        return;
    }
    app->focus_from_pointer = true;
    app->event_kind = KUI_EVENT_POINTER_DOWN;
    app->event_x = x;
    app->event_y = y;
    app->event_dx = 0.0;
    app->event_dy = 0.0;
    int hit = kui_hit_test(app, x, y);
    app->press_node = hit;
    kui_press_focus(app, hit);
    app->press_x = x;
    app->press_y = y;
    app->press_text_identity = kui_node_identity(app, kui_hover_test(app, x, y));
    app->event_node = hit;
    app->event_msg = kui_click_message(app, hit, x, y);
    app->touch_active = true;
    app->touch_long_sent = false;
    app->touch_start_x = x;
    app->touch_start_y = y;
    app->touch_start_ms = kui_touch_clock(app);
    app->touch_grace_ms = 0.0;
    app->finger.state = KUI_FINGER_WAITS;
}

void kui_app_touch_move(KuiApp app_handle, double x, double y) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL || !app->touch_active) {
        return;
    }
    app->event_kind = KUI_EVENT_PAN;
    app->event_x = x;
    app->event_y = y;
    app->event_dx = x - app->touch_start_x;
    app->event_dy = y - app->touch_start_y;
    app->event_node = -1;
    app->event_msg = 0;
}

void kui_app_touch_up(KuiApp app_handle, double x, double y) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) {
        return;
    }
    app->event_activated = false;
    double dx = x - app->touch_start_x;
    double dy = y - app->touch_start_y;
    double distance = sqrt(dx * dx + dy * dy);
    app->event_x = x;
    app->event_y = y;
    app->event_dx = dx;
    app->event_dy = dy;
    if (distance >= 48.0) {
        app->event_kind = KUI_EVENT_SWIPE;
        app->event_node = -1;
        app->event_msg = 0;
    } else {
        app->event_kind = KUI_EVENT_POINTER_UP;
        int hit = kui_hit_test(app, x, y);
        /* A long press already consumed this touch, so its release does not activate the node. */
        if (app->touch_active && !app->touch_long_sent && hit == app->press_node) {
            app->event_node = hit;
            app->event_msg = kui_click_message(app, hit, x, y);
            /* A click moves focus as a browser does: the nearest focusable ancestor takes it, and a
             * click on nothing focusable clears it. Without the second half a field stayed focused for
             * the rest of the session once it had been clicked. */
            app->event_activated = hit >= 0;
            kui_press_focus(app, hit);
            kui_click_focus(app, hit);
        } else {
            app->event_node = -1;
            app->event_msg = 0;
        }
    }
    app->press_node = -1;
    app->press_text_identity = 0;
    app->touch_active = false;
}

double kui_event_dx(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? kui_mirror_delta(app, app->event_dx) : 0.0;
}

double kui_pointer_x(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app ? kui_mirror_to_app(app, app->pointer_x) : 0.0;
}

double kui_pointer_y(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app ? app->pointer_y : 0.0;
}

double kui_event_scroll_px(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? kui_mirror_delta(app, app->event_wheel.px) : 0.0;
}

double kui_event_scroll_py(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_wheel.py : 0.0;
}

bool kui_event_scroll_precise(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_wheel.precise;
}

int kui_event_scroll_phase(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_wheel.phase : 0;
}

int kui_event_scroll_momentum(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_wheel.momentum : 0;
}

double kui_event_dy(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_dy : 0.0;
}

double kui_event_scale(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_scale : 1.0;
}

void kui_app_touch2_down(KuiApp app_handle, double x, double y) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) {
        return;
    }
    app->touch2_active = true;
    app->touch2_x = x;
    app->touch2_y = y;
    double dx = x - app->touch_start_x;
    double dy = y - app->touch_start_y;
    app->pinch_start_distance = sqrt(dx * dx + dy * dy);
    if (app->pinch_start_distance < 1.0) {
        app->pinch_start_distance = 1.0;
    }
    app->pinch_active = true;
    app->event_scale = 1.0;
}

void kui_app_touch2_move(KuiApp app_handle, double x, double y) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL || !app->touch2_active || !app->pinch_active) {
        return;
    }
    app->touch2_x = x;
    app->touch2_y = y;
    double dx = x - app->touch_start_x;
    double dy = y - app->touch_start_y;
    double distance = sqrt(dx * dx + dy * dy);
    app->event_scale = distance / app->pinch_start_distance;
    app->event_kind = KUI_EVENT_PINCH;
    app->event_x = x;
    app->event_y = y;
    app->event_dx = dx;
    app->event_dy = dy;
}

void kui_app_touch2_up(KuiApp app_handle, double x, double y) {
    KuiAppRec *app = app_from(app_handle);
    if (app == NULL) {
        return;
    }
    (void)x;
    (void)y;
    app->touch2_active = false;
    if (app->pinch_active) {
        app->pinch_active = false;
        app->event_kind = KUI_EVENT_PINCH_END;
    }
}

void kui_custom_text_input(KuiApp handle, bool enabled, double x, double y, double height) {
    KuiAppRec *app = app_from(handle);
    if (!app) return;
    app->custom_text_input = enabled;
    bool held = app->focused >= 0 && app->focused < app->node_count;
    app->custom_caret[0] = kui_mirror_to_window(app, held ? &app->nodes[app->focused] : NULL, x);
    app->custom_caret[1] = y;
    app->custom_caret[2] = 2.0;
    app->custom_caret[3] = height > 0 ? height : 1.0;
    kui_platform_sync_text_input(app);
}

void kui_event_routing(KuiApp handle, bool enabled) {
    KuiAppRec *app = app_from(handle);
    if (app) app->route_events = enabled;
}

void kui_event_resolve(KuiApp handle, bool prevent) {
    KuiAppRec *app = app_from(handle);
    if (!app) return;
    int action = app->pending_default;
    app->pending_default = 0;
    if (action == KUI_EVENT_SCROLL) {
        if (!prevent) scroll_event(app);
    } else {
        kui_platform_resolve(app, action, prevent);
    }
    if (prevent) app->event_activated = false;
}

int kui_event_kind(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app ? app->event_kind : 0;
}
int kui_event_modifiers(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app ? kui_platform_modifiers(app) : 0;
}
int kui_key_length(KuiApp handle, KuiNode node) {
    return (int)strlen(kui_node_key_text(handle, node));
}
int kui_key_byte(KuiApp handle, KuiNode node, int index) {
    const char *key = kui_node_key_text(handle, node);
    return index>=0 && (size_t)index<strlen(key) ? (unsigned char)key[index] : 0;
}
double kui_profile_allocations(KuiApp handle) { return (double)kui_render_allocations(handle); }
double kui_profile_clock(void) { return (double)SDL_GetTicksNS() / 1000000.0; }

bool kui_event_is(KuiApp handle, int kind) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return false;
    /* A finger that drags is a pointer that moves, and one that leaves after a swipe lets go. */
    if (kind == KUI_EVENT_POINTER_MOVE && app->event_kind == KUI_EVENT_PAN) return true;
    if (kind == KUI_EVENT_POINTER_UP && app->event_kind == KUI_EVENT_SWIPE) return true;
    return app->event_kind == kind;
}

bool kui_event_msg_is(KuiApp handle, int msg_id) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_msg == msg_id;
}

bool kui_event_activated(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_activated &&
        (app->event_kind == KUI_EVENT_POINTER_UP || app->event_kind == KUI_EVENT_KEY_DOWN);
}

KuiNode kui_event_node(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->event_node < 0) {
        return 0;
    }
    return handle_of(app->event_node);
}

KuiNode kui_event_press_focus(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (!app || app->event_kind != KUI_EVENT_POINTER_DOWN || app->event_press_focus < 0)
        return 0;
    return handle_of(app->event_press_focus);
}

int kui_event_msg(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_msg : 0;
}

double kui_event_x(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->event_kind == KUI_EVENT_RESIZE) return app != NULL ? app->event_x : 0.0;
    /* A scroll event carries its delta here. */
    return app->event_kind == KUI_EVENT_SCROLL ? kui_mirror_delta(app, app->event_x) : kui_mirror_to_app(app, app->event_x);
}

double kui_event_y(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_y : 0.0;
}

int kui_event_scancode(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    int code = app->event_scancode;
    if ((code == SDL_SCANCODE_LEFT || code == SDL_SCANCODE_RIGHT) && kui_mirror_arrows(app))
        return code == SDL_SCANCODE_LEFT ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT;
    return code;
}

bool kui_event_repeat(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_repeat;
}

void kui_prevent_activation(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) app->event_activated = false;
}

int kui_event_key(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    int key = app->event_key;
    if ((key == (int)SDLK_LEFT || key == (int)SDLK_RIGHT) && kui_mirror_arrows(app))
        return key == (int)SDLK_LEFT ? (int)SDLK_RIGHT : (int)SDLK_LEFT;
    return key;
}

/* 1 for a single click, 2 for a double click, 3 for a triple click. */
int kui_event_clicks(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && app->event_clicks > 0 ? app->event_clicks : 1;
}

int kui_event_mods(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? kui_platform_mods(app->event_mods) : 0;
}

int kui_event_right_mods(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    int mods = app != NULL ? app->event_mods : 0;
    return (mods & SDL_KMOD_RSHIFT ? KUI_MOD_SHIFT : 0) | (mods & SDL_KMOD_RCTRL ? KUI_MOD_CTRL : 0) |
           (mods & SDL_KMOD_RALT ? KUI_MOD_ALT : 0) | (mods & SDL_KMOD_RGUI ? KUI_MOD_GUI : 0);
}

void kui_event_text_set(KuiAppRec *app, const char *text) {
    size_t length = strlen(text);
    if (length >= app->event_text_size) {
        size_t size = length < 64 ? 64 : length + 1;
        char *grown = length < INT_MAX ? realloc(app->event_text, size) : NULL;
        if (grown == NULL) {
            app->event_text_len = 0;
            return;
        }
        app->event_text = grown;
        app->event_text_size = size;
    } else if (app->event_text_size > 65536 && length < 1024) {
        /* A large paste or dictation is over: give its memory back. */
        char *smaller = realloc(app->event_text, 1024);
        if (smaller != NULL) {
            app->event_text = smaller;
            app->event_text_size = 1024;
        }
    }
    memcpy(app->event_text, text, length + 1);
    app->event_text_len = (int)length;
}

int kui_event_text_len(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_text_len : 0;
}

int kui_event_text_byte(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= app->event_text_len) {
        return 0;
    }
    return (unsigned char)app->event_text[index];
}

bool kui_event_primary(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && kui_platform_primary_mods(app->event_mods);
}

bool kui_event_shift(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL && (app->event_mods & SDL_KMOD_SHIFT) != 0;
}

int kui_event_preedit_caret(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->event_preedit_caret : 0;
}

int kui_text_index_at(KuiApp handle, KuiNode node_handle, double x, double y) {
    KuiAppRec *app = app_from(handle);
    int index = index_of(app, node_handle);
    if (index < 0) return 0;
    KuiNodeRec *node = &app->nodes[index];
    x = kui_mirror_to_window(app, node, x);
    return kui_transform_inverse(node->transform, &x, &y)
        ? kui_text_node_index(app, node, x, y) : 0;
}

double kui_text_line_width(KuiApp handle, const char *text, double size, int family, int weight, bool italic) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? kui_text_measure_line(app, text, size, family, weight, italic) : 0.0;
}

double kui_text_extent_of(KuiApp handle, const char *text, double size, int family, int weight, bool italic, int part) {
    KuiAppRec *app = app_from(handle);
    double all[7] = {0};
    if (app != NULL && text != NULL && part >= 0 && part < 7) kui_text_extent(app, text, size, family, weight, italic, all);
    return part >= 0 && part < 7 ? all[part] : 0.0;
}

bool kui_font_load(KuiApp handle, int slot, const char *path, int weight, bool italic) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || !kui_text_font_load(app, slot, path, weight, italic)) return false;
    int kept = slot - KUI_FONT_SLOT_FIRST;
    free(app->loaded_fonts[kept].path);
    app->loaded_fonts[kept].path = strdup(path);
    app->loaded_fonts[kept].weight = weight;
    app->loaded_fonts[kept].italic = italic;
    for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w))
        kui_text_font_load(w, slot, path, weight, italic);
    return true;
}

double kui_text_caret_x(KuiApp handle, KuiNode node_handle, int index) {
    KuiAppRec *app = app_from(handle);
    int node_index = index_of(app, node_handle);
    if (node_index < 0) return 0.0;
    double x, y, height;
    kui_text_node_caret(app, &app->nodes[node_index], index, &x, &y, &height);
    kui_transform_point(app->nodes[node_index].transform, &x, &y);
    return kui_mirror_from_window(app, &app->nodes[node_index], x, 0.0);
}

double kui_text_caret_y(KuiApp handle, KuiNode node_handle, int index) {
    KuiAppRec *app = app_from(handle);
    int node_index = index_of(app, node_handle);
    if (node_index < 0) return 0.0;
    double x, y, height;
    kui_text_node_caret(app, &app->nodes[node_index], index, &x, &y, &height);
    kui_transform_point(app->nodes[node_index].transform, &x, &y);
    return y;
}

int kui_text_range_rect_count(KuiApp handle, KuiNode node_handle, int start, int end) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) return 0;
    app->range_rect_count = 0;
    int index = index_of(app, node_handle);
    int count = index >= 0 ? kui_text_node_ranges(app, &app->nodes[index], start, end) : 0;
    for (int i = 0; i < count; i++) {
        float *rect = app->range_rects[i];
        rect[0] = (float)kui_mirror_from_window(app, &app->nodes[index], rect[0], rect[2]);
    }
    return count;
}

double kui_text_range_rect_x(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= app->range_rect_count) {
        return 0.0;
    }
    return app->range_rects[index][0];
}

double kui_text_range_rect_y(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= app->range_rect_count) {
        return 0.0;
    }
    return app->range_rects[index][1];
}

double kui_text_range_rect_w(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= app->range_rect_count) {
        return 0.0;
    }
    return app->range_rects[index][2];
}

double kui_text_range_rect_h(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= app->range_rect_count) {
        return 0.0;
    }
    return app->range_rects[index][3];
}

static void clipboard_keep(KuiAppRec *app, const char *text) {
    size_t length = strlen(text);
    char *kept = length < INT_MAX ? malloc(length + 1) : NULL;
    if (kept != NULL) memcpy(kept, text, length + 1);
    free(app->clipboard);
    app->clipboard = kept;
    app->clipboard_len = kept != NULL ? (int)length : 0;
}

int kui_clipboard_set_text(KuiApp handle, const char *text) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || text == NULL) {
        return 0;
    }
    clipboard_keep(app, text);
    return kui_clipboard_put(app, text) ? app->clipboard_len : 0;
}

int kui_clipboard_get_text(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return 0;
    }
    char *text = kui_clipboard_take(app);
    clipboard_keep(app, text != NULL ? text : "");
    SDL_free(text);
    return app->clipboard_len;
}

int kui_clipboard_text_len(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->clipboard_len : 0;
}

int kui_text_direction(KuiApp handle, const char *text) {
    (void)handle;
    return kui_text_is_rtl(text) ? 1 : 0;
}

int kui_clipboard_text_byte(KuiApp handle, int index) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || index < 0 || index >= app->clipboard_len) {
        return 0;
    }
    return (unsigned char)app->clipboard[index];
}

double kui_text_caret_h(KuiApp handle, KuiNode node_handle, int index) {
    KuiAppRec *app = app_from(handle);
    int node_index = index_of(app, node_handle);
    if (node_index < 0) return 0.0;
    double x, y, height;
    kui_text_node_caret(app, &app->nodes[node_index], index, &x, &y, &height);
    /* The caret grows with the transform's linear scale where it stands. */
    return kui_transform_scale_at(app->nodes[node_index].transform, x, y) * height;
}

int kui_script(KuiApp handle, const char *path) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return 0;
    }
    return kui_script_load(app, path);
}

int kui_snapshot(KuiApp handle, const char *path) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return 0;
    }
    return kui_write_snapshot(app, path);
}

int kui_tree_json(KuiApp handle, const char *path) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL) {
        return 0;
    }
    return kui_write_tree(app, path);
}

int kui_draw_call_count(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->draw_calls : 0;
}

double kui_last_layout_ms(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->layout_ms : 0.0;
}

unsigned long long kui_render_allocations(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    return app != NULL ? app->render_allocs : 0;
}

void kui_gpu_wait(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL && app->gpu != NULL) {
        SDL_WaitForGPUIdle(app->gpu);
    }
}

void kui_native_scroll_moved(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) app->native_scroll_active_ns = SDL_GetTicksNS() + 300000000ull;
}

/* A headless run counts in its own frames, so what it draws does not depend on the computer. */
static double frame_clock(const KuiAppRec *app) { return app->headless ? app->time_ms + 1.0 : kui_profile_clock(); }

void kui_app_frame_in(KuiApp handle, double ms) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) app->frame_due = ms < 0.0 ? 0.0 : frame_clock(app) + ms;
}

double kui_app_frame_due(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app == NULL || app->frame_due <= 0.0) return -1.0;
    double left = app->frame_due - frame_clock(app);
    if (left > 0.0) return left;
    app->frame_due = 0.0;
    return 0.0;
}

double kui_waker(void) {
    extern void kk_wake(double app);
    return (double)(uintptr_t)kk_wake;
}

void kui_wake(KuiApp handle) {
    KuiAppRec *app = app_from(handle);
    if (app != NULL) kui_platform_wake(app);
}

/* Whether a node is the one painted at its index on the last frame, so its painted geometry applies. */
static bool hit_painted(const KuiAppRec *app, int index) {
    return index < app->hit_extent && kui_node_state(app, index)->hit_identity != 0 &&
           kui_node_state(app, index)->hit_identity == layout_identity_of(app, index);
}

/* The stacking order the node was painted with, which a hover z-index may have changed. */
static int hit_z_of(const KuiAppRec *app, int index) {
    return hit_painted(app, index) ? kui_node_state(app, index)->hit_z : app->nodes[index].style.z_index;
}

/* `pointer-events` inherits, as in CSS: below a node that refuses the pointer, descendants refuse it
 * too unless their own hover rule takes it back. parent_none carries the ancestors' state. */
/* CSS hit-tests the border box *with its rounded corners*: a 70px circle does not answer a press at
 * the corner of the square that carries it, and `.bb8:hover` must not fire for a pointer sitting just
 * outside the droid's ball. */
static bool inside_rounded(const KuiNodeRec *node, double lx, double ly, double w, double h) {
    const double *radius = node->style.radius;
    if (w <= 0.0 || h <= 0.0) return true;
    double scale = kui_corner_scale(radius, w, h);
    double tl = fmax(0.0, radius[0] * scale);
    double tr = fmax(0.0, radius[1] * scale);
    double bl = fmax(0.0, radius[2] * scale);
    double br = fmax(0.0, radius[3] * scale);
    if (tl <= 0.0 && tr <= 0.0 && bl <= 0.0 && br <= 0.0) return true;
    double cx = lx, cy = ly, r = 0.0;
    if (cx < tl && cy < tl) { cx = tl; cy = tl; r = tl; }
    else if (cx > w - tr && cy < tr) { cx = w - tr; cy = tr; r = tr; }
    else if (cx < bl && cy > h - bl) { cx = bl; cy = h - bl; r = bl; }
    else if (cx > w - br && cy > h - br) { cx = w - br; cy = h - br; r = br; }
    else return true;
    double dx = lx - cx, dy = ly - cy;
    return dx * dx + dy * dy <= r * r;
}

bool kui_node_invisible(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    return node->style.visibility_hidden && !(node->style.hover_visible && kui_hover_target(app, index));
}

static int hit_walk_in(KuiAppRec *app, int index, double x, double y, bool parent_none) {
    if (index < 0 || index >= app->node_count) return -1;
    const KuiNodeRec *node = &app->nodes[index];
    /* `visibility: hidden` takes no pointer, for the box or what it holds. */
    if (node->used && kui_node_invisible(app, index)) return -1;
    /* A face turned away with backface-visibility: hidden is not painted, and the page's hit test
     * passes through it to what is behind, as it does for anything not drawn. */
    if (!node->used || node->hidden || node->inert || node->style.backface_culled) return -1;
    /* Collapsed as painted: a hover scale(0 -> 1) that the last frame drew covers its box,
     * although this frame's tree was laid out at the resting scale(0). */
    if (hit_painted(app, index) ? kui_node_state(app, index)->hit_collapsed : node->transform_collapsed) return -1;
    KuiTransform transform = node->transform;
    double bx = node->x, by = node->y, bw = node->w, bh = node->h;
    if (hit_painted(app, index)) {
        transform = kui_node_state(app, index)->hit_transform;
        bx = kui_node_state(app, index)->hit_rect[0];
        by = kui_node_state(app, index)->hit_rect[1];
        bw = kui_node_state(app, index)->hit_rect[2];
        bh = kui_node_state(app, index)->hit_rect[3];
    }
    double lx = x, ly = y;
    bool inside = kui_transform_inverse(transform, &lx, &ly) &&
                  lx >= bx && lx < bx + bw && ly >= by && ly < by + bh;
    bool in_rect = inside;
    if (inside && node->style.radius[0] + node->style.radius[1] + node->style.radius[2] +
                      node->style.radius[3] > 0.0)
        inside = inside_rounded(node, lx - bx, ly - by, bw, bh);
    /* A clipping box with rounded corners clips its in-flow content's hit test to the rounded
     * border, but a positioned descendant has its own paint layer, which Chrome clips to the box's
     * rectangle: a pointer in the corner still reaches it (tooltips-1's hover glow). */
    bool rect_only = node->clip && !inside && in_rect;
    bool accepts = !node->style.no_pointer_events && (!parent_none || node->style.pointer_events_auto);
    /* `pointer-events: none` plus a hover rule that sets it back: the node takes the pointer only
     * while its hover scope is already hovered, which is the state the previous frame resolved. */
    if (!accepts && node->style.hover_pointer_events && kui_hover_target(app, index)) accepts = true;
    bool none_below = !accepts;
    int hit = inside && accepts ? index : -1;
    if ((inside || rect_only || !node->clip) && node->first_child >= 0) {
        int order[128];
        int count = 0;
        bool overflow = false;
        for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
            if (count < 128) order[count++] = child;
            else overflow = true;
        }
        if (!overflow) {
            for (int i = 1; i < count; i++) {
                int value = order[i];
                int z = hit_z_of(app, value);
                int j = i - 1;
                while (j >= 0 && hit_z_of(app, order[j]) > z) {
                    order[j + 1] = order[j];
                    j--;
                }
                order[j + 1] = value;
            }
        }
        if (overflow) {
            for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
                if (rect_only && app->nodes[child].style.position == 0) continue;
                int candidate = hit_walk_in(app, child, x, y, none_below);
                if (candidate >= 0) hit = candidate;
            }
        } else {
            for (int i = count - 1; i >= 0; i--) {
                if (rect_only && app->nodes[order[i]].style.position == 0) continue;
                int candidate = hit_walk_in(app, order[i], x, y, none_below);
                if (candidate >= 0) return candidate;
            }
        }
    }
    return hit;
}

static int hit_walk(KuiAppRec *app, int index, double x, double y) {
    return hit_walk_in(app, index, x, y, false);
}

/* A text node with a span that carries a message is a click target, as a link inside a paragraph is. */
static bool node_has_span_message(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    for (int i = 0; i < node->span_count; i++) {
        if (app->text_span_arena[node->span_first + i].message != 0) return true;
    }
    return false;
}

/* The node that a click on `index` goes to: itself, or the nearest one around it that takes clicks. */
int kui_click_target(KuiAppRec *app, int index) {
    for (int i = index; i >= 0; i = app->nodes[i].parent) {
        const KuiNodeRec *node = &app->nodes[i];
        if ((app->dom != NULL && kui_dom_find_key(app->dom, node->key) != NULL) ||
            node->msg != 0 || node_has_span_message(app, i) || node->kind == KUI_INPUT ||
            node->kind == KUI_BUTTON || node->kind == KUI_SCROLL || strcmp(node->role, "button") == 0 ||
            strcmp(node->role, "text field") == 0 ||
            (app->label_for_count > 0 && kui_label_target(app, i) >= 0)) /* a `<label for>` */
            return i;
    }
    return -1;
}

static int hit_test_mode(KuiAppRec *app, double x, double y, bool visual) {
    if (app == NULL || app->root < 0 || app->node_count == 0) return -1;
    if ((app->width > 0 && (x < 0 || x >= app->width)) ||
        (app->height > 0 && (y < 0 || y >= app->height))) return -1;

    /* Visit in paint order. An unclipped child can extend beyond its parent. */
    int hit = hit_walk(app, app->root, x, y);
    if (hit < 0 || !kui_pointer_allowed(app, hit)) return -1;
    if (visual) return hit;
    int target = kui_click_target(app, hit);
    return target >= 0 && kui_pointer_allowed(app, target) ? target : -1;
}

/* Whether pressing here moves the window: on a node that drags it, and not on something inside that takes a press. */
bool kui_drags_window(KuiAppRec *app, double x, double y) {
    int index = app->in_frame ? -1 : hit_test_mode(app, x, y, true);
    int target = index >= 0 ? kui_click_target(app, index) : -1;
    for (; index >= 0 && index != target; index = app->nodes[index].parent)
        if (app->nodes[index].drags_window) return true;
    return false;
}

int kui_hit_test(KuiAppRec *app, double x, double y) {
    return hit_test_mode(app, x, y, false);
}

int kui_hover_test(KuiAppRec *app, double x, double y) {
    return hit_test_mode(app, x, y, true);
}


static const char *json_field(const char *line, const char *key) {
    const char *p = line;
    for (;;) {
        p = strstr(p, key);
        if (p == NULL) return NULL;
        p += strlen(key);
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ':') break;
    }
    p++;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

static double json_number(const char *line, const char *key) {
    const char *p = json_field(line, key);
    if (p == NULL) {
        return 0.0;
    }
    return strtod(p, NULL);
}

/* The modifiers of a scripted event in SDL's bits, which every reader expects. A test writes
 * KUI_MOD_ values. A live run sends what a window reports, and its bits pass as they are. */
static int script_mods(const KuiAppRec *app, int mods) {
    if (app->live != NULL || mods > 15) return mods;
    return (mods & KUI_MOD_SHIFT ? SDL_KMOD_LSHIFT : 0) | (mods & KUI_MOD_CTRL ? SDL_KMOD_LCTRL : 0) |
           (mods & KUI_MOD_ALT ? SDL_KMOD_LALT : 0) | (mods & KUI_MOD_GUI ? SDL_KMOD_LGUI : 0);
}

static int json_hex4(const char *p) {
    int value = 0;
    for (int i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)p[i];
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                    c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) return -1;
        value = value * 16 + digit;
    }
    return value;
}

static void json_string_value(const char *line, const char *key, char *out, size_t capacity) {
    if (capacity == 0) return;
    out[0] = '\0';
    const char *p = json_field(line, key);
    if (p == NULL || *p++ != '"') return;
    size_t used = 0;
    while (*p != '\0' && *p != '"' && used + 1 < capacity) {
        if (*p == '\\') {
            p++;
            char escaped = *p;
            if (escaped == '\0') break;
            p++;
            if (escaped == 'u') {
                int codepoint = json_hex4(p);
                if (codepoint < 0) break;
                p += 4;
                if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                    if (p[0] != '\\' || p[1] != 'u') break;
                    int low = json_hex4(p + 2);
                    if (low < 0xDC00 || low > 0xDFFF) break;
                    p += 6;
                    codepoint = 0x10000 + (codepoint - 0xD800) * 0x400 + low - 0xDC00;
                } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) break;
                if (codepoint == 0) break; /* The flat string ABI cannot carry NUL. */
                char encoded[4];
                int bytes;
                if (codepoint < 0x80) { encoded[0] = (char)codepoint; bytes = 1; }
                else if (codepoint < 0x800) {
                    encoded[0] = (char)(0xC0 | (codepoint >> 6));
                    encoded[1] = (char)(0x80 | (codepoint & 0x3F)); bytes = 2;
                } else if (codepoint < 0x10000) {
                    encoded[0] = (char)(0xE0 | (codepoint >> 12));
                    encoded[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
                    encoded[2] = (char)(0x80 | (codepoint & 0x3F)); bytes = 3;
                } else {
                    encoded[0] = (char)(0xF0 | (codepoint >> 18));
                    encoded[1] = (char)(0x80 | ((codepoint >> 12) & 0x3F));
                    encoded[2] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
                    encoded[3] = (char)(0x80 | (codepoint & 0x3F)); bytes = 4;
                }
                if (used + (size_t)bytes >= capacity) break;
                memcpy(out + used, encoded, (size_t)bytes);
                used += (size_t)bytes;
            } else {
                char decoded = escaped == 'n' ? '\n' : escaped == 'r' ? '\r' : escaped == 't' ? '\t' :
                               escaped == 'b' ? '\b' : escaped == 'f' ? '\f' : escaped;
                if (escaped != 'n' && escaped != 'r' && escaped != 't' && escaped != 'b' &&
                    escaped != 'f' && escaped != '"' && escaped != '\\' && escaped != '/') break;
                out[used++] = decoded;
            }
        } else {
            unsigned char c = (unsigned char)*p;
            size_t bytes = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 :
                           (c & 0xF8) == 0xF0 ? 4 : 0;
            if (bytes == 0 || used + bytes >= capacity) break;
            size_t i = 1;
            while (i < bytes && ((unsigned char)p[i] & 0xC0) == 0x80) i++;
            if (i != bytes) break;
            memcpy(out + used, p, bytes);
            used += bytes; p += bytes;
        }
    }
    out[used] = '\0';
}

/* Queues the events one script line describes. False only when there is no memory for them. */
bool kui_script_line(KuiAppRec *app, char *line) {
    /* Room for the two events a click adds. */
    if (app->script_count + 2 > app->script_capacity) {
        int capacity = app->script_capacity > 0 ? app->script_capacity * 2 : 256;
        KuiScriptEvent *grown = realloc(app->script, (size_t)capacity * sizeof(KuiScriptEvent));
        if (grown == NULL) return false;
        memset(grown + app->script_capacity, 0, (size_t)(capacity - app->script_capacity) * sizeof(KuiScriptEvent));
        app->script = grown;
        app->script_capacity = capacity;
    }
    char *p = line;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p == '\0' || *p == '\n' || *p == '#') {
        return true;
    }
    char type[32];
    json_string_value(p, "\"type\"", type, sizeof(type));
    if (strcmp(type, "click") == 0) {
        double x = json_number(p, "\"x\"");
        double y = json_number(p, "\"y\"");
        KuiScriptEvent *down = &app->script[app->script_count++];
        down->kind = KUI_EVENT_POINTER_DOWN;
        down->x = x;
        down->y = y;
        json_string_value(p, "\"target\"", down->text, sizeof(down->text));
        KuiScriptEvent *up = &app->script[app->script_count++];
        up->kind = KUI_EVENT_POINTER_UP;
        up->x = x;
        up->y = y;
        json_string_value(p, "\"target\"", up->text, sizeof(up->text));
    } else if (strcmp(type, "pointer_down") == 0 ||
               strcmp(type, "pointer_move") == 0 || strcmp(type, "pointer_up") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = strcmp(type, "pointer_down") == 0 ? KUI_EVENT_POINTER_DOWN :
                      strcmp(type, "pointer_move") == 0 ? KUI_EVENT_POINTER_MOVE : KUI_EVENT_POINTER_UP;
        event->x = json_number(p, "\"x\"");
        event->y = json_number(p, "\"y\"");
        event->mods = script_mods(app, (int)json_number(p, "\"mods\""));
        event->key = (int)json_number(p, "\"clicks\"");
        event->pointer = (int)json_number(p, "\"pointer\"");
        event->finger = (int)json_number(p, "\"finger\"");
        json_string_value(p, "\"target\"", event->text, sizeof(event->text));
    } else if (strcmp(type, "pointer_cancel") == 0 || strcmp(type, "pointer_leave") == 0 ||
               strcmp(type, "blur") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = strcmp(type, "blur") == 0 ? KUI_EVENT_BLUR : KUI_EVENT_POINTER_CANCEL;
        event->precise = strcmp(type, "pointer_leave") == 0;
        event->pointer = (int)json_number(p, "\"pointer\"");
    } else if (strcmp(type, "context_menu") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = KUI_EVENT_CONTEXT_MENU;
        event->x = json_number(p, "\"x\"");
        event->y = json_number(p, "\"y\"");
        json_string_value(p, "\"target\"", event->text, sizeof(event->text));
    } else if (strcmp(type, "text") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = KUI_EVENT_TEXT;
        json_string_value(p, "\"text\"", event->text, sizeof(event->text));
    } else if (strcmp(type, "ime_preedit") == 0 || strcmp(type, "ime_commit") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = strcmp(type, "ime_preedit") == 0 ? KUI_EVENT_IME_PREEDIT : KUI_EVENT_IME_COMMIT;
        json_string_value(p, "\"text\"", event->text, sizeof(event->text));
        event->key = (int)json_number(p, "\"caret\"");
    } else if (strcmp(type, "key") == 0 || strcmp(type, "key_up") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = strcmp(type, "key") == 0 ? KUI_EVENT_KEY_DOWN : KUI_EVENT_KEY_UP;
        event->key = (int)json_number(p, "\"key\"");
        event->scancode = (int)json_number(p, "\"scancode\"");
        event->repeat = json_number(p, "\"repeat\"") != 0.0;
        event->mods = script_mods(app, (int)json_number(p, "\"mods\""));
    } else if (strcmp(type, "scroll") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = KUI_EVENT_SCROLL;
        event->x = json_number(p, "\"x\"");
        event->y = json_number(p, "\"y\"");
        event->dx = json_number(p, "\"dx\"");
        event->dy = json_number(p, "\"dy\"");
        event->px = json_number(p, "\"px\"");
        event->py = json_number(p, "\"py\"");
        event->phase = (int)json_number(p, "\"phase\"");
        event->momentum = (int)json_number(p, "\"momentum\"");
        /* Pixel deltas mean a trackpad unless the line says "precise": 0, as a mouse wheel's do. */
        event->precise = json_field(p, "\"precise\"") != NULL ? json_number(p, "\"precise\"") != 0.0
                                                              : event->px != 0.0 || event->py != 0.0;
    } else if (strcmp(type, "wait") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = KUI_EVENT_NONE;
        event->key = (int)fmin(10000.0, fmax(1.0, json_number(p, "\"frames\"")));
    } else if (strcmp(type, "menu") == 0) {
        /* Not an input event: the answer the next question of a headless run gets. */
        KuiAppRec *first = kui_window_first(app);
        if (first->menu_answer_next >= first->menu_answer_count) first->menu_answer_next = first->menu_answer_count = 0;
        if (first->menu_answer_count < 16)
            json_string_value(p, "\"choose\"", first->menu_answers[first->menu_answer_count++],
                              sizeof(first->menu_answers[0]));
    } else if (strcmp(type, "push") == 0) {
        KuiAppRec *first = kui_window_first(app);
        json_string_value(p, "\"what\"", first->push_says, sizeof(first->push_says));
        if (first->push_pretend != NULL) first->push_pretend(first);
    } else if (strcmp(type, "camera") == 0) {
        json_string_value(p, "\"what\"", app->camera_sees, sizeof(app->camera_sees));
    } else if (strcmp(type, "close") == 0) {
        app->script[app->script_count++].kind = KUI_EVENT_CLOSE;
    } else if (strcmp(type, "back") == 0) {
        app->script[app->script_count++].kind = KUI_EVENT_BACK;
    } else if (strcmp(type, "open") == 0) {
        KuiScriptEvent *event = &app->script[app->script_count++];
        event->kind = KUI_EVENT_OPEN;
        json_string_value(p, "\"what\"", event->text, sizeof(event->text));
    } else if (strcmp(type, "resize") == 0) {
        double width = json_number(p, "\"width\""), height = json_number(p, "\"height\"");
        if (width >= 1 && height >= 1 && width <= 8192 && height <= 8192) {
            KuiScriptEvent *event = &app->script[app->script_count++];
            event->kind = KUI_EVENT_RESIZE;
            event->x = width; event->y = height;
        }
    } else {
        fprintf(stderr, "kui: no script event is called \"%s\"\n", type);
    }
    return true;
}

int kui_script_load(KuiAppRec *app, const char *path) {
    if (app == NULL || path == NULL) {
        return 0;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }
    char line[2048];
    while (fgets(line, sizeof(line), file) != NULL) {
        if (!kui_script_line(app, line)) break;
    }
    fclose(file);
    return app->script_count;
}
