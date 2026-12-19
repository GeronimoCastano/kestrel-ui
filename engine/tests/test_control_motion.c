/* What a control looks like between two states: a wheel notch that glides, a trackpad that follows the
 * fingers, borders and fills that fade on their own curves, and what reduced motion leaves of it. Also
 * the inset and placeholder of a text field, and glyphs drawn without font smoothing. */
#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define STEP 10.0

static KuiNode column(KuiApp app, KuiNode parent, const char *key, double w, double h) {
    KuiNode node = kui_node(app, KUI_COLUMN, parent, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    kui_node_f32(app, node, KUI_PROP_FLEX_SHRINK, 0);
    return node;
}

/* ---- scrolling ---- */

/* How far the scroll container around a node has moved it. */
static double scrolled(KuiApp app, const char *key) {
    KuiAppRec *rec = kui_internal_app(app);
    for (int i = 0; i < rec->node_count; i++)
        if (strcmp(rec->nodes[i].key, key) == 0) return rec->nodes[i].ancestor_scroll_y;
    return NAN;
}

static double scroll_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = column(app, 0, "root", 200, 200);
    KuiNode list = kui_node(app, KUI_SCROLL, root, "list");
    kui_node_f32(app, list, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, list, KUI_PROP_HEIGHT, 100);
    column(app, list, "content", 100, 1000);
    kui_frame_end(app);
    return scrolled(app, "content");
}

/* Plays one scroll event and records the offset of each frame, 10 ms apart, from the frame that takes it. */
static void play_scroll(const char *event, bool reduced, double *offsets, int count) {
    char path[] = "/tmp/kui-control-motion-XXXXXX";
    int fd = mkstemp(path);
    FILE *script = fd >= 0 ? fdopen(fd, "w") : NULL;
    CHECK(script != NULL);
    if (script == NULL) return;
    fprintf(script, "%s\n", event);
    fclose(script);
    setenv("KUI_SCRIPT", path, 1);
    KuiApp app = kui_app_create("scroll", 200, 200, 0);
    unsetenv("KUI_SCRIPT");
    CHECK(app != 0);
    kui_app_set_reduced_motion(app, reduced);
    double before = scroll_frame(app);
    CHECK(before == 0.0);
    int taken = 0;
    for (int i = 0; i < 20 && !taken; i++) {
        while (kui_event_poll(app, 0.0)) taken |= kui_event_is(app, KUI_EVENT_SCROLL);
        if (!taken) scroll_frame(app);
    }
    CHECK(taken);
    for (int i = 0; i < count; i++) {
        if (i > 0) kui_app_tick(app, STEP);
        offsets[i] = scroll_frame(app);
    }
    CHECK(!kui_app_animating(app));
    kui_app_destroy(app);
    remove(path);
}

static void test_scrolling(void) {
    double at[40];
    /* Three notches: 120 px over 200 ms, eased at both ends, never backwards, and then still. */
    play_scroll("{\"type\":\"scroll\",\"x\":50,\"y\":50,\"dy\":-3,\"px\":0,\"py\":-120,\"precise\":0}", false, at, 40);
    CHECK(at[0] < 1.0);
    CHECK(at[1] > 0.0 && at[1] < 12.0);
    CHECK(at[10] > 40.0 && at[10] < 100.0);
    CHECK(at[19] < 120.0);
    for (int i = 1; i < 40; i++) {
        CHECK(at[i] >= at[i - 1]);
        CHECK(at[i] - at[i - 1] < 20.0);
    }
    CHECK(fabs(at[21] - 120.0) < 0.01 && at[39] == at[21]);
    /* Reduced motion goes straight there. */
    play_scroll("{\"type\":\"scroll\",\"x\":50,\"y\":50,\"dy\":-3,\"px\":0,\"py\":-120,\"precise\":0}", true, at, 3);
    CHECK(fabs(at[0] - 120.0) < 0.01);
    /* Ten trackpad pixels arrive as exactly one tick, and still move ten pixels, at once. */
    play_scroll("{\"type\":\"scroll\",\"x\":50,\"y\":50,\"dy\":-1,\"px\":0,\"py\":-10,\"precise\":1}", false, at, 3);
    CHECK(fabs(at[0] - 10.0) < 0.01 && at[2] == at[0]);
}

