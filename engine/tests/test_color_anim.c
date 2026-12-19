#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("color anim", 100, 60, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode box = kui_node(app, KUI_BOX, root, "tint");
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100.0);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60.0);
    kui_node_color(app, box, KUI_PROP_FILL, 0xFF0000FFu);
    double stops[2] = {(double)0xFF0000FFu, (double)0x0000FFFFu};
    kui_node_keyframes_color(app, box, KUI_PROP_FILL, stops, 2, 100.0, KUI_ANIM_ONCE, 0);
    kui_app_tick(app, 50.0);
    kui_frame_end(app);
    CHECK(kui_snapshot(app, "/tmp/kui-color-anim.png") == 1);
    SDL_Surface *surface = SDL_LoadPNG("/tmp/kui-color-anim.png");
    CHECK(surface != NULL);
    if (surface != NULL) {
        Uint8 r = 0, g = 0, b = 0, a = 0;
        CHECK(SDL_ReadSurfacePixel(surface, 50, 30, &r, &g, &b, &a));
        CHECK(abs((int)r - 128) <= 6 && g <= 3 && abs((int)b - 128) <= 6 && a == 255);
        SDL_DestroySurface(surface);
    }
    remove("/tmp/kui-color-anim.png");
    kui_app_destroy(app);
    if (!failures) puts("color animation tests passed");
    return failures ? 1 : 0;
}
