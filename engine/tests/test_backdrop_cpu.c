#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

/* A 200x120 root holding one 40x30 filled box at (10, 10). Tests set the child's backdrop style. */
static KuiAppRec *make_page(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (app == NULL) return NULL;
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app->nodes == NULL) {
        free(app);
        return NULL;
    }
    app->width = 200.0;
    app->height = 120.0;
    app->root = 0;
    app->focused = -1;
    app->nodes[0] = (KuiNodeRec){.used = true, .kind = KUI_BOX, .parent = -1, .first_child = 1,
                                 .next_sibling = -1, .x = 0, .y = 0, .w = 200, .h = 120,
                                 .style.opacity = 1};
    app->nodes[1] = (KuiNodeRec){.used = true, .kind = KUI_BOX, .parent = 0, .first_child = -1,
                                 .next_sibling = -1, .x = 10, .y = 10, .w = 40, .h = 30,
                                 .style.opacity = 1, .style.fill = 0xff0000ff};
    app->node_count = 2;
    return app;
}

static void free_page(KuiAppRec *app) {
    free(app->quads);
    free(app->clip_chains);
    free(app->nodes);
    free(app);
}

/* The index of the only quad of this kind, or -1 when there are none or several. */
static int only_quad(const KuiAppRec *app, int count, int kind) {
    int found = -1;
    for (int i = 0; i < count; i++) {
        if (app->quads[i].kind != kind) continue;
        if (found >= 0) return -1;
        found = i;
    }
    return found;
}

static void blur_and_saturate(void) {
    KuiAppRec *app = make_page();
    if (app == NULL) { failures++; return; }
    app->nodes[1].style.backdrop_blur = 6.0;
    app->nodes[1].style.backdrop_saturate = 0.35;
    app->nodes[1].style.has_backdrop_saturate = true;
    int count = kui_render_collect(app);
    int marker = only_quad(app, count, KUI_QUAD_BACKDROP_FILTER);
    int fill = only_quad(app, count, 0);
    CHECK(marker >= 0);
    CHECK(fill >= 0);
    if (marker >= 0 && fill >= 0) {
        const KuiQuad *quad = &app->quads[marker];
        /* The marker sits under the fill, so the fill paints over the blurred backdrop. */
        CHECK(marker < fill);
        CHECK(fabsf(quad->softness - 6.0f) < 1e-4f);
        /* Saturate is carried by the colour matrix: its diagonal is 0.213 + 0.787 s, 0.715 + 0.285 s and
         * 0.072 + 0.928 s, and the offset is zero. */
        CHECK(fabsf(quad->color2[0] - (0.213f + 0.787f * 0.35f)) < 1e-4f);
        CHECK(fabsf(quad->border[0] - (0.715f + 0.285f * 0.35f)) < 1e-4f);
        CHECK(fabsf(quad->gradient[0] - (0.072f + 0.928f * 0.35f)) < 1e-4f);
        CHECK(fabsf(quad->points[0]) < 1e-4f);
        /* The marker covers the border box plus the one-pixel anti-aliasing pad. */
        CHECK(fabsf(quad->x - 9.0f) < 1e-4f);
        CHECK(fabsf(quad->y - 9.0f) < 1e-4f);
        CHECK(fabsf(quad->w - 42.0f) < 1e-4f);
        CHECK(fabsf(quad->h - 32.0f) < 1e-4f);
        CHECK(fabsf(quad->color[3] - 1.0f) < 1e-4f);
    }
    free_page(app);
}

static void saturate_only(void) {
    KuiAppRec *app = make_page();
    if (app == NULL) { failures++; return; }
    app->nodes[1].style.backdrop_saturate = 1.8;
    app->nodes[1].style.has_backdrop_saturate = true;
    int count = kui_render_collect(app);
    int marker = only_quad(app, count, KUI_QUAD_BACKDROP_FILTER);
    CHECK(marker >= 0);
    if (marker >= 0) {
        CHECK(fabsf(app->quads[marker].softness) < 1e-4f);
        CHECK(fabsf(app->quads[marker].color2[0] - (0.213f + 0.787f * 1.8f)) < 1e-4f);
        CHECK(fabsf(app->quads[marker].border[0] - (0.715f + 0.285f * 1.8f)) < 1e-4f);
        CHECK(fabsf(app->quads[marker].gradient[0] - (0.072f + 0.928f * 1.8f)) < 1e-4f);
    }
    free_page(app);
}

static void no_filter_no_marker(void) {
    KuiAppRec *app = make_page();
    if (app == NULL) { failures++; return; }
    int count = kui_render_collect(app);
    CHECK(only_quad(app, count, KUI_QUAD_BACKDROP_FILTER) < 0);
    free_page(app);
    app = make_page();
    if (app == NULL) { failures++; return; }
    /* Saturate of exactly 1 and no blur leave the backdrop unchanged, so no marker is emitted. */
    app->nodes[1].style.backdrop_saturate = 1.0;
    app->nodes[1].style.has_backdrop_saturate = true;
    count = kui_render_collect(app);
    CHECK(only_quad(app, count, KUI_QUAD_BACKDROP_FILTER) < 0);
    free_page(app);
    /* A NaN or negative blur is neutral, as the prop setter treats it. */
    app = make_page();
    if (app == NULL) { failures++; return; }
    app->nodes[1].style.backdrop_blur = NAN;
    count = kui_render_collect(app);
    CHECK(only_quad(app, count, KUI_QUAD_BACKDROP_FILTER) < 0);
    free_page(app);
    app = make_page();
    if (app == NULL) { failures++; return; }
    app->nodes[1].style.backdrop_blur = -3.0;
    count = kui_render_collect(app);
    CHECK(only_quad(app, count, KUI_QUAD_BACKDROP_FILTER) < 0);
    free_page(app);
}

static void opacity_scales_the_composite(void) {
    KuiAppRec *app = make_page();
    if (app == NULL) { failures++; return; }
    app->nodes[1].style.backdrop_blur = 4.0;
    app->nodes[1].style.opacity = 0.5;
    int count = kui_render_collect(app);
    int marker = only_quad(app, count, KUI_QUAD_BACKDROP_FILTER);
    CHECK(marker >= 0);
    if (marker >= 0) {
        CHECK(fabsf(app->quads[marker].color[3] - 0.5f) < 0.01f);
    }
    free_page(app);
    /* A translucent parent fades the composite of an opaque child. */
    app = make_page();
    if (app == NULL) { failures++; return; }
    app->nodes[0].style.opacity = 0.5;
    app->nodes[1].style.backdrop_blur = 4.0;
    count = kui_render_collect(app);
    marker = only_quad(app, count, KUI_QUAD_BACKDROP_FILTER);
    CHECK(marker >= 0);
    if (marker >= 0) {
        CHECK(fabsf(app->quads[marker].color[3] - 0.5f) < 0.01f);
    }
    free_page(app);
}

int main(void) {
    blur_and_saturate();
    saturate_only();
    no_filter_no_marker();
    opacity_scales_the_composite();
    if (failures) {
        fprintf(stderr, "%d backdrop filter checks failed\n", failures);
        return 1;
    }
    return 0;
}
