#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (!app) return 1;
    app->nodes = calloc(KUI_MAX_NODES, sizeof(KuiNodeRec));
    if (!app->nodes) { free(app); return 1; }
    app->node_capacity = KUI_MAX_NODES;
    app->node_count = 5;
    app->root = 0;
    app->width = 900;
    app->height = 600;
    for (int i = 0; i < 5; ++i) {
        app->nodes[i].used = true;
        app->nodes[i].text = "";
        app->nodes[i].kind = KUI_COLUMN;
        app->nodes[i].parent = i - 1;
        app->nodes[i].first_child = i < 4 ? i + 1 : -1;
        app->nodes[i].next_sibling = -1;
        KuiStyle *style = &app->nodes[i].style;
        style->flex_basis = -1.0;
        style->left = style->right = style->top = style->bottom = NAN;
        style->left_percent = style->top_percent = NAN;
        style->aspect_ratio = 0.0;
    }
    app->nodes[3].first_child = -1;
    app->nodes[3].next_sibling = 4;
    app->nodes[4].parent = 2;
    KuiStyle *parent = &app->nodes[1].style;
    KuiStyle *child = &app->nodes[2].style;
    KuiStyle *nested = &app->nodes[3].style;
    KuiStyle *zero = &app->nodes[4].style;
    child->has_width_percent = true; child->width_percent = 80;
    child->has_max_width_percent = true; child->max_width_percent = 50;
    child->has_height_percent = true; child->height_percent = 50;
    child->has_min_height_percent = true; child->min_height_percent = 60;
    nested->has_width_percent = true; nested->width_percent = 50;
    nested->has_height_percent = true; nested->height_percent = 25;
    zero->has_width_percent = zero->has_height_percent = true;
    for (int frame = 0; frame < 2; ++frame) {
        parent->width = frame == 0 ? 400 : 600;
        parent->height = frame == 0 ? 200 : 300;
        kui_layout(app);
        CHECK(fabs(app->nodes[2].w - parent->width * .5) < .001);
        CHECK(fabs(app->nodes[2].h - parent->height * .6) < .001);
        CHECK(fabs(app->nodes[3].w - parent->width * .25) < .001);
        CHECK(fabs(app->nodes[3].h - parent->height * .15) < .001);
        CHECK(app->nodes[4].w == 0.0 && app->nodes[4].h == 0.0);
    }
    kui_layout_shutdown(app);
    free(app->nodes);
    free(app);
    if (!failures) puts("percentage layout passed");
    return failures != 0;
}
