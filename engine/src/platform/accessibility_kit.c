/* Screen readers on Windows and Linux. AccessKit (third_party/accesskit) speaks UI Automation and
 * AT-SPI; this file gives it the tree and passes on what the reader asks for. The library is loaded
 * at run time from the app's own folder, so an app links without it. */
#include "../internal.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#include "accesskit/accesskit.h"

#if defined(SDL_PLATFORM_WIN32)
#define LIBRARY_NAME "accesskit.dll"
#else
#define LIBRARY_NAME "libaccesskit.so"
#endif

#define COMMON_CALLS(X) \
    X(accesskit_node_new) X(accesskit_node_set_bounds) X(accesskit_node_set_transform) \
    X(accesskit_node_set_label) X(accesskit_node_set_value) X(accesskit_node_set_description) \
    X(accesskit_node_set_placeholder) X(accesskit_node_set_numeric_value) X(accesskit_node_set_min_numeric_value) \
    X(accesskit_node_set_max_numeric_value) X(accesskit_node_set_toggled) \
    X(accesskit_node_set_selected) X(accesskit_node_set_disabled) X(accesskit_node_set_live) \
    X(accesskit_node_set_modal) X(accesskit_node_push_child) X(accesskit_node_add_action) \
    X(accesskit_node_set_character_lengths) X(accesskit_node_set_word_starts) \
    X(accesskit_node_set_text_selection) X(accesskit_affine_scale_non_uniform) \
    X(accesskit_tree_update_with_capacity_and_focus) X(accesskit_tree_update_push_node) \
    X(accesskit_tree_update_set_tree_info) X(accesskit_tree_update_set_focus) X(accesskit_tree_info_new) \
    X(accesskit_tree_info_set_toolkit_name) X(accesskit_action_request_free)
#if defined(SDL_PLATFORM_WIN32)
#define CALLS(X) COMMON_CALLS(X) \
    X(accesskit_windows_subclassing_adapter_new) X(accesskit_windows_subclassing_adapter_free) \
    X(accesskit_windows_subclassing_adapter_update_if_active) X(accesskit_windows_queued_events_raise)
#else
#define CALLS(X) COMMON_CALLS(X) \
    X(accesskit_unix_adapter_new) X(accesskit_unix_adapter_free) X(accesskit_unix_adapter_update_if_active) \
    X(accesskit_unix_adapter_set_root_window_bounds) X(accesskit_unix_adapter_update_window_focus_state)
#endif

static struct {
#define FIELD(name) __typeof__(&name) name;
    CALLS(FIELD)
#undef FIELD
} kit;

#define ROOT ((accesskit_node_id)1)
#define RUN_CHARACTERS 200 /* AccessKit counts the words of a run in a byte */

/* What a request about a node needs, kept from the last tree: requests come from other threads. */
typedef struct {
    accesskit_node_id id;
    KuiNode node;
    uint64_t identity; /* its own, where the id had to differ */
    int msg;
    bool focusable;
    bool enabled;
} Known;

typedef struct {
    KuiAppRec *app; /* its handle is set after the window opens, so threads read it when they need it */
#if defined(SDL_PLATFORM_WIN32)
    accesskit_windows_subclassing_adapter *adapter;
#else
    accesskit_unix_adapter *adapter;
    bool focused;
    SDL_Rect inner;
#endif
    SDL_Mutex *lock;
    Known *known; /* an open hash table; an id of 0 is a free slot */
    size_t capacity;
    size_t count;
    KuiNode focus_wanted;
    bool tree_wanted;
} Reader;

static bool load_from(const char *folder, const char *name) {
    char path[2048];
    int length = SDL_snprintf(path, sizeof(path), "%s%s", folder, name);
    if (length <= 0 || (size_t)length >= sizeof(path)) return false;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) return false;
    SDL_SharedObject *library = SDL_LoadObject(path);
    if (library == NULL) return false;
    bool complete = true;
#define LOAD(name) complete = (kit.name = (__typeof__(&name))SDL_LoadFunction(library, #name)) != NULL && complete;
    CALLS(LOAD)
#undef LOAD
    if (!complete) SDL_UnloadObject(library);
    return complete;
}

