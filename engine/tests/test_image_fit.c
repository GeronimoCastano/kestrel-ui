#include "../src/internal.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void expect_pixel(SDL_Surface *surface, int x, int y, int r0, int g0, int b0) {
    Uint8 r, g, b, a;
    SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
    if (abs((int)r - r0) > 28 || abs((int)g - g0) > 28 || abs((int)b - b0) > 28) {
        fprintf(stderr, "pixel (%d,%d)=%d,%d,%d expected %d,%d,%d\n", x, y, r, g, b, r0, g0, b0);
        failures++;
    }
}

/* A long page of pictures holds the ones near the screen. Those scrolled past go when the engine
 * trims, and the ones being drawn never do. */
static void check_far_images(void) {
    KuiApp app = kui_app_create("far images", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    KuiAppRec *rec = kui_internal_app(app);
    const char *snapshot = "/tmp/kui-far-images.png";
    const double offsets[] = {0.0, 2900.0};
    for (int frame = 0; frame < 2; frame++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode list = kui_node(app, KUI_SCROLL, root, "list");
        kui_node_f32(app, list, KUI_PROP_WIDTH, 200);
        kui_node_f32(app, list, KUI_PROP_HEIGHT, 200);
        kui_node_f32(app, list, KUI_PROP_SCROLL_Y, offsets[frame]);
        KuiNode content = kui_node(app, KUI_COLUMN, list, "content");
        kui_node_f32(app, content, KUI_PROP_HEIGHT, 3100);
        kui_node_f32(app, content, KUI_PROP_FLEX_SHRINK, 0);
        const char *files[] = {KUI_SOURCE_DIR "/assets/images/checker.png", KUI_SOURCE_DIR "/tests/designs/css-images/pic.svg"};
        for (int i = 0; i < 2; i++) {
            KuiNode picture = kui_node(app, KUI_IMAGE, content, i == 0 ? "near" : "far");
            kui_node_image(app, picture, files[i], 1);
            kui_node_f32(app, picture, KUI_PROP_POSITION, 1);
            kui_node_f32(app, picture, KUI_PROP_TOP, i * 3000.0);
            kui_node_f32(app, picture, KUI_PROP_WIDTH, 64);
            kui_node_f32(app, picture, KUI_PROP_HEIGHT, 64);
        }
        kui_frame_end(app);
        CHECK(kui_snapshot(app, snapshot));
        /* First only the one at the top, then that one still cached beside the one at the end. */
        CHECK(rec->image_count == frame + 1);
    }
    /* The engine trims while the frame it drew is still the current one; here that frame has ended. */
    rec->frame--;
    kui_image_trim(rec, 0);
    CHECK(rec->image_count == 1);
    /* One large SVG exceeds the budget on its own. It must survive its
     * visible frame and the second after it, so a picture that comes back is not drawn again. Then it
     * is evicted even if no later frame loads anything. */
    int width = 0, height = 0;
    rec->frame++;
    kui_frame_begin(app);
    kui_node(app, KUI_COLUMN, 0, "root");
    CHECK(kui_image_get(rec, NULL, KUI_SOURCE_DIR "/assets/icons/archive.svg",
                        1600, 1600, true, false, &(bool){false}, &width, &height) != NULL);
    kui_frame_end(app);
    CHECK(rec->image_count == 2);
    CHECK(rec->image_budget_pending);
    for (int frame = 0; frame < 62; frame++) {
        kui_frame_begin(app);
        kui_node(app, KUI_COLUMN, 0, "root");
        kui_frame_end(app);
        if (frame == 0) CHECK(rec->image_count == 2);
    }
    CHECK(rec->image_count <= 1);
    CHECK(!rec->image_budget_pending);
    remove(snapshot);
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("image fit", 200, 340, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    double table[768];
    for (int i = 0; i < 768; i++) table[i] = i / 256 * 32;
    CHECK(kui_image_lookup_source(app, 1, KUI_SOURCE_DIR "/assets/images/checker.png"));
    CHECK(!kui_image_lookup(app, 1, table, 767));
    CHECK(kui_image_lookup(app, 1, table, 768));
    CHECK(kui_image_bin(app, "lut:1", 1, 0) == 128 * 128);
    CHECK(kui_image_bin(app, "lut:1", 2, 32) == 128 * 128);
    CHECK(kui_image_bin(app, "lut:1", 3, 64) == 128 * 128);
    CHECK(kui_image_bin(app, "lut:1", 0, (183 * 32 + 19 * 64) >> 8) == 128 * 128);
    table[0] = 256;
    CHECK(!kui_image_lookup(app, 1, table, 768));
    CHECK(!kui_image_lookup_source(app, 1, "no-such-source.png"));
    CHECK(kui_image_bin(app, "lut:1", 1, 0) == 128 * 128);
    for (int i = 0; i < 256; i++) table[i] = 255;
    CHECK(kui_image_lookup(app, 1, table, 768));
    CHECK(kui_image_bin(app, "lut:1", 1, 255) == 128 * 128);
    kui_image_lookup_release(app, "lut:1");
    CHECK(kui_image_bin(app, "lut:1", 1, 255) == 0);
    char path[1024];
    snprintf(path, sizeof(path), "%s/tests/designs/css-images/pic.svg", KUI_SOURCE_DIR);
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0x0B1020FF);
    KuiNode none = kui_node(app, KUI_IMAGE, root, "none");
    kui_node_image(app, none, path, 3);
    kui_node_f32(app, none, KUI_PROP_POSITION, 1);
    kui_node_f32(app, none, KUI_PROP_LEFT, 40);
    kui_node_f32(app, none, KUI_PROP_TOP, 40);
    kui_node_f32(app, none, KUI_PROP_WIDTH, 120);
    kui_node_f32(app, none, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, none, KUI_PROP_FILL, 0xE2E8F0FF);
    kui_node_f32(app, none, KUI_PROP_RADIUS_TL, 8);
    kui_node_f32(app, none, KUI_PROP_RADIUS_TR, 8);
    kui_node_f32(app, none, KUI_PROP_RADIUS_BL, 8);
    kui_node_f32(app, none, KUI_PROP_RADIUS_BR, 8);
    KuiNode scale = kui_node(app, KUI_IMAGE, root, "scale");
    kui_node_image(app, scale, path, 4);
    kui_node_f32(app, scale, KUI_PROP_POSITION, 1);
    kui_node_f32(app, scale, KUI_PROP_LEFT, 40);
    kui_node_f32(app, scale, KUI_PROP_TOP, 140);
    kui_node_f32(app, scale, KUI_PROP_WIDTH, 120);
    kui_node_f32(app, scale, KUI_PROP_HEIGHT, 120);
    kui_node_color(app, scale, KUI_PROP_FILL, 0xE2E8F0FF);
    kui_frame_end(app);
    const char *snapshot = "/tmp/kui-image-fit.png";
    CHECK(kui_snapshot(app, snapshot));
    SDL_Surface *surface = SDL_LoadPNG(snapshot);
    CHECK(surface != NULL);
    if (surface) {
        expect_pixel(surface, 100, 50, 239, 68, 68);
        expect_pixel(surface, 100, 95, 59, 130, 246);
        expect_pixel(surface, 45, 50, 226, 232, 240);
        expect_pixel(surface, 100, 115, 11, 16, 32);
        expect_pixel(surface, 100, 190, 239, 68, 68);
        expect_pixel(surface, 100, 230, 59, 130, 246);
        expect_pixel(surface, 45, 190, 226, 232, 240);
        SDL_DestroySurface(surface);
    }
    remove(snapshot);
    kui_app_destroy(app);
    check_far_images();
    return failures ? 1 : 0;
}
