#include "../internal.h"
#include <stdio.h>

static bool live(KuiAppRec *app, int index) {
    return index >= 0 && index < app->node_count && app->nodes[index].used;
}

static bool visible(KuiAppRec *app, int index) {
    int visited = 0;
    while (index >= 0) {
        if (!live(app, index) || ++visited > app->node_count) return false;
        KuiNodeRec *node = &app->nodes[index];
        if (node->hidden || node->disabled) return false;
        index = node->parent;
    }
    return true;
}

static uint64_t mix(uint64_t hash, uint64_t value) {
    for (int i = 0; i < 8; i++) {
        hash = (hash ^ (value & 0xFF)) * UINT64_C(1099511628211);
        value >>= 8;
    }
    return hash;
}

/* Keys are scoped by ancestor keys. Keyless siblings use their position among siblings of their kind, so a
 * text that comes and goes does not make another list or row of the ones below it. */
uint64_t kui_node_identity(KuiAppRec *app, int index) {
    if (!live(app, index)) return 0;
    if (app->nodes[index].identity_hash != 0) return app->nodes[index].identity_hash;
    int chain[KUI_MAX_NODES];
    int count = 0;
    uint64_t hash = UINT64_C(1469598103934665603);
    while (index >= 0) {
        if (!live(app, index) || count == KUI_MAX_NODES) return 0;
        if (app->nodes[index].identity_hash != 0) {
            hash = app->nodes[index].identity_hash;
            break;
        }
        chain[count++] = index;
        index = app->nodes[index].parent;
    }
    while (count > 0) {
        KuiNodeRec *node = &app->nodes[chain[--count]];
        hash = mix(hash, (uint64_t)node->kind);
        hash = mix(hash, node->key[0] != '\0');
        if (node->key[0] != '\0') {
            for (const unsigned char *key = (const unsigned char *)node->key; *key; key++)
                hash = (hash ^ *key) * UINT64_C(1099511628211);
            hash = mix(hash, 0);
        } else {
            hash = mix(hash, (uint64_t)node->sibling_ordinal);
        }
        node->identity_hash = hash;
    }
    return hash != 0 ? hash : 1;
}

void kui_node_invalidate_identity(KuiAppRec *app, int index) {
    int current = index;
    for (;;) {
        KuiNodeRec *node = &app->nodes[current];
        node->identity_hash = 0;
        for (int link = node->first_link; link > 0; link = app->nodes[link].next_sibling) app->nodes[link].identity_hash = 0;
        if (node->first_child >= 0) {
            current = node->first_child;
            continue;
        }
        while (current != index && app->nodes[current].next_sibling < 0)
            current = app->nodes[current].parent;
        if (current == index) return;
        current = app->nodes[current].next_sibling;
    }
}

void kui_node_change_kind(KuiAppRec *app, int index, int kind) {
    if (app->nodes[index].kind == kind) return;
    app->nodes[index].kind = kind;
    int parent = app->nodes[index].parent;
    if (parent >= 0) app->nodes[index].sibling_ordinal = kui_next_ordinal(&app->nodes[parent], kind);
    kui_node_invalidate_identity(app, index);
}

static int find_identity(KuiAppRec *app, uint64_t id) {
    if (id == 0) return -1;
    for (int i = 0; i < app->node_count; i++)
        if (live(app, i) && kui_node_identity(app, i) == id) return i;
    return -1;
}

int kui_node_find_identity(KuiAppRec *app, uint64_t id) {
    return find_identity(app, id);
}

/* The kind and the key of a node, wherever it is in the tree; 0 without a key. */
uint64_t kui_node_name(const KuiAppRec *app, int index) {
    if (index < 0 || index >= app->node_count || app->nodes[index].key[0] == '\0') return 0;
    uint64_t hash = mix(UINT64_C(1469598103934665603), (uint64_t)app->nodes[index].kind);
    for (const unsigned char *key = (const unsigned char *)app->nodes[index].key; *key; key++)
        hash = (hash ^ *key) * UINT64_C(1099511628211);
    return hash != 0 ? hash : 1;
}

