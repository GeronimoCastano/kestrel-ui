/* A right-to-left window (mirror.c): its frame is the mirror image of the other one, and what the app reads stays
 * as the app wrote it. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 320, H = 200 };
static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode sized(KuiApp app, int kind, KuiNode parent, const char *key, double w, double h, uint32_t fill) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    kui_node_f32(app, node, KUI_PROP_FLEX_SHRINK, 0);
    if (fill) kui_node_color(app, node, KUI_PROP_FILL, fill);
    return node;
}

/* Something of each kind that has a left and a right. */
static void scene(KuiApp app, bool on) {
    kui_frame_begin(app);
    kui_app_mirror(app, on);
    KuiNode root = sized(app, KUI_COLUMN, 0, "root", W, H, 0x101418FF);
    kui_node_f32(app, root, KUI_PROP_PADDING_LEFT, 12);
    KuiNode row = sized(app, KUI_ROW, root, "row", W - 12, 60, 0);
    kui_node_f32(app, row, KUI_PROP_GAP, 8);
    KuiNode corner = sized(app, KUI_BOX, row, "corner", 50, 40, 0xFFAA00FF);
    kui_node_f32(app, corner, KUI_PROP_RADIUS_TL, 16);
    KuiNode edge = sized(app, KUI_BOX, row, "edge", 50, 40, 0x556677FF);
    kui_node_f32(app, edge, KUI_PROP_BORDER_LEFT, 6);
    kui_node_color(app, edge, KUI_PROP_BORDER_LEFT_COLOR, 0xFF0000FF);
    KuiNode shadow = sized(app, KUI_BOX, row, "shadow", 40, 40, 0xEEEEEEFF);
    kui_node_color(app, shadow, KUI_PROP_SHADOW_COLOR, 0xFF00FFFF);
    kui_node_f32(app, shadow, KUI_PROP_SHADOW_X, 5);
    kui_node_color(app, shadow, KUI_PROP_SHADOW2_COLOR, 0x00FF00FF);
    kui_node_f32(app, shadow, KUI_PROP_SHADOW2_X, 9);
    KuiNode fade = sized(app, KUI_BOX, row, "fade", 60, 40, 0);
    kui_node_i32(app, fade, KUI_PROP_GRADIENT_MODE, 1);
    kui_node_color(app, fade, KUI_PROP_GRADIENT_A, 0xFF0000FF);
    kui_node_color(app, fade, KUI_PROP_GRADIENT_B, 0x0000FFFF);
    kui_node_f32(app, fade, KUI_PROP_GRADIENT_ANGLE, 90);
    KuiNode stage = sized(app, KUI_BOX, root, "stage", 200, 50, 0x203040FF);
    KuiNode slid = sized(app, KUI_BOX, stage, "slid", 30, 20, 0x00AAFFFF);
    kui_node_f32(app, slid, KUI_PROP_TRANSLATE_X, 25);
    KuiNode view = sized(app, KUI_SCROLL, root, "view", 100, 40, 0x223322FF);
    KuiNode wide = sized(app, KUI_ROW, view, "wide", 300, 40, 0);
    sized(app, KUI_BOX, wide, "first", 60, 40, 0x44CC44FF);
    sized(app, KUI_BOX, wide, "second", 60, 40, 0xCC4444FF);
    KuiNode kept = sized(app, KUI_ROW, root, "kept", 90, 20, 0);
    kui_node_i32(app, kept, KUI_PROP_MIRROR, KUI_MIRROR_NEVER);
    sized(app, KUI_BOX, kept, "a", 30, 20, 0xFFFFFFFF);
    sized(app, KUI_BOX, kept, "b", 60, 20, 0x888888FF);
    kui_frame_end(app);
}

static KuiNodeRec *record(KuiApp app, const char *key) {
    return &kui_internal_app(app)->nodes[kui_node_index(kui_internal_app(app), key)];
}

static double x_of(KuiApp app, const char *key) { return kui_node_x(app, kui_node_find(app, key)); }

static bool near(double a, double b) { return fabs(a - b) < 0.01; }

static void draw(KuiApp handle, unsigned char *pixels) {
    KuiAppRec *app = kui_internal_app(handle);
    memset(pixels, 0, (size_t)W * H * 4);
    kui_raster_quads(app, pixels, W, H, app->quads, kui_render_collect(app));
}

