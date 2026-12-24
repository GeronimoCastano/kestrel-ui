/* Paint the batch-6 ports needed:
 *   - a box with thirty box-shadow layers paints every one (buttons-6 draws its "?" from 27);
 *   - a transparent border side paints nothing, so a CSS border triangle keeps its shape
 *     (tooltips-6's arrow);
 *   - KUI_PROP_PAINT_SHIFT_X moves a repeating paint, as an animated background-position does;
 *   - a press-only transition eases while pressed and snaps back on release, and a scope may name
 *     a node later in the tree (buttons-6's coin sits before its button);
 *   - a hover drop-shadow offset replaces the resting one while the scope is hovered. */
#include "kui/kui.h"
#include "../src/internal.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

#define SNAPSHOT_PATH "/tmp/kui-batch6-paint.png"

static int index_of_key(KuiApp app, const char *key) {
    return (int)(kui_node_find(app, key) & 0xffffffffLL) - 1;
}

static void size(KuiApp app, KuiNode node, double w, double h) {
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
}

static void place(KuiApp app, KuiNode node, double left, double top) {
    kui_node_f32(app, node, KUI_PROP_POSITION, 1.0);
    kui_node_f32(app, node, KUI_PROP_LEFT, left);
    kui_node_f32(app, node, KUI_PROP_TOP, top);
}

static KuiNode white_root(KuiApp app) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    size(app, root, 120.0, 120.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFFu);
    return root;
}

/* The red channel at (x, y) of the app's last frame, or -1. */
static int red_at(KuiApp app, int x, int y) {
    if (kui_snapshot(app, SNAPSHOT_PATH) != 1) return -1;
    SDL_Surface *surface = SDL_LoadPNG(SNAPSHOT_PATH);
    if (surface == NULL) return -1;
    Uint8 r = 0, g = 0, b = 0, a = 0;
    int red = SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a) ? r : -1;
    SDL_DestroySurface(surface);
    remove(SNAPSHOT_PATH);
    return red;
}

/* A 4x4 black box at (2, 2) with thirty hard shadow copies, layer k at (4k, 4k) more... each layer
 * k sits 3 * (k + 1) px to the right on the same row, as box-shadow copies do. */
static void shadows_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode dot = kui_node(app, KUI_BOX, root, "dot");
    size(app, dot, 3.0, 3.0);
    place(app, dot, 0.0, 10.0);
    kui_node_color(app, dot, KUI_PROP_FILL, 0x000000FFu);
    for (int k = 0; k < 30; k++) {
        if (k % 16 == 0) kui_node_f32(app, dot, KUI_PROP_SHADOW_LAYER_PAGE, (double)k);
        int slot = KUI_PROP_SHADOW_LAYER_BASE + 6 * (k % 16);
        kui_node_color(app, dot, slot, 0x000000FFu);
        kui_node_f32(app, dot, slot + 1, 3.0 * (k + 1));
        kui_node_f32(app, dot, slot + 2, 0.0);
    }
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

/* A 10x10 box with 5px borders, only the top one coloured: CSS draws a downward triangle. */
static void triangle_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode arrow = kui_node(app, KUI_BOX, root, "arrow");
    size(app, arrow, 10.0, 10.0);
    place(app, arrow, 20.0, 20.0);
    for (int side = 21; side <= 24; side++) kui_node_f32(app, arrow, side, 5.0); /* KUI_PROP_BORDER_SIDE_* */
    kui_node_color(app, arrow, KUI_PROP_BORDER_TOP_COLOR, 0x000000FFu);
    kui_node_color(app, arrow, KUI_PROP_BORDER_RIGHT_COLOR, 0xFFFFFF00u);
    kui_node_color(app, arrow, KUI_PROP_BORDER_BOTTOM_COLOR, 0xFFFFFF00u);
    kui_node_color(app, arrow, KUI_PROP_BORDER_LEFT_COLOR, 0xFFFFFF00u);
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

/* A 40x10 strip tiled with an 8px paint whose left half is black, shifted right by `shift`. */
static void paint_frame(KuiApp app, double shift) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode strip = kui_node(app, KUI_BOX, root, "strip");
    size(app, strip, 40.0, 10.0);
    place(app, strip, 0.0, 0.0);
    kui_node_paint(app, strip, "tile 8 8 1\nlayer linear 90 0 #000000ff 0.5 #000000ff 0.5 #ffffffff 1 #ffffffff");
    kui_node_f32(app, strip, KUI_PROP_PAINT_SHIFT_X, shift);
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

