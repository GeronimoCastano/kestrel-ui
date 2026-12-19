/* Animated stroke-dashoffset: a keyframe track on KUI_PROP_SVG_DASH_OFFSET moves the dash pattern
 * of an inline SVG while the clock runs, which is how a CSS `stroke-dashoffset` animation draws a
 * line over time. The test renders the same dashed line at two phases and reads the pixels. */
#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

#define LINE "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 10'>" \
             "<line x1='0' y1='5' x2='40' y2='5' stroke='#000000' stroke-width='6' " \
             "stroke-dasharray='10 10'/></svg>"

typedef struct { Uint8 r, g, b; } Rgb;

static double last_offset;

static Rgb read_pixel(KuiApp app, int x, int y) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-svg-dash-%d-%d-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", x, y,
             (unsigned long long)SDL_GetTicksNS());
    Rgb value = {0, 0, 0};
    if (!kui_snapshot(app, path)) { failures++; return value; }
    SDL_Surface *surface = SDL_LoadPNG(path);
    if (surface != NULL) {
        Uint8 a = 0;
        if (!SDL_ReadSurfacePixel(surface, (float)x, (float)y, &value.r, &value.g, &value.b, &a)) failures++;
        SDL_DestroySurface(surface);
    } else {
        failures++;
    }
    remove(path);
    return value;
}

/* One frame: a white field with the dashed line on it. `offset` is the dash offset at this frame's
 * clock time; the offset arrives through a timed keyframe track that ends at 20 units. */
static void frame(KuiApp app, double tick_ms) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 20);
    kui_node_f32(app, root, KUI_PROP_ALIGN_ITEMS, 0);
    kui_node_f32(app, root, KUI_PROP_JUSTIFY_CONTENT, 0);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFFu);
    KuiNode line = kui_node(app, KUI_IMAGE, root, "line");
    kui_node_svg(app, line, LINE, 0);
    kui_node_f32(app, line, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, line, KUI_PROP_HEIGHT, 10);
    /* The markup's own dash list, then the offset the animation moves. */
    kui_node_f32(app, line, KUI_PROP_SVG_DASH_BASE, 10.0);
    kui_node_f32(app, line, KUI_PROP_SVG_DASH_BASE + 1, 10.0);
    kui_node_f32(app, line, KUI_PROP_SVG_DASH_COUNT, 2);
    kui_node_f32(app, line, KUI_PROP_SVG_DASH_OFFSET, 0.0);
    /* A transition on another property (as on the hovered voltage button) must not turn the
     * per-frame keyframe writes into a 400 ms transition that starts again every frame. */
    kui_node_f32(app, line, KUI_PROP_TRANSITION_MS, 400.0);
    if (tick_ms > 0.0) {
        const double values[2] = {0.0, 20.0};
        const double timing[5] = {0.0, 1.0, 0.0, 0.0, 0.0};
        kui_node_keyframes_timed(app, line, KUI_PROP_SVG_DASH_OFFSET, values, 2, 1000.0, timing, 5);
    }
    kui_app_tick(app, tick_ms);
    last_offset = kui_node_get_f32(app, line, KUI_PROP_SVG_DASH_OFFSET);
    kui_frame_end(app);
}

/* A moving triangular clip inside a translated group, and independent dashed lines. */
static void parts(KuiApp app) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xffffffffu);
    KuiNode svg = kui_node(app, KUI_IMAGE, root, "drawing");
    kui_node_svg(app, svg,
        "<svg viewBox='0 0 40 20'><defs><clipPath id='cut'>"
        "<path class='mask' d='M0 0H12L0 12Z'/></clipPath></defs>"
        "<g id='group' transform='translate(1 0)'><rect width='20' height='12' "
        "clip-path='url(#cut)' fill='#000'/></g>"
        "<g stroke='#000' stroke-width='3' stroke-dasharray='10 10'>"
        "<line class='a b' x2='40' y1='14' y2='14'/><line x2='40' y1='18' y2='18'/></g></svg>", 0);
    kui_node_f32(app, svg, KUI_PROP_WIDTH, 40);
    kui_node_f32(app, svg, KUI_PROP_HEIGHT, 20);
    KuiNode group = kui_node(app, KUI_BOX, svg, "#group");
    KuiNode mask = kui_node(app, KUI_BOX, svg, ".mask");
    KuiNode line = kui_node(app, KUI_BOX, svg, ".b");
    const double timing[] = {0, 1, 0, 0, 0};
    kui_node_keyframes_timed(app, group, KUI_PROP_TRANSLATE_X, (double[]){0, 20}, 2, 1000, timing, 5);
    kui_node_keyframes_timed(app, mask, KUI_PROP_TRANSLATE_Y, (double[]){0, 8}, 2, 1000, timing, 5);
    kui_node_keyframes_timed(app, line, KUI_PROP_SVG_DASH_OFFSET, (double[]){0, 20}, 2, 1000, timing, 5);
    kui_node_keyframes_color_timed(app, line, KUI_PROP_BORDER_COLOR, (double[]){0xff000000u, 0xff0000ffu}, 2, 1000, timing, 5);
    kui_app_tick(app, 500);
    kui_frame_end(app);
    CHECK(read_pixel(app, 13, 6).r < 60);
    CHECK(read_pixel(app, 13, 2).r > 200);
    CHECK(read_pixel(app, 19, 10).r > 200);
    CHECK(read_pixel(app, 3, 6).r > 200);
    Rgb red = read_pixel(app, 15, 14);
    CHECK(red.r > 200 && red.g > 95 && red.g < 165);
    CHECK(read_pixel(app, 5, 14).g > 200);
    CHECK(read_pixel(app, 5, 18).r < 60);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("svg dash", 40, 20, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;

    /* At rest the dash covers x 0..10 and 20..30, so 7 is ink and 17 is field. */
    frame(app, 0.0);
    Rgb ink = read_pixel(app, 7, 5);
    Rgb field = read_pixel(app, 17, 5);
    CHECK(ink.r < 90 && ink.g < 90 && ink.b < 90);
    CHECK(field.r > 200 && field.g > 200 && field.b > 200);

    /* Half way through the run the offset is 10: the pattern moved on by ten units, so the two
     * sampled points swapped. */
    frame(app, 500.0);
    Rgb moved_ink = read_pixel(app, 17, 5);
    Rgb moved_field = read_pixel(app, 7, 5);
    CHECK(moved_ink.r < 90 && moved_ink.g < 90 && moved_ink.b < 90);
    CHECK(moved_field.r > 200 && moved_field.g > 200 && moved_field.b > 200);

    /* The property itself holds the animated value, so the write reached the style. */
    CHECK(last_offset > 9.5);
    CHECK(last_offset < 10.5);

    parts(app);
    kui_app_destroy(app);
    if (failures != 0) {
        fprintf(stderr, "%d svg dash check(s) failed\n", failures);
        return 1;
    }
    printf("svg dash tests passed\n");
    return 0;
}
