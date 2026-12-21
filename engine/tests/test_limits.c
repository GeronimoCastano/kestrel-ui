/* What happens at the size limits of a node record and of a frame: long keys stay different keys, long
 * text is cut on a whole character and keeps its full accessible name, and a full frame says so. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static void long_keys(KuiApp app, KuiAppRec *state) {
    char a[200], b[200], limit[KUI_KEY_CAP + 1];
    memset(a, 'k', sizeof(a) - 1);
    a[sizeof(a) - 1] = '\0';
    memcpy(b, a, sizeof(b));
    b[sizeof(b) - 2] = 'x';
    memset(limit, 'z', sizeof(limit) - 1);
    limit[KUI_KEY_CAP - 1] = '\0'; /* the longest key that is stored as it is */

    /* Once on a tree without a key index, and once with the index a scope lookup starts. */
    for (int pass = 0; pass < 2; pass++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode first = kui_node(app, KUI_BOX, root, a);
        KuiNode second = kui_node(app, KUI_BOX, root, b);
        KuiNode third = kui_node(app, KUI_BOX, root, limit);
        CHECK(kui_node_find(app, a) == first);
        CHECK(kui_node_find(app, b) == second);
        CHECK(kui_node_find(app, limit) == third);
        CHECK(strcmp(kui_node_key_text(app, third), limit) == 0);
        CHECK(kui_node_key_is(app, first, a) && !kui_node_key_is(app, first, b));
        CHECK(kui_node_key_count(app, b) == 1 && kui_node_key_at(app, b, 0) == second);
        CHECK(kui_node_identity(state, 1) != kui_node_identity(state, 2));
        KuiNode child = kui_node(app, KUI_BOX, second, "child");
        kui_node_hover_scope(app, child, b);
        CHECK(state->nodes[4].style.hover_scope_plus_one == 3);
        /* A scope named before it is built is found at the end of the frame. */
        kui_node_focus_scope(app, child, "later");
        kui_node(app, KUI_BOX, root, "later");
        kui_frame_end(app);
        CHECK(state->nodes[4].style.focus_scope_plus_one == 6);
    }
    /* With a repeated key a scope is the first node that has it. */
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node(app, KUI_BOX, root, "twice");
    kui_node(app, KUI_BOX, root, "twice");
    kui_node_hover_scope(app, kui_node(app, KUI_BOX, root, "child"), "twice");
    CHECK(state->nodes[3].style.hover_scope_plus_one == 2);
    kui_frame_end(app);
}

static void long_text(KuiApp app, KuiAppRec *state) {
    char paragraph[601], book[3001];
    memset(paragraph, 'p', sizeof(paragraph) - 1);
    paragraph[sizeof(paragraph) - 1] = '\0';
    for (size_t i = 0; i + 1 < sizeof(book); i += 2) memcpy(book + i, "\xC3\xA9", 2); /* e acute, two bytes */
    book[sizeof(book) - 1] = '\0';
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode text = kui_node(app, KUI_TEXT, root, "paragraph");
    kui_node_text(app, text, paragraph);
    KuiNode cut = kui_node(app, KUI_TEXT, root, "book");
    kui_node_text(app, cut, book);
    KuiNode named = kui_node(app, KUI_TEXT, root, "named");
    kui_node_label(app, named, "Name");
    kui_node_text(app, named, paragraph);
    kui_frame_end(app);
    /* A screen reader reads the whole paragraph. */
    CHECK(strcmp(kui_accessibility_name(state, 1), paragraph) == 0);
    CHECK(strcmp(kui_accessibility_name(state, 3), "Name") == 0);
    size_t kept = strlen(state->nodes[2].text);
    CHECK(kept == KUI_TEXT_CAP - 2); /* 1,023 bytes would split a character */
    CHECK(memcmp(state->nodes[2].text, book, kept) == 0);
}

static void full_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    int built = 1;
    for (;;) {
        KuiNode node = kui_node(app, KUI_BOX, root, "");
        if (node == 0) break;
        kui_node_f32(app, node, KUI_PROP_MIN_HEIGHT, -1); /* layout walks the whole tree for this one */
        kui_node_f32(app, node, KUI_PROP_HEIGHT, 1);
        CHECK(kui_nodes_full(app) == (++built == KUI_MAX_NODES));
        if (built > KUI_MAX_NODES) break;
    }
    CHECK(built == KUI_MAX_NODES);
    CHECK(kui_nodes_full(app));
    kui_frame_end(app);
    kui_frame_begin(app);
    CHECK(!kui_nodes_full(app));
    kui_node(app, KUI_COLUMN, 0, "root");
    kui_frame_end(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create_with_font("limits", 360, 240, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    CHECK(app != 0);
    if (app == 0) return 1;
    KuiAppRec *state = kui_internal_app(app);
    long_keys(app, state);
    long_text(app, state);
    full_frame(app);
    kui_app_destroy(app);
    if (failures == 0) printf("limit tests passed\n");
    return failures == 0 ? 0 : 1;
}