/* A 20x20 coin that fades out over 200ms while the "button" is pressed and snaps back after. The
 * coin comes first in the tree, as a z-index: -1 sibling would, so its scope names a later node. */
static void press_frame(KuiApp app, double dt, bool pressed) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode coin = kui_node(app, KUI_BOX, root, "coin");
    size(app, coin, 20.0, 20.0);
    place(app, coin, 70.0, 0.0);
    kui_node_color(app, coin, KUI_PROP_FILL, 0x000000FFu);
    kui_node_active_scope(app, coin, "button");
    kui_node_f32(app, coin, KUI_PROP_ACTIVE_OPACITY, 0.0);
    kui_node_f32(app, coin, KUI_PROP_TRANSITION_MS, 200.0);
    kui_node_f32(app, coin, KUI_PROP_TRANSITION_EASING, (double)KUI_EASE_LINEAR);
    kui_node_f32(app, coin, KUI_PROP_TRANSITION_OPACITY, 1.0);
    kui_node_f32(app, coin, KUI_PROP_TRANSITION_ON_PRESS, 1.0);
    KuiNode button = kui_node(app, KUI_BOX, root, "button");
    size(app, button, 60.0, 60.0);
    place(app, button, 0.0, 0.0);
    if (pressed) {
        kui_internal_app(app)->press_node = index_of_key(app, "button");
        kui_internal_app(app)->press_identity = kui_node_identity(kui_internal_app(app), kui_internal_app(app)->press_node);
    }
    kui_frame_end(app);
    kui_app_tick(app, dt);
}

/* A drop-shadow 4px right at rest and 1px right while the "area" is hovered. */
static void filter_frame(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode area = kui_node(app, KUI_BOX, root, "area");
    size(app, area, 30.0, 30.0);
    place(app, area, 0.0, 0.0);
    KuiNode shade = kui_node(app, KUI_BOX, area, "shade");
    size(app, shade, 10.0, 10.0);
    kui_node_color(app, shade, KUI_PROP_FILL, 0x000000FFu);
    kui_node_hover_scope(app, shade, "area");
    kui_node_color(app, shade, KUI_PROP_FILTER_SHADOW_COLOR, 0xFF0000FFu);
    kui_node_f32(app, shade, KUI_PROP_FILTER_SHADOW_X, 4.0);
    kui_node_f32(app, shade, KUI_PROP_HOVER_FILTER_SHADOW_X, 1.0);
    kui_frame_end(app);
    kui_app_tick(app, 16.0);
}

/* Translate before turning, then cancel both hover components on press. */
static void camera_frame(KuiApp app, bool pressed) {
    KuiAppRec *rec = kui_internal_app(app);
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    kui_node_f32(app, root, KUI_PROP_PERSPECTIVE, 200);
    KuiNode body = kui_node(app, KUI_BOX, root, "body");
    size(app, body, 50, 50);
    place(app, body, 35, 35);
    kui_node_msg(app, body, 1);
    kui_node_color(app, body, KUI_PROP_FILL, 0x000000FFu);
    kui_node_f32(app, body, KUI_PROP_PRESERVE_3D, 1);
    kui_node_f32(app, body, KUI_PROP_TRANSLATE_Z_FIRST, 1);
    kui_node_f32(app, body, KUI_PROP_TRANSLATE_Z, 40);
    kui_node_f32(app, body, KUI_PROP_HOVER_TRANSLATE_Z, 60);
    kui_node_f32(app, body, KUI_PROP_HOVER_ROTATE_X, 0.3);
    kui_node_f32(app, body, KUI_PROP_ACTIVE_ROTATE_X, 0);
    kui_node_f32(app, body, KUI_PROP_ACTIVE_TRANSLATE_Z, 10);
    kui_node_f32(app, body, KUI_PROP_HOVER_SKEW_X, 0.1);
    kui_node_f32(app, body, KUI_PROP_HOVER_TRANSLATE_X, 5);
    kui_node_f32(app, body, KUI_PROP_ACTIVE_TRANSLATE_X, 0);
    kui_node_f32(app, body, KUI_PROP_OUTLINE_WIDTH, 3);
    kui_node_color(app, body, KUI_PROP_FOCUS_VISIBLE_OUTLINE_COLOR, 0x3366FFFFu);
    KuiNode print = kui_node(app, KUI_BOX, body, "print");
    size(app, print, 40, 60);
    place(app, print, 5, 10);
    kui_node_color(app, print, KUI_PROP_FILL, 0xFF0000FFu);
    kui_node_f32(app, print, KUI_PROP_TRANSLATE_Z, -20);
    kui_node_f32(app, print, KUI_PROP_Z_INDEX, 5);
    rec->press_node = pressed ? index_of_key(app, "body") : -1;
    rec->press_identity = pressed ? kui_node_identity(rec, rec->press_node) : 0;
    kui_app_tick(app, 16);
    kui_frame_end(app);
}

