#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode at(KuiApp app, int kind, KuiNode parent, const char *key, double x, double y, double w, double h) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    return node;
}

/* Draws one shape on white and returns the sum of its ink in pixels, or a picture to look into. */
static SDL_Surface *drawn(const char *data, unsigned fill, unsigned line, double width, double turn, double scale) {
    KuiApp app = kui_app_create("shape", 200, 200, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return NULL;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_f32(app, root, KUI_PROP_WIDTH, 200);
    kui_node_f32(app, root, KUI_PROP_HEIGHT, 200);
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode shape = at(app, KUI_PATH, root, "shape", 50, 50, 100, 100);
    if (fill) kui_node_color(app, shape, KUI_PROP_FILL, fill);
    if (line) kui_node_color(app, shape, KUI_PROP_BORDER_COLOR, line);
    if (turn != 0) kui_node_f32(app, shape, KUI_PROP_ROTATE, turn);
    if (scale != 1) kui_node_f32(app, shape, KUI_PROP_SCALE, scale);
    CHECK(kui_node_shape(app, shape, data, width));
    kui_frame_end(app);
    char path[512];
    snprintf(path, sizeof(path), "%s/kui-shape-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *raw = SDL_LoadPNG(path), *out = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(raw);
    remove(path);
    kui_app_destroy(app);
    CHECK(out != NULL);
    return out;
}

static double ink(SDL_Surface *s, int x, int y) {
    return 1.0 - ((Uint8 *)s->pixels)[y * s->pitch + x * 4] / 255.0;
}

static double area(const char *data, unsigned fill, unsigned line, double width, double turn, double scale) {
    SDL_Surface *s = drawn(data, fill, line, width, turn, scale);
    double sum = 0;
    if (s) for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++) sum += ink(s, x, y);
    if (s && s->w != 200) sum *= 200.0 / s->w * 200.0 / s->w;
    SDL_DestroySurface(s);
    return sum;
}

#define NEAR(value, wanted, within) do { double v_ = (value); if (fabs(v_ - (wanted)) > (within)) { \
    fprintf(stderr, "FAIL %d: %s = %.3f, wanted %.3f\n", __LINE__, #value, v_, (double)(wanted)); failures++; } } while (0)

int main(void) {
    SDL_setenv_unsafe("KUI_HEADLESS", "1", 1);
    const unsigned black = 0x000000FF;
    /* Areas are exact to well under a pixel per edge, whatever the sides' positions and slopes. */
    NEAR(area("M10 10H90V90H10Z", black, 0, 0, 0, 1), 6400, 1);
    NEAR(area("M10.3 10.6H90.55V90.2H10.3Z", black, 0, 0, 0, 1), 80.25 * 79.6, 4);
    NEAR(area("M10 10L90 40L30 90Z", black, 0, 0, 0, 1), 0.5 * fabs(80.0 * 80 - 20.0 * 30), 8);
    NEAR(area("M50 10A40 40 0 1 1 49.99 10Z", black, 0, 0, 0, 1), M_PI * 1600, 10);
    NEAR(area("M10 10H90V90H10Z", black, 0, 0, 0.5, 1), 6400, 12);
    NEAR(area("M10 10H90V90H10Z", black, 0, 0, 0, 0.5), 1600, 4);
    /* Two subpaths of the same direction union; opposite directions cut a hole. */
    NEAR(area("M10 10H60V60H10ZM30 30H90V90H30Z", black, 0, 0, 0, 1), 2500 + 3600 - 900, 4);
    NEAR(area("M10 10H90V90H10ZM30 30V70H70V30Z", black, 0, 0, 0, 1), 6400 - 1600, 4);
    /* Self-crossing outlines, a bow tie. */
    NEAR(area("M10 10L90 90V10L10 90Z", black, 0, 0, 0, 1), 3200, 12);
    /* Strokes: round ends, closed rings, and no darker overlap when translucent. */
    NEAR(area("M20 50H80", 0, black, 10, 0, 1), 600 + M_PI * 25, 4);
    NEAR(area("M20 20L80 80", 0, black, 10, 0, 1), 10 * hypot(60, 60) + M_PI * 25, 8);
    NEAR(area("M20 20H80V80H20Z", 0, black, 10, 0, 1), 70 * 70 - (4 - M_PI) * 25 - 50 * 50, 4);
    NEAR(area("M50 50", 0, black, 20, 0, 1), 0, 0.01); /* a lone move draws nothing */
    SDL_Surface *cross = drawn("M20 20L80 80L20 80L80 20", 0, 0x00000080, 12, 0, 1);
    if (cross) {
        double most = 0;
        for (int y = 0; y < cross->h; y++) for (int x = 0; x < cross->w; x++) most = fmax(most, ink(cross, x, y));
        NEAR(most, 128 / 255.0, 0.01);
        SDL_DestroySurface(cross);
    }
    /* A solid interior has no seams between its slabs. */
    SDL_Surface *disc = drawn("M50 10C72 10 90 28 90 50S72 90 50 90S10 72 10 50S28 10 50 10Z", 0x00000080, 0, 0, 0.3, 1);
    if (disc) {
        double k = disc->w / 200.0, low = 1, high = 0;
        for (int y = (int)(75 * k); y < 125 * k; y++) for (int x = (int)(75 * k); x < 125 * k; x++) {
            low = fmin(low, ink(disc, x, y));
            high = fmax(high, ink(disc, x, y));
        }
        CHECK(high - low < 0.005);
        SDL_DestroySurface(disc);
    }
    KuiApp app = kui_app_create("shape", 100, 100, KUI_APP_HEADLESS);
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root"), shape = kui_node(app, KUI_PATH, root, "shape");
    CHECK(kui_node_shape(app, shape, "", 1));
    CHECK(kui_node_shape(app, shape, " \n", 1));
    CHECK(!kui_node_shape(app, shape, "hello", 1));
    CHECK(!kui_node_shape(app, shape, "M0 0L1 1'/>", 1));
    CHECK(!kui_node_shape(app, shape, "M0 0L1 1", NAN));
    CHECK(!kui_node_shape(app, root, "M0 0L1 1", 1));
    kui_frame_end(app);
    kui_app_destroy(app);
    if (failures == 0) printf("shape: ok\n");
    return failures != 0;
}
