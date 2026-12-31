#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app == NULL || !kui_text_init_fonts(app)) {
        fprintf(stderr, "font initialization failed\n");
        return 1;
    }
    double width, height, width2, height2;
    kui_text_measure(app, "same text", 20, &width, &height);
    kui_text_measure(app, "same text", 20, &width2, &height2);
    CHECK(width == width2 && height == height2);
    CHECK(app->measure_hits == 1);
    app->text_line_height = 2.0;
    kui_text_measure(app, "same text", 20, &width2, &height2);
    CHECK(width2 == width && height2 == 40.0);
    app->text_line_height = 0.0;

    /* A fixed-strike emoji occupies one logical cell, even on a Retina display. */
    app->render_scale = 2;
    kui_text_measure(app, "👋", 17, &width, &height);
    CHECK(width > 0 && width < 26);
    app->render_scale = 1;
    /* A text symbol with the emoji selector takes the colour font, as a plain emoji does. */
    kui_text_measure(app, "\xF0\x9F\xA7\xA1", 17, &width, &height);
    if (app->faces[KUI_FACE_COLOR_EMOJI] != NULL) {
        kui_text_measure(app, "\xE2\x9D\xA4\xEF\xB8\x8F", 17, &width2, &height2);
        CHECK(width2 == width);
    }

#if defined(__APPLE__)
    /* Apple's rounded letters take as much room as its plain ones, within a hundredth. */
    KuiTextOutline round = kui_text_outline(app, "First conversations", 34.0, "ui-rounded", 600, false, 0.0);
    KuiTextOutline plain = kui_text_outline(app, "First conversations", 34.0, "system-ui", 600, false, 0.0);
    if (fabs(round.width / plain.width - 1.0) >= 0.01) fprintf(stderr, "rounded %f, plain %f\n", round.width, plain.width);
    CHECK(fabs(round.width / plain.width - 1.0) < 0.01);
    free(round.points);
    free(plain.points);

    /* A stress mark sits over the middle of its letter and clear of it. The font has no place for it. */
    const char *families[] = {"ui-rounded", "system-ui"};
    for (int f = 0; f < 2; f++) {
        for (double size = 11.0; size <= 44.0; size *= 4.0) {
            double box[2][3]; /* left, right and top of the ink of the letter, and of the letter with its mark */
            double mark_left = INFINITY, mark_right = -INFINITY, mark_bottom = -INFINITY;
            for (int marked = 0; marked < 2; marked++) {
                KuiTextOutline ink = kui_text_outline(app, marked ? "\xD0\xBE\xCC\x81" : "\xD0\xBE", size, families[f], 600, false, 0.0);
                box[marked][0] = box[marked][2] = INFINITY;
                box[marked][1] = -INFINITY;
                for (int p = 0; p < ink.count; p += ink.points[p] == KUI_OUTLINE_CURVE ? 8 : 4) {
                    int points = ink.points[p] == KUI_OUTLINE_CURVE ? 3 : 1;
                    for (const float *at = &ink.points[p + 2]; points > 0; points--, at += 2) {
                        box[marked][0] = fmin(box[marked][0], at[0]);
                        box[marked][1] = fmax(box[marked][1], at[0]);
                        box[marked][2] = fmin(box[marked][2], at[1]);
                        if (!marked || at[1] >= box[0][2] - size * 0.02) continue;
                        mark_left = fmin(mark_left, at[0]);
                        mark_right = fmax(mark_right, at[0]);
                        mark_bottom = fmax(mark_bottom, at[1]);
                    }
                }
                free(ink.points);
            }
            double off = (mark_left + mark_right - box[0][0] - box[0][1]) / 2.0 / size, gap = (box[0][2] - mark_bottom) / size;
            if (!(fabs(off) < 0.03) || !(gap > 0.06 && gap < 0.14)) fprintf(stderr, "%s %g: off by %f, gap %f\n", families[f], size, off, gap);
            CHECK(fabs(off) < 0.03);
            CHECK(gap > 0.06 && gap < 0.14);
        }
    }