static bool load_library(void) {
    static int state;
    if (state == 0) {
        const char *base = SDL_GetBasePath();
        bool loaded = base != NULL && (load_from(base, LIBRARY_NAME) || load_from(base, "lib/" LIBRARY_NAME));
#if defined(KUI_ACCESSKIT_FOLDER)
        loaded = loaded || load_from(KUI_ACCESSKIT_FOLDER "/", LIBRARY_NAME);
#endif
#if defined(KUI_INSTALL_DIR)
        loaded = loaded || load_from(KUI_INSTALL_DIR "/../../lib/kestrel-ui/", LIBRARY_NAME);
#endif
        if (!loaded) SDL_Log("%s is missing, so screen readers cannot read this app.", LIBRARY_NAME);
        state = loaded ? 1 : -1;
    }
    return state > 0;
}

static accesskit_role role_for(const KuiNodeRec *node, bool named) {
    static const struct { const char *name; accesskit_role role; } roles[] = {
        {"alert", ACCESSKIT_ROLE_ALERT}, {"blockquote", ACCESSKIT_ROLE_BLOCKQUOTE}, {"button", ACCESSKIT_ROLE_BUTTON},
        {"cell", ACCESSKIT_ROLE_CELL}, {"checkbox", ACCESSKIT_ROLE_CHECK_BOX},
        {"columnheader", ACCESSKIT_ROLE_COLUMN_HEADER}, {"combobox", ACCESSKIT_ROLE_COMBO_BOX},
        {"dialog", ACCESSKIT_ROLE_DIALOG}, {"grid", ACCESSKIT_ROLE_GRID}, {"gridcell", ACCESSKIT_ROLE_GRID_CELL},
        {"heading", ACCESSKIT_ROLE_HEADING}, {"image", ACCESSKIT_ROLE_IMAGE}, {"img", ACCESSKIT_ROLE_IMAGE},
        {"link", ACCESSKIT_ROLE_LINK}, {"list", ACCESSKIT_ROLE_LIST}, {"listbox", ACCESSKIT_ROLE_LIST_BOX},
        {"listitem", ACCESSKIT_ROLE_LIST_ITEM}, {"menu", ACCESSKIT_ROLE_MENU}, {"menuitem", ACCESSKIT_ROLE_MENU_ITEM},
        {"navigation", ACCESSKIT_ROLE_NAVIGATION}, {"option", ACCESSKIT_ROLE_LIST_BOX_OPTION},
        {"progressbar", ACCESSKIT_ROLE_PROGRESS_INDICATOR}, {"radio", ACCESSKIT_ROLE_RADIO_BUTTON},
        {"region", ACCESSKIT_ROLE_REGION}, {"row", ACCESSKIT_ROLE_ROW}, {"rowgroup", ACCESSKIT_ROLE_ROW_GROUP},
        {"separator", ACCESSKIT_ROLE_SPLITTER}, {"slider", ACCESSKIT_ROLE_SLIDER}, {"status", ACCESSKIT_ROLE_STATUS}, {"switch", ACCESSKIT_ROLE_SWITCH},
        {"tab", ACCESSKIT_ROLE_TAB}, {"table", ACCESSKIT_ROLE_TABLE}, {"tablist", ACCESSKIT_ROLE_TAB_LIST},
        {"text", ACCESSKIT_ROLE_LABEL}, {"toolbar", ACCESSKIT_ROLE_TOOLBAR}, {"tooltip", ACCESSKIT_ROLE_TOOLTIP},
        {"tree", ACCESSKIT_ROLE_TREE}, {"treeitem", ACCESSKIT_ROLE_TREE_ITEM},
    };
    if (node->kind == KUI_INPUT) {
        if (node->secure) return ACCESSKIT_ROLE_PASSWORD_INPUT;
        return node->multiline ? ACCESSKIT_ROLE_MULTILINE_TEXT_INPUT : ACCESSKIT_ROLE_TEXT_INPUT;
    }
    for (size_t i = 0; i < SDL_arraysize(roles); i++)
        if (strcmp(node->role, roles[i].name) == 0) return roles[i].role;
    if (node->msg != 0 || node->kind == KUI_BUTTON) return ACCESSKIT_ROLE_BUTTON;
    if (node->kind == KUI_TEXT) return ACCESSKIT_ROLE_LABEL;
    /* AccessKit leaves a plain container out of what the reader sees. */
    return named ? ACCESSKIT_ROLE_GROUP : ACCESSKIT_ROLE_GENERIC_CONTAINER;
}

