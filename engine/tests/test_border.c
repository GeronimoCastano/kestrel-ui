#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

/* A 1px border at a fractional position paints on the pixel-snapped border
 * box, as Chromium does: each edge rounds to the nearest device pixel and the
 * border covers whole device pixels at full colour, with no bleed into the
 * neighbouring rows. */

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

enum { PAGE = 0x000000FF, FILL = 0x0F172AFF, EDGE = 0xE2E8F0FF };

static void expect(SDL_Surface *surface, int x, int y, Uint32 rgba, int line) {
    Uint8 r, g, b, a;
    if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a)) {
        fprintf(stderr, "FAIL %d: read (%d,%d)\n", line, x, y);
        failures++;
        return;
    }
    int er = (int)(rgba >> 24), eg = (int)(rgba >> 16 & 0xFF), eb = (int)(rgba >> 8 & 0xFF);
    if (abs(r - er) > 1 || abs(g - eg) > 1 || abs(b - eb) > 1) {
        fprintf(stderr, "FAIL %d: (%d,%d) is %d,%d,%d, expected %d,%d,%d\n", line, x, y, r, g, b, er, eg, eb);
        failures++;
    }
}
#define EXPECT(s, x, y, c) expect(s, x, y, c, __LINE__)

static void test_scale(int scale) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", scale == 2 ? "2" : "1", 1);
    KuiApp app = kui_app_create("Border snap", 200, 160, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, PAGE);
    KuiNode box = kui_node(app, KUI_BOX, root, "box");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 20.6f);
    kui_node_f32(app, box, KUI_PROP_TOP, 40.3f);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 50);
    kui_node_color(app, box, KUI_PROP_FILL, FILL);
    kui_node_color(app, box, KUI_PROP_BORDER_COLOR, EDGE);
    for (int prop = KUI_PROP_BORDER_LEFT; prop <= KUI_PROP_BORDER_BOTTOM; prop++)
        kui_node_f32(app, box, prop, 1);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-border-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        /* Device edges: round(20.6s), round(40.3s), round(120.6s), round(90.3s). */
        int x0 = scale == 1 ? 21 : 41, y0 = scale == 1 ? 40 : 81;
        int x1 = scale == 1 ? 121 : 241, y1 = scale == 1 ? 90 : 181;
        int mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
        EXPECT(surface, mx, y0 - 1, PAGE);
        for (int i = 0; i < scale; i++) {
            EXPECT(surface, mx, y0 + i, EDGE);
            EXPECT(surface, mx, y1 - 1 - i, EDGE);
            EXPECT(surface, x0 + i, my, EDGE);
            EXPECT(surface, x1 - 1 - i, my, EDGE);
        }
        EXPECT(surface, mx, y0 + scale, FILL);
        EXPECT(surface, mx, y1 - 1 - scale, FILL);
        EXPECT(surface, x0 + scale, my, FILL);
        EXPECT(surface, x1 - 1 - scale, my, FILL);
        EXPECT(surface, mx, y1, PAGE);
        EXPECT(surface, x0 - 1, my, PAGE);
        EXPECT(surface, x1, my, PAGE);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

static void test_pattern(int style, int edge_x, int gap_x) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("Border pattern", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, PAGE);
    KuiNode box = kui_node(app, KUI_BOX, root, "pattern");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 10);
    kui_node_f32(app, box, KUI_PROP_TOP, 10);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 80);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 80);
    kui_node_color(app, box, KUI_PROP_FILL, FILL);
    kui_node_color(app, box, KUI_PROP_BORDER_COLOR, EDGE);
    for (int prop = KUI_PROP_BORDER_LEFT; prop <= KUI_PROP_BORDER_BOTTOM; prop++)
        kui_node_f32(app, box, prop, 4);
    kui_node_i32(app, box, KUI_PROP_BORDER_STYLE, style);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-pattern-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        EXPECT(surface, edge_x, 11, EDGE);
        EXPECT(surface, gap_x, 11, FILL);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

static void test_double(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("Border double", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, PAGE);
    KuiNode box = kui_node(app, KUI_BOX, root, "double");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 10);
    kui_node_f32(app, box, KUI_PROP_TOP, 10);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 80);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 80);
    kui_node_color(app, box, KUI_PROP_FILL, FILL);
    kui_node_color(app, box, KUI_PROP_BORDER_COLOR, EDGE);
    for (int prop = KUI_PROP_BORDER_LEFT; prop <= KUI_PROP_BORDER_BOTTOM; prop++)
        kui_node_f32(app, box, prop, 6);
    kui_node_i32(app, box, KUI_PROP_BORDER_STYLE, 3);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-double-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        EXPECT(surface, 20, 11, EDGE);
        EXPECT(surface, 20, 13, FILL);
        EXPECT(surface, 20, 15, EDGE);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

static void test_outline(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp app = kui_app_create("Outline", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, PAGE);
    KuiNode box = kui_node(app, KUI_BOX, root, "outline");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 20);
    kui_node_f32(app, box, KUI_PROP_TOP, 20);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 20);
    kui_node_color(app, box, KUI_PROP_FILL, FILL);
    kui_node_f32(app, box, KUI_PROP_OUTLINE_WIDTH, 2);
    kui_node_f32(app, box, KUI_PROP_OUTLINE_OFFSET, 3);
    kui_node_color(app, box, KUI_PROP_OUTLINE_COLOR, EDGE);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-outline-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        EXPECT(surface, 20, 16, EDGE);
        EXPECT(surface, 20, 19, PAGE);
        EXPECT(surface, 20, 21, FILL);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

static void test_mixed_sides(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "2", 1);
    KuiApp app = kui_app_create("Mixed sides", 100, 100, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, PAGE);
    KuiNode box = kui_node(app, KUI_BOX, root, "box");
    kui_node_i32(app, box, KUI_PROP_POSITION, 1);
    kui_node_f32(app, box, KUI_PROP_LEFT, 10);
    kui_node_f32(app, box, KUI_PROP_TOP, 10);
    kui_node_f32(app, box, KUI_PROP_WIDTH, 60);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 40);
    kui_node_color(app, box, KUI_PROP_FILL, FILL);
    kui_node_f32(app, box, KUI_PROP_BORDER_LEFT, 4);
    kui_node_f32(app, box, KUI_PROP_BORDER_BOTTOM, 6);
    kui_node_color(app, box, KUI_PROP_BORDER_LEFT_COLOR, 0xEF4444FF);
    kui_node_color(app, box, KUI_PROP_BORDER_BOTTOM_COLOR, 0x22D3EEFF);
    kui_node_i32(app, box, KUI_PROP_BORDER_BOTTOM_STYLE, 1);
    kui_frame_end(app);
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-mixed-sides-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        EXPECT(surface, 12 * 2, 20 * 2, 0xEF4444FF);
        EXPECT(surface, 12 * 2, 47 * 2, 0x22D3EEFF);
        EXPECT(surface, 20 * 2, 47 * 2, FILL);
        SDL_DestroySurface(surface);
    }
    remove(path);
    kui_app_destroy(app);
}

int main(void) {
    test_scale(1);
    test_scale(2);
    test_pattern(2, 12, 20);
    test_pattern(1, 12, 16);
    test_double();
    test_outline();
    test_mixed_sides();
    return failures ? 1 : 0;
}