static void test_camera(KuiApp app) {
    KuiAppRec *rec = kui_internal_app(app);
    rec->pointer_present = false;
    camera_frame(app, false);
    int body = index_of_key(app, "body");
    KuiTransform camera = rec->nodes[body].transform;
    CHECK(fabs(camera.a / (1 + camera.pw) - 1.25) < 1e-5);
    CHECK(red_at(app, 60, 60) == 0);
    CHECK(red_at(app, 60, 100) > 200);
    rec->pointer_present = true;
    rec->pointer_x = rec->pointer_y = 60;
    camera_frame(app, false);
    CHECK(fabs(rec->nodes[body].style.rotate_x - .3) < 1e-5);
    CHECK(rec->nodes[body].style.translate_z == 60);
    double x = 65, y = 60;
    kui_transform_point(rec->nodes[body].transform, &x, &y);
    CHECK(fabs(y - 60) < 0.01);
    camera_frame(app, true);
    CHECK(rec->nodes[body].style.rotate_x == 0 && rec->nodes[body].style.translate_z == 10);
    CHECK(rec->nodes[body].style.translate_x == 0);
    rec->pointer_present = false;
    camera_frame(app, false);
    CHECK(rec->nodes[body].style.rotate_x == 0 && rec->nodes[body].style.translate_z == 40);
    CHECK(rec->nodes[body].style.skew_x == 0);
}

static void test_crossing_planes(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    kui_node_f32(app, root, KUI_PROP_PRESERVE_3D, 1);
    KuiNode sheet = kui_node(app, KUI_BOX, root, "sheet");
    size(app, sheet, 80, 80);
    place(app, sheet, 20, 20);
    kui_node_f32(app, sheet, KUI_PROP_TRANSLATE_Z, 5);
    kui_node_color(app, sheet, KUI_PROP_FILL, 0x000000FFu);
    KuiNode flap = kui_node(app, KUI_BOX, root, "flap");
    size(app, flap, 80, 80);
    place(app, flap, 20, 20);
    kui_node_f32(app, flap, KUI_PROP_ROTATE_X, -0.5);
    kui_node_color(app, flap, KUI_PROP_FILL, 0xFF0000FFu);
    kui_app_tick(app, 16);
    kui_frame_end(app);
    CHECK(red_at(app, 60, 35) > 230);
    CHECK(red_at(app, 60, 65) < 20);
}

static void test_vertical(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode column = kui_node(app, KUI_TEXT, root, "kana");
    kui_node_text(app, column, "アイA");
    kui_node_f32(app, column, KUI_PROP_VERTICAL_LR, 1);
    kui_node_f32(app, column, KUI_PROP_FONT_SIZE, 12);
    kui_node_f32(app, column, KUI_PROP_LINE_HEIGHT, 14.0 / 12.0);
    kui_node_f32(app, column, KUI_PROP_LETTER_SPACING, 1);
    kui_frame_end(app);
    KuiAppRec *rec = kui_internal_app(app);
    KuiNodeRec *n = &rec->nodes[index_of_key(app, "kana")];
    double w = 0, h = 0;
    kui_text_measure_node_width(rec, n, 14, &w, &h);
    CHECK(fabs(w - 14) < 0.01 && h > 25);
    KuiQuad glyph[3] = {0};
    int count = kui_text_node_emit(rec, n, 0xFFFFFF80u, glyph, 3);
    CHECK(count == 3);
    CHECK(glyph[1].y > glyph[0].y + 8);
    CHECK(glyph[2].xform[1] == 1 && glyph[2].xform[2] == -1);
    KuiPaint *ink = kui_paint_register(rec, 82, "tile 14 1 0\nlayer linear 180 0 #ff0000ff 1 #0000ff80");
    kui_paint_vertical_glyphs(ink, glyph, count, n->y, h);
    CHECK(glyph[0].color[0] > glyph[1].color[0]);
    CHECK(glyph[0].color[3] <= 0.51 && glyph[0].color[3] > glyph[1].color[3]);
}