static Known *find(const Reader *reader, accesskit_node_id id) {
    if (reader->capacity == 0) return NULL;
    size_t at = (size_t)(id * 0x9E3779B97F4A7C15ULL >> 20) & (reader->capacity - 1);
    while (reader->known[at].id != 0 && reader->known[at].id != id) at = (at + 1) & (reader->capacity - 1);
    return &reader->known[at];
}

/* Keeps at least half of the table free. */
static void make_room(Reader *reader) {
    if (reader->count * 2 < reader->capacity) return;
    Reader grown = {.capacity = reader->capacity == 0 ? 256 : reader->capacity * 2};
    grown.known = calloc(grown.capacity, sizeof(Known));
    if (grown.known == NULL) abort();
    for (size_t i = 0; i < reader->capacity; i++)
        if (reader->known[i].id != 0) *find(&grown, reader->known[i].id) = reader->known[i];
    free(reader->known);
    reader->known = grown.known;
    reader->capacity = grown.capacity;
}

typedef struct {
    Reader *reader;
    KuiAppRec *app;
    accesskit_tree_update *update;
    accesskit_node_id focus;
} Build;

static bool is_enabled(const KuiAppRec *app, int index) {
    for (int i = index; i >= 0; i = app->nodes[i].parent)
        if (app->nodes[i].disabled) return false;
    return true;
}

/* An id that no other node of this tree has. Two nodes can share an identity, and AccessKit refuses that. */
static accesskit_node_id claim(Build *build, uint64_t wanted) {
    accesskit_node_id id = wanted;
    make_room(build->reader);
    for (;;) {
        if (id > ROOT) {
            Known *slot = find(build->reader, id);
            if (slot->id == 0) {
                slot->id = id;
                build->reader->count++;
                return id;
            }
        }
        id = (id ^ 0x5851F42D4C957F2DULL) * 1099511628211ULL + 1;
    }
}

/* The field's text in runs of whole lines, or of RUN_CHARACTERS where a line is longer, with the caret and
 * the selection. A reader follows typing and arrow keys through these. */
static void add_text(Build *build, accesskit_node *field, accesskit_node_id field_id, const KuiNodeRec *node,
                     accesskit_rect bounds) {
    const char *text = node->text;
    int length = (int)strlen(text), at = 0, runs = 0;
    int anchor = node->selection_start, caret = node->caret_index;
    if (node->selection_start == node->selection_end) anchor = caret;
    else if (caret == node->selection_start) anchor = node->selection_end;
    if (anchor < 0 || anchor > length) anchor = length;
    if (caret < 0 || caret > length) caret = length;
    accesskit_text_selection selection = {{0, 0}, {0, 0}};
    do {
        char part[RUN_CHARACTERS * 4 + 1];
        uint8_t lengths[RUN_CHARACTERS], words[RUN_CHARACTERS];
        size_t count = 0, word_count = 0;
        int start = at;
        bool in_word = false, line_ended = false;
        accesskit_node_id id = claim(build, (field_id ^ (uint64_t)(runs + 1)) * 1099511628211ULL);
        while (at < length && count < RUN_CHARACTERS && !line_ended) {
            if (at == anchor) selection.anchor = (accesskit_text_position){id, count};
            if (at == caret) selection.focus = (accesskit_text_position){id, count};
            int next = at + 1;
            while (next < length && ((unsigned char)text[next] & 0xC0) == 0x80) next++;
            bool space = text[at] == ' ' || text[at] == '\t' || text[at] == '\n';
            if (!space && !in_word) words[word_count++] = (uint8_t)count;
            in_word = !space;
            line_ended = text[at] == '\n';
            lengths[count++] = (uint8_t)(next - at);
            at = next;
        }
        bool last = at >= length && !line_ended;
        if (last && anchor == length) selection.anchor = (accesskit_text_position){id, count};
        if (last && caret == length) selection.focus = (accesskit_text_position){id, count};
        memcpy(part, text + start, (size_t)(at - start));
        part[at - start] = '\0';
        accesskit_node *run = kit.accesskit_node_new(ACCESSKIT_ROLE_TEXT_RUN);
        kit.accesskit_node_set_bounds(run, bounds);
        kit.accesskit_node_set_value(run, part);
        kit.accesskit_node_set_character_lengths(run, count, lengths);
        kit.accesskit_node_set_word_starts(run, word_count, words);
        kit.accesskit_node_push_child(field, id);
        kit.accesskit_tree_update_push_node(build->update, id, run);
        runs++;
        if (last) break;
    } while (true);
    if (selection.anchor.node == 0) selection.anchor = selection.focus;
    if (selection.focus.node == 0) selection.focus = selection.anchor;
    if (selection.focus.node != 0) kit.accesskit_node_set_text_selection(field, selection);
}

