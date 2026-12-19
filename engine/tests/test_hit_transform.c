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
    KuiApp app = kui_app_create("hit transform", 480, 320, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 480);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 320);
    KuiNode parent = positioned(app, KUI_BOX, root, "scaled", 100, 100, 200, 100);
    kui_node_f32(app, parent, KUI_PROP_SCALE, 2.0);
    KuiNode child = positioned(app, KUI_BUTTON, parent, "child", 0, 0, 50, 50);
    kui_node_color(app, child, KUI_PROP_FILL, 0xDC265AFFu);
    KuiNode rotated = positioned(app, KUI_BOX, root, "rotated", 100, 220, 100, 60);
    kui_node_f32(app, rotated, KUI_PROP_ROTATE, 1.5707963267948966);
    KuiNode marker = positioned(app, KUI_BUTTON, rotated, "marker", 0, 0, 40, 20);
    kui_node_color(app, marker, KUI_PROP_FILL, 0x28C56CFFu);
    KuiNode field = positioned(app, KUI_INPUT, rotated, "field", 55, 20, 50, 32);
    kui_node_text(app, field, "abcd");
    KuiNode cornered = positioned(app, KUI_BOX, root, "cornered", 300, 20, 100, 60);
    kui_node_f32(app, cornered, KUI_PROP_ROTATE, 1.5707963267948966);
    kui_node_f32(app, cornered, KUI_PROP_TRANSFORM_ORIGIN_X, 0.0);
    kui_node_f32(app, cornered, KUI_PROP_TRANSFORM_ORIGIN_Y, 0.0);
    KuiNode corner_marker = positioned(app, KUI_BUTTON, cornered, "corner-marker", 0, 0, 20, 10);
    kui_node_color(app, corner_marker, KUI_PROP_FILL, 0x3B82F6FFu);
    KuiNode pixeled = positioned(app, KUI_BOX, root, "pixeled", 400, 220, 60, 40);
    kui_node_f32(app, pixeled, KUI_PROP_ROTATE, 1.5707963267948966);
    kui_node_f32(app, pixeled, KUI_PROP_TRANSFORM_ORIGIN_X_PX, 10.0);
    kui_node_f32(app, pixeled, KUI_PROP_TRANSFORM_ORIGIN_Y_PX, 5.0);
    KuiNode pixel_marker = positioned(app, KUI_BUTTON, pixeled, "pixel-marker", 0, 0, 10, 5);
    kui_node_color(app, pixel_marker, KUI_PROP_FILL, 0x10B981FFu);
    kui_frame_end(app);

    /* The scaled child paints from (0,50) to (100,150); its layout frame is
       (100,100)-(150,150). A visual point wins; a layout-only point does not. */
    CHECK(kui_hit_test_node(app, 25, 75) == child);
    CHECK(kui_hit_test_node(app, 140, 125) != child);

    /* The rotated marker is tall in visual space: its parent is 100x60 at
       (100,220), rotated about (150,250), so the marker's visual box spans
       x=160..180, y=200..260. */
    CHECK(kui_hit_test_node(app, 170, 230) == marker);
    CHECK(kui_hit_test_node(app, 105, 225) != marker);
    /* Rotation around the top-left corner puts the marker at x=280..300,
       y=20..40 instead of the center-origin visual box. */
    CHECK(kui_hit_test_node(app, 295, 25) == corner_marker);
    CHECK(kui_hit_test_node(app, 310, 30) != corner_marker);
    CHECK(kui_hit_test_node(app, 412, 220) == pixel_marker);
    CHECK(kui_hit_test_node(app, 400, 220) != pixel_marker);
    double cx = kui_text_caret_x(app, field, 2), cy = kui_text_caret_y(app, field, 2);
    CHECK(kui_text_caret_y(app, field, 3) > cy);
    CHECK(kui_text_index_at(app, field, cx - 3.0, cy) == 2);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-transform-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface != NULL) {
        CHECK(pixel(surface, 25, 75) == 0xDC265AFFu);
        CHECK(pixel(surface, 140, 125) != 0xDC265AFFu);
        CHECK(pixel(surface, 170, 230) == 0x28C56CFFu);
        CHECK(pixel(surface, 105, 225) != 0x28C56CFFu);
        CHECK(pixel(surface, 295, 25) == 0x3B82F6FFu);
        CHECK(pixel(surface, 310, 30) != 0x3B82F6FFu);
        CHECK(pixel(surface, 412, 220) == 0x10B981FFu);
        CHECK(pixel(surface, 400, 220) != 0x10B981FFu);
        SDL_DestroySurface(surface);
    }
    remove(path);

    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d hit-transform checks failed\n", failures);
        return 1;
    }
    printf("hit transform: ok\n");
    return 0;
}
