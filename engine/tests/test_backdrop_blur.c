/* Backdrop filters. A black-to-white edge seen through a blurred box must follow the Gaussian's
 * cumulative curve: at distance t from the edge the value is Phi(t / sigma). A small sigma runs at
 * full resolution; a large one runs through a downsampled target, and both must agree. The colour
 * matrix is checked on a red backdrop (grayscale) and a white one (invert). */
#include "../src/internal.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void expect_rgb(SDL_Surface *surface, int x, int y, int r, int g, int b, int tolerance) {
    Uint8 pr, pg, pb, pa;
    CHECK(SDL_ReadSurfacePixel(surface, x, y, &pr, &pg, &pb, &pa));
    int dr = abs((int)pr - r), dg = abs((int)pg - g), db = abs((int)pb - b);
    if (dr > tolerance || dg > tolerance || db > tolerance) {
        fprintf(stderr, "pixel (%d,%d) is %d,%d,%d, want %d,%d,%d +- %d\n", x, y, pr, pg, pb, r, g, b,
                tolerance);
        failures++;
    }
}

static SDL_Surface *snapshot(KuiApp app, const char *name) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-%s-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", name,
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    remove(path);
    return surface;
}

static KuiNode absolute_box(KuiApp app, KuiNode parent, const char *name, double left, double top, double width,
                            double height) {
    KuiNode box = kui_node(app, KUI_BOX, parent, name);
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, left);
    kui_node_f32(app, box, KUI_PROP_TOP, top);
    kui_node_f32(app, box, KUI_PROP_WIDTH, width);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, height);
    return box;
}

/* The left 150 px are black and the rest white. Two full-width boxes blur that edge, one at sigma 10
 * (full resolution) and one at sigma 40 (a factor-4 downsampled target). */