static void add_children(Build *build, int index, accesskit_node *parent);

static void add_node(Build *build, int index, accesskit_node *parent) {
    KuiAppRec *app = build->app;
    const KuiNodeRec *node = &app->nodes[index];
    if (!node->used || node->hidden || node->inert || node->style.opacity <= 0.01) return;
    if (!kui_focus_within_scope(app, index) || node->w <= 0.0 || node->h <= 0.0 ||
        (node->kind == KUI_TEXT && node->text[0] == '\0')) {
        /* What this box holds can still show. */
        add_children(build, index, parent);
        return;
    }
    const char *name = kui_accessibility_name(app, index);
    accesskit_role role = role_for(node, name[0] != '\0');
    accesskit_node_id id = claim(build, kui_node_identity(app, index));
    accesskit_node *made = kit.accesskit_node_new(role);
    double frame[4] = {node->x, node->y, node->w, node->h};
    kui_transform_rect(node->transform, frame);
    accesskit_rect bounds = {frame[0], frame[1], frame[0] + frame[2], frame[1] + frame[3]};
    kit.accesskit_node_set_bounds(made, bounds);

    bool enabled = is_enabled(app, index), focusable = kui_focus_allowed(app, index);
    Known *known = find(build->reader, id);
    known->node = ((KuiNode)node->generation << 32) | (KuiNode)(index + 1);
    known->identity = kui_node_identity(app, index);
    known->msg = node->kind == KUI_INPUT ? 0 : node->msg;
    known->focusable = focusable;
    known->enabled = enabled;
    if (index == app->focused) build->focus = id;
    if (!enabled) kit.accesskit_node_set_disabled(made);
    if (focusable) kit.accesskit_node_add_action(made, ACCESSKIT_ACTION_FOCUS);

    if (node->kind == KUI_INPUT) {
        const char *label = node->secure ? name : node->label;
        if (label[0] != '\0') kit.accesskit_node_set_label(made, label);
        if (node->placeholder && node->hint[0] != '\0') kit.accesskit_node_set_placeholder(made, node->hint);
        if (!node->secure) add_text(build, made, id, node, bounds);
        if (focusable) kit.accesskit_node_add_action(made, ACCESSKIT_ACTION_CLICK);
    } else if (role == ACCESSKIT_ROLE_LABEL) {
        kit.accesskit_node_set_value(made, name);
    } else {
        if (name[0] != '\0') kit.accesskit_node_set_label(made, name);
        if (role == ACCESSKIT_ROLE_SLIDER && enabled && node->msg != 0) {
            kit.accesskit_node_add_action(made, ACCESSKIT_ACTION_INCREMENT);
            kit.accesskit_node_add_action(made, ACCESSKIT_ACTION_DECREMENT);
        } else if (enabled && node->msg != 0) {
            kit.accesskit_node_add_action(made, ACCESSKIT_ACTION_CLICK);
        }
        if (role == ACCESSKIT_ROLE_CHECK_BOX || role == ACCESSKIT_ROLE_SWITCH || role == ACCESSKIT_ROLE_RADIO_BUTTON)
            kit.accesskit_node_set_toggled(made, node->selected ? ACCESSKIT_TOGGLED_TRUE : ACCESSKIT_TOGGLED_FALSE);
        else if (role == ACCESSKIT_ROLE_TAB || role == ACCESSKIT_ROLE_LIST_BOX_OPTION ||
                 role == ACCESSKIT_ROLE_TREE_ITEM || node->selected)
            kit.accesskit_node_set_selected(made, node->selected);
        if (node->value_text[0] != '\0') {
            kit.accesskit_node_set_value(made, node->value_text);
            char *end = NULL;
            double number = SDL_strtod(node->value_text, &end);
            bool percent = end != node->value_text && strcmp(end, "%") == 0;
            if ((role == ACCESSKIT_ROLE_SLIDER || role == ACCESSKIT_ROLE_PROGRESS_INDICATOR) &&
                (percent || (end != node->value_text && *end == '\0'))) {
                kit.accesskit_node_set_numeric_value(made, number);
                if (percent) {
                    kit.accesskit_node_set_min_numeric_value(made, 0.0);
                    kit.accesskit_node_set_max_numeric_value(made, 100.0);
                }
            }
        }
        if (role == ACCESSKIT_ROLE_ALERT) kit.accesskit_node_set_live(made, ACCESSKIT_LIVE_ASSERTIVE);
        if (role == ACCESSKIT_ROLE_STATUS) kit.accesskit_node_set_live(made, ACCESSKIT_LIVE_POLITE);
        if (role == ACCESSKIT_ROLE_DIALOG) kit.accesskit_node_set_modal(made);
    }
    const char *more = node->hint[0] != '\0' && !node->placeholder ? node->hint : node->tooltip;
    if (more[0] != '\0' && strcmp(more, name) != 0) kit.accesskit_node_set_description(made, more);
    add_children(build, index, made);
    kit.accesskit_node_push_child(parent, id);
    kit.accesskit_tree_update_push_node(build->update, id, made);
}