static void test_focus_and_order(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    KuiNode input = kui_node(app, KUI_INPUT, root, "field");
    size(app, input, 40, 30);
    kui_node_f32(app, input, KUI_PROP_FOCUS_WIDTH, 70);
    kui_node_f32(app, input, KUI_PROP_FOCUS_BORDER_WIDTH, 3.5);
    kui_focus(app, input);
    KuiNode local = kui_node(app, KUI_BOX, root, "local");
    size(app, local, 20, 20);
    place(app, local, 60, 60);
    kui_node_f32(app, local, KUI_PROP_ROTATE, 1.57079632679);
    kui_node_f32(app, local, KUI_PROP_TRANSLATE_X, 10);
    kui_node_f32(app, local, KUI_PROP_LOCAL_TRANSLATE_X, 1);
    kui_node_f32(app, local, KUI_PROP_SCALED_TRANSLATION, 1);
    kui_node_f32(app, local, KUI_PROP_SCALE, 2);
    kui_frame_end(app);
    KuiAppRec *rec = kui_internal_app(app);
    KuiNodeRec *n = &rec->nodes[index_of_key(app, "local")];
    CHECK(fabs(n->x - 60) < 0.01 && fabs(n->y - 80) < 0.01);
    n = &rec->nodes[index_of_key(app, "field")];
    CHECK(n->w == 70 && n->style.border[0] == 3.5);
}

/* A positional animation can coexist with hover scale. A CSS animation
 * on the transform property instead replaces the entire declaration. */
static void test_animation_scope(KuiApp app) {
    KuiAppRec *rec = kui_internal_app(app);
    rec->pointer_present = true;
    rec->pointer_x = rec->pointer_y = 15;
    double timing[] = {0, 1, 0, 0, 0}, values[] = {0, 10};
    for (int frame = 0; frame < 2; frame++) {
        kui_frame_begin(app);
        KuiNode root = white_root(app);
        KuiNode area = kui_node(app, KUI_BOX, root, "scope");
        size(app, area, 100, 100);
        for (int replace = 0; replace <= 1; replace++) {
            KuiNode n = kui_node(app, KUI_BOX, area, replace ? "whole" : "component");
            size(app, n, 20, 20);
            kui_node_hover_scope(app, n, "scope");
            kui_node_f32(app, n, KUI_PROP_HOVER_SCALE, 1.25);
            kui_node_f32(app, n, KUI_PROP_ANIMATION_REPLACES_TRANSFORM, replace);
            kui_node_keyframes_timed(app, n, KUI_PROP_TRANSLATE_Y, values, 2, 500, timing, 5);
        }
        kui_app_tick(app, 50);
        kui_frame_end(app);
    }
    CHECK(rec->nodes[index_of_key(app, "component")].style.visual_scale == 1.25);
    CHECK(rec->nodes[index_of_key(app, "whole")].style.translate_y > 0);
    CHECK(rec->nodes[index_of_key(app, "whole")].style.visual_scale == 1);
}

