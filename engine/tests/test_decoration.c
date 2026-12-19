#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static int red_like(Uint8 r, Uint8 g, Uint8 b) { return r > 200 && g < 80 && b < 80; }
static int blue_like(Uint8 r, Uint8 g, Uint8 b) { return b > 180 && r < 90 && g < 140; }

static SDL_Surface *snapshot_surface(KuiApp app, const char *tag) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-%s-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", tag,
             (unsigned long long)SDL_GetTicksNS());
    if (!kui_snapshot(app, path)) return NULL;
    SDL_Surface *surface = SDL_LoadPNG(path);
    remove(path);
    return surface;
}

static long color_pixels(SDL_Surface *surface, int (*match)(Uint8, Uint8, Uint8)) {
    if (surface == NULL) return -1;
    long count = 0;
    for (int y = 0; y < surface->h; y++) {
        for (int x = 0; x < surface->w; x++) {
            Uint8 r, g, b, a;
            if (SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a) && match(r, g, b)) count++;
        }
    }
    return count;
}

/* Vertical centre of the red ink in each column; a solid line has one centre,
 * a wave moves it up and down across the run. */
static double red_center_variation(SDL_Surface *surface) {
    double low = 1e9, high = -1e9;
    if (surface == NULL) return 0.0;
    for (int x = 0; x < surface->w; x++) {
        int min_y = 1 << 20, max_y = -1;
        for (int y = 0; y < surface->h; y++) {
            Uint8 r, g, b, a;
            if (SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a) && red_like(r, g, b)) {
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
            }
        }
        if (max_y >= 0) {
            double center = (min_y + max_y) * 0.5;
            if (center < low) low = center;
            if (center > high) high = center;
        }
    }
    return high >= low ? high - low : 0.0;
}

static SDL_Surface *render_decoration(int decoration, int style, KuiApp *app_out) {
    KuiApp app = kui_app_create("decoration", 260, 110, KUI_APP_HEADLESS);
    *app_out = app;
    if (!app) return NULL;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0x0B1020FF);
    KuiNode text = kui_node(app, KUI_TEXT, root, "text");
    kui_node_text(app, text, "WWWW");
    kui_node_f32(app, text, KUI_PROP_FONT_SIZE, 40);
    kui_node_color(app, text, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF);
    kui_node_i32(app, text, KUI_PROP_TEXT_DECORATION, decoration);
    kui_node_color(app, text, KUI_PROP_DECORATION_COLOR, 0xFF0000FF);
    kui_node_f32(app, text, KUI_PROP_DECORATION_THICKNESS, 4);
    kui_node_f32(app, text, KUI_PROP_DECORATION_OFFSET, 2);
    kui_node_i32(app, text, KUI_PROP_DECORATION_STYLE, style);
    kui_frame_end(app);
    SDL_Surface *surface = snapshot_surface(app, "decoration");
    return surface;
}

static void test_decorations(void) {
    KuiApp solid_app = 0, dashed_app = 0, strike_app = 0, wavy_app = 0;
    SDL_Surface *solid = render_decoration(1, 0, &solid_app);
    SDL_Surface *dashed = render_decoration(1, 2, &dashed_app);
    SDL_Surface *strike = render_decoration(2, 0, &strike_app);
    SDL_Surface *wavy = render_decoration(1, 4, &wavy_app);
    long solid_px = color_pixels(solid, red_like);
    long dashed_px = color_pixels(dashed, red_like);
    long strike_px = color_pixels(strike, red_like);
    long wavy_px = color_pixels(wavy, red_like);
    CHECK(solid_px > 40);
    CHECK(dashed_px > 0);
    CHECK(dashed_px < solid_px);
    CHECK(strike_px > 40);
    CHECK(wavy_px > 0);
    CHECK(wavy_px > solid_px);
    CHECK(red_center_variation(solid) <= 1.0);
    CHECK(red_center_variation(wavy) >= 3.0);
    SDL_DestroySurface(solid);
    SDL_DestroySurface(dashed);
    SDL_DestroySurface(strike);
    SDL_DestroySurface(wavy);
    kui_app_destroy(solid_app);
    kui_app_destroy(dashed_app);
    kui_app_destroy(strike_app);
    kui_app_destroy(wavy_app);
}

static long hover_border_pixels(int hovered) {
    if (hovered) setenv("KUI_POINTER", "50,20", 1);
    else unsetenv("KUI_POINTER");
    KuiApp app = kui_app_create("hover-border", 120, 60, KUI_APP_HEADLESS);
    if (!app) return -1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode box = kui_node(app, KUI_BOX, root, "box");
    kui_node_f32(app, box, KUI_PROP_WIDTH, 100);
    kui_node_f32(app, box, KUI_PROP_HEIGHT, 40);
    kui_node_f32(app, box, KUI_PROP_BORDER_LEFT, 4);
    kui_node_f32(app, box, KUI_PROP_BORDER_TOP, 4);
    kui_node_f32(app, box, KUI_PROP_BORDER_RIGHT, 4);
    kui_node_f32(app, box, KUI_PROP_BORDER_BOTTOM, 4);
    kui_node_color(app, box, KUI_PROP_BORDER_COLOR, 0x111827FF);
    kui_node_color(app, box, KUI_PROP_HOVER_BORDER_COLOR, 0xFF0000FF);
    kui_frame_end(app);
    SDL_Surface *surface = snapshot_surface(app, "hover-border");
    long count = color_pixels(surface, red_like);
    SDL_DestroySurface(surface);
    kui_app_destroy(app);
    unsetenv("KUI_POINTER");
    return count;
}

static long hover_text_pixels(int hovered) {
    if (hovered) setenv("KUI_POINTER", "20,20", 1);
    else unsetenv("KUI_POINTER");
    KuiApp app = kui_app_create("hover-text", 160, 60, KUI_APP_HEADLESS);
    if (!app) return -1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode text = kui_node(app, KUI_TEXT, root, "text");
    kui_node_text(app, text, "HOVER");
    kui_node_f32(app, text, KUI_PROP_FONT_SIZE, 36);
    kui_node_f32(app, text, KUI_PROP_WIDTH, 160);
    kui_node_f32(app, text, KUI_PROP_HEIGHT, 60);
    kui_node_color(app, text, KUI_PROP_TEXT_COLOR, 0x111827FF);
    kui_node_color(app, text, KUI_PROP_HOVER_TEXT_COLOR, 0x0000FFFF);
    kui_frame_end(app);
    SDL_Surface *surface = snapshot_surface(app, "hover-text");
    long count = color_pixels(surface, blue_like);
    SDL_DestroySurface(surface);
    kui_app_destroy(app);
    unsetenv("KUI_POINTER");
    return count;
}

int main(void) {
    SDL_Init(0);
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "2", 1);
    test_decorations();
    long border_off = hover_border_pixels(0);
    long border_on = hover_border_pixels(1);
    long text_off = hover_text_pixels(0);
    long text_on = hover_text_pixels(1);
    CHECK(border_off == 0);
    CHECK(border_on > 500);
    CHECK(text_off == 0);
    CHECK(text_on > 20);
    return failures ? 1 : 0;
}