static void add_children(Build *build, int index, accesskit_node *parent) {
    const KuiNodeRec *nodes = build->app->nodes;
    for (int i = nodes[index].first_child; i >= 0; i = nodes[i].next_sibling) add_node(build, i, parent);
    /* The links of a text stand in a chain of their own, and 0 ends it at the start. */
    if (nodes[index].first_link > 0)
        for (int i = nodes[index].first_link; i > 0; i = nodes[i].next_sibling) add_node(build, i, parent);
}

static accesskit_tree_update *build_tree(void *data) {
    Reader *reader = data;
    KuiAppRec *app = reader->app;
    int count = app->node_count;
    SDL_LockMutex(reader->lock);
    accesskit_tree_update *update = kit.accesskit_tree_update_with_capacity_and_focus((size_t)count + 1, ROOT);
    accesskit_node *root = kit.accesskit_node_new(ACCESSKIT_ROLE_WINDOW);
    Build build = {reader, app, update, ROOT};
    if (reader->known != NULL) memset(reader->known, 0, reader->capacity * sizeof(Known));
    reader->count = 0;
    if (count > 0) {
        kui_links_place(app);
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(app->window, &width, &height);
        if (width > 0 && height > 0 && app->width > 0 && app->height > 0) {
            kit.accesskit_node_set_transform(
                root, kit.accesskit_affine_scale_non_uniform((double)width / app->width, (double)height / app->height));
            kit.accesskit_node_set_bounds(root, (accesskit_rect){0, 0, app->width, app->height});
        }
        const char *title = SDL_GetWindowTitle(app->window);
        if (title != NULL && title[0] != '\0') kit.accesskit_node_set_label(root, title);
        for (int i = 0; i < count; i++)
            if (app->nodes[i].parent < 0) add_node(&build, i, root);
    }
    kit.accesskit_tree_update_push_node(update, ROOT, root);
    accesskit_tree_info *info = kit.accesskit_tree_info_new(ROOT);
    kit.accesskit_tree_info_set_toolkit_name(info, "Kestrel UI");
    kit.accesskit_tree_update_set_tree_info(update, info);
    kit.accesskit_tree_update_set_focus(update, build.focus);
    SDL_UnlockMutex(reader->lock);
    return update;
}

/* A reader started. On Linux this is not the app's thread, so the app sends the tree itself. */
static accesskit_tree_update *activated(void *data) {
#if defined(SDL_PLATFORM_WIN32)
    return build_tree(data);
#else
    Reader *reader = data;
    SDL_LockMutex(reader->lock);
    reader->tree_wanted = true;
    SDL_UnlockMutex(reader->lock);
    kui_wake(reader->app->handle);
    return NULL;
#endif
}

static void acted(accesskit_action_request *request, void *data) {
    Reader *reader = data;
    SDL_LockMutex(reader->lock);
    Known *slot = find(reader, request->target_node);
    Known known = slot != NULL && slot->id != 0 ? *slot : (Known){0};
    accesskit_action action = request->action;
    bool focus = known.focusable && (action == ACCESSKIT_ACTION_FOCUS || (action == ACCESSKIT_ACTION_CLICK && known.msg == 0));
    if (focus) reader->focus_wanted = known.node;
    SDL_UnlockMutex(reader->lock);
    kit.accesskit_action_request_free(request);
    if (known.msg != 0 && known.enabled) {
        int step = action == ACCESSKIT_ACTION_INCREMENT ? 1 : action == ACCESSKIT_ACTION_DECREMENT ? -1 : 0;
        if (step != 0 || action == ACCESSKIT_ACTION_CLICK)
            kui_app_post_assistive(reader->app->handle, known.msg, step, known.identity);
    }
    kui_wake(reader->app->handle);
}