/* More scroll containers on screen than the store starts with: each one keeps its own offset. */
static void test_many_containers(KuiApp app) {
    enum { COUNT = 150 };
    for (int frame = 0; frame < 3; frame++) {
        kui_frame_begin(app);
        KuiNode root = column(app, 0, "root", 200, 20.0 * COUNT);
        for (int i = 0; i < COUNT; i++) {
            char key[32];
            snprintf(key, sizeof(key), "list-%d", i);
            KuiNode list = kui_node(app, KUI_SCROLL, root, key);
            kui_node_f32(app, list, KUI_PROP_WIDTH, 100);
            kui_node_f32(app, list, KUI_PROP_HEIGHT, 20);
            kui_node_f32(app, list, KUI_PROP_FLEX_SHRINK, 0);
            kui_node_f32(app, list, KUI_PROP_SCROLL_Y, 1 + i % 50);
            snprintf(key, sizeof(key), "content-%d", i);
            column(app, list, key, 100, 200);
        }
        kui_frame_end(app);
    }
    KuiAppRec *rec = kui_internal_app(app);
    CHECK(rec->scroll_store_capacity >= COUNT);
    for (int i = 0; i < COUNT; i++) {
        char key[32];
        snprintf(key, sizeof(key), "content-%d", i);
        CHECK(scrolled(app, key) == 1 + i % 50);
    }
}

/* ---- transitions ---- */

static KuiNode box_frame(KuiApp app, bool on, bool fill_curve) {
    kui_frame_begin(app);
    KuiNode root = column(app, 0, "root", 200, 200);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);
    KuiNode box = column(app, root, fill_curve ? "curved" : "box", 100, 40);
    kui_node_color(app, box, KUI_PROP_FILL, on ? 0xFF0000FF : 0x000000FF);
    for (int side = 0; side < 4; side++) kui_node_f32(app, box, KUI_PROP_BORDER_LEFT + side, 2);
    kui_node_color(app, box, KUI_PROP_BORDER_COLOR, on ? 0xFF0000FF : 0x000000FF);
    kui_node_f32(app, box, KUI_PROP_TRANSLATE_X, on ? 50 : 0);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_MS, 100);
    kui_node_f32(app, box, KUI_PROP_TRANSITION_EASING, KUI_EASE_LINEAR);
    if (fill_curve) {
        /* Nothing until late in the transition. */
        kui_node_f32(app, box, KUI_PROP_TRANSITION_FILL_BEZIER_X1, 1);
        kui_node_f32(app, box, KUI_PROP_TRANSITION_FILL_BEZIER_Y1, 0);
        kui_node_f32(app, box, KUI_PROP_TRANSITION_FILL_BEZIER_X2, 1);
        kui_node_f32(app, box, KUI_PROP_TRANSITION_FILL_BEZIER_Y2, 0);
    }
    kui_frame_end(app);
    return box;
}

static float border_red(KuiApp app) {
    KuiAppRec *rec = kui_internal_app(app);
    for (int i = 0; i < rec->quad_count; i++)
        if (rec->quads[i].border[0] > 0.0f) return rec->quads[i].color[0];
    return -1.0f;
}

static float fill_red(KuiApp app) {
    KuiAppRec *rec = kui_internal_app(app);
    for (int i = 0; i < rec->quad_count; i++)
        if (rec->quads[i].border[0] <= 0.0f && fabs(rec->quads[i].w - 100) < 4.1 && rec->quads[i].kind == 0)
            return rec->quads[i].color[0];
    return -1.0f;
}

static void test_transitions(KuiApp app) {
    /* A border fades with the fill it surrounds. */
    box_frame(app, false, false);
    CHECK(border_red(app) < 0.01f);
    box_frame(app, true, false);
    CHECK(border_red(app) < 0.01f);
    kui_app_tick(app, 50);
    box_frame(app, true, false);
    CHECK(border_red(app) > 0.4f && border_red(app) < 0.6f);
    CHECK(kui_app_animating(app));
    kui_app_tick(app, 60);
    box_frame(app, true, false);
    CHECK(border_red(app) > 0.99f);
    CHECK(!kui_app_animating(app));

    /* A fill with a curve of its own leaves the other properties on theirs. The box takes the place of
     * the red one, and starts with its own black border. */
    box_frame(app, false, true);
    CHECK(border_red(app) < 0.01f);
    box_frame(app, true, true);
    kui_app_tick(app, 50);
    box_frame(app, true, true);
    CHECK(border_red(app) > 0.4f && border_red(app) < 0.6f);
    CHECK(fill_red(app) >= 0.0f && fill_red(app) < 0.25f);
    double half = kui_node_x(app, kui_node_find(app, "curved"));
    CHECK(half > 20.0 && half < 30.0);
    kui_app_tick(app, 60);
    box_frame(app, true, true);
    CHECK(fill_red(app) > 0.99f);

    /* Reduced motion: the box is there at once, and its colour still fades. */
    kui_app_set_reduced_motion(app, true);
    box_frame(app, false, false);
    kui_app_tick(app, 200);
    box_frame(app, false, false);
    box_frame(app, true, false);
    kui_app_tick(app, 50);
    box_frame(app, true, false);
    CHECK(fabs(kui_node_x(app, kui_node_find(app, "box")) - 50.0) < 0.01);
    CHECK(border_red(app) > 0.4f && border_red(app) < 0.6f);
    kui_app_set_reduced_motion(app, false);
}