static void test_covered_edges(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FFu);
    KuiNode block = kui_node(app, KUI_BOX, root, "rounded");
    size(app, block, 40, 40);
    place(app, block, 10, 10);
    kui_node_color(app, block, KUI_PROP_FILL, 0xFFFFFFFFu);
    kui_node_color(app, block, KUI_PROP_BORDER_COLOR, 0x000000FFu);
    for (int i = 0; i < 4; i++) {
        kui_node_f32(app, block, KUI_PROP_BORDER_LEFT + i, 2);
        kui_node_f32(app, block, KUI_PROP_RADIUS_TL + i, 4);
    }
    KuiNode strip = kui_node(app, KUI_BOX, root, "white-tile");
    size(app, strip, 40, 10);
    place(app, strip, 10, 60);
    kui_node_color(app, strip, KUI_PROP_FILL, 0xFFFFFFFFu);
    kui_node_paint(app, strip, "tile 8 8 1\nlayer linear 90 0 #ffffffff 0.5 #ffffffff 0.5 #ffffff00 1 #ffffff00");
    kui_node_f32(app, strip, KUI_PROP_PAINT_SHIFT_X, 0.5);
    kui_frame_end(app);
    CHECK(red_at(app, 12, 10) < 5);
    CHECK(red_at(app, 20, 20) > 250);
    CHECK(red_at(app, 14, 64) > 250);
}

static void test_blend(KuiApp app) {
    setenv("KUI_COMPOSITING_SPACE", "display-p3", 1);
    kui_frame_begin(app);
    KuiNode root = white_root(app);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFF5F6DFFu);
    KuiNode film = kui_node(app, KUI_BOX, root, "film");
    size(app, film, 50, 50);
    kui_node_color(app, film, KUI_PROP_FILL, 0x007BFFFFu);
    kui_node_f32(app, film, KUI_PROP_OPACITY, 0.65);
    kui_frame_end(app);
    int red = red_at(app, 20, 20);
    CHECK(red >= 113 && red <= 121);
    unsetenv("KUI_COMPOSITING_SPACE");
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("batch6-paint", 120, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    KuiAppRec *rec = kui_internal_app(app);
    rec->pointer_present = false;

    shadows_frame(app);
    CHECK(rec->nodes[index_of_key(app, "dot")].style.shadow_count == 30);
    /* Layer 29 is a copy 90px right, at x 90 to 93. */
    CHECK(red_at(app, 91, 11) < 40);
    CHECK(red_at(app, 50, 30) > 200);

    triangle_frame(app);
    /* The box is 10px including its borders, so the top band's middle (25, 21) is ink while its
     * corners belong to the transparent sides, as does the bottom half. */
    CHECK(red_at(app, 25, 21) < 60);
    CHECK(red_at(app, 21, 23) > 200);
    CHECK(red_at(app, 25, 28) > 200);

    paint_frame(app, 0.0);
    CHECK(red_at(app, 1, 5) < 40);
    CHECK(red_at(app, 6, 5) > 200);
    paint_frame(app, 4.0);
    CHECK(red_at(app, 1, 5) > 200);
    CHECK(red_at(app, 6, 5) < 40);

    press_frame(app, 16.0, false);
    CHECK(kui_node_state(rec, index_of_key(app, "coin"))->opacity_value > 0.99);
    /* Pressed for four frames: the coin fades 0.08 a frame over its 200ms. */
    for (int f = 0; f < 4; f++) press_frame(app, 16.0, true);
    double mid = kui_node_state(rec, index_of_key(app, "coin"))->opacity_value;
    CHECK(mid > 0.6 && mid < 0.8);
    /* Released, as a mouse-up does: the base duration is zero, so the coin is back at once. */
    rec->press_node = -1;
    rec->press_identity = 0;
    press_frame(app, 16.0, false);
    CHECK(kui_node_state(rec, index_of_key(app, "coin"))->opacity_value > 0.99);

    filter_frame(app);
    CHECK(rec->nodes[index_of_key(app, "shade")].style.filter_shadow_x == 4.0);
    rec->pointer_present = true;
    rec->pointer_x = 20.0;
    rec->pointer_y = 20.0;
    filter_frame(app);
    filter_frame(app);
    CHECK(rec->nodes[index_of_key(app, "shade")].style.filter_shadow_x == 1.0);

    test_camera(app);
    test_crossing_planes(app);
    test_vertical(app);
    test_focus_and_order(app);
    test_animation_scope(app);
    test_covered_edges(app);
    test_blend(app);
    kui_app_destroy(app);
    if (failures) {
        fprintf(stderr, "%d batch-6 paint checks failed\n", failures);
        return 1;
    }
    puts("batch-6 paint tests passed");
    return 0;
}
