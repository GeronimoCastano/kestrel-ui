#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* clip-path: inset() clips the element's own fill and overflowing children;
 * circle() stays a circle on a non-square box; neither changes layout. */

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode positioned(KuiApp app, KuiNode parent, const char *key, double x, double y,
                          double w, double h) {
    KuiNode node = kui_node(app, KUI_BOX, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    return node;
}

static void inset(KuiApp app, KuiNode node, double top, double right, double bottom, double left) {
    kui_node_f32(app, node, KUI_PROP_CLIP_INSET_TOP, top);
    kui_node_f32(app, node, KUI_PROP_CLIP_INSET_RIGHT, right);
    kui_node_f32(app, node, KUI_PROP_CLIP_INSET_BOTTOM, bottom);
    kui_node_f32(app, node, KUI_PROP_CLIP_INSET_LEFT, left);
}

static void circle(KuiApp app, KuiNode node, double cx, double cy, double radius) {
    kui_node_f32(app, node, KUI_PROP_CLIP_CIRCLE_X, cx);
    kui_node_f32(app, node, KUI_PROP_CLIP_CIRCLE_Y, cy);
    kui_node_f32(app, node, KUI_PROP_CLIP_CIRCLE_RADIUS, radius);
}

static bool read(SDL_Surface *surface, int x, int y, Uint8 rgb[3]) {
    Uint8 a = 0;
    if (!SDL_ReadSurfacePixel(surface, x, y, &rgb[0], &rgb[1], &rgb[2], &a)) {
        failures++;
        return false;
    }
    return true;
}

static bool near(Uint8 a, int b, int tolerance) {
    return abs((int)a - b) <= tolerance;
}

static void test_clip_path(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("clip path", 170, 140, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 170);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 140);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);

    /* A: inset clips the box's own fill. */
    KuiNode a = positioned(app, root, "a", 10, 10, 40, 40);
    kui_node_color(app, a, KUI_PROP_FILL, 0xFF0000FF);
    inset(app, a, 5, 10, 5, 10);

    /* B: inset clips an overflowing in-flow child. */
    KuiNode b = positioned(app, root, "b", 60, 10, 40, 40);
    kui_node_color(app, b, KUI_PROP_FILL, 0x0000FFFF);
    inset(app, b, 8, 8, 8, 8);
    KuiNode b_child = kui_node(app, KUI_BOX, b, "b-child");
    kui_node_f32(app, b_child, KUI_PROP_WIDTH, 60);
    kui_node_f32(app, b_child, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, b_child, KUI_PROP_FILL, 0x00FF00FF);

    /* C: a circle on a 60x40 box stays circular rather than becoming an
     * ellipse inscribed in the box. */
    KuiNode c = positioned(app, root, "c", 10, 60, 60, 40);
    kui_node_color(app, c, KUI_PROP_FILL, 0x2266FFFF);
    circle(app, c, 30, 20, 20);

    /* D: no clip-path leaves the box untouched. */
    KuiNode d = positioned(app, root, "d", 90, 60, 40, 40);
    kui_node_color(app, d, KUI_PROP_FILL, 0xFFFF00FF);
    kui_frame_end(app);

    /* Layout is unaffected by clip-path. */
    CHECK(fabs(kui_node_w(app, a) - 40.0) < 0.01);
    CHECK(fabs(kui_node_h(app, a) - 40.0) < 0.01);
    CHECK(fabs(kui_node_w(app, b) - 40.0) < 0.01);
    CHECK(fabs(kui_node_h(app, b) - 40.0) < 0.01);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-clip-path-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    Uint8 rgb[3];
    if (surface != NULL) {
        read(surface, 12, 12, rgb);
        CHECK(near(rgb[0], 0, 4) && near(rgb[1], 0, 4) && near(rgb[2], 0, 4));
        read(surface, 25, 25, rgb);
        CHECK(near(rgb[0], 255, 4) && near(rgb[1], 0, 4) && near(rgb[2], 0, 4));
        read(surface, 70, 20, rgb);
        CHECK(near(rgb[1], 255, 8) && near(rgb[0], 0, 8));
        read(surface, 93, 20, rgb);
        CHECK(near(rgb[0], 0, 8) && near(rgb[1], 0, 8) && near(rgb[2], 0, 8));
        read(surface, 40, 80, rgb);
        CHECK(near(rgb[2], 255, 8) && near(rgb[0], 30, 12));
        read(surface, 14, 64, rgb);
        CHECK(near(rgb[0], 0, 8) && near(rgb[1], 0, 8) && near(rgb[2], 0, 8));
        read(surface, 110, 80, rgb);
        CHECK(near(rgb[0], 255, 4) && near(rgb[1], 255, 4));
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
}

int main(void) {
    test_clip_path();
    return failures ? 1 : 0;
}
