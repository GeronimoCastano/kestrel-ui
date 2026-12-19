/* Box shadow layers four to eight: their ids start at KUI_PROP_SHADOW_LAYER_BASE, and the first
 * listed layer paints on top where two layers overlap. */
#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void expect_pixel(SDL_Surface *surface, int x, int y, int r, int g, int b) {
    Uint8 pr, pg, pb, pa;
    CHECK(SDL_ReadSurfacePixel(surface, x, y, &pr, &pg, &pb, &pa));
    CHECK(abs((int)pr - r) <= 2 && abs((int)pg - g) <= 2 && abs((int)pb - b) <= 2);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("Shadow layers", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode box = kui_node(app, KUI_BOX, root, "box");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 40);
    kui_node_f32(app, box, KUI_PROP_TOP, 40);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 60);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 60);
    /* Layer four is red, 30 px to the right of the box. Layer five is green, 30 px below it.
     * Layer four is listed first, so it paints over layer five. */
    kui_node_color(app, box, KUI_PROP_SHADOW_LAYER_BASE + 0, 0xFF0000FF);
    kui_node_f32(app, box, KUI_PROP_SHADOW_LAYER_BASE + 1, 30);
    kui_node_f32(app, box, KUI_PROP_SHADOW_LAYER_BASE + 2, 0);
    kui_node_color(app, box, KUI_PROP_SHADOW_LAYER_BASE + 6, 0x00FF00FF);
    kui_node_f32(app, box, KUI_PROP_SHADOW_LAYER_BASE + 7, 0);
    kui_node_f32(app, box, KUI_PROP_SHADOW_LAYER_BASE + 8, 30);
    kui_frame_end(app);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-shadow-layers-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        expect_pixel(surface, 115, 70, 255, 0, 0);       /* red alone: x 70..130, y 40..100 */
        expect_pixel(surface, 70, 115, 0, 255, 0);       /* green alone: x 40..100, y 70..130 */
        expect_pixel(surface, 85, 85, 255, 0, 0);        /* both: the first listed layer is on top */
        expect_pixel(surface, 130, 130, 255, 255, 255);  /* neither reaches this far */
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
    if (failures) {
        fprintf(stderr, "%d shadow layer checks failed\n", failures);
        return 1;
    }
    printf("shadow layers: ok\n");
    return 0;
}
