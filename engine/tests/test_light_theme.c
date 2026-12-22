/* The light theme. Boxes, inline SVG art and background paints change colour by one rule, so a chart's
 * line matches its legend swatch. A photo keeps its colours, and a tinted icon takes the adapted tint.
 * The art is cached, so a theme switch in a running app must redraw it. */
#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define CELL 40
enum { BOX_BLUE, SVG_BLUE, SVG_CURRENT, SVG_WHITE, SVG_TINTED, PHOTO, PAINT, CELLS };

static const char *BLUE = "<svg width='40' height='40'><rect width='40' height='40' fill='#2050c0'/></svg>";
static const char *CURRENT = "<svg width='40' height='40'><rect width='40' height='40' fill='currentColor'/></svg>";
static const char *WHITE = "<svg width='40' height='40'><rect width='40' height='40' fill='#ffffff'/></svg>";

static KuiNode cell(KuiApp app, KuiNode root, int kind, int index, const char *name) {
    KuiNode node = kui_node(app, kind, root, name);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, index * CELL);
    kui_node_f32(app, node, KUI_PROP_TOP, 0);
    kui_node_f32(app, node, KUI_PROP_WIDTH, CELL);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, CELL);
    return node;
}

static void picture(KuiApp app, KuiNode root, int index, const char *name, const char *markup,
                    unsigned int current, unsigned int tint) {
    KuiNode node = cell(app, root, KUI_BOX, index, name);
    kui_node_svg_color(app, node, markup, current, 0);
    kui_node_color(app, node, KUI_PROP_TEXT_COLOR, tint);
}

static void draw(KuiApp app, const char *photo, unsigned char out[CELLS][3]) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-light-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, CELLS * CELL);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, CELL);
    kui_node_color(app, root, KUI_PROP_FILL, 0x101010FF);
    kui_node_color(app, cell(app, root, KUI_BOX, BOX_BLUE, "box"), KUI_PROP_FILL, 0x2050C0FF);
    picture(app, root, SVG_BLUE, "blue", BLUE, 0xFFFFFFFF, 0xFFFFFFFF);
    picture(app, root, SVG_CURRENT, "current", CURRENT, 0x2050C0FF, 0xFFFFFFFF);
    picture(app, root, SVG_WHITE, "white", WHITE, 0xFFFFFFFF, 0xFFFFFFFF);
    picture(app, root, SVG_TINTED, "tinted", WHITE, 0xFFFFFFFF, 0x2050C0FF);
    KuiNode image = cell(app, root, KUI_BOX, PHOTO, "photo");
    kui_node_image(app, image, photo, 2);
    kui_node_color(app, image, KUI_PROP_TEXT_COLOR, 0xFFFFFFFF);
    kui_node_paint(app, cell(app, root, KUI_BOX, PAINT, "paint"),
                   "tile 40 40 0\nlayer linear 90 0 #2050c0ff 1 #2050c0ff");
    kui_frame_end(app);
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    remove(path);
    for (int i = 0; surface != NULL && i < CELLS; i++) {
        Uint8 a;
        CHECK(SDL_ReadSurfacePixel(surface, i * CELL + CELL / 2, CELL / 2, &out[i][0], &out[i][1], &out[i][2], &a));
    }
    SDL_DestroySurface(surface);
}

static bool near(const unsigned char *a, int r, int g, int b) {
    return abs(a[0] - r) <= 3 && abs(a[1] - g) <= 3 && abs(a[2] - b) <= 3;
}

static void check_cell(const char *theme, const char *name, const unsigned char *got, int r, int g, int b) {
    if (near(got, r, g, b)) return;
    fprintf(stderr, "%s %s is %d,%d,%d, want %d,%d,%d\n", theme, name, got[0], got[1], got[2], r, g, b);
    failures++;
}

static void check_dark(const char *theme, unsigned char c[CELLS][3]) {
    static const char *names[] = {"box", "svg", "currentColor", "white svg", "tinted svg", "photo", "paint"};
    for (int i = 0; i < CELLS; i++) {
        if (i == SVG_WHITE) check_cell(theme, names[i], c[i], 255, 255, 255);
        else check_cell(theme, names[i], c[i], 0x20, 0x50, 0xC0);
    }
}

static void check_light(unsigned char c[CELLS][3]) {
    const unsigned char *box = c[BOX_BLUE];
    CHECK(!near(box, 0x20, 0x50, 0xC0));
    check_cell("light", "svg", c[SVG_BLUE], box[0], box[1], box[2]);
    check_cell("light", "currentColor", c[SVG_CURRENT], box[0], box[1], box[2]);
    check_cell("light", "tinted svg", c[SVG_TINTED], box[0], box[1], box[2]);
    check_cell("light", "paint", c[PAINT], box[0], box[1], box[2]);
    check_cell("light", "photo", c[PHOTO], 0x20, 0x50, 0xC0);
    /* White art on a dark page is a dark icon on a light one. */
    CHECK(c[SVG_WHITE][0] < 40 && c[SVG_WHITE][1] < 40 && c[SVG_WHITE][2] < 40);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    unsetenv("KUI_LIGHT");
    char photo[1024];
    snprintf(photo, sizeof(photo), "%s/kui-light-photo-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    SDL_Surface *blue = SDL_CreateSurface(CELL, CELL, SDL_PIXELFORMAT_RGBA32);
    CHECK(blue != NULL && SDL_FillSurfaceRect(blue, NULL, SDL_MapSurfaceRGBA(blue, 0x20, 0x50, 0xC0, 255)));
    CHECK(SDL_SavePNG(blue, photo));
    SDL_DestroySurface(blue);

    KuiApp app = kui_app_create("Light theme", CELLS * CELL, CELL, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return 1;
    unsigned char dark[CELLS][3] = {{0}}, light[CELLS][3] = {{0}}, again[CELLS][3] = {{0}}, own[CELLS][3] = {{0}};
    draw(app, photo, dark);
    check_dark("dark", dark);
    kui_app_set_light_theme(app, true);
    draw(app, photo, light);
    check_light(light);
    kui_app_set_light_theme(app, false);
    draw(app, photo, again);
    check_dark("dark again", again);
    /* An app that brings its own light palette turns the adaptation off. */
    kui_app_set_light_theme(app, true);
    kui_app_set_light_adapt(app, false);
    draw(app, photo, own);
    check_dark("own palette", own);
    kui_app_destroy(app);
    remove(photo);
    if (failures) {
        fprintf(stderr, "%d light theme checks failed\n", failures);
        return 1;
    }
    printf("light theme: ok\n");
    return 0;
}
