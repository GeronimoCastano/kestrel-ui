#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); failures++; } } while (0)

static int node(KuiAppRec *app, int parent, int kind, const char *key) {
    int index = app->node_count++;
    KuiNodeRec *n = &app->nodes[index];
    memset(n, 0, sizeof(*n));
    n->used = true;
    n->text = "";
    n->generation = 1;
    n->kind = kind;
    n->parent = parent;
    n->first_child = n->last_child = n->next_sibling = -1;
    SDL_strlcpy(n->key, key, sizeof(n->key));
    n->label = key;
    SDL_strlcpy(n->role, kind == KUI_BUTTON ? "button" : kind == KUI_INPUT ? "textbox" : "group", sizeof(n->role));
    if (parent >= 0) {
        KuiNodeRec *p = &app->nodes[parent];
        if (p->last_child >= 0) {
            n->sibling_ordinal = app->nodes[p->last_child].sibling_ordinal + 1;
            app->nodes[p->last_child].next_sibling = index;
        }
        else p->first_child = index;
        p->last_child = index;
    } else app->root = index;
    kui_focus_node_built(app, index);
    return index;
}

static void rebuild(KuiAppRec *app) {
    kui_focus_frame_begin(app);
    memset(app->nodes, 0, (size_t)app->node_capacity * sizeof(*app->nodes));
    app->node_count = 0;
    app->root = -1;
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app == NULL) return 1;
    app->focused = app->press_node = -1;
    int root = node(app, -1, KUI_COLUMN, "root");
    int opener = node(app, root, KUI_BUTTON, "open");
    int modal = node(app, root, KUI_COLUMN, "modal");
    int after = node(app, root, KUI_BUTTON, "after");
    int one = node(app, modal, KUI_BUTTON, "one");
    int two = node(app, modal, KUI_INPUT, "two");
    int hidden = node(app, root, KUI_COLUMN, "hidden");
    int hidden_child = node(app, hidden, KUI_BUTTON, "hidden-child");
    app->nodes[hidden].hidden = true;
    CHECK(!kui_focus_allowed(app, hidden_child));
    app->nodes[modal].style.drag_cursor = KUI_CURSOR_POINTER;
    app->nodes[one].style.cursor = KUI_CURSOR_RESIZE_EW;
    app->hovered = one;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_AUTO);
    app->press_node = one;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_POINTER);
    app->hovered = after;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_POINTER);
    app->nodes[modal].style.drag_cursor = KUI_CURSOR_GRAB;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_GRAB);
    app->press_node = -1;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_AUTO);
    app->nodes[modal].style.drag_cursor = 0;
    CHECK(kui_focus_step(app, 1) == opener);
    CHECK(kui_focus_step(app, 1) == one); /* Tree order, not creation-slot order. */
    CHECK(kui_focus_step(app, 1) == two);
    CHECK(kui_focus_step(app, 1) == after);
    CHECK(kui_focus_step(app, 1) == opener);
    CHECK(kui_focus_scope_push_rec(app, modal));
    CHECK(app->focused == one);
    CHECK(kui_focus_step(app, 1) == two);
    CHECK(kui_focus_step(app, 1) == one);
    CHECK(kui_focus_step(app, -1) == two);
    CHECK(!kui_focus_set_rec(app, opener));
    CHECK(app->focused == two);
    app->nodes[opener].w = 80;
    app->nodes[opener].h = 40;
    app->nodes[opener].msg = 7;
    app->nodes[one].x = 100;
    app->nodes[one].w = 80;
    app->nodes[one].h = 40;
    app->nodes[one].msg = 8;
    CHECK(kui_hit_test(app, 10, 10) == -1);
    CHECK(kui_hit_test(app, 110, 10) == one);
    SDL_Event event = {0};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_TAB;
    event.key.mod = SDL_KMOD_SHIFT;
    CHECK(kui_platform_map_event(app, &event));
    CHECK(app->focused == one && app->event_node == one);
    CHECK(!app->focus_from_pointer);
    event.key.key = SDLK_RETURN;
    event.key.mod = SDL_KMOD_NONE;
    kui_platform_map_event(app, &event);
    CHECK(app->event_msg == 8);
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 10;
    event.button.y = 10;
    kui_platform_map_event(app, &event);
    CHECK(app->focus_from_pointer);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    kui_platform_map_event(app, &event);
    CHECK(app->event_msg == 0 && app->focused == one);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_TAB;
    event.key.mod = SDL_KMOD_NONE;
    kui_platform_map_event(app, &event);
    CHECK(!app->focus_from_pointer);
    kui_focus_set_rec(app, two);

    const char *tree_path = getenv("KUI_FOCUS_CPU_TREE");
    if (tree_path == NULL) tree_path = "/tmp/kui-focus-cpu.json";
    CHECK(kui_write_tree(app, tree_path) == 1);
    FILE *tree = fopen(tree_path, "rb");
    CHECK(tree != NULL);
    if (tree != NULL) {
        char contents[16384];
        size_t size = fread(contents, 1, sizeof(contents) - 1, tree);
        contents[size] = '\0';
        fclose(tree);
        const char *a11y = strstr(contents, "\"accessibility\"");
        CHECK(a11y != NULL);
        if (a11y != NULL) {
            CHECK(strstr(a11y, "\"label\": \"open\"") == NULL);
            CHECK(strstr(a11y, "\"label\":\"one\"") != NULL);
        }
        if (getenv("KUI_FOCUS_CPU_TREE") == NULL) remove(tree_path);
    }

    int nested = node(app, modal, KUI_COLUMN, "nested");
    int confirm = node(app, nested, KUI_BUTTON, "confirm");
    CHECK(kui_focus_scope_push_rec(app, nested));
    CHECK(app->focused == confirm);
    CHECK(kui_focus_step(app, 1) == confirm);
    CHECK(kui_focus_scope_pop_rec(app));
    CHECK(app->focused == two);
    CHECK(kui_focus_scope_pop_rec(app));
    CHECK(app->focused == opener);
    CHECK(!kui_focus_scope_pop_rec(app));
    /* With no focus before, closing the scope gives it to nothing. */
    app->focused = -1;
    app->focus_identity = 0;
    CHECK(kui_focus_scope_push_rec(app, modal));
    CHECK(app->focused >= 0);
    CHECK(kui_focus_scope_pop_rec(app));
    CHECK(app->focused == -1);
    CHECK(kui_focus_set_rec(app, opener));
    app->nodes[hidden].hidden = false;
    app->nodes[hidden].disabled = true;
    CHECK(!kui_focus_allowed(app, hidden_child));
    app->nodes[modal].style.drag_cursor = KUI_CURSOR_POINTER;
    app->nodes[one].style.cursor = KUI_CURSOR_RESIZE_EW;
    app->hovered = one;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_AUTO);
    app->press_node = one;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_POINTER);
    app->hovered = after;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_POINTER);
    app->nodes[modal].style.drag_cursor = KUI_CURSOR_GRAB;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_GRAB);
    app->press_node = -1;
    CHECK(kui_drag_cursor(app) == KUI_CURSOR_AUTO);
    app->nodes[modal].style.drag_cursor = 0;

    /* Focus and pointer capture follow a keyed node across a rebuild/reorder. */
    app->press_node = opener;
    rebuild(app);
    root = node(app, -1, KUI_COLUMN, "root");
    node(app, root, KUI_BUTTON, "inserted-before");
    opener = node(app, root, KUI_BUTTON, "open");
    modal = node(app, root, KUI_COLUMN, "modal");
    one = node(app, modal, KUI_BUTTON, "one");
    two = node(app, modal, KUI_INPUT, "two");
    kui_focus_frame_end(app);
    CHECK(app->focused == opener && opener == 2);
    CHECK(app->press_node == opener);
    CHECK(kui_focus_scope_push_rec(app, modal));
    kui_focus_set_rec(app, two);
    CHECK(kui_focus_scope_push_rec(app, modal)); /* Same top scope is idempotent. */
    CHECK(app->focus_scope_count == 1 && app->focused == two);

    rebuild(app);
    root = node(app, -1, KUI_COLUMN, "root");
    opener = node(app, root, KUI_BUTTON, "open");
    modal = node(app, root, KUI_COLUMN, "modal");
    one = node(app, modal, KUI_BUTTON, "one");
    two = node(app, modal, KUI_INPUT, "two");
    kui_focus_frame_end(app);
    CHECK(app->focused == two);
    CHECK(app->focus_scope_count == 1);
    CHECK(!kui_focus_set_rec(app, opener));

    /* Removing the modal restores its opener instead of a recycled slot. */
    rebuild(app);
    root = node(app, -1, KUI_COLUMN, "root");
    node(app, root, KUI_BUTTON, "unrelated");
    opener = node(app, root, KUI_BUTTON, "open");
    kui_focus_frame_end(app);
    CHECK(app->focus_scope_count == 0);
    CHECK(app->focused == opener);

    app->nodes[opener].disabled = true;
    kui_focus_frame_end(app);
    CHECK(app->focused == -1);
    CHECK(kui_focus_step(app, -1) == 1);
    CHECK(!kui_focus_scope_push_rec(app, -1));
    CHECK(kui_focus_scope_depth(0) == 0);
    CHECK(!kui_focus_scope_pop(0));
