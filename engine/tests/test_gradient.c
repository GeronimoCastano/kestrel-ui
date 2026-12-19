#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode gradient(KuiApp app, KuiNode root, const char *key, double width, double height,
                        uint32_t a, uint32_t b, uint32_t fill, double angle) {
    KuiNode node = kui_node(app, KUI_BOX, root, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, width);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, height);
    kui_node_color(app, node, KUI_PROP_FILL, fill);
    kui_node_color(app, node, KUI_PROP_GRADIENT_A, a);
    kui_node_color(app, node, KUI_PROP_GRADIENT_B, b);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_MODE, 1);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_ANGLE, angle);
    return node;
}

static void pixel(SDL_Surface *surface, int x, int y, int red, int green, int blue) {
    Uint8 r, g, b, a;
    CHECK(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
    CHECK(abs((int)r - red) <= 3 && abs((int)g - green) <= 3 && abs((int)b - blue) <= 3);
    CHECK(a == 255);
}

static void transparent_radial(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "radial-root");
    KuiNode node = kui_node(app, KUI_BOX, root, "radial-alpha");
    kui_node_f32(app, node, KUI_PROP_WIDTH, 48.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 32.0);
    kui_node_color(app, node, KUI_PROP_FILL, 0x0EA5E9FFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_A, 0xFBBF24FFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_B, 0x00000000u);
    kui_node_color(app, node, KUI_PROP_GRADIENT_C, 0xFBBF24FFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_D, 0x00000000u);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_MODE, 2.0);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_C_POS, 0.18);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_D_POS, 0.19);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_CENTER_X, 0.3);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_CENTER_Y, 0.3);
    kui_frame_end(app);
    CHECK(kui_snapshot(app, "/tmp/kui-radial-alpha.png") == 1);
    SDL_Surface *surface = SDL_LoadPNG("/tmp/kui-radial-alpha.png");
    CHECK(surface != NULL);
    if (surface != NULL) {
        Uint8 r = 0, g = 0, b = 0, a = 0;
        CHECK(SDL_ReadSurfacePixel(surface, 14, 10, &r, &g, &b, &a));
        CHECK(abs((int)r - 251) <= 5 && abs((int)g - 191) <= 5 && abs((int)b - 36) <= 5);
        CHECK(SDL_ReadSurfacePixel(surface, 46, 16, &r, &g, &b, &a));
        CHECK(abs((int)r - 14) <= 5 && abs((int)g - 165) <= 5 && abs((int)b - 233) <= 5);
        SDL_DestroySurface(surface);
    }
    remove("/tmp/kui-radial-alpha.png");
}

static void pixel_near(SDL_Surface *surface, int x, int y, int red, int green, int blue, int tolerance) {
    Uint8 r, g, b, a;
    CHECK(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
    CHECK(abs((int)r - red) <= tolerance && abs((int)g - green) <= tolerance && abs((int)b - blue) <= tolerance);
}

/* A repeating radial ellipse with a 0.25 period: the colour depends on the ellipse fraction
 * modulo 0.25, so the same ellipse angle repeats four times across the box. */
static void ellipse_repeat(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "ellipse-root");
    KuiNode node = kui_node(app, KUI_BOX, root, "ellipse-repeat");
    kui_node_f32(app, node, KUI_PROP_WIDTH, 80.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 40.0);
    kui_node_color(app, node, KUI_PROP_FILL, 0x000000FFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_A, 0xFF0000FFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_C, 0xFF0000FFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_D, 0x0000FFFFu);
    kui_node_color(app, node, KUI_PROP_GRADIENT_B, 0x0000FFFFu);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_C_POS, 0.5);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_D_POS, 0.5);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_MODE, 2.0);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_RADIAL_ELLIPSE, 1.0);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_CENTER_X, 0.5);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_CENTER_Y, 0.5);
    kui_node_f32(app, node, KUI_PROP_GRADIENT_REPEAT, 0.25);
    kui_frame_end(app);
    CHECK(kui_snapshot(app, "/tmp/kui-ellipse-repeat.png") == 1);
    SDL_Surface *surface = SDL_LoadPNG("/tmp/kui-ellipse-repeat.png");
    CHECK(surface != NULL);
    if (surface != NULL) {
        /* Fractions 0.22 and 0.89 of the period are blue; 0.26 and 0.68 land in the red half. */
        pixel(surface, 52, 20, 0, 0, 255);
        pixel(surface, 43, 20, 255, 0, 0);
        pixel(surface, 30, 20, 0, 0, 255);
        SDL_DestroySurface(surface);
    }
    remove("/tmp/kui-ellipse-repeat.png");
}

/* A mask ramps the box's alpha from 0 at 20% to 1 at 50% and back to 0 at 80% across. The
 * snapshot is composited over the clear colour (about 15, 18, 26), so red is alpha*255 + (1-alpha)*15. */
static void mask_ramp(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "mask-root");
    KuiNode node = kui_node(app, KUI_BOX, root, "mask-ramp");
    kui_node_f32(app, node, KUI_PROP_WIDTH, 100.0);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, 20.0);
    kui_node_color(app, node, KUI_PROP_FILL, 0xFF0000FFu);
    kui_node_f32(app, node, KUI_PROP_MASK_MODE, 1.0);
    kui_node_f32(app, node, KUI_PROP_MASK_ANGLE, 90.0);
    kui_node_f32(app, node, KUI_PROP_MASK_START, 0.2);
    kui_node_f32(app, node, KUI_PROP_MASK_PEAK, 0.5);
    kui_node_f32(app, node, KUI_PROP_MASK_END, 0.8);
    kui_frame_end(app);
    CHECK(kui_snapshot(app, "/tmp/kui-mask-ramp.png") == 1);
    SDL_Surface *surface = SDL_LoadPNG("/tmp/kui-mask-ramp.png");
    CHECK(surface != NULL);
    if (surface != NULL) {
        pixel_near(surface, 10, 10, 15, 18, 26, 6);
        pixel_near(surface, 35, 10, 139, 9, 13, 6);
        pixel_near(surface, 50, 10, 251, 0, 0, 6);
        pixel_near(surface, 65, 10, 131, 9, 13, 6);
        pixel_near(surface, 90, 10, 15, 18, 26, 6);
        SDL_DestroySurface(surface);
    }
    remove("/tmp/kui-mask-ramp.png");
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("gradient pixels", 400, 220, KUI_APP_HEADLESS);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    gradient(app, root, "diagonal", 300, 100, 0xFF0000FF, 0x0000FFFF, 0, 135);
    gradient(app, root, "transparent-start", 100, 40, 0xFF000000, 0x0000FFFF, 0x00FF00FF, 90);
    gradient(app, root, "transparent-end", 100, 40, 0xFF0000FF, 0x0000FF00, 0xFFFFFFFF, 90);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-gradient-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path) == 1);
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        pixel(surface, 250, 25, 79, 0, 176);
        pixel(surface, 50, 120, 0, 126, 129);
        pixel(surface, 50, 160, 255, 129, 129);
        SDL_DestroySurface(surface);
    }
    remove(path);
    transparent_radial(app);
    ellipse_repeat(app);
    mask_ramp(app);
    kui_app_destroy(app);
    if (!failures) puts("gradient GPU pixel tests passed");
    return failures ? 1 : 0;
}
