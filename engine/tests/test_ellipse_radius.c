#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("ellipse radius", 160, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0x0B1020FF);
    KuiNode box = kui_node(app, KUI_BOX, root, "ellipse");
    kui_node_f32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 20);
    kui_node_f32(app, box, KUI_PROP_TOP, 20);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, box, KUI_PROP_FILL, 0x22C55EFF);
    kui_node_f32(app, box, KUI_PROP_RADIUS_PERCENT_X, 0.5);
    kui_node_f32(app, box, KUI_PROP_RADIUS_PERCENT_Y, 0.5);
    kui_frame_end(app);
    CHECK(kui_snapshot(app, "/tmp/kui-ellipse-radius.png"));
    SDL_Surface *surface = SDL_LoadPNG("/tmp/kui-ellipse-radius.png");
    CHECK(surface != NULL);
    if (surface) {
        Uint8 r, g, b, a;
        SDL_ReadSurfacePixel(surface, 21, 21, &r, &g, &b, &a);
        CHECK(g < 120);
        SDL_ReadSurfacePixel(surface, 70, 50, &r, &g, &b, &a);
        CHECK(g > 150);
        SDL_ReadSurfacePixel(surface, 22, 50, &r, &g, &b, &a);
        CHECK(g > 120);
        SDL_ReadSurfacePixel(surface, 118, 50, &r, &g, &b, &a);
        CHECK(g > 120);
        SDL_ReadSurfacePixel(surface, 70, 22, &r, &g, &b, &a);
        CHECK(g > 120);
        SDL_ReadSurfacePixel(surface, 70, 78, &r, &g, &b, &a);
        CHECK(g > 120);
        SDL_DestroySurface(surface);
    }
    kui_app_destroy(app);
    return failures ? 1 : 0;
}
