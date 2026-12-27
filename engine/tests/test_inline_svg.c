/* An SVG document held in memory draws like a file SVG: the engine parses it once, measures its
 * natural size and rasterizes it at the size the node draws it. */
#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static const char *ICON =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16' width='16' height='16' fill='none'>"
    "<path fill='#ff0000' d='M0 0h16v16H0z'/></svg>";

static void expect_near(SDL_Surface *surface, int x, int y, Uint8 tolerance, Uint8 er, Uint8 eg, Uint8 eb, int line) {
    Uint8 r = 0, g = 0, b = 0, a = 0;
    if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a)) {
        fprintf(stderr, "FAIL %d: read (%d,%d)\n", line, x, y);
        failures++;
        return;
    }
    if (abs(r - er) > tolerance || abs(g - eg) > tolerance || abs(b - eb) > tolerance) {
        fprintf(stderr, "FAIL %d: (%d,%d) is %d,%d,%d, expected %d,%d,%d\n", line, x, y,
                r, g, b, er, eg, eb);
        failures++;
    }
}
#define EXPECT_NEAR(s, x, y, tolerance, r, g, b) expect_near(s, x, y, tolerance, r, g, b, __LINE__)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("Inline SVG", 64, 64, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;

    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 64);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 64);
    kui_node_f32(app, root, KUI_PROP_ALIGN_ITEMS, 2);
    kui_node_f32(app, root, KUI_PROP_JUSTIFY_CONTENT, 2);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFFu);
    /* The icon is 32 px square, centred, and scales its 16 unit document up. */
    KuiNode icon = kui_node(app, KUI_IMAGE, root, "icon");
    kui_node_svg(app, icon, ICON, 0);
    kui_node_f32(app, icon, KUI_PROP_WIDTH, 32);
    kui_node_f32(app, icon, KUI_PROP_HEIGHT, 32);
    /* A second icon with no size of its own takes the document's natural 16 px. */
    KuiNode natural = kui_node(app, KUI_IMAGE, root, "natural");
    kui_node_svg(app, natural, ICON, 0);
    /* A raster-only SVG follows the same sizing and sampling path. */
    KuiNode raster = kui_node(app, KUI_IMAGE, root, "raster");
    kui_node_svg(app, raster,
        "<svg xmlns='http://www.w3.org/2000/svg' width='8' height='8' viewBox='0 0 8 8'>"
        "<image width='8' height='8' href='data:image/png;base64,"
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNg+M8AAAICAQB7CYF4AAAAAElFTkSuQmCC'/></svg>", 0);
    KuiNode tint = kui_node(app, KUI_IMAGE, root, "tint");
    kui_node_f32(app, tint, KUI_PROP_POSITION, 1);
    kui_node_f32(app, tint, KUI_PROP_TOP, 0);
    kui_node_f32(app, tint, KUI_PROP_LEFT, 0);
    kui_node_svg_color(app, tint,
        "<svg width='10' height='10'><rect fill-opacity='0.5' fill='currentColor' width='10' height='10'/></svg>",
        0x00000080, 0);
    kui_frame_end(app);

    CHECK(kui_node_w(app, icon) == 32.0);
    CHECK(kui_node_w(app, natural) == 16.0);
    CHECK(kui_node_h(app, natural) == 16.0);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-inline-svg-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface != NULL) {
        /* The 32 px icon is centred at (16..47); the 16 px one follows it in the column. The
         * compositor lightens or darkens image texels by a fixed amount, so compare with a
         * tolerance of a few steps rather than an exact value. */
        EXPECT_NEAR(surface, 31, 56, 40, 0, 255, 0);
        EXPECT_NEAR(surface, 31, 31, 40, 255, 0, 0);
        EXPECT_NEAR(surface, 20, 20, 40, 255, 0, 0);
        EXPECT_NEAR(surface, 2, 2, 15, 191, 191, 191);
        SDL_DestroySurface(surface);
    }
    remove(path);

    /* Pictures that a stranger made to stop the app or to fill the memory. Each one draws something or
     * nothing, in a moment. */
    static const char *hostile[] = {
        "<svg width='1e30' height='1e30' viewBox='0 0 9 9'><path d='M0 0h9v9z'/></svg>",
        "<svg width='1e39' height='1' viewBox='0 0 9 9'><path d='M0 0h9v9z'/></svg>",
        "<svg width='9' height='999999999'><path d='M0 0h9v9z'/></svg>",
        "<svg width='9' height='9'><path d='M0 0L1e30 9' stroke='red' stroke-dasharray='0.01'/></svg>",
        "<svg width='9' height='9'><path d='M0 0L99999999999999999999 9' stroke='red' stroke-width='1e9' stroke-dasharray='0 2'/></svg>",
        "<svg width='9' height='9'><path d='M0 0A1e30 1e30 0 1 1 1e30 9C1e38 1e38 -1e38 1e38 3 3' stroke='red' stroke-linejoin='round'/></svg>",
        "<svg width='9' height='9'><g transform='scale(1e30) rotate(3)'><circle r='1e20' stroke='red'/></g></svg>",
    };
    Uint64 began = SDL_GetTicks();
    for (size_t i = 0; i < sizeof(hostile) / sizeof(hostile[0]); i++) {
        kui_frame_begin(app);
        KuiNode page = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode picture = kui_node(app, KUI_IMAGE, page, "hostile");
        kui_node_svg(app, picture, hostile[i], 0);
        kui_node_f32(app, picture, KUI_PROP_WIDTH, 32);
        kui_node_f32(app, picture, KUI_PROP_HEIGHT, 32);
        kui_frame_end(app);
    }
    CHECK(SDL_GetTicks() - began < 20000);

    /* A colour that changes each frame keeps a bounded number of drawings. */
    static char large[200000];
    int used = snprintf(large, sizeof(large), "<svg width='9' height='9'><path fill='currentColor' d='M0 0");
    while (used < (int)sizeof(large) - 32) used += snprintf(large + used, sizeof(large) - (size_t)used, "h1");
    snprintf(large + used, sizeof(large) - (size_t)used, "'/></svg>");
    for (unsigned i = 0; i < 3000; i++) {
        kui_frame_begin(app);
        KuiNode page = kui_node(app, KUI_COLUMN, 0, "root");
        kui_node_svg_color(app, kui_node(app, KUI_IMAGE, page, "tinted"), i < 2990 ? ICON : large, i << 8 | 255, 0);
        kui_frame_end(app);
    }
    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d inline svg check(s) failed\n", failures);
        return 1;
    }
    printf("inline svg tests passed\n");
    return 0;
}
