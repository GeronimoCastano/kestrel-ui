#include "../src/internal.h"
#include <math.h>
#include <stdio.h>

static int failures;
static void check(const float clip[4], float width, float height, int pixels_w, int pixels_h,
                  int x, int y, int w, int h) {
    SDL_Rect actual = kui_gpu_scissor(clip, width, height, pixels_w, pixels_h);
    if (actual.x != x || actual.y != y || actual.w != w || actual.h != h) {
        fprintf(stderr, "scissor: got %d,%d %dx%d; expected %d,%d %dx%d\n",
                actual.x, actual.y, actual.w, actual.h, x, y, w, h);
        failures++;
    }
}

static void software_clip(void) {
    SDL_Surface *surface = SDL_CreateSurface(40, 40, SDL_PIXELFORMAT_RGBA32);
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (!app || !surface) { failures++; goto done; }
    app->renderer = SDL_CreateSoftwareRenderer(surface);
    if (!app->renderer) { failures++; goto done; }
    app->software = true;
    app->width = app->height = 40;
    app->focused = -1;
    KuiNodeRec nodes[2] = {
        {.used = true, .kind = KUI_BOX, .parent = -1, .first_child = 1, .next_sibling = -1,
         .x = 5, .y = 5, .w = 10, .h = 10, .clip = true, .style.opacity = 1},
        {.used = true, .kind = KUI_BOX, .parent = 0, .first_child = -1, .next_sibling = -1,
         .x = 0, .y = 0, .w = 30, .h = 30, .style.opacity = 1, .style.fill = 0xff0000ff}
    };
    app->nodes = nodes;
    app->node_count = 2;
    kui_render(app);
    for (int y = 0; y < 40; y++) {
        for (int x = 0; x < 40; x++) {
            Uint8 r, g, b, a;
            bool inside = x >= 5 && x < 15 && y >= 5 && y < 15;
            if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a) ||
                (r == 255 && g == 0 && b == 0) != inside) {
                fprintf(stderr, "software clip mismatch at %d,%d\n", x, y);
                failures++;
                goto done;
            }
        }
    }
done:
    if (app) {
        SDL_DestroyRenderer(app->renderer);
        free(app->quads);
        free(app);
    }
    SDL_DestroySurface(surface);
}

int main(void) {
    software_clip();
    /* Android/Retina backing pixels differ from layout coordinates. */
    check((float[]){10, 20, 390, 600}, 390, 800, 1170, 2400, 30, 60, 1140, 1740);
    check((float[]){10, 20, 390, 600}, 390, 800, 780, 1600, 20, 40, 760, 1160);
    /* Headless @2x quads are already scaled; never scale their clips twice. */
    check((float[]){20, 40, 780, 1200}, 780, 1600, 780, 1600, 20, 40, 760, 1160);
    check((float[]){-10, -20, 110, 120}, 100, 100, 200, 200, 0, 0, 200, 200);
    check((float[]){120, 120, 140, 140}, 100, 100, 200, 200, 200, 200, 0, 0);
    check((float[]){0.25f, 0.25f, 10.25f, 10.25f}, 100, 100, 200, 200, 0, 0, 21, 21);
    check((float[]){10, 10, 0, 0}, 100, 100, 200, 200, 0, 0, 0, 0);
    check((float[]){NAN, 0, 100, 100}, 100, 100, 200, 200, 0, 0, 0, 0);
    check((float[]){0, 0, 100, 100}, 0, 100, 200, 200, 0, 0, 0, 0);
    return failures ? 1 : 0;
}
