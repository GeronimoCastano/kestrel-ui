#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* overflow clip with border-radius cuts children along the rounded padding
 * box, nested clips with different radii compose, and the clipping node's
 * own shadow stays outside its clip. */

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode positioned(KuiApp app, KuiNode parent, const char *key, double x, double y, double w, double h) {
    KuiNode node = kui_node(app, KUI_BOX, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    return node;
}

static void rounded(KuiApp app, KuiNode node, double radius) {
    for (int prop = KUI_PROP_RADIUS_TL; prop <= KUI_PROP_RADIUS_BR; prop++) kui_node_f32(app, node, prop, radius);
    kui_node_flag(app, node, KUI_FLAG_CLIP, true);
}

static void read(SDL_Surface *surface, int scale, double x, double y, Uint8 rgb[3]) {
    Uint8 a = 0;
    if (!SDL_ReadSurfacePixel(surface, (int)(x * scale), (int)(y * scale), &rgb[0], &rgb[1], &rgb[2], &a)) {
        rgb[0] = rgb[1] = rgb[2] = 0;
        failures++;
    }
}

static void test_scale(int scale) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", scale == 2 ? "2" : "1", 1);
    KuiApp app = kui_app_create("rounded clip", 180, 160, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 180);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 160);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);
    /* A: a 40px child inside a 12px-radius parent. */
    KuiNode a = positioned(app, root, "a", 20, 20, 40, 40);
    rounded(app, a, 12);
    kui_node_color(app, positioned(app, a, "a-child", 0, 0, 40, 40), KUI_PROP_FILL, 0x0000FFFF);
    /* B: a 4px-radius clip inside a 24px-radius clip. */
    KuiNode b = positioned(app, root, "b", 80, 20, 60, 60);
    rounded(app, b, 24);
    KuiNode inner = positioned(app, b, "b-inner", 0, 30, 60, 30);
    rounded(app, inner, 4);
    kui_node_color(app, positioned(app, inner, "b-child", 0, 0, 60, 30), KUI_PROP_FILL, 0xFF0000FF);
    /* D: the clipping node's own shadow spreads past its clip. */
    KuiNode d = positioned(app, root, "d", 20, 100, 40, 40);
    rounded(app, d, 8);
    kui_node_color(app, d, KUI_PROP_FILL, 0x0000FFFF);
    kui_node_color(app, d, KUI_PROP_SHADOW_COLOR, 0x00FF00FF);
    kui_node_f32(app, d, KUI_PROP_SHADOW_SPREAD, 6);
    /* E: an absolute child whose containing block is the viewport escapes an
     * overflow clip on a non-positioned DOM ancestor. */
    KuiNode e = kui_node(app, KUI_BOX, root, "e");
    kui_node_f32(app, e, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, e, KUI_PROP_HEIGHT, 20);
    kui_node_f32(app, e, KUI_PROP_MARGIN_LEFT, 120);
    kui_node_f32(app, e, KUI_PROP_MARGIN_TOP, 20);
    rounded(app, e, 4);
    kui_node_color(app, e, KUI_PROP_FILL, 0x1E293BFF);
    KuiNode pin = kui_node(app, KUI_BOX, e, "pin");
    kui_node_i32(app, pin, KUI_PROP_POSITION, 1);
    kui_node_f32(app, pin, KUI_PROP_RIGHT, 2);
    kui_node_f32(app, pin, KUI_PROP_BOTTOM, 2);
    kui_node_f32(app, pin, KUI_PROP_WIDTH, 8);
    kui_node_f32(app, pin, KUI_PROP_HEIGHT, 6);
    kui_node_color(app, pin, KUI_PROP_FILL, 0x38BDF8FF);
    /* F: CSS scales a 9px radius down to 7px on a 14x14 box. */
    KuiNode f = positioned(app, root, "f", 140, 100, 14, 14);
    rounded(app, f, 9);
    kui_node_color(app, f, KUI_PROP_FILL, 0xFF0000FF);
    /* G: a bordered image paints under its border. */
    char image_path[1024];
    snprintf(image_path, sizeof(image_path), "%s/kui-image-border-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    SDL_Surface *green = SDL_CreateSurface(40, 30, SDL_PIXELFORMAT_RGBA8888);
    CHECK(green != NULL);
    if (green) {
        SDL_FillSurfaceRect(green, NULL, SDL_MapRGB(SDL_GetPixelFormatDetails(green->format),
                                                   SDL_GetSurfacePalette(green), 0, 255, 0));
        CHECK(SDL_SavePNG(green, image_path));
        SDL_DestroySurface(green);
    }
    KuiNode img = kui_node(app, KUI_IMAGE, root, "img");
    kui_node_i32(app, img, KUI_PROP_POSITION, 1);
    kui_node_f32(app, img, KUI_PROP_LEFT, 100);
    kui_node_f32(app, img, KUI_PROP_TOP, 110);
    kui_node_f32(app, img, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, img, KUI_PROP_HEIGHT, 30);
    kui_node_image(app, img, image_path, 2);
    for (int side = KUI_PROP_BORDER_LEFT; side <= KUI_PROP_BORDER_BOTTOM; side++)
        kui_node_f32(app, img, side, 4.0);
    kui_node_color(app, img, KUI_PROP_BORDER_COLOR, 0xFF0000FF);
    rounded(app, img, 8);
    /* H: TL+BL radii exceed the 10px height; CSS scales both from 10px to 5px. */
    KuiNode h = positioned(app, root, "h", 20, 60, 10, 10);
    kui_node_f32(app, h, KUI_PROP_RADIUS_TL, 10);
    kui_node_f32(app, h, KUI_PROP_RADIUS_BL, 10);
    kui_node_color(app, h, KUI_PROP_FILL, 0xFF0000FF);
    kui_frame_end(app);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-rounded-clip-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        double half = 0.5 / scale; /* centre of the device pixel at (x, y) */
        Uint8 p[3];
        read(surface, scale, 21 + half, 21 + half, p); /* outside the 12px arc */
        CHECK(p[2] < 8);
        read(surface, scale, 40, 20 + half, p); /* straight top edge: full */
        CHECK(p[2] > 250);
        read(surface, scale, 20 + half, 40, p);
        CHECK(p[2] > 250);
        /* Near the arc, coverage follows the distance from the device pixel
         * centre to the 12px circle around (32, 32), in device pixels. */
        for (int i = 0; i < 6 * scale; i++) {
            double x = 22.0 + (double)i / scale + half, y = 23.0 + half;
            double outside = (sqrt((32 - x) * (32 - x) + (32 - y) * (32 - y)) - 12.0) * scale;
            double cover = outside > 0.5 ? 0.0 : outside < -0.5 ? 1.0 : 0.5 - outside;
            read(surface, scale, x, y, p);
            CHECK(abs((int)p[2] - (int)lround(255.0 * cover)) <= 12);
        }
        read(surface, scale, 81 + half, 78 + half, p); /* cut by the outer 24px corner */
        CHECK(p[0] < 8);
        read(surface, scale, 80 + half, 50 + half, p); /* cut by the inner 4px corner */
        CHECK(p[0] < 60);
        read(surface, scale, 110, 65, p);
        CHECK(p[0] > 250);
        read(surface, scale, 63, 120, p); /* own shadow outside the clip */
        CHECK(p[1] > 200);
        read(surface, scale, 171, 153, p); /* viewport-anchored pin escapes e's clip */
        CHECK(p[2] > 200 && p[1] > 140);
        read(surface, scale, 141.5, 101.5, p); /* outside the CSS-clamped 7px corner */
        CHECK(p[0] < 8);
        read(surface, scale, 101.5, 125, p); /* image border, not the green image */
        CHECK(p[0] > 240 && p[1] < 20);
        read(surface, scale, 120, 125, p); /* image interior */
        CHECK(p[1] > 200);
        read(surface, scale, 22.5, 62.5, p); /* inside the scaled 5px TL corner */
        CHECK(p[0] > 200);
        SDL_DestroySurface(surface);
    }
    remove(path);
    remove(image_path);
    kui_app_destroy(app);
}

int main(void) {
    test_scale(1);
    test_scale(2);
    return failures ? 1 : 0;
}
