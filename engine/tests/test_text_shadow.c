#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void color_box(SDL_Surface *surface, int r0, int g0, int b0, int *X, int *Y, int *W, int *H) {
    int minx = surface->w, miny = surface->h, maxx = -1, maxy = -1;
    for (int y = 0; y < surface->h; y++) {
        for (int x = 0; x < surface->w; x++) {
            Uint8 r, g, b, a;
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            if (abs((int)r - r0) < 45 && abs((int)g - g0) < 45 && abs((int)b - b0) < 45) {
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
        }
    }
    *X = minx;
    *Y = miny;
    *W = maxx >= minx ? maxx - minx + 1 : 0;
    *H = maxy >= miny ? maxy - miny + 1 : 0;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("text shadow", 300, 160, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FF);
    KuiNode text = kui_node(app, KUI_TEXT, root, "text");
    kui_node_text(app, text, "H");
    kui_node_f32(app, text, KUI_PROP_FONT_SIZE, 72);
    kui_node_color(app, text, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF);
    kui_node_color(app, text, KUI_PROP_TEXT_SHADOW_COLOR, 0xFF0000FF);
    kui_node_f32(app, text, KUI_PROP_TEXT_SHADOW_X, 12);
    kui_node_f32(app, text, KUI_PROP_TEXT_SHADOW_Y, 10);
    kui_frame_end(app);
    const char *path = "/tmp/kui-text-shadow.png";
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        int wx, wy, ww, wh, sx, sy, sw, sh;
        color_box(surface, 255, 255, 255, &wx, &wy, &ww, &wh);
        color_box(surface, 255, 0, 0, &sx, &sy, &sw, &sh);
        CHECK(ww > 0 && wh > 0);
        CHECK(sw > 0 && sh > 0);
        CHECK(sx >= wx + 6);
        CHECK(sy >= wy + 5);
        CHECK(sw >= ww / 2);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
    return failures ? 1 : 0;
}
