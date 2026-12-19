#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiNode positioned(KuiApp app, int kind, KuiNode parent, const char *key,
                          int x, int y, int width, int height) {
    KuiNode node = kui_node(app, kind, parent, key);
    kui_node_i32(app, node, KUI_PROP_POSITION, 1);
    kui_node_f32(app, node, KUI_PROP_LEFT, x);
    kui_node_f32(app, node, KUI_PROP_TOP, y);
    kui_node_f32(app, node, KUI_PROP_WIDTH, width);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, height);
    return node;
}

static void nested_scroll(KuiApp app, int offset) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_BOX, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode outer = positioned(app, KUI_SCROLL, root, "outer", 10, 10, 160, 120);
    kui_node_f32(app, outer, KUI_PROP_SCROLL_X, 20);
    kui_node_f32(app, outer, KUI_PROP_SCROLL_Y, offset);
    KuiNode inner = positioned(app, KUI_SCROLL, outer, "inner", 40, 100, 100, 50);
    kui_node_f32(app, inner, KUI_PROP_SCROLL_X, 10);
    kui_node_f32(app, inner, KUI_PROP_SCROLL_Y, 30);
    KuiNode crop = positioned(app, KUI_BOX, inner, "crop", 20, 40, 45, 50);
    kui_node_flag(app, crop, KUI_FLAG_CLIP, true);
    KuiNode field = positioned(app, KUI_INPUT, crop, "field", 5, 0, 100, 60);
    kui_node_color(app, field, KUI_PROP_FILL, 0xFF0000FF);
    kui_node_text(app, field, "abcdef");
    /* A late child of an early sibling must stay behind the later sibling. */
    KuiNode under = positioned(app, KUI_BOX, root, "under", 220, 30, 60, 60);
    KuiNode top = positioned(app, KUI_BUTTON, root, "top", 220, 30, 60, 60);
    KuiNode behind = positioned(app, KUI_BUTTON, under, "behind", 0, 0, 60, 60);
    kui_node_i32(app, under, KUI_PROP_Z_INDEX, 5);
    kui_node_i32(app, top, KUI_PROP_Z_INDEX, 1);
    kui_frame_end(app);

    int y = 120 - offset;
    CHECK(kui_node_x(app, field) == 75 && kui_node_y(app, field) == 150);
    CHECK(kui_hit_test_node(app, 55, y + 3) == field);
    CHECK(kui_hit_test_node(app, 90, y + 3) == inner);
    CHECK(kui_hit_test_node(app, 55, y + 43) == outer);
    CHECK(kui_hit_test_node(app, 235, 45) == behind);
    double cx = kui_text_caret_x(app, field, 3), cy = kui_text_caret_y(app, field, 3);
    CHECK(cx >= 55 && cx < 100 && cy >= y && cy < y + 60);
    CHECK(kui_text_index_at(app, field, cx, cy + 2) == 3);

    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-nested-scroll-%llu.png",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    CHECK(surface != NULL);
    if (surface) {
        Uint8 r, g, b, a;
        CHECK(SDL_ReadSurfacePixel(surface, 55, y + 3, &r, &g, &b, &a));
        CHECK(r == 255 && g == 0 && b == 0);
        CHECK(SDL_ReadSurfacePixel(surface, 90, y + 3, &r, &g, &b, &a));
        CHECK(g == 255 && b == 255);
        CHECK(SDL_ReadSurfacePixel(surface, 55, y + 43, &r, &g, &b, &a));
        CHECK(g == 255 && b == 255);
        SDL_DestroySurface(surface);
    }
    remove(path);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("input test", 400, 300, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) {
        return 1;
    }
    kui_app_set_safe_area(app, 20.0, 0.0, 10.0, 12.0);
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode scroll = kui_node(app, KUI_SCROLL, root, "scroll");
    kui_node_f32(app, scroll, KUI_PROP_HEIGHT, 80.0);
    kui_node_f32(app, scroll, KUI_PROP_WIDTH, 300.0);
    KuiNode tall = kui_node(app, KUI_BUTTON, scroll, "tall");
    kui_node_text(app, tall, "Tall");
    kui_node_f32(app, tall, KUI_PROP_HEIGHT, 240.0);
    kui_node_f32(app, tall, KUI_PROP_WIDTH, 300.0);
    kui_node_msg(app, tall, 7);
    kui_frame_end(app);

    printf("scroll %.1f %.1f %.1f %.1f tall %.1f %.1f %.1f %.1f\n",
           kui_node_x(app, scroll), kui_node_y(app, scroll), kui_node_w(app, scroll), kui_node_h(app, scroll),
           kui_node_x(app, tall), kui_node_y(app, tall), kui_node_w(app, tall), kui_node_h(app, tall));
    CHECK(kui_node_y(app, root) == 20.0);
    CHECK(kui_node_h(app, root) == 270.0);
    CHECK(kui_hit_test_node(app, 20.0, 30.0) == tall);
    CHECK(kui_hit_test_node(app, 20.0, 150.0) == 0);
    kui_focus(app, tall);
    CHECK(kui_focused(app) == tall);

    kui_app_set_safe_area(app, 0, 0, 0, 0);
    nested_scroll(app, 70);
    nested_scroll(app, 80);
    nested_scroll(app, 80);
    kui_app_destroy(app);
    if (failures == 0) {
        printf("input tests passed\n");
        return 0;
    }
    return 1;
}