#if defined(__APPLE__)
    /* The grab cursor is an SDL colour cursor built from AppKit's closed hand, not a
     * per-frame NSCursor set. Each macOS version sets its own hotspot inside the bitmap. */
    size_t cursor_bytes = 0;
    int hot_x = -1, hot_y = -1;
    unsigned char *cursor_png = kui_platform_apple_cursor_image(KUI_CURSOR_GRAB, &cursor_bytes, &hot_x, &hot_y);
    CHECK(cursor_png != NULL && cursor_bytes > 8);
    CHECK(cursor_png != NULL && cursor_png[0] == 0x89 && cursor_png[1] == 'P' && cursor_png[2] == 'N' && cursor_png[3] == 'G');
    /* The PNG header stores the width and height as big-endian words at bytes 16 and 20. */
    CHECK(cursor_png != NULL && cursor_bytes > 24);
    if (cursor_png != NULL && cursor_bytes > 24) {
        int width = cursor_png[18] << 8 | cursor_png[19];
        int height = cursor_png[22] << 8 | cursor_png[23];
        CHECK(hot_x > 0 && hot_x < width && hot_y > 0 && hot_y < height);
    }
    free(cursor_png);
#endif
    /* A view asks for focus while it rebuilds the tree: the last frame answers until the node is back. */
    app->focus_scope_count = 0;
    app->in_frame = false;
    rebuild(app);
    root = node(app, -1, KUI_COLUMN, "root");
    int field = node(app, root, KUI_INPUT, "field");
    kui_focus_frame_end(app);
    CHECK(kui_focus_set_rec(app, field));
    CHECK(kui_focus_key_held(app, "field"));
    app->in_frame = true;
    rebuild(app);
    CHECK(kui_focus_key_held(app, "field") && !kui_focus_key_held(app, "root"));
    root = node(app, -1, KUI_COLUMN, "root");
    field = node(app, root, KUI_INPUT, "field");
    CHECK(kui_focus_key_held(app, "field"));
    app->in_frame = false;
    kui_focus_frame_end(app);
    /* The window loses the keyboard and gets it back, with a rebuild in between. */
    kui_focus_window(app, false);
    CHECK(app->focused == -1 && !kui_focus_key_held(app, "field"));
    rebuild(app);
    root = node(app, -1, KUI_COLUMN, "root");
    node(app, root, KUI_BUTTON, "new");
    field = node(app, root, KUI_INPUT, "field");
    kui_focus_frame_end(app);
    kui_focus_window(app, true);
    CHECK(app->focused == field);
    kui_focus_window(app, true);
    CHECK(app->focused == field);
    /* With the keyboard of a screen open, a button leaves it to the field. Another place puts it away. */
    int button = app->nodes[root].first_child, other = node(app, root, KUI_INPUT, "other");
    app->keyboard = 300.0;
    kui_press_focus(app, button);
    CHECK(app->focused == field);
    kui_press_focus(app, other);
    CHECK(app->focused == other);
    kui_press_focus(app, root);
    CHECK(app->focused == -1);
    kui_press_focus(app, button);
    CHECK(app->focused == button);
    kui_press_focus(app, field);
    app->keyboard = 0.0;
    kui_press_focus(app, button);
    CHECK(app->focused == button);
    free(app);
    if (!failures) puts("focus CPU tests passed");
    return failures ? 1 : 0;
}
