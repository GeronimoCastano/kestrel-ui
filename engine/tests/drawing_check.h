/* What the drawing tests share: a white page, boxes at exact places and the pixels that came out. */
#include "internal.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define NEAR(value, wanted, within) do { double v_ = (value); if (!(fabs(v_ - (wanted)) <= (within))) { \
    fprintf(stderr, "FAIL %d: %s = %.3f, wanted %.3f\n", __LINE__, #value, v_, (double)(wanted)); failures++; } } while (0)

static KuiNode at(KuiApp app, int kind, KuiNode parent, const char *key, double x, double y, double w, double h) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    return node;
}

static KuiNode page(KuiApp app, double w, double h) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, w);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, h);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    return root;
}

static SDL_Surface *seen(KuiApp app) {
    char path[512];
    snprintf(path, sizeof(path), "%s/kui-seen-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *raw = SDL_LoadPNG(path), *out = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(raw);
    remove(path);
    CHECK(out != NULL);
    return out;
}

static int channel(SDL_Surface *s, int x, int y, int c) {
    return s == NULL || x < 0 || y < 0 || x >= s->w || y >= s->h ? -1 : ((Uint8 *)s->pixels)[y * s->pitch + x * 4 + c];
}

/* The sum of what is missing from white in one channel, in whole pixels. */
static double ink(SDL_Surface *s, int c, int x0, int y0, int x1, int y1) {
    double sum = 0;
    for (int y = y0; s && y < y1; y++) for (int x = x0; x < x1; x++) sum += 1.0 - channel(s, x, y, c) / 255.0;
    return sum;
}