#if !defined(SDL_PLATFORM_WIN32)
static void deactivated(void *data) { (void)data; }

/* AT-SPI has no way to ask the window where it is or whether it has the keyboard. */
static void tell_window(Reader *reader, SDL_Window *window) {
    bool focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (focused != reader->focused) {
        reader->focused = focused;
        kit.accesskit_unix_adapter_update_window_focus_state(reader->adapter, focused);
    }
    SDL_Rect inner = {0, 0, 0, 0};
    SDL_GetWindowPosition(window, &inner.x, &inner.y);
    SDL_GetWindowSizeInPixels(window, &inner.w, &inner.h);
    if (SDL_memcmp(&inner, &reader->inner, sizeof(inner)) == 0) return;
    reader->inner = inner;
    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    kit.accesskit_unix_adapter_set_root_window_bounds(
        reader->adapter,
        (accesskit_rect){inner.x - left, inner.y - top, inner.x + inner.w + right, inner.y + inner.h + bottom},
        (accesskit_rect){inner.x, inner.y, inner.x + inner.w, inner.y + inner.h});
}
#endif

void kui_accessibility_open(KuiAppRec *app) {
    if (app->headless || app->window == NULL || app->reader != NULL || !load_library()) return;
    Reader *reader = calloc(1, sizeof(Reader));
    if (reader == NULL) return;
    reader->app = app;
    reader->lock = SDL_CreateMutex();
#if defined(SDL_PLATFORM_WIN32)
    HWND window = SDL_GetPointerProperty(SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (window != NULL && !IsWindowVisible(window))
        reader->adapter = kit.accesskit_windows_subclassing_adapter_new(window, activated, reader, acted, reader);
#else
    reader->adapter = kit.accesskit_unix_adapter_new(activated, reader, acted, reader, deactivated, reader);
#endif
    if (reader->adapter == NULL) {
        SDL_DestroyMutex(reader->lock);
        free(reader);
        return;
    }
    app->reader = reader;
}

void kui_accessibility_update(KuiAppRec *app) {
    Reader *reader = app != NULL ? app->reader : NULL;
    if (reader == NULL) return;
#if defined(SDL_PLATFORM_WIN32)
    accesskit_windows_queued_events *events =
        kit.accesskit_windows_subclassing_adapter_update_if_active(reader->adapter, build_tree, reader);
    if (events != NULL) kit.accesskit_windows_queued_events_raise(events);
#else
    tell_window(reader, app->window);
    kit.accesskit_unix_adapter_update_if_active(reader->adapter, build_tree, reader);
#endif
}

bool kui_accessibility_due(KuiAppRec *app) {
    Reader *reader = app->reader;
    if (reader == NULL) return false;
    SDL_LockMutex(reader->lock);
    KuiNode focus = reader->focus_wanted;
    bool tree = reader->tree_wanted;
    reader->focus_wanted = 0;
    reader->tree_wanted = false;
    SDL_UnlockMutex(reader->lock);
    if (tree) kui_accessibility_update(app);
    if (focus == 0 || kui_focused(app->handle) == focus) return false;
    kui_focus(app->handle, focus);
    return true;
}

/* The node is live in the tree, and AccessKit tells the reader about its changes. */
void kui_accessibility_say(KuiAppRec *app, const char *text, bool urgent) {
    (void)app; (void)text; (void)urgent;
}

bool kui_accessibility_mark_stale(KuiAppRec *app) {
    return app->reader != NULL;
}

void kui_accessibility_shutdown(KuiAppRec *app) {
    Reader *reader = app != NULL ? app->reader : NULL;
    if (reader == NULL) return;
    app->reader = NULL;
#if defined(SDL_PLATFORM_WIN32)
    kit.accesskit_windows_subclassing_adapter_free(reader->adapter);
#else
    kit.accesskit_unix_adapter_free(reader->adapter);
#endif
    SDL_DestroyMutex(reader->lock);
    free(reader->known);
    free(reader);
}