/* ---- text ---- */

static void field_frame(KuiApp app, double padding, double border, double opacity, uint32_t placeholder) {
    kui_frame_begin(app);
    KuiNode root = column(app, 0, "root", 200, 200);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);
    KuiNode field = kui_node(app, KUI_INPUT, root, "field");
    kui_node_f32(app, field, KUI_PROP_WIDTH, 150);
    kui_node_f32(app, field, KUI_PROP_HEIGHT, 40);
    kui_node_f32(app, field, KUI_PROP_FONT_SIZE, 16);
    kui_node_color(app, field, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF);
    kui_node_f32(app, field, KUI_PROP_OPACITY, opacity);
    if (placeholder != 0) kui_node_color(app, field, KUI_PROP_PLACEHOLDER_COLOR, placeholder);
    if (padding >= 0.0) {
        kui_node_f32(app, field, KUI_PROP_PADDING_LEFT, padding);
        kui_node_f32(app, field, KUI_PROP_PADDING_RIGHT, padding);
    }
    for (int side = 0; side < 4; side++) kui_node_f32(app, field, KUI_PROP_BORDER_LEFT + side, border);
    kui_node_flag(app, field, KUI_FLAG_PLACEHOLDER, true);
    kui_node_hint(app, field, "HHH");
    kui_frame_end(app);
}

/* The first glyph of the placeholder: where its left edge is, and how bright it is. */
static double first_glyph(KuiApp app, float *brightness) {
    KuiAppRec *rec = kui_internal_app(app);
    for (int i = 0; i < rec->quad_count; i++) {
        if (rec->quads[i].u1 <= rec->quads[i].u0 || rec->quads[i].h >= 40) continue;
        if (brightness != NULL) *brightness = rec->quads[i].color[0] * rec->quads[i].color[3];
        return rec->quads[i].x;
    }
    return -1.0;
}

static void test_fields(KuiApp app) {
    float full = 0, faded = 0, named = 0, dimmed = 0;
    field_frame(app, -1, 0, 1, 0);
    double bare = first_glyph(app, &faded);
    CHECK(bare >= 10.0 && bare < 13.0);
    /* The text starts inside the border and the padding. */
    field_frame(app, 14, 0, 1, 0);
    double padded = first_glyph(app, NULL);
    CHECK(fabs(padded - bare - 4.0) < 0.6);
    field_frame(app, 14, 3, 1, 0);
    CHECK(fabs(first_glyph(app, NULL) - padded - 3.0) < 0.6);
    /* A placeholder is fainter than the text, unless it names a colour, and it dims with the field. */
    field_frame(app, 14, 0, 1, 0xFFFFFFFF);
    first_glyph(app, &full);
    CHECK(full > 0.99f && faded > 0.5f && faded < 0.7f);
    field_frame(app, 14, 0, 1, 0x808080FF);
    first_glyph(app, &named);
    field_frame(app, 14, 0, 0.5, 0x808080FF);
    first_glyph(app, &dimmed);
    CHECK(dimmed > 0.0f && dimmed < named * 0.7f);
}

static void test_font_smoothing(KuiApp app) {
    KuiAppRec *rec = kui_internal_app(app);
    for (int plain = 0; plain < 2; plain++) {
        kui_app_set_font_smoothing(app, !plain);
        field_frame(app, 14, 0, 1, 0xFFFFFFFF);
        CHECK(first_glyph(app, NULL) > 0.0);
        bool found = false;
        for (int i = 0; i < rec->glyph_count; i++) found |= rec->glyphs[i].used && rec->glyphs[i].light_level == 5;
        CHECK(found == (plain == 1));
    }
    kui_app_set_font_smoothing(app, true);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    unsetenv("KUI_REDUCED_MOTION");
    unsetenv("KUI_FRAME_MS");
    test_scrolling();
    KuiApp app = kui_app_create("control motion", 200, 200, 0);
    if (app == 0) return 1;
    test_many_containers(app);
    test_transitions(app);
    test_font_smoothing(app);
    test_fields(app);
    kui_app_destroy(app);
    if (failures == 0) puts("control motion passed");
    return failures != 0;
}
