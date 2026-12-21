/* A window pays for the nodes it builds, not for KUI_MAX_NODES.
 *
 * The bound for a 30-node window is 512 KB of engine-held tables (kui_app_footprint: the window
 * record, the node records and every per-node table, arena and cache grown since). What it holds:
 *   the record itself                ~121 KB
 *   32 node records (6.4 KB each)    ~206 KB
 *   32 per-node state records        ~ 12 KB
 *   the text measure ring and shaped-text table, a few dozen entries each, ~ 50 KB
 *   one 2 KB box transition block per node that transitions (two here)
 * about 400 KB. Before the tables grew on demand the same window held 8.2 MB: a 6.6 MB record and
 * 256 node records allocated up front. Any table that went back to KUI_MAX_NODES entries of 64
 * bytes or more (128 KB) would cross the bound. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

enum { SMALL_BOUND = 512 * 1024 };

/* A root column of rows, each a box with a text label: 1 + 2 * rows + 1 nodes. Two boxes move on
 * hover and so transition; the rest never do. */
static void scene(KuiApp app, int rows) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 360);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 240);
    for (int i = 0; i < rows; i++) {
        char key[32];
        snprintf(key, sizeof(key), "row%d", i);
        KuiNode row = kui_node(app, KUI_BOX, root, key);
        kui_node_f32(app, row, KUI_PROP_HEIGHT, 20);
        kui_node_color(app, row, KUI_PROP_FILL, 0x202020FF);
        if (i < 2) {
            kui_node_f32(app, row, KUI_PROP_TRANSITION_MS, 200);
            kui_node_f32(app, row, KUI_PROP_HOVER_TRANSLATE_Y, -2);
        }
        snprintf(key, sizeof(key), "label%d", i);
        KuiNode label = kui_node(app, KUI_TEXT, row, key);
        char text[32];
        snprintf(text, sizeof(text), "Row number %d", i);
        kui_node_text(app, label, text);
        kui_node_f32(app, label, KUI_PROP_FONT_SIZE, 14);
    }
    KuiNode footer = kui_node(app, KUI_SPACER, root, "footer");
    kui_node_f32(app, footer, KUI_PROP_HEIGHT, 4);
}

static void frames(KuiApp app, int rows, int count) {
    for (int i = 0; i < count; i++) {
        kui_frame_begin(app);
        scene(app, rows);
        kui_frame_end(app);
    }
}

static int box_blocks(const KuiAppRec *state) {
    int blocks = 0;
    for (int i = 0; i < state->node_state_capacity; i++) blocks += state->node_state[i].box_transition != NULL;
    return blocks;
}

/* A clock, a counter or a log draws text that no later frame draws again. */
static void changing_text(KuiApp app, int frame) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    for (int i = 0; i < 12; i++) {
        char key[32], text[32];
        snprintf(key, sizeof(key), "line%d", i);
        snprintf(text, sizeof(text), "%d and %d", frame, i);
        KuiNode line = kui_node(app, KUI_TEXT, root, key);
        kui_node_text(app, line, text);
        kui_node_f32(app, line, KUI_PROP_FONT_SIZE, 12);
    }
    kui_frame_end(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create_with_font("footprint", 360, 240, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    CHECK(app != 0);
    if (app == 0) return 1;
    KuiAppRec *state = kui_internal_app(app);

    frames(app, 14, 4);
    CHECK(state->node_count == 30);
    size_t small = kui_app_footprint(state);
    fprintf(stderr, "30 nodes: %zu bytes (record %zu, %d node records, %d state records, %d box blocks)\n",
            small, sizeof(KuiAppRec), state->node_capacity, state->node_state_capacity, box_blocks(state));
    CHECK(small < SMALL_BOUND);
    CHECK(state->node_capacity <= 64);
    CHECK(state->node_state_capacity <= 64);
    /* Only the two rows with a transition step box transitions, so only they hold slots. */
    CHECK(box_blocks(state) == 2);
    CHECK(state->measure_capacity < KUI_MEASURE_CACHE_SLOTS);
    CHECK(state->text_emit_capacity < KUI_TEXT_EMIT_SLOTS);

    /* A larger tree grows the tables with it, by no more than a few records per node. */
    frames(app, 499, 2);
    CHECK(state->node_count == 1000);
    size_t large = kui_app_footprint(state);
    fprintf(stderr, "1000 nodes: %zu bytes\n", large);
    CHECK(large > small);
    CHECK((large - small) / (1000 - 30) < 2 * (sizeof(KuiNodeRec) + sizeof(KuiNodeState)) + 1024);
    CHECK(box_blocks(state) == 2);

    /* Back to the small tree: the rows that left drop their transition state. */
    frames(app, 14, 2);
    CHECK(state->node_capacity >= 1000);
    frames(app, 14, 1);
    CHECK(state->node_count == 30);
    CHECK(box_blocks(state) == 2);

    size_t settled = kui_app_footprint(state);
    fprintf(stderr, "30 nodes after burst: %zu bytes\n", settled);
    CHECK(state->node_capacity == 64);
    CHECK(settled + 900 * sizeof(KuiNodeRec) < large);
    frames(app, 499, 2);
    CHECK(state->node_count == 1000);
    CHECK(strcmp(state->nodes[999].key, "footer") == 0);
    CHECK(box_blocks(state) == 2);

    /* The cache of shaped text lets go of text nobody draws, so it stays half empty and quick to search. */
    for (int i = 0; i < 600; i++) changing_text(app, i);
    fprintf(stderr, "after 7200 different texts: %d of %d cache slots used\n", state->text_emit_count, state->text_emit_capacity);
    CHECK(state->text_emit_count * 2 <= state->text_emit_capacity);
    CHECK(state->text_emit_capacity <= 2 * KUI_TEXT_EMIT_SLOTS);
    kui_app_destroy(app);
    if (failures == 0) printf("app footprint tests passed\n");
    return failures == 0 ? 0 : 1;
}