#endif

    const char *paragraph = "One two three four five six seven eight nine ten.";
    kui_text_measure_width(app, paragraph, 18, 90.0, &width, &height);
    kui_text_measure_width(app, paragraph, 18, 300.0, &width2, &height2);
    CHECK(height > height2);
    CHECK(width <= 90.0 && width2 <= 300.0);
    unsigned long long hits = app->measure_hits;
    kui_text_measure_width(app, paragraph, 18, 90.0, &width2, &height2);
    CHECK(width2 == width && height2 == height);
    CHECK(app->measure_hits == hits + 1);

    char long_text[600];
    memset(long_text, 'a', sizeof(long_text) - 1);
    long_text[sizeof(long_text) - 1] = '\0';
    kui_text_measure_width(app, long_text, 18, 120.0, &width, &height);
    hits = app->measure_hits;
    kui_text_measure_width(app, long_text, 18, 120.0, &width2, &height2);
    CHECK(app->measure_hits == hits + 1);

    double first = kui_text_caret_offset(app, "Wi", 20, 1);
    CHECK(kui_text_index_at_offset(app, "Wi", 20, first * 0.1) == 0);
    CHECK(kui_text_index_at_offset(app, "Wi", 20, first * 0.9) == 1);
    CHECK(kui_text_index_at_offset(app, "Wi", 20, 10000.0) == 2);
    CHECK(kui_text_caret_offset(app, "éx", 20, 1) == 0.0);
    first = kui_text_caret_offset(app, "éx", 20, 2);
    CHECK(kui_text_index_at_offset(app, "éx", 20, first * 0.9) == 2);

    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.x = 30.0;
    node.y = 40.0;
    node.w = 180.0;
    node.h = 200.0;
    node.style.font_size = 20.0;
    node.style.line_height = 1.5;
    node.text = "Alpha\nBeta\n";
    double cx, cy, ch;
    kui_text_node_caret(app, &node, 6, &cx, &cy, &ch);
    CHECK(cx == 30.0 && cy == 70.0 && ch == 30.0);
    kui_text_node_caret(app, &node, 11, &cx, &cy, &ch);
    CHECK(cx == 30.0 && cy == 100.0);
    CHECK(kui_text_node_index(app, &node, 30.0, 72.0) == 6);
    CHECK(kui_text_node_index(app, &node, 999.0, 72.0) == 10);
    CHECK(kui_text_node_ranges(app, &node, 1, 9) == 2);
    CHECK(app->range_rects[1][1] == 70.0f);
    CHECK(app->range_rects[0][3] == 30.0f);
    CHECK(app->range_rects[0][2] > 0 && app->range_rects[1][2] > 0);
    CHECK(kui_text_node_ranges(app, &node, 9, 1) == 2);

    node.text = "Alpha Beta Gamma Delta";
    node.w = 80.0;
    kui_text_node_caret(app, &node, 6, &cx, &cy, &ch);
    CHECK(cx == node.x && cy > node.y);
    CHECK(kui_text_node_index(app, &node, cx, cy + 1.0) == 6);
    CHECK(kui_text_node_ranges(app, &node, 1, 21) >= 3);
    node.style.text_align = 2;
    double end_x, end_y, end_h;
    kui_text_node_caret(app, &node, 5, &end_x, &end_y, &end_h);
    CHECK(fabs(end_x - (node.x + node.w)) < 0.1);

    node.kind = KUI_INPUT;
    node.w = 180.0;
    node.h = 44.0;
    node.style.text_align = 0;
    node.style.line_height = 0;
    node.secure = true;
    node.text = "é中x";
    kui_text_node_caret(app, &node, 2, &cx, &cy, &ch);
    kui_text_node_caret(app, &node, 5, &end_x, &end_y, &end_h);
    double star = kui_text_caret_offset(app, "•••", 20, 3);
    CHECK(fabs(cx - (node.x + 10.0 + star)) < 0.1);
    CHECK(fabs(end_x - (node.x + 10.0 + 2.0 * star)) < 0.1);
    CHECK(kui_text_node_index(app, &node, cx, cy + 1.0) == 2);
    CHECK(kui_text_node_index(app, &node, end_x, cy + 1.0) == 5);
    CHECK(kui_text_node_ranges(app, &node, 0, 5) == 1);
    CHECK(fabs(app->range_rects[0][2] - 2.0 * star) < 0.1);

    /* Multiline inputs use the same wrapped, scrolled geometry for painting,
     * pointer hits, selection rectangles and IME candidate placement. */
    node.secure = false;
    node.multiline = true;
    node.w = 150.0;
    node.h = 80.0;
    node.style.line_height = 1.5;
    node.text = "Alpha\né中\nBeta\nGamma\n";
    node.caret_index = (int)strlen(node.text);
    kui_text_node_caret(app, &node, node.caret_index, &cx, &cy, &ch);
    CHECK(cx == node.x + 10 && cy + ch <= node.y + node.h - 10 + 0.01);
    CHECK(kui_text_node_index(app, &node, cx, cy + 1) == node.caret_index);
    node.caret_index = 8; /* after é, a UTF-8 byte boundary on the second line */
    kui_text_node_caret(app, &node, 8, &cx, &cy, &ch);
    CHECK(cy == node.y + 40.0 && ch == 30.0);
    CHECK(kui_text_node_index(app, &node, cx, cy + 1) == 8);
    CHECK(kui_text_node_ranges(app, &node, 0, 16) >= 3);
    node.text = "Alpha Beta Gamma Delta";
    node.caret_index = 0;
    kui_text_node_caret(app, &node, 11, &cx, &cy, &ch);
    CHECK(cy > node.y + 10);
    CHECK(kui_text_node_index(app, &node, cx, cy + 1) == 11);

    node.text = "abTAIL";
    node.caret_index = 2;
    node.selection_start = 2;
    node.selection_end = 6;
    strcpy(node.preedit, "界\nline\nlast");
    node.preedit_caret = (int)strlen(node.preedit);
    int ranges = kui_text_node_preedit_geometry(app, &node, &cx, &cy, &ch);
    CHECK(ranges == 3 && cy + ch <= node.y + node.h - 10 + 0.01);
    KuiNodeRec composed = node;
    composed.text = "ab界\nline\nlast";
    composed.preedit[0] = '\0';
    composed.caret_index = (int)strlen(composed.text);
    kui_text_node_caret(app, &composed, composed.caret_index, &end_x, &end_y, &end_h);
    CHECK(fabs(cx - end_x) < 0.01 && cy == end_y && ch == end_h);
    KuiQuad ime_quads[64], composed_quads[64];
    int ime_count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, ime_quads, 64);
    int composed_count = kui_text_node_emit(app, &composed, 0xFFFFFFFFu, composed_quads, 64);
    CHECK(ime_count == composed_count && ime_count > 5);
    for (int i = 0; i < ime_count && i < composed_count; i++) {
        CHECK(ime_quads[i].x == composed_quads[i].x && ime_quads[i].y == composed_quads[i].y);
    }
    node.multiline = false;
    node.preedit[0] = '\0';
    node.selection_start = node.selection_end = 0;

    node.text = "Alpha\r\nBeta";
    node.kind = KUI_TEXT;
    node.secure = false;
    node.style.line_height = 1.5;
    kui_text_node_caret(app, &node, 7, &cx, &cy, &ch);
    CHECK(cx == node.x && cy == node.y + 30.0);

    char filled[4000];
    memset(filled, '\n', sizeof(filled) - 1);
    filled[sizeof(filled) - 1] = '\0';
    node.text = filled;
    kui_text_node_caret(app, &node, (int)sizeof(filled) - 1, &cx, &cy, &ch);
    CHECK(cy == node.y + (sizeof(filled) - 1) * 30.0);

    KuiQuad *glyphs = calloc(3000, sizeof(*glyphs));
    CHECK(glyphs != NULL);
    if (glyphs != NULL) {
        node.text = "Alpha\nBeta";
        int count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, glyphs, 3000);
        CHECK(count == 9);
        CHECK(glyphs[5].y > glyphs[0].y + 20.0f);
        memset(filled, 'x', 600);
        filled[600] = '\0';
        node.text = filled;
        node.kind = KUI_INPUT;
        count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, glyphs, 3000);
        CHECK(count == 600);
        node.secure = true;
        node.text = "é中x";
        count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, glyphs, 3000);
        CHECK(count == 3);
        node.secure = false;
        node.text = "abcd";
        strcpy(node.preedit, "XY");
        node.caret_index = 2;
        count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, glyphs, 3000);
        CHECK(count == 6); /* ab + XY + cd: suffix moves after the composition. */
        for (int i = 1; i < count; i++) CHECK(glyphs[i].x > glyphs[i - 1].x);
        node.selection_start = 1;
        node.selection_end = 3;
        count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, glyphs, 3000);
        CHECK(count == 4); /* a + XY + d: composition replaces the selection. */
        node.preedit[0] = '\0';
        node.secure = true;
        node.text = "é中x";
        free(glyphs);
    }

    /* The renderer and tree writer can be tested without creating a GPU. */
    node.used = true;
    node.first_child = node.last_child = node.next_sibling = -1;
    node.style.opacity = 1.0;
    node.style.text_color = 0xFFFFFFFFu;
    node.selection_start = 0;
    node.selection_end = 5;
    node.caret_visible = true;
    node.caret_index = 5;
    node.preedit[0] = '\0';
    app->nodes[0] = node;
    app->node_count = 1;
    app->root = 0;
    app->focused = -1;
    app->width = 400;
    app->height = 240;
    app->render_scale = 1.0;
    // Force overflow on the first new glyph. Even a single static frame
    // must contain the same glyphs as the subsequent warm-cache frame.
    int old_width = app->atlas_width;
    for (int i = 0; i < app->glyph_capacity; i++) app->glyphs[i].used = false;
    app->glyph_count = 0;
    for (int i = 0; i < app->text_emit_capacity; i++) app->text_emit_cache[i].used = false;
    app->text_emit_count = 0;
    app->atlas_shelf_y = app->atlas_height;
    int first_count = kui_render_collect(app);
    CHECK(first_count > 3);
    CHECK(app->atlas_width > old_width && !app->atlas_grow);
    CHECK(first_count == kui_render_collect(app));
    /* From 1024 on a full atlas starts over first, and grows only if the screen refills it soon. */
    int full = 0;
    for (int size = app->atlas_width; size < 1024; size = app->atlas_width) {
        app->atlas_shelf_y = app->atlas_height;
        app->atlas_grow = true;
        CHECK(kui_text_frame_begin(app) && app->atlas_width == size * 2 && app->atlas_height == size * 2);
    }
    full = app->atlas_width;
    app->frame = 5000;
    app->atlas_grow = true;
    CHECK(kui_text_frame_begin(app) && app->atlas_width == full && app->atlas_height == full);
    app->frame = 5010;
    app->atlas_grow = true;
    CHECK(kui_text_frame_begin(app) && app->atlas_width == full && app->atlas_height == full * 2);
    app->atlas_grow = true;
    CHECK(kui_text_frame_begin(app) && app->atlas_width == full * 2 && app->atlas_height == full * 2);
    CHECK(!kui_text_frame_begin(app));
    CHECK(first_count == kui_render_collect(app));
    CHECK(fabs(app->quads[0].w - 2.0 * star) < 0.1);
    unsigned long long allocations = app->render_allocs;
    kui_render_collect(app);
    CHECK(app->render_allocs == allocations);
    strcpy(app->nodes[0].preedit, "secret-preedit");
    kui_render_collect(app);
    char tree_path[1024];
    snprintf(tree_path, sizeof(tree_path), "%s/kui-text-cpu-tree.json",
             getenv("TMPDIR") != NULL ? getenv("TMPDIR") : "/tmp");
    CHECK(kui_write_tree(app, tree_path) == 1);
    FILE *tree = fopen(tree_path, "rb");
    CHECK(tree != NULL);
    if (tree != NULL) {
        char contents[8192];
        size_t length = fread(contents, 1, sizeof(contents) - 1, tree);
        contents[length] = '\0';
        fclose(tree);
        CHECK(strstr(contents, "secret-preedit") == NULL);
        CHECK(strstr(contents, "é中x") == NULL);
        remove(tree_path);
    }

    for (int i = 0; i < 600; i++) {
        char text[32];
        snprintf(text, sizeof(text), "eviction %d", i);
        kui_text_measure(app, text, 12 + i % 9, &width, &height);
        CHECK(width > 0.0 && height > 0.0);
    }
    kui_text_measure(app, "same text", 20, &width, &height);
    CHECK(width > 0.0 && height > 0.0);

    /* A letter-spaced line laid out at its own max-content width, which layout hands back as a
     * float a few millionths short, stays on one line (forms-4's em dashes wrapped). */
    app->text_letter_spacing = 3.2;
    const char *dashed = "\xE2\x80\x94SPACE\xE2\x80\x94";
    kui_text_measure_width(app, dashed, 34, 0.0, &width, &height);
    kui_text_measure_width(app, dashed, 34, (double)nextafterf((float)width, 0.0f), &width2, &height2);
    CHECK(height2 == height);
    app->text_letter_spacing = 0.0;

    /* A blurred text shadow draws each glyph from a mask blurred once and padded by three sigma. */
    KuiNodeRec shadowed = {0};
    shadowed.kind = KUI_TEXT;
    shadowed.w = 200.0;
    shadowed.h = 40.0;
    shadowed.style.font_size = 20.0;
    shadowed.text = "I";
    KuiQuad sharp[4], soft[4];
    int sharp_count = kui_text_node_emit(app, &shadowed, 0xFFFFFFFF, sharp, 4);
    app->text_blur_q = 32; /* text-shadow blur 8px: sigma 4px, padded 12px a side */
    int soft_count = kui_text_node_emit(app, &shadowed, 0xFFFFFFFF, soft, 4);
    app->text_blur_q = 0;
    CHECK(sharp_count == 1 && soft_count == 1);
    if (sharp_count == 1 && soft_count == 1) {
        CHECK(fabs((soft[0].w - sharp[0].w) - 24.0) < 1.0);
        CHECK(fabs((sharp[0].x - soft[0].x) - 12.0) < 1.0);
        CHECK(soft[0].u0 != sharp[0].u0 || soft[0].v0 != sharp[0].v0);
    }

    /* Text in a box scaled 2x rasterises at twice the density: same layout box, a glyph with twice
     * the atlas pixels, so the stretched quad stays sharp (tooltips-4's panel). */
    KuiQuad boosted[4];
    /* A wide glyph, so the rasteriser's one-pixel antialiased edge does not dominate the ratio. */
    shadowed.text = "W";
    sharp_count = kui_text_node_emit(app, &shadowed, 0xFFFFFFFF, sharp, 4);
    app->text_raster_boost = 2.0;
    int boosted_count = kui_text_node_emit(app, &shadowed, 0xFFFFFFFF, boosted, 4);
    app->text_raster_boost = 1.0;
    CHECK(boosted_count == 1);
    if (sharp_count == 1 && boosted_count == 1) {
        if (getenv("KUI_TEST_VERBOSE"))
            fprintf(stderr, "boost sharp %.2fx%.2f uv %.4f %.4f boosted %.2fx%.2f uv %.4f %.4f\n", sharp[0].w, sharp[0].h,
                    sharp[0].u1 - sharp[0].u0, sharp[0].v1 - sharp[0].v0, boosted[0].w, boosted[0].h,
                    boosted[0].u1 - boosted[0].u0, boosted[0].v1 - boosted[0].v0);
        CHECK(fabs(boosted[0].w - sharp[0].w) < 1.0 && fabs(boosted[0].h - sharp[0].h) < 1.0);
        double sharp_texels = (sharp[0].u1 - sharp[0].u0) * (sharp[0].v1 - sharp[0].v0);
        double boosted_texels = (boosted[0].u1 - boosted[0].u0) * (boosted[0].v1 - boosted[0].v0);
        CHECK(boosted_texels > sharp_texels * 3.0);
    }
    /* Unchanged text comes from the cache at any size. A size like 13.6 missed on every frame. */
    KuiNodeRec fractional = shadowed;
    fractional.style.font_size = 13.6;
    fractional.text = "D";
    CHECK(kui_text_node_emit(app, &fractional, 0xFFFFFFFF, sharp, 4) == 1);
    for (int i = 0; i < app->text_emit_capacity; i++) {
        KuiTextEmitCache *entry = &app->text_emit_cache[i];
        if (entry->used && entry->count == 1) entry->quads[0].w = 777.0f;
    }
    CHECK(kui_text_node_emit(app, &fractional, 0xFFFFFFFF, sharp, 4) == 1 && sharp[0].w == 777.0f);

    kui_text_shutdown(app);
    free(app->quads);
    free(app);
    if (failures == 0) puts("text CPU tests passed");
    return failures == 0 ? 0 : 1;
}