/* The one node with this name, or -1 when there is none or several. */
int kui_node_find_name(KuiAppRec *app, uint64_t name) {
    int found = -1;
    if (name == 0) return -1;
    for (int i = 0; i < app->node_count; i++) {
        if (!live(app, i) || kui_node_name(app, i) != name) continue;
        if (found >= 0) return -1;
        found = i;
    }
    return found;
}

/* A node again after the tree was built anew. A box that appears above can move it to another place, and
 * then its key finds it. */
static int find_again(KuiAppRec *app, uint64_t id, uint64_t name) {
    int index = find_identity(app, id);
    return index >= 0 || id == 0 ? index : kui_node_find_name(app, name);
}

bool kui_focus_within_scope(KuiAppRec *app, int index) {
    if (!live(app, index)) return false;
    int visited = 0;
    for (int ancestor = index; ancestor >= 0; ancestor = app->nodes[ancestor].parent) {
        if (!live(app, ancestor) || ++visited > app->node_count || app->nodes[ancestor].hidden) return false;
    }
    if (app->focus_scope_count == 0) return true;
    uint64_t scope = app->focus_scopes[app->focus_scope_count - 1].root_identity;
    for (int ancestor = index; ancestor >= 0; ancestor = app->nodes[ancestor].parent)
        if (kui_node_identity(app, ancestor) == scope) return true;
    return false;
}

bool kui_pointer_allowed(KuiAppRec *app, int index) {
    return visible(app, index) && kui_focus_within_scope(app, index);
}

/* Capture follows the press target even when the pointer leaves it. A
 * composite control can own the drag cursor for all of its children. */
int kui_drag_cursor(KuiAppRec *app) {
    for (int i = app->press_node; i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        int cursor = app->nodes[i].style.drag_cursor;
        if (cursor) return cursor;
    }
    return KUI_CURSOR_AUTO;
}

bool kui_focus_allowed(KuiAppRec *app, int index) {
    if (!kui_pointer_allowed(app, index)) return false;
    KuiNodeRec *node = &app->nodes[index];
    if (node->kind == KUI_INPUT || node->kind == KUI_BUTTON) return true;
    return node->msg != 0 && strcmp(node->role, "group") != 0;
}

bool kui_focus_set_rec(KuiAppRec *app, int index) {
    if (getenv("KUI_FOCUS_TRACE") != NULL)
        fprintf(stderr, "focus_set %s allowed=%d\n", index >= 0 && index < app->node_count ? app->nodes[index].key : "-", kui_focus_allowed(app, index));
    if (!kui_focus_allowed(app, index)) return false;
    app->tab_origin = 0;
    app->focused = index;
    app->focus_identity = kui_node_identity(app, index);
    return true;
}

/* A pointer press or release moves focus without keyboard use, so :focus-visible does not apply. */
bool kui_focus_set_pointer(KuiAppRec *app, int index) {
    app->focus_keyboard = false;
    return kui_focus_set_rec(app, index);
}

/* :focus-visible: keyboard focus, and focus on a text field, show the visible focus style. */
bool kui_focus_visible(const KuiAppRec *app, int index) {
    if (app->focus_keyboard) return true;
    return index >= 0 && index < app->node_count && app->nodes[index].kind == KUI_INPUT;
}

void kui_press_focus(KuiAppRec *app, int hit) {
    app->tab_origin = 0;
    app->focus_keyboard = false;
    app->text_input_closed = 0;
    if (hit < 0 && app->focus_scope_count > 0) return; /* outside a modal */
    /* A press moves focus as a browser does: the nearest focusable ancestor of the
       pressed node takes it, and a press on nothing focusable clears it. */
    bool writes = app->keyboard > 0.0 && app->focused >= 0 && app->focused < app->node_count &&
                  app->nodes[app->focused].kind == KUI_INPUT;
    for (int index = hit; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
        /* A button leaves the keyboard of the screen where it is, as the systems with one do. */
        if (writes && app->nodes[index].kind != KUI_INPUT && kui_focus_allowed(app, index)) return;
        if (kui_focus_set_rec(app, index)) return;
    }
    app->focused = -1;
    app->focus_identity = 0;
}

