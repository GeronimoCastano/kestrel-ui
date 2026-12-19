#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("double outline", 200, 160, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0x0B1020FF);
    KuiNode box = kui_node(app, KUI_BOX, root, "box");
    kui_node_f32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 50);
    kui_node_f32(app, box, KUI_PROP_TOP, 50);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, box, KUI_PROP_FILL, 0x0F172AFF);
    kui_node_f32(app, box, KUI_PROP_OUTLINE_WIDTH, 9);
    kui_node_color(app, box, KUI_PROP_OUTLINE_COLOR, 0x38BDF8FF);
    kui_node_f32(app, box, KUI_PROP_OUTLINE_STYLE, 3);
    kui_frame_end(app);
    const char *path = "/tmp/kui-outline-double.png";
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        Uint8 r, g, b, a;
        SDL_ReadSurfacePixel(surface, 48, 80, &r, &g, &b, &a);
        CHECK(r > 40 && b > 200);
        SDL_ReadSurfacePixel(surface, 45, 80, &r, &g, &b, &a);
        CHECK(r < 40 && b < 80);
        SDL_ReadSurfacePixel(surface, 42, 80, &r, &g, &b, &a);
        CHECK(r > 40 && b > 200);
        SDL_ReadSurfacePixel(surface, 100, 48, &r, &g, &b, &a);
        CHECK(r > 40 && b > 200);
        SDL_ReadSurfacePixel(surface, 100, 45, &r, &g, &b, &a);
        CHECK(r < 40 && b < 80);
        SDL_ReadSurfacePixel(surface, 100, 42, &r, &g, &b, &a);
        CHECK(r > 40 && b > 200);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
    return failures ? 1 : 0;
}
