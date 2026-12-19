/* Filter effects. A blurred edge must follow the Gaussian's cumulative curve, as backdrop blur does: at
 * distance t from the edge the coverage is Phi(t / sigma). A drop shadow is a copy of the node's
 * coverage shifted by its offset and drawn under the node in the shadow colour; the blur length is its
 * standard deviation. A node without a filter must stay sharp, and a blurred parent must blur what its child blurred.
 * Pixels are read before the app is destroyed, as the other snapshot tests do. */
#include "kui/kui.h"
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

/* A 300 by 200 white root. The caller adds nodes under *root, then calls finish_scene and destroys the app. */
static KuiApp begin_scene(const char *title, KuiNode *root) {
    KuiApp app = kui_app_create(title, 300, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 0;
    kui_frame_begin(app);
    *root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, *root, KUI_PROP_FILL, 0xFFFFFFFF);
    return app;
}

static SDL_Surface *finish_scene(KuiApp app, const char *name) {
    if (!app) return NULL;
    kui_frame_end(app);
    return snapshot(app, name);
}

/* A black box covers x from 100 to 200 and is blurred with sigma 10. Away from the frame's top and bottom,
 * the grey at x is 255 * (1 - Phi((x + 0.5 - 100) / 10)). A black box with no filter, from x = 10 to 30,
 * must stay sharp: white at x = 9 and black at x = 10. */
static void blur_scene(void) {
    KuiNode root;
    KuiApp app = begin_scene("Filter blur", &root);
    KuiNode blurred = absolute_box(app, root, "blurred", 100, 0, 100, 200);
    kui_node_color(app, blurred, KUI_PROP_FILL, 0x000000FF);
    kui_node_f32(app, blurred, KUI_PROP_FILTER_BLUR, 10.0);
    KuiNode sharp = absolute_box(app, root, "sharp", 10, 0, 20, 200);
    kui_node_color(app, sharp, KUI_PROP_FILL, 0x000000FF);
    SDL_Surface *surface = finish_scene(app, "filter-blur");
    if (surface) {
        expect_rgb(surface, 80, 100, 249, 249, 249, 3);  /* Phi(-1.95) */
        expect_rgb(surface, 90, 100, 211, 211, 211, 3);  /* Phi(-0.95) */
        expect_rgb(surface, 100, 100, 122, 122, 122, 3); /* Phi(0.05) */
        expect_rgb(surface, 110, 100, 37, 37, 37, 3);    /* Phi(1.05) */
        expect_rgb(surface, 120, 100, 5, 5, 5, 3);       /* Phi(2.05) */
        expect_rgb(surface, 9, 100, 255, 255, 255, 1);   /* the unfiltered box starts at x = 10 */
        expect_rgb(surface, 10, 100, 0, 0, 0, 1);
        SDL_DestroySurface(surface);
    }
    if (app) kui_app_destroy(app);
}

/* A 60 by 60 red box at (50, 50) casts a hard black shadow offset by (20, 10), so the shadow covers
 * x from 70 to 130 and y from 60 to 120. The box is drawn over its shadow. */
static void shadow_scene(void) {
    KuiNode root;
    KuiApp app = begin_scene("Filter shadow", &root);
    KuiNode box = absolute_box(app, root, "shadowed", 50, 50, 60, 60);
    kui_node_color(app, box, KUI_PROP_FILL, 0xFF0000FF);
    kui_node_f32(app, box, KUI_PROP_FILTER_SHADOW_X, 20.0);
    kui_node_f32(app, box, KUI_PROP_FILTER_SHADOW_Y, 10.0);
    kui_node_color(app, box, KUI_PROP_FILTER_SHADOW_COLOR, 0x000000FF);
    SDL_Surface *surface = finish_scene(app, "filter-shadow");
    if (surface) {
        expect_rgb(surface, 60, 55, 255, 0, 0, 1);         /* the box */
        expect_rgb(surface, 100, 115, 0, 0, 0, 1);         /* shadow below the box */
        expect_rgb(surface, 125, 100, 0, 0, 0, 1);         /* shadow right of the box */
        expect_rgb(surface, 45, 100, 255, 255, 255, 1);    /* outside both */
        expect_rgb(surface, 250, 150, 255, 255, 255, 1);
        SDL_DestroySurface(surface);
    }
    if (app) kui_app_destroy(app);
}

/* The same box with a drop-shadow standard deviation of 10. Its right edge at x = 130 has
 * coverage Phi((130 - (x + 0.5)) / 10) times the vertical coverage Phi(2) - Phi(-4). */
static void shadow_blur_scene(void) {
    KuiNode root;
    KuiApp app = begin_scene("Filter shadow blur", &root);
    KuiNode box = absolute_box(app, root, "shadowed", 50, 50, 60, 60);
    kui_node_color(app, box, KUI_PROP_FILL, 0xFF0000FF);
    kui_node_f32(app, box, KUI_PROP_FILTER_SHADOW_X, 20.0);
    kui_node_f32(app, box, KUI_PROP_FILTER_SHADOW_Y, 10.0);
    kui_node_f32(app, box, KUI_PROP_FILTER_SHADOW_BLUR, 10.0);
    kui_node_color(app, box, KUI_PROP_FILTER_SHADOW_COLOR, 0x000000FF);
    SDL_Surface *surface = finish_scene(app, "filter-shadow-blur");
    if (surface) {
        expect_rgb(surface, 130, 100, 135, 135, 135, 4); /* Phi(-0.05) */
        expect_rgb(surface, 125, 100, 87, 87, 87, 4);    /* Phi(0.45) */
        expect_rgb(surface, 200, 100, 255, 255, 255, 2); /* far past the shadow */
        SDL_DestroySurface(surface);
    }
    if (app) kui_app_destroy(app);
}

