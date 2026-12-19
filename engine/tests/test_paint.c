/* Background paints: a CSS gradient stack rasterized into a repeating tile. The test paints two
 * linear layers with uneven stops over a black box and reads the colours back from a snapshot. */
#include "../src/internal.h"
#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void expect(SDL_Surface *surface, int x, int y, int er, int eg, int eb, int tolerance, int line) {
    Uint8 r = 0, g = 0, b = 0, a = 0;
    if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a)) {
        fprintf(stderr, "FAIL %d: read (%d,%d)\n", line, x, y);
        failures++;
        return;
    }
    if (abs((int)r - er) > tolerance || abs((int)g - eg) > tolerance || abs((int)b - eb) > tolerance) {
        fprintf(stderr, "FAIL %d: (%d,%d) is %d,%d,%d, expected %d,%d,%d\n", line, x, y,
                r, g, b, er, eg, eb);
        failures++;
    }
}
#define EXPECT(s, x, y, r, g, b, t) expect(s, x, y, r, g, b, t, __LINE__)

/* tile 16x16; the first listed layer paints on top: a white band from 0 to 50% and clear after,
 * so the top-left of each tile is white and the bottom-right shows the layer under it. */
static const char *SPEC =
    "tile 16 16 1\n"
    "layer linear 90 0.0 #ffffffFF 0.5 #ffffffFF 0.5 #00000000 1.0 #00000000\n"
    "layer linear 180 0.0 #ff0000FF 1.0 #0000FFFF";

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiAppRec *record = calloc(1, sizeof(*record));
    KuiPaint *oval = kui_paint_register(record, 30, "tile 20 20 0\n"
        "layer ellipse 0.5 0.5 0.5 0.25 0 #ffffffff 1 #ffffff00");
    unsigned char *oval_pixels = kui_paint_pixels(oval, 20, 20);
    CHECK(oval_pixels != NULL);
    if (oval_pixels) {
        CHECK(oval_pixels[4 * (10*20+16)+3] > 60);
        CHECK(oval_pixels[4 * (16*20+10)+3] == 0);
        free(oval_pixels);
    }
    KuiPaint *ink = kui_paint_register(record, 31, "tile 20 10 0\nlayer linear 90 0 #ff0000ff 1 #0000ffff");
    KuiQuad glyph = {.kind = 6, .w = 10, .x = 0};
    kui_paint_glyphs(ink, &glyph, 1, 0);
    CHECK(glyph.color[0] > 0.99 && glyph.color2[2] > 0.49 && glyph.color2[2] < 0.51);
    kui_paint_glyphs(ink, &glyph, 1, -10);
    CHECK(glyph.color[0] < 0.51 && glyph.color2[2] > 0.99);
    KuiPaint *shape = kui_paint_register(record, 2, "tile 20 10 0\n"
        "corners 80 20 0 0 60 40 0 0\npolygon 0 0 100 0 100 100 50 50 0 100\n"
        "inset 4 0 #ff0000ff\nlayer linear 0 0 #0000ffff 1 #0000ffff");
    unsigned char *masked = kui_paint_pixels(shape, 20, 10);
    CHECK(masked != NULL);
    if (masked) {
        CHECK(masked[3] == 0);
        CHECK(masked[4 * (9*20+10)+3] == 0);
        CHECK(masked[4 * (6*20+1)] == 255);
        CHECK(masked[4 * (4*20+10)+2] == 255);
        free(masked);
    }
    KuiPaint *paint = record != NULL ? kui_paint_register(record, 1, SPEC) : NULL;
    CHECK(paint != NULL);
    if (paint != NULL) {
        /* The rasterizer writes exact sRGB texels before the GPU touches them. */
        unsigned char *pixels = kui_paint_pixels(paint, 16, 16);
        CHECK(pixels != NULL);
        if (pixels != NULL) {
            const unsigned char *white = pixels + (2 * 16 + 2) * 4;
            CHECK(white[0] == 255 && white[1] == 255 && white[2] == 255 && white[3] == 255);
            /* The gradient runs down the tile: 9% in at y = 1, 91% in at y = 14. */
            const unsigned char *red = pixels + (1 * 16 + 12) * 4;
            CHECK(abs((int)red[0] - 231) <= 2 && red[1] == 0 && abs((int)red[2] - 24) <= 2);
            const unsigned char *blue = pixels + (14 * 16 + 12) * 4;
            CHECK(abs((int)blue[0] - 24) <= 2 && blue[1] == 0 && abs((int)blue[2] - 231) <= 2);
            free(pixels);
        }
    }
    /* The gradient restarts at its own left edge and reveals the base outside. */
    KuiPaint *area = kui_paint_register(record, 3, "tile 8 4 1\n"
        "layer linear 90 0 #ff0000ff 1 #0000ffff in .25 .25 .5 .5\n"
        "layer linear 0 0 #00ff00ff");
    CHECK(area != NULL);
    unsigned char *region = area ? kui_paint_pixels(area, 16, 8) : NULL;
    CHECK(region != NULL);
    if (region) {
        CHECK(region[(1*16+5)*4+1] == 255);
        CHECK(region[(2*16+4)*4] > 230);
        CHECK(region[(5*16+11)*4+2] > 230);
        CHECK(region[(5*16+12)*4+1] == 255);
        free(region);
    }
    CHECK(!kui_paint_register(record, 4, "tile 8 4 0\nlayer linear 90 0 #ffffffff in 0 0 -1 1"));
    /* On a Display P3 surface a legacy CSS gradient interpolates between its stops in P3,
     * not sRGB. The middle row is 8.5/16 of the way down the tile, so red/green is
     * (175,157,26); an sRGB interpolation would be near (127,129,0). */
    setenv("KUI_COMPOSITING_SPACE", "display-p3", 1);
    KuiPaint *wide = kui_paint_register(record, 5, "tile 16 16 0\nlayer linear 90 0 #ff0000ff 1 #00ff00ff");
    CHECK(wide != NULL);
    if (wide != NULL) {
        unsigned char *p3 = kui_paint_pixels(wide, 16, 16);
        CHECK(p3 != NULL);
        if (p3 != NULL) {
            const unsigned char *middle = p3 + (8 * 16 + 8) * 4;
            CHECK(abs((int)middle[0] - 175) <= 2 && abs((int)middle[1] - 157) <= 2 &&
                  abs((int)middle[2] - 26) <= 2);
            free(p3);
        }
    }
    unsetenv("KUI_COMPOSITING_SPACE");
    kui_paint_shutdown(record);
    free(record);

    KuiApp app = kui_app_create("Paint", 64, 64, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "painted");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 64.0);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 64.0);
    kui_node_color(app, root, KUI_PROP_FILL, 0x000000FFu);
    kui_node_paint(app, root, SPEC);
    /* A translucent node fades its paint: the opaque white band over black lands at 40%. */
    kui_node_f32(app, root, KUI_PROP_OPACITY, 0.4);
    kui_frame_end(app);

    CHECK(kui_snapshot(app, "/tmp/kui-paint.png") == 1);
    SDL_Surface *surface = SDL_LoadPNG("/tmp/kui-paint.png");
    CHECK(surface != NULL);
    if (surface != NULL) {
        /* The top layer is white until half of the tile across; at 40% over black that is 102. */
        EXPECT(surface, 2, 2, 102, 102, 102, 6);
        EXPECT(surface, 6, 2, 102, 102, 102, 6);
        /* The right half shows the layer under it: a red-to-blue gradient down the tile. */
        EXPECT(surface, 12, 1, 92, 0, 10, 6);
        EXPECT(surface, 12, 14, 10, 0, 92, 6);
        /* And it repeats: the next tile repeats the same colours. */
        EXPECT(surface, 18, 2, 102, 102, 102, 6);
        EXPECT(surface, 28, 1, 92, 0, 10, 6);
        SDL_DestroySurface(surface);
    }
    remove("/tmp/kui-paint.png");
    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d paint check(s) failed\n", failures);
        return 1;
    }
    printf("paint tests passed\n");
    return 0;
}