static void blur_scene(void) {
    KuiApp app = kui_app_create("Backdrop blur", 300, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode black = absolute_box(app, root, "black", 0, 0, 150, 200);
    kui_node_color(app, black, KUI_PROP_FILL, 0x000000FF);
    KuiNode narrow = absolute_box(app, root, "blur10", 0, 0, 300, 100);
    kui_node_f32(app, narrow, KUI_PROP_BACKDROP_BLUR, 10.0);
    KuiNode wide = absolute_box(app, root, "blur40", 0, 100, 300, 100);
    kui_node_f32(app, wide, KUI_PROP_BACKDROP_BLUR, 40.0);
    kui_frame_end(app);

    SDL_Surface *surface = snapshot(app, "backdrop-blur");
    if (surface) {
        /* Pixel centres sit at x + 0.5; Phi((x + 0.5 - 150) / sigma) gives the expected grey. */
        expect_rgb(surface, 160, 50, 218, 218, 218, 2);  /* Phi(1.05) at sigma 10 */
        expect_rgb(surface, 140, 50, 44, 44, 44, 2);     /* Phi(-0.95) at sigma 10 */
        expect_rgb(surface, 190, 150, 215, 215, 215, 3); /* Phi(1.01) at sigma 40, downsampled */
        expect_rgb(surface, 110, 150, 41, 41, 41, 3);    /* Phi(-0.99) at sigma 40 */
        expect_rgb(surface, 230, 150, 249, 249, 249, 3); /* Phi(2.01) at sigma 40 */
        expect_rgb(surface, 70, 150, 6, 6, 6, 3);        /* Phi(-1.99) at sigma 40 */
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
}

/* A red box on the left has grayscale(1) behind it: its luminance 0.2126 * 255 is about 54. A white
 * box on the right has invert(1) behind it: white becomes black. Both matrices come from the
 * twelve prop ids, row-major 3x3 then the offset. */
static void colour_scene(void) {
    KuiApp app = kui_app_create("Backdrop colour", 300, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode red = absolute_box(app, root, "red", 0, 0, 150, 100);
    kui_node_color(app, red, KUI_PROP_FILL, 0xFF0000FF);
    KuiNode gray = absolute_box(app, root, "grayscale", 0, 0, 150, 100);
    const double luminance[12] = {0.2126, 0.7152, 0.0722, 0.2126, 0.7152, 0.0722,
                                  0.2126, 0.7152, 0.0722, 0.0, 0.0, 0.0};
    for (int i = 0; i < 12; i++) {
        kui_node_f32(app, gray, KUI_PROP_BACKDROP_MATRIX_BASE + i, luminance[i]);
    }
    KuiNode invert = absolute_box(app, root, "invert", 150, 100, 150, 100);
    const double negate[12] = {-1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, -1.0, 1.0, 1.0, 1.0};
    for (int i = 0; i < 12; i++) {
        kui_node_f32(app, invert, KUI_PROP_BACKDROP_MATRIX_BASE + i, negate[i]);
    }
    kui_frame_end(app);

    SDL_Surface *surface = snapshot(app, "backdrop-colour");
    if (surface) {
        expect_rgb(surface, 75, 50, 54, 54, 54, 3);    /* grayscale of pure red */
        expect_rgb(surface, 225, 150, 0, 0, 0, 2);     /* invert of white */
        expect_rgb(surface, 225, 50, 255, 255, 255, 2); /* outside the inverted box: white stays */
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
}

static void target_lifetime(void) {
    KuiApp app = kui_app_create("Target reuse", 300, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    KuiAppRec *state = kui_internal_app(app);
    if (!state->gpu) { kui_app_destroy(app); return; }
    for (int cycle = 0; cycle < 2; cycle++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
        KuiNode black = absolute_box(app, root, "black", 0, 0, 150, 200);
        kui_node_color(app, black, KUI_PROP_FILL, 0x000000FF);
        KuiNode wide = absolute_box(app, root, "wide", 0, 0, 300, 200);
        kui_node_f32(app, wide, KUI_PROP_BACKDROP_BLUR, 40);
        kui_frame_end(app);
        CHECK(state->backdrop_scene != NULL);
        CHECK(!state->backdrop_levels[0][0] && !state->backdrop_levels[0][1]);
        CHECK(state->backdrop_levels[2][0] && state->backdrop_levels[2][1]);
        SDL_Surface *surface = snapshot(app, "wide-only");
        if (surface) {
            expect_rgb(surface, 190, 100, 215, 215, 215, 3);
            SDL_DestroySurface(surface);
        }

        kui_frame_begin(app);
        root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode group = absolute_box(app, root, "group", 0, 0, 300, 200);
        kui_node_f32(app, group, KUI_PROP_FILTER_BLUR, 2);
        for (int i = 0; i < 1100; i++) {
            KuiNode box = absolute_box(app, group, "", i % 200, i / 200, 1, 1);
            kui_node_color(app, box, KUI_PROP_FILL, 0xFF0000FF);
        }
        kui_frame_end(app);
        CHECK(state->filter_textures[0][0] != NULL);
        CHECK(state->quad_capacity > 1024 && state->instance_capacity > 1024);
        for (int frame = 0; frame < 10; frame++) {
            kui_frame_begin(app);
            root = kui_node(app, KUI_COLUMN, 0, "root");
            kui_node_color(app, root, KUI_PROP_FILL, 0xFF0000FF);
            kui_frame_end(app);
        }
        CHECK(!state->backdrop_scene);
        CHECK(!state->backdrop_levels[2][0] && !state->backdrop_levels[2][1]);
        CHECK(!state->filter_textures[0][0]);
        CHECK(state->quad_capacity == 1024 && state->instance_capacity == 1024);
    }
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    target_lifetime();
    blur_scene();
    colour_scene();
    if (failures) {
        fprintf(stderr, "%d backdrop checks failed\n", failures);
        return 1;
    }
    printf("backdrop blur: ok\n");
    return 0;
}
