#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static double cdf(double x) { return 0.5 * (1.0 + erf(x / sqrt(2.0))); }

static void test_scale(int scale) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", scale == 2 ? "2" : "1", 1);
    KuiApp app = kui_app_create("Gaussian shadow", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode box = kui_node(app, KUI_BOX, root, "shadow");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 40);
    kui_node_f32(app, box, KUI_PROP_TOP, 40);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 100);
    kui_node_color(app, box, KUI_PROP_SHADOW_COLOR, 0x000000FF);
    kui_node_f32(app, box, KUI_PROP_SHADOW_BLUR, 20);
    kui_frame_end(app);
    CHECK(kui_node_w(app, box) == 100); /* Backing pixels never mutate model bounds. */
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-shadow-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        CHECK(surface->w == 200 * scale && surface->h == 200 * scale);
        /* Closed-form convolution of a rectangle and sigma=blur/2 Gaussian.
         * This reference does not use the shader's quadrature approximation. */
        for (int x = 10; x <= 90; x += 10) {
            double px = x + 0.5 / scale, py = 90 + 0.5 / scale;
            double alpha = (cdf((px - 40) / 10) - cdf((px - 140) / 10)) *
                           (cdf((py - 40) / 10) - cdf((py - 140) / 10));
            int expected = (int)lround(255 * (1 - alpha));
            Uint8 r, g, b, a;
            CHECK(SDL_ReadSurfacePixel(surface, x * scale, 90 * scale, &r, &g, &b, &a));
            CHECK(abs(r - expected) <= 2 && abs(g - expected) <= 2 && abs(b - expected) <= 2);
            CHECK(a == 255);
        }
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

static void test_inset(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "2", 1);
    KuiApp app = kui_app_create("Inset shadow", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode box = kui_node(app, KUI_BOX, root, "inset");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 20);
    kui_node_f32(app, box, KUI_PROP_TOP, 20);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 60);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, box, KUI_PROP_FILL, 0xFFFFFFFF);
    kui_node_color(app, box, KUI_PROP_SHADOW_COLOR, 0x000000FF);
    kui_node_f32(app, box, KUI_PROP_SHADOW_BLUR, 8);
    kui_node_f32(app, box, KUI_PROP_SHADOW_INSET, 1);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-inset-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        Uint8 r, g, b, a;
        /* Chromium renders the inset shadow as a Gaussian with sigma = blur / 2, so a black 8 px
           blur is half strength on the box edge and fades inward. Chromium's pixels at 2x:
           R = 183 at CSS x 22.0 to 22.5 (2.25 px inside the left edge) and R = 172 at CSS x
           78.0 to 78.5 (1.75 px inside the right edge). */
        CHECK(SDL_ReadSurfacePixel(surface, 22 * 2, 50 * 2, &r, &g, &b, &a));
        CHECK(r >= 180 && r <= 186);
        CHECK(SDL_ReadSurfacePixel(surface, 50 * 2, 50 * 2, &r, &g, &b, &a));
        CHECK(r > 240);
        CHECK(SDL_ReadSurfacePixel(surface, 78 * 2, 50 * 2, &r, &g, &b, &a));
        CHECK(r >= 169 && r <= 175);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

/* An outer shadow never paints under its own box: a translucent panel over white shows white through
 * its fill alone, as CSS clips box-shadow out of the border box. */
static void test_translucent_box(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("Translucent shadow", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode box = kui_node(app, KUI_BOX, root, "panel");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 20);
    kui_node_f32(app, box, KUI_PROP_TOP, 20);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 60);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, box, KUI_PROP_FILL, 0x00000080);
    kui_node_color(app, box, KUI_PROP_SHADOW_COLOR, 0x000000FF);
    kui_node_f32(app, box, KUI_PROP_SHADOW_BLUR, 10);
    kui_node_f32(app, box, KUI_PROP_SHADOW_SPREAD, 5);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-translucent-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        Uint8 r, g, b, a;
        CHECK(SDL_ReadSurfacePixel(surface, 50, 50, &r, &g, &b, &a));
        CHECK(abs(r - 127) <= 3); /* white under half black, with no shadow beneath */
        CHECK(SDL_ReadSurfacePixel(surface, 18, 50, &r, &g, &b, &a));
        CHECK(r < 100); /* the shadow still paints outside */
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

int main(void) {
    test_translucent_box();
    test_scale(1);
    test_scale(2);
    test_inset();
    return failures ? 1 : 0;
}
