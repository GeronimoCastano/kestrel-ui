/* CSS matrix() and perspective: the layout composes a node's projective transform with its parent's,
 * the GPU shader maps the quad through it, and hit testing inverts it. The affine and perspective
 * cases are checked against the expected geometry of the pixels and of the hit tests. */
#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiNode positioned(KuiApp app, int kind, KuiNode parent, const char *key,
                          int x, int y, int width, int height) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, width);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, height);
    return node;
}

static unsigned int pixel(SDL_Surface *surface, int x, int y) {
    Uint8 r = 0, g = 0, b = 0, a = 0;
    CHECK(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
    return (unsigned int)r << 24 | (unsigned int)g << 16 | (unsigned int)b << 8 | a;
}

int main(void) {
    KuiApp app = kui_app_create("matrix transform", 240, 160, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 240);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 160);

    /* skewX(tan 0.5) about the top-left corner: matrix(1, 0, 0.5, 1, 0, 0). The box's local
     * (x, y) lands at x + 0.5 * (y - 20) for origin (20, 20). */
    KuiNode skew = positioned(app, KUI_BUTTON, root, "skew", 20, 20, 60, 40);
    kui_node_color(app, skew, KUI_PROP_FILL, 0xDC265AFFu);
    kui_node_f32(app, skew, KUI_PROP_TRANSFORM_ORIGIN_X_PX, 0.0);
    kui_node_f32(app, skew, KUI_PROP_TRANSFORM_ORIGIN_Y_PX, 0.0);
    kui_node_f32(app, skew, KUI_PROP_TRANSFORM_MATRIX_A, 1.0);
    kui_node_f32(app, skew, KUI_PROP_TRANSFORM_MATRIX_D, 1.0);
    kui_node_f32(app, skew, KUI_PROP_TRANSFORM_MATRIX_C, 0.5);

    /* A perspective row about the top-left corner of a 60x40 box at (120, 20). The divisor is
     * w = 1 + 0.002 * (y - 20), so the right edge is at x = 120 + 60 / w: about 180 at the top and
     * about 176.6 at y = 50. */
    KuiNode tilt = positioned(app, KUI_BUTTON, root, "tilt", 120, 20, 60, 40);
    kui_node_color(app, tilt, KUI_PROP_FILL, 0x28C56CFFu);
    kui_node_f32(app, tilt, KUI_PROP_TRANSFORM_ORIGIN_X_PX, 0.0);
    kui_node_f32(app, tilt, KUI_PROP_TRANSFORM_ORIGIN_Y_PX, 0.0);
    kui_node_f32(app, tilt, KUI_PROP_TRANSFORM_MATRIX_A, 1.0);
    kui_node_f32(app, tilt, KUI_PROP_TRANSFORM_MATRIX_D, 1.0);
    kui_node_f32(app, tilt, KUI_PROP_TRANSFORM_MATRIX_PY, 0.002);
    KuiNode collapsed = positioned(app, KUI_BOX, root, "collapsed", 30, 95, 50, 40);
    kui_node_f32(app, collapsed, KUI_PROP_SCALE, 0.0);
    kui_node_color(app, collapsed, KUI_PROP_FILL, 0xAABBCCFFu);
    KuiNode inner = positioned(app, KUI_BUTTON, collapsed, "inner", 0, 0, 20, 20);
    kui_node_color(app, inner, KUI_PROP_FILL, 0x224466FFu);
    kui_frame_end(app);
    CHECK(kui_hit_test_node(app, 40, 105) != inner);

    /* Points inside and outside the skewed parallelogram. At y = 55 its left edge is at x = 37.5. */
    CHECK(kui_hit_test_node(app, 50, 55) == skew);
    CHECK(kui_hit_test_node(app, 25, 55) != skew);
    CHECK(kui_hit_test_node(app, 40, 22) == skew);
    CHECK(kui_hit_test_node(app, 18, 22) != skew);

    /* The perspective box: its right edge is at about x = 176.6 at y = 50 and 179.8 at y = 22. */
    CHECK(kui_hit_test_node(app, 150, 50) == tilt);
    CHECK(kui_hit_test_node(app, 178, 50) != tilt);
    CHECK(kui_hit_test_node(app, 175, 50) == tilt);
    CHECK(kui_hit_test_node(app, 178, 22) == tilt);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-matrix-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface != NULL) {
        CHECK(pixel(surface, 40, 105) != 0x224466FFu);
        CHECK(pixel(surface, 60, 120) != 0xAABBCCFFu);
        CHECK(pixel(surface, 50, 55) == 0xDC265AFFu);
        CHECK(pixel(surface, 25, 55) != 0xDC265AFFu);
        CHECK(pixel(surface, 40, 22) == 0xDC265AFFu);
        CHECK(pixel(surface, 18, 22) != 0xDC265AFFu);
        CHECK(pixel(surface, 150, 50) == 0x28C56CFFu);
        CHECK(pixel(surface, 178, 50) != 0x28C56CFFu);
        CHECK(pixel(surface, 175, 50) == 0x28C56CFFu);
        CHECK(pixel(surface, 178, 22) == 0x28C56CFFu);
        SDL_DestroySurface(surface);
    }
    remove(path);

    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d matrix-transform checks failed\n", failures);
        return 1;
    }
    printf("matrix transform: ok\n");
    return 0;
}
