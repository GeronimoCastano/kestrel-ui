#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode positioned(KuiApp app, int kind, KuiNode parent, const char *key,
                          double x, double y, double w, double h) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    return node;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("rotated clip", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 200);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode clip = positioned(app, KUI_BOX, root, "clip", 50, 50, 100, 100);
    kui_node_color(app, clip, KUI_PROP_FILL, 0x0000FFFF);
    kui_node_f32(app, clip, KUI_PROP_ROTATE, 3.14159265358979323846 / 4.0);
    kui_node_flag(app, clip, KUI_FLAG_CLIP, true);
    KuiNode child = positioned(app, KUI_BOX, clip, "child", 0, 0, 100, 100);
    kui_node_color(app, child, KUI_PROP_FILL, 0xFF0000FF);
    kui_frame_end(app);

    char path[512];
    snprintf(path, sizeof(path), "%s/kui-rotated-clip-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface != NULL) {
        Uint8 *base = (Uint8 *)surface->pixels;
        Uint8 r = 0, g = 0, b = 0, a = 0;
        const SDL_PixelFormatDetails *details = SDL_GetPixelFormatDetails(surface->format);
        SDL_GetRGBA(*(Uint32 *)(base + (size_t)100 * surface->pitch + 100 * 4),
                    details, NULL, &r, &g, &b, &a);
        CHECK(r > 200 && g < 30 && b < 30);
        SDL_GetRGBA(*(Uint32 *)(base + (size_t)55 * surface->pitch + 55 * 4),
                    details, NULL, &r, &g, &b, &a);
        CHECK(!(r > 200 && g < 30 && b < 30));
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
    if (failures == 0) {
        printf("rotated clip: ok\n");
        return 0;
    }
    return 1;
}