void kui_click_focus(KuiAppRec *app, int hit) {
    if (app->label_for_count == 0) return;
    /* A click inside a `<label for>` focuses the control it names. The press on the label already
     * cleared focus, as a press on anything unfocusable does, so the field takes it on release, as
     * in a browser. A focusable node nearer the pointer keeps the click. */
    for (int index = hit; index >= 0 && index < app->node_count; index = app->nodes[index].parent) {
        if (kui_focus_allowed(app, index)) return;
        int target = kui_label_target(app, index);
        if (target >= 0) {
            kui_focus_set_rec(app, target);
            return;
        }
    }
}

int kui_focus_step(KuiAppRec *app, int direction) {
    int order[KUI_MAX_NODES];
    int count = 0, visited = 0, index = app->root;
    while (live(app, index) && visited++ < app->node_count) {
        if (kui_focus_allowed(app, index)) order[count++] = index;
        for (int link = app->nodes[index].first_link; link > 0; link = app->nodes[link].next_sibling)
            if (kui_focus_allowed(app, link)) order[count++] = link;
        if (app->nodes[index].first_child >= 0) {
            index = app->nodes[index].first_child;
        } else {
            while (index >= 0 && app->nodes[index].next_sibling < 0) index = app->nodes[index].parent;
            if (index >= 0) index = app->nodes[index].next_sibling;
        }
    }
    if (count == 0) {
        app->focused = -1;
        app->focus_identity = 0;
        return -1;
    }
    int current = -1;
    int origin = app->focused;
    if (origin < 0 && app->tab_origin) origin = find_identity(app, app->tab_origin);
    app->tab_origin = 0;
    for (int i = 0; i < count; i++) if (order[i] == origin) current = i;
    int next = current < 0 ? (direction < 0 ? count - 1 : 0)
                          : (current + (direction < 0 ? count - 1 : 1)) % count;
    kui_focus_set_rec(app, order[next]);
    return app->focused;
}

bool kui_focus_scope_push_rec(KuiAppRec *app, int index) {
    if (!live(app, index) || !visible(app, index)) return false;
    uint64_t id = kui_node_identity(app, index);
    if (app->focus_scope_count > 0 && app->focus_scopes[app->focus_scope_count - 1].root_identity == id)
        return true;
    if (app->focus_scope_count == KUI_FOCUS_SCOPE_LIMIT) return false;
    KuiFocusScope *scope = &app->focus_scopes[app->focus_scope_count++];
    scope->root_identity = id;
    scope->restore_identity = kui_node_identity(app, app->focused);
    if (scope->restore_identity == 0) scope->restore_identity = app->focus_identity;
    app->focused = -1;
    kui_focus_step(app, 1);
    return true;
}

bool kui_focus_scope_pop_rec(KuiAppRec *app) {
    if (app->focus_scope_count == 0) return false;
    uint64_t restore = app->focus_scopes[--app->focus_scope_count].restore_identity;
    app->focused = -1;
    app->focus_identity = 0;
    /* Nothing had the focus before, so nothing takes it: a field would open the keyboard of a phone. */
    if (restore == 0 && app->focus_scope_count == 0) return true;
    if (!kui_focus_set_rec(app, find_identity(app, restore))) kui_focus_step(app, 1);
    return true;
}

/* The window lost or regained the keyboard. Its field comes back with it, as in a browser or any
 * native window. A click that activates the window moves focus after this, so it still wins. */