static void wheel(KuiApp handle, double dx) {
    KuiAppRec *app = kui_internal_app(handle);
    const KuiNodeRec *view = record(handle, "view");
    char line[128];
    snprintf(line, sizeof(line), "{\"type\":\"scroll\",\"x\":%g,\"y\":%g,\"dx\":%g,\"dy\":0}", view->x + 5, view->y + 5, dx);
    CHECK(kui_test_event(handle, line));
    while (app->script_pos < app->script_count) kui_event_poll(handle, 0);
    CHECK(app->event_kind == KUI_EVENT_SCROLL);
}

int main(void) {
    KuiApp plain = kui_app_create("left to right", W, H, KUI_APP_HEADLESS);
    KuiApp turned = kui_app_create("right to left", W, H, KUI_APP_HEADLESS);
    if (!plain || !turned) return 1;
    scene(plain, false);
    scene(turned, true);

    static const char *keys[] = {"row", "corner", "edge", "shadow", "fade", "stage", "slid", "view", "first", "kept"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        const KuiNodeRec *a = record(plain, keys[i]), *b = record(turned, keys[i]);
        CHECK(near(b->x, W - a->x - a->w) && near(b->y, a->y) && near(b->w, a->w));
        /* The app reads what it laid out. */
        CHECK(near(x_of(turned, keys[i]), x_of(plain, keys[i])));
        /* The place of a box on screen leads to it, and so does its place in the app's layout. */
        double y = a->y + a->h / 2;
        CHECK(kui_node_contains(turned, kui_node_find(turned, keys[i]), a->x + a->w / 2, y));
    }
    /* A kept row stands where the mirrored one puts it and keeps its order. */
    CHECK(near(record(turned, "a")->x, W - 12 - 90) && near(record(turned, "b")->x, W - 12 - 60));
    CHECK(near(x_of(turned, "a"), x_of(plain, "a")) && near(x_of(turned, "b"), x_of(plain, "b")));

    /* The frame, pixel for pixel. Rounded corners and edges may differ by a rounding step. The kept row does not turn. */
    unsigned char *left = malloc((size_t)W * H * 4), *right = malloc((size_t)W * H * 4);
    if (!left || !right) return 1;
    draw(plain, left);
    draw(turned, right);
    int kept_from = (int)record(plain, "kept")->y, seen = 0, wrong = 0;
    for (int y = 0; y < kept_from; y++)
        for (int x = 0; x < W; x++)
            for (int c = 0; c < 3; c++) {
                int a = left[(y * W + x) * 4 + c], b = right[(y * W + W - 1 - x) * 4 + c];
                seen += a > 40;
                wrong += abs(a - b) > 40;
            }
    CHECK(seen > 2000);
    if (wrong > 12) fprintf(stderr, "%d channels differ\n", wrong);
    CHECK(wrong <= 12);
    /* Drawing gives the styles back as the app wrote them. */
    CHECK(record(turned, "corner")->style.radius[0] == 16 && record(turned, "corner")->style.radius[1] == 0);
    CHECK(record(turned, "edge")->style.border[0] == 6 && record(turned, "shadow")->style.shadow_x == 5);

    /* A row wider than its box goes on to the left, so a wheel has to turn that way to reach the rest. */
    KuiAppRec *app = kui_internal_app(turned);
    CHECK(near(kui_node_max_scroll_x(turned, kui_node_find(turned, "view")), 200));
    wheel(turned, 1);
    scene(turned, true);
    CHECK(near(record(turned, "first")->x, W - 12 - 60));
    wheel(turned, -1);
    CHECK(near(kui_event_dx(turned), 1));
    scene(turned, true);
    CHECK(near(record(turned, "first")->x, W - 12 - 60 + 40) && near(x_of(turned, "first"), x_of(plain, "first")));
    wheel(turned, 1);
    CHECK(kui_mirror_arrows(app) && !kui_mirror_arrows(kui_internal_app(plain)));

    /* The next frame can run the other way again. */
    scene(turned, false);
    CHECK(near(record(turned, "corner")->x, 12) && !kui_mirror_arrows(app));
    draw(turned, right);
    CHECK(memcmp(left, right, (size_t)W * H * 4) == 0);
    free(left);
    free(right);
    kui_app_destroy(turned);
    kui_app_destroy(plain);
    if (!failures) puts("mirror tests passed");
    return failures != 0;
}
