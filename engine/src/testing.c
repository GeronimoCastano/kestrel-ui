/* What kui.testing needs from the engine: a repeatable run without a window, events one at a time, and
 * the nodes of the last frame. Apps never call this file. */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

/* The nodes a person could find on the last frame, in tree order, so a parent comes before its children. */
static int *g_shown;
static int g_shown_count;
static int g_shown_capacity;
static int *g_depth;

void kui_test_prepare(void) {
    kui_simulated_time = true;
    /* The harness settings every headless test uses. The clock moves 16 ms a frame, so a run gives the
     * same result on a slow machine, and a store such as secrets stays in memory. */
    SDL_setenv_unsafe("KUI_HEADLESS", "1", 1);
    SDL_setenv_unsafe("KUI_FRAME_MS", "16", 1);
    SDL_setenv_unsafe("KUI_FRAMES", "2000000000", 1);
    if (getenv("KUI_SCALE") == NULL) SDL_setenv_unsafe("KUI_SCALE", "1", 1);
    SDL_unsetenv_unsafe("KUI_SCRIPT");
}

bool kui_test_event(KuiApp handle, const char *line) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || line == NULL) return false;
    /* Every earlier event has been delivered, so the queue never grows past one step. */
    if (app->script_pos >= app->script_count) app->script_pos = app->script_count = 0;
    char *copy = SDL_strdup(line);
    if (copy == NULL) return false;
    int before = app->script_count;
    memset(app->script != NULL ? app->script + before : NULL, 0,
           app->script != NULL ? (size_t)(app->script_capacity - before) * sizeof(KuiScriptEvent) : 0);
    bool ok = kui_script_line(app, copy);
    SDL_free(copy);
    return ok;
}

bool kui_test_pending(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    return app != NULL && app->script_pos < app->script_count;
}

static void collect(KuiAppRec *app, int index, int depth) {
    KuiNodeRec *node = &app->nodes[index];
    if (!node->used || node->hidden || node->inert) return;
    if (g_shown_count == g_shown_capacity) {
        int capacity = g_shown_capacity > 0 ? g_shown_capacity * 2 : 256;
        int *shown = realloc(g_shown, (size_t)capacity * sizeof(int));
        if (shown == NULL) return;
        g_shown = shown;
        int *depths = realloc(g_depth, (size_t)capacity * sizeof(int));
        if (depths == NULL) return;
        g_depth = depths;
        g_shown_capacity = capacity;
    }
    g_shown[g_shown_count] = index;
    g_depth[g_shown_count++] = depth;
    for (int link = node->first_link; link > 0; link = app->nodes[link].next_sibling) collect(app, link, depth + 1);
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling)
        collect(app, child, depth + 1);
}

int kui_test_nodes(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    g_shown_count = 0;
    if (app != NULL && app->root >= 0) {
        kui_links_place(app);
        collect(app, app->root, 0);
    }
    return g_shown_count;
}

static KuiNodeRec *shown_node(KuiAppRec *app, int position) {
    if (app == NULL || position < 0 || position >= g_shown_count || g_shown[position] >= app->node_count) return NULL;
    return &app->nodes[g_shown[position]];
}

static bool inside(KuiAppRec *app, int index, int ancestor) {
    while (index >= 0 && index != ancestor) index = app->nodes[index].parent;
    return index >= 0;
}

/* A click at the node's middle reaches it when the click goes to a part of it, or to the node that takes
 * its clicks, as a button takes those of its label. The page around a list also holds a row that is
 * scrolled out of the list, but does not take its clicks. */
static bool reachable(KuiAppRec *app, int index, double x, double y) {
    if (kui_is_link(&app->nodes[index])) index = app->nodes[index].parent;
    int hit = kui_hit_test(app, x, y);
    return hit >= 0 && (inside(app, hit, index) || hit == kui_click_target(app, index));
}

/* The pointer meets the node at its middle, whether or not a click does something there. */
static bool uncovered(KuiAppRec *app, int index, double x, double y) {
    if (kui_is_link(&app->nodes[index])) index = app->nodes[index].parent;
    int under = kui_hover_test(app, x, y);
    return under >= 0 && inside(app, under, index);
}

double kui_test_number(KuiApp handle, int position, int what) {
    KuiAppRec *app = kui_internal_app(handle);
    KuiNodeRec *node = shown_node(app, position);
    if (node == NULL) return 0.0;
    int index = g_shown[position];
    double frame[4] = {node->x, node->y, node->w, node->h};
    if (!kui_transform_is_identity(node->transform)) kui_transform_rect(node->transform, frame);
    switch (what) {
    case KUI_TEST_DEPTH: return g_depth[position];
    case KUI_TEST_X: return frame[0];
    case KUI_TEST_Y: return frame[1];
    case KUI_TEST_WIDTH: return frame[2];
    case KUI_TEST_HEIGHT: return frame[3];
    case KUI_TEST_FOCUSED: return app->focused == index;
    case KUI_TEST_DISABLED: return node->disabled;
    case KUI_TEST_SELECTED: return node->selected;
    case KUI_TEST_REACHABLE: return reachable(app, index, frame[0] + frame[2] * 0.5, frame[1] + frame[3] * 0.5);
    case KUI_TEST_UNCOVERED: return uncovered(app, index, frame[0] + frame[2] * 0.5, frame[1] + frame[3] * 0.5);
    default: return 0.0;
    }
}

static const char *shown_text(KuiAppRec *app, int position, int what) {
    KuiNodeRec *node = shown_node(app, position);
    if (node == NULL) return "";
    const char *text = what == KUI_TEST_KEY ? node->key : what == KUI_TEST_ROLE ? node->role :
                       what == KUI_TEST_LABEL ? node->label : node->text;
    /* A test must not print a password either. */
    if (node->secure && what == KUI_TEST_TEXT) return "";
    return text != NULL ? text : "";
}

int kui_test_text_length(KuiApp handle, int position, int what) {
    return (int)strlen(shown_text(kui_internal_app(handle), position, what));
}

int kui_test_text_byte(KuiApp handle, int position, int what, int index) {
    const char *text = shown_text(kui_internal_app(handle), position, what);
    return index >= 0 && (size_t)index < strlen(text) ? (unsigned char)text[index] : 0;
}