void kui_focus_window(KuiAppRec *app, bool active) {
    if (!active) {
        uint64_t held = app->focused >= 0 ? kui_node_identity(app, app->focused) : app->focus_identity;
        bool keyboard = app->focus_keyboard;
        kui_press_focus(app, -1);
        app->focus_keyboard = keyboard;
        if (held != 0) app->blur_identity = held;
        return;
    }
    uint64_t held = app->blur_identity;
    app->blur_identity = 0;
    if (held != 0 && app->focused < 0 && app->focus_identity == 0)
        kui_focus_set_rec(app, find_identity(app, held));
}

bool kui_focus_key_held(KuiAppRec *app, const char *key) {
    if (key == NULL || key[0] == '\0') return false;
    char shortened[KUI_KEY_CAP];
    key = kui_stored_key(key, shortened);
    /* Mid-frame the focused node may not be built yet: the last frame's answer stands until it is. */
    if (app->in_frame && app->focused < 0)
        return app->focus_identity != 0 && strcmp(app->frame_focus_key, key) == 0;
    if (!live(app, app->focused)) return false;
    return strcmp(app->nodes[app->focused].key, key) == 0 && kui_focus_allowed(app, app->focused);
}

void kui_focus_frame_begin(KuiAppRec *app) {
    /* A view asks which field has focus while it builds the tree that will hold that field. */
    app->frame_focus_key[0] = '\0';
    if (kui_focus_allowed(app, app->focused))
        SDL_strlcpy(app->frame_focus_key, app->nodes[app->focused].key, sizeof(app->frame_focus_key));
    app->focus_identity = kui_node_identity(app, app->focused);
    app->focus_name = kui_node_name(app, app->focused);
    app->press_identity = kui_node_identity(app, app->press_node);
    app->press_name = kui_node_name(app, app->press_node);
    app->focused = -1;
}

void kui_focus_node_built(KuiAppRec *app, int index) {
    if (app->focus_identity == 0 && app->press_identity == 0) return;
    uint64_t id = kui_node_identity(app, index);
    if (id == app->focus_identity) app->focused = index;
    if (id == app->press_identity) app->press_node = index;
}

void kui_focus_frame_end(KuiAppRec *app) {
    while (app->focus_scope_count > 0) {
        int root = find_identity(app, app->focus_scopes[app->focus_scope_count - 1].root_identity);
        if (root >= 0 && visible(app, root)) break;
        kui_focus_scope_pop_rec(app);
    }
    if (app->focused < 0 && app->focus_identity != 0)
        app->focused = find_again(app, app->focus_identity, app->focus_name);
    if (!kui_focus_allowed(app, app->focused)) {
        app->focused = -1;
        app->focus_identity = 0;
        if (app->focus_scope_count > 0) kui_focus_step(app, 1);
    } else {
        app->focus_identity = kui_node_identity(app, app->focused);
    }
    if (app->press_identity != 0) app->press_node = find_again(app, app->press_identity, app->press_name);
}

int kui_focus_group_step(KuiAppRec *app, int direction) {
    if (app == NULL || app->focused < 0 || app->focused >= app->node_count) return -1;
    KuiNodeRec *node = &app->nodes[app->focused];
    int parent = node->parent;
    if (parent < 0) return -1;
    bool radio = strcmp(node->role, "radio") == 0;
    bool tab = strcmp(node->role, "tab") == 0;
    if (!radio && !tab) return -1;
    int members[KUI_MAX_NODES];
    int count = 0;
    for (int child = app->nodes[parent].first_child; child >= 0 && count < KUI_MAX_NODES;
         child = app->nodes[child].next_sibling) {
        KuiNodeRec *candidate = &app->nodes[child];
        if (strcmp(candidate->role, radio ? "radio" : "tab") == 0 && kui_focus_allowed(app, child))
            members[count++] = child;
    }
    if (count < 2) return -1;
    int current = -1;
    for (int i = 0; i < count; i++) if (members[i] == app->focused) current = i;
    if (current < 0) return -1;
    int next = (current + (direction < 0 ? count - 1 : 1)) % count;
    return kui_focus_set_rec(app, members[next]) ? members[next] : -1;
}