/* A blurred parent with sigma 10 holds a blurred black child whose edge sits at x = 100. The child's
 * blur and the parent's blur add in variance, so the total sigma is sqrt(200), about 14.1. */
static void nested_scene(void) {
    KuiNode root;
    KuiApp app = begin_scene("Filter nested", &root);
    KuiNode outer = absolute_box(app, root, "outer", 0, 0, 300, 200);
    kui_node_f32(app, outer, KUI_PROP_FILTER_BLUR, 10.0);
    KuiNode inner = absolute_box(app, outer, "inner", 100, 0, 100, 200);
    kui_node_color(app, inner, KUI_PROP_FILL, 0x000000FF);
    kui_node_f32(app, inner, KUI_PROP_FILTER_BLUR, 10.0);
    SDL_Surface *surface = finish_scene(app, "filter-nested");
    if (surface) {
        expect_rgb(surface, 100, 100, 124, 124, 124, 6); /* Phi(0.035) at sigma 14.1 */
        expect_rgb(surface, 60, 100, 254, 254, 254, 6);  /* Phi(-2.79) at sigma 14.1 */
        expect_rgb(surface, 150, 100, 0, 0, 0, 6);       /* deep inside the child */
        SDL_DestroySurface(surface);
    }
    if (app) kui_app_destroy(app);
}

/* A fading group crosses a blue sibling. Its opaque green child covers the red
 * group before compositing, so no red should leak into the centre. */
static void opacity_group_scene(void) {
    KuiNode root;
    KuiApp app = begin_scene("Group opacity", &root);
    KuiNode blue = absolute_box(app, root, "blue", 0, 0, 100, 100);
    kui_node_color(app, blue, KUI_PROP_FILL, 0x0000ffff);
    KuiNode group = absolute_box(app, root, "group", 0, 0, 100, 100);
    kui_node_color(app, group, KUI_PROP_FILL, 0xff0000ff);
    kui_node_f32(app, group, KUI_PROP_OPACITY, .5);
    KuiNode child = absolute_box(app, group, "child", 20, 20, 60, 60);
    kui_node_color(app, child, KUI_PROP_FILL, 0x00ff00ff);
    SDL_Surface *surface = finish_scene(app, "group-opacity");
    if (surface) {
        expect_rgb(surface, 50, 50, 0, 128, 128, 2);
        expect_rgb(surface, 10, 10, 128, 0, 128, 2);
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
}

/* A half-transparent red box with a red shadow 10px to its right sits over a blue sibling, not its
 * white parent. Fill and shadow compose once over the blue: purple in both, never pink.
 * Below, a 50% radius makes an 80x40 ellipse, and its shadow, moved 120px right, is the same
 * ellipse: (150, 125) lies inside a 20px-radius pill but outside the ellipse. */
static void translucent_shadow_scene(void) {
    KuiNode root;
    KuiApp app = begin_scene("Translucent shadow", &root);
    KuiNode blue = absolute_box(app, root, "blue", 0, 0, 200, 100);
    kui_node_color(app, blue, KUI_PROP_FILL, 0x0000ffff);
    KuiNode box = absolute_box(app, root, "box", 20, 20, 100, 40);
    kui_node_color(app, box, KUI_PROP_FILL, 0xff0000ff);
    kui_node_color(app, box, KUI_PROP_SHADOW_COLOR, 0xff0000ff);
    kui_node_f32(app, box, KUI_PROP_SHADOW_X, 10);
    kui_node_f32(app, box, KUI_PROP_OPACITY, .5);
    KuiNode oval = absolute_box(app, root, "oval", 20, 120, 80, 40);
    kui_node_color(app, oval, KUI_PROP_FILL, 0x00ff00ff);
    kui_node_color(app, oval, KUI_PROP_SHADOW_COLOR, 0x000000ff);
    kui_node_f32(app, oval, KUI_PROP_SHADOW_X, 120);
    kui_node_f32(app, oval, KUI_PROP_RADIUS_PERCENT_X, .5);
    kui_node_f32(app, oval, KUI_PROP_RADIUS_PERCENT_Y, .5);
    SDL_Surface *surface = finish_scene(app, "translucent-shadow");
    if (surface) {
        expect_rgb(surface, 60, 40, 128, 0, 128, 2);
        expect_rgb(surface, 125, 40, 128, 0, 128, 2);
        expect_rgb(surface, 150, 125, 255, 255, 255, 2);
        expect_rgb(surface, 190, 125, 0, 0, 0, 2);
        expect_rgb(surface, 180, 140, 0, 0, 0, 2);
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    translucent_shadow_scene();
    setenv("KUI_SCALE", "1", 1);
    opacity_group_scene();
    blur_scene();
    shadow_scene();
    shadow_blur_scene();
    nested_scene();
    if (failures) {
        fprintf(stderr, "%d filter checks failed\n", failures);
        return 1;
    }
    printf("filter: ok\n");
    return 0;
}
