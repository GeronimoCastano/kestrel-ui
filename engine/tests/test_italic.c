#include "kui/kui.h"
#include "../src/internal.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void ink_box(SDL_Surface *surface, Uint8 r0, Uint8 g0, Uint8 b0, int *W, int *H) {
    int minx = surface->w, miny = surface->h, maxx = -1, maxy = -1;
    for (int y = 0; y < surface->h; y++) {
        for (int x = 0; x < surface->w; x++) {
            Uint8 r, g, b, a;
            SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a);
            if (r > r0 - 40 && r < r0 + 40 && g < g0 + 40 && b < b0 + 40) {
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
        }
    }
    *W = maxx >= minx ? maxx - minx + 1 : 0;
    *H = maxy >= miny ? maxy - miny + 1 : 0;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("italic", 320, 220, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode regular = kui_node(app, KUI_TEXT, root, "regular");
    kui_node_text(app, regular, "HHH");
    kui_node_f32(app, regular, KUI_PROP_FONT_SIZE, 56.0);
    kui_node_color(app, regular, KUI_PROP_TEXT_COLOR, 0xE11D48FF);
    KuiNode italic = kui_node(app, KUI_TEXT, root, "italic");
    kui_node_text(app, italic, "HHH");
    kui_node_f32(app, italic, KUI_PROP_FONT_SIZE, 56.0);
    kui_node_color(app, italic, KUI_PROP_TEXT_COLOR, 0x1D4ED8FF);
    kui_node_f32(app, italic, KUI_PROP_ITALIC, 1.0);
    kui_frame_end(app);
    KuiAppRec *rec = kui_internal_app(app);
    double mw1, mh1, mw2, mh2;
    kui_text_measure_node_width(rec, &rec->nodes[1], 0.0, &mw1, &mh1);
    kui_text_measure_node_width(rec, &rec->nodes[2], 0.0, &mw2, &mh2);
    CHECK(fabs(mw1 - mw2) < 0.5);
    const char *path = "/tmp/kui-italic.png";
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        int rw, rh, iw, ih;
        ink_box(surface, 225, 29, 72, &rw, &rh);
        ink_box(surface, 29, 78, 216, &iw, &ih);
        CHECK(rw > 0 && rh > 0);
        CHECK(iw > rw + 2);
        CHECK(ih > 0);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
    return failures ? 1 : 0;
}
