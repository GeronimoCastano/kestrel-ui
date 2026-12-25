#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include FT_MULTIPLE_MASTERS_H

static int failures;
#if defined(__APPLE__)
#define KUI_TEST_APPLE 1
#else
#define KUI_TEST_APPLE 0
#endif
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

/* The ink a glyph renders, as the sum of its coverage, at the face's current size. */
static double glyph_ink(FT_Face face, unsigned int gid) {
    if (FT_Load_Glyph(face, gid, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) return -1.0;
    if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) return -1.0;
    FT_Bitmap *b = &face->glyph->bitmap;
    double sum = 0.0;
    for (unsigned int r = 0; r < b->rows; r++)
        for (unsigned int c = 0; c < b->width; c++) sum += b->buffer[r * b->pitch + c] / 255.0;
    return sum;
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (!app || !kui_text_init_fonts(app)) return 1;
    CHECK(app->faces[5] == NULL);
    CHECK(kui_family_face(app, 1) == 5);
    CHECK(app->faces[5] != NULL && strstr(app->faces[5]->family_name, "JetBrains") != NULL);
    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.w = 400; node.h = 80;
    node.style.font_size = 32;
    node.text = "Weight and width";
    double regular, bold, height, regular2;
    node.style.font_weight = 400;
    kui_text_measure_node_width(app, &node, 0, &regular, &height);
    node.style.font_family = 1;
    double mono;
    kui_text_measure_node_width(app, &node, 0, &mono, &height);
    CHECK(fabs(mono - regular) > 1.0);
    node.style.font_family = 0;
    unsigned long long misses = app->measure_misses;
    node.style.font_weight = 700;
    kui_text_measure_node_width(app, &node, 0, &bold, &height);
    CHECK(app->measure_misses == misses + 1);
    CHECK(bold != regular); /* Inter is a variable face; weight changes advances. */
    node.style.font_weight = 400;
    kui_text_measure_node_width(app, &node, 0, &regular2, &height);
    CHECK(regular2 == regular);
    CHECK(app->text_font_weight == 0);

    double w22, h22, w44, h44, w32, h32, w64, h64;
    kui_text_measure(app, "kestrel", 22, &w22, &h22);
    kui_text_measure(app, "kestrel", 44, &w44, &h44);
    kui_text_measure(app, "kestrel", 32, &w32, &h32);
    kui_text_measure(app, "kestrel", 64, &w64, &h64);
    fprintf(stderr, "w22 %.4f w44 %.4f w32 %.4f w64 %.4f\n", w22, w44, w32, w64);
    /* Inter's optical size is clamped at 32, so 32 and 64 share one design and
     * scale linearly; 26.6 advance rounding differs by platform. */
    CHECK(fabs(w64 - w32 * 2.0) < 0.5);
    /* font-optical-sizing:auto: 44px uses the tighter opsz=32 design, 22px
     * the opsz=22 instance, so the larger run is visibly narrower than 2x. */
    CHECK(w44 < w22 * 2.0 - 2.0);
    /* Blink rounds ascent, descent and line gap to device pixels. Inter 22px
     * is 21 + 5 at DPR 1 and 21.5 + 5.5 at DPR 2; 44px is 43 + 11. */
    CHECK(h22 == 26.0 && h44 == 54.0);
    app->render_scale = 2.0;
    kui_text_measure(app, "kestrel", 22, &w22, &h22);
    CHECK(h22 == 27.0);
    app->render_scale = 1.0;
    kui_text_measure(app, "kestrel", 22, &w22, &h22);
    CHECK(h22 == 26.0); /* The measure cache keys on the scale. */
    {
        /* Normal line heights Chromium lays out for each family at 22px,
         * DPR 1 then DPR 2. */
        const struct { int family; double height[2]; } normal[] = {{0, {26.0, 27.0}}, {1, {29.0, 29.0}}};
        for (size_t i = 0; i < sizeof(normal) / sizeof(normal[0]); i++) {
            for (int dpr = 1; dpr <= 2; dpr++) {
                KuiNodeRec probe = {0};
                probe.kind = KUI_TEXT;
                probe.style.font_size = 22;
                probe.style.font_family = normal[i].family;
                probe.text = "Hx";
                double w, h;
                app->render_scale = dpr;
                kui_text_measure_node_width(app, &probe, 0, &w, &h);
                CHECK(h == normal[i].height[dpr - 1]);
            }
        }
        app->render_scale = 1.0;
        app->text_face = 0;
    }
    {
        FT_MM_Var *v = app->face_variations[0];
        CHECK(v != NULL && v->num_axis <= 16);
        for (int size = 10; v != NULL && size <= 40; size += 6) {
            double w, h;
            kui_text_measure(app, "opsz", size, &w, &h);
            FT_Fixed coords[16];
            CHECK(FT_Get_Var_Design_Coordinates(app->faces[0], v->num_axis, coords) == 0);
            for (FT_UInt axis = 0; axis < v->num_axis; axis++) {
                if (v->axis[axis].tag != 0x6F70737A) continue; /* 'opsz' */
                double expected = size < 14 ? 14 : size > 32 ? 32 : size;
                CHECK(coords[axis] == (FT_Fixed)(expected * 65536));
            }
        }
    }
    app->text_line_height = 1.2;
    kui_text_measure(app, "fractional", 58, &w44, &h44);
    /* Blink stores a line-height in 1/64 px and truncates it: 58 x 1.2 is 69.59375. */
    CHECK(fabs(h44 - 69.59375) < 0.0001);
    app->text_line_height = 0.0;

    KuiQuad quads[128];
    int count = kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    CHECK(count > 5);
    int glyphs = app->glyph_count;
    node.style.font_weight = 700;
    kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    CHECK(app->glyph_count > glyphs);
    int bold_glyphs = app->glyph_count;
    node.style.font_weight = 400;
    kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    CHECK(app->glyph_count == bold_glyphs); /* Regular entries survived bold drawing. */
    node.style.font_weight = 700;
    double x, y, h;
    kui_text_node_caret(app, &node, (int)strlen(node.text), &x, &y, &h);
    CHECK(fabs(x - bold) < 1.0);
    CHECK(kui_text_node_index(app, &node, x + 10, y + 1) == (int)strlen(node.text));
    CHECK(app->text_font_weight == 0);

    /* Backing density changes atlas ink, while model/caret coordinates remain
     * logical and both raster sizes retain independent cached glyphs. */
    node.style.font_weight = 400;
    kui_text_node_caret(app, &node, (int)strlen(node.text), &x, &y, &h);
    double logical_end = x;
    int before_density = app->glyph_count;
    app->render_scale = 2.0;
    kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    CHECK(app->glyph_count > before_density);
    int density_glyphs = app->glyph_count;
    kui_text_node_caret(app, &node, (int)strlen(node.text), &x, &y, &h);
    CHECK(x == logical_end);
    kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    CHECK(app->glyph_count == density_glyphs);
    app->render_scale = 1.0;
    kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    CHECK(app->glyph_count == density_glyphs);

    /* Stem darkening dilates cached glyph ink around the original outline:
     * more ink on Apple platforms (more again for light ink, cached as its own
     * entry), the same centroid and unchanged advances. */
    {
        node.style.font_family = 0;
        node.style.font_weight = 400;
        node.style.font_size = 32;
        node.text = "H";
        FT_Face face = app->faces[0];
        unsigned int gid = FT_Get_Char_Index(face, 'H');
        const uint32_t inks[2] = {0x101418FF, 0xFFFFFFFF};
        double ink[2] = {0}, cx[2] = {0}, cy[2] = {0};
        KuiGlyph *found[2] = {NULL, NULL};
        for (int pass = 0; pass < 2; pass++) {
            kui_text_node_emit(app, &node, inks[pass], quads, 128);
            for (int i = 0; i < app->glyph_count; i++) {
                KuiGlyph *c = &app->glyphs[i];
                /* Glyph keys carry the size in 26.6 units, so 32 px is 2048. */
                if (c->used && c->glyph_id == gid && c->face_index == 0 && c->size == 32 * 64 &&
                    c->font_weight == 400 && c->raster_scale == 1.0 && c->subpixel_x == 0 &&
                    c->light_level == (pass == 1 && KUI_TEST_APPLE ? 4 : 0)) found[pass] = c;
            }
            KuiGlyph *g = found[pass];
            CHECK(g != NULL);
            for (int r = 0; g != NULL && r < g->height; r++)
                for (int c = 0; c < g->width; c++) {
                    double v = app->atlas_pixels[((size_t)(g->atlas_y + r) * app->atlas_width + g->atlas_x + c) * 4 + 3] / 255.0;
                    if (KUI_TEST_APPLE && v > 0.0 && v < 1.0) {
                        /* Undo the mask's S-curve contrast (p = 1.5 light,
                         * 1.1 dark), which skews partial edge pixels. */
                        double odds = pow(v / (1.0 - v), 1.0 / (pass == 1 ? 1.5 : 1.1));
                        v = odds / (1.0 + odds);
                    }
                    ink[pass] += v;
                    cx[pass] += v * (g->bearing_x + c + 0.5);
                    cy[pass] += v * (g->bearing_y - r - 0.5);
                }
        }
        CHECK(FT_Load_Glyph(face, gid, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0);
        double raw_advance = face->glyph->advance.x / 64.0;
        CHECK(FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) == 0);
        FT_Bitmap *b = &face->glyph->bitmap;
        double raw = 0, rx = 0, ry = 0;
        for (unsigned int r = 0; r < b->rows; r++)
            for (unsigned int c = 0; c < b->width; c++) {
                double v = b->buffer[r * b->pitch + c] / 255.0;
                raw += v;
                rx += v * (face->glyph->bitmap_left + c + 0.5);
                ry += v * (face->glyph->bitmap_top - r - 0.5);
            }
        fprintf(stderr, "stem ink raw %.2f dark %.2f light %.2f; centroid x %.3f %.3f %.3f y %.3f %.3f %.3f\n", raw, ink[0], ink[1], rx / raw, cx[0] / ink[0], cx[1] / ink[1], ry / raw, cy[0] / ink[0], cy[1] / ink[1]);
        if (KUI_TEST_APPLE) {
            CHECK(found[0] != found[1]);
            CHECK(ink[0] > raw * 1.04 && ink[0] < raw * 1.2);
            CHECK(ink[1] > ink[0] * 1.05 && ink[1] < raw * 1.4);
        } else {
            CHECK(found[0] == found[1]);
            CHECK(fabs(ink[0] - raw) < 0.01);
        }
        for (int pass = 0; pass < 2; pass++) {
            CHECK(raw > 0 && ink[pass] > 0 && fabs(rx / raw - cx[pass] / ink[pass]) < 0.05);
            CHECK(raw > 0 && ink[pass] > 0 && fabs(ry / raw - cy[pass] / ink[pass]) < 0.05);
            CHECK(found[pass] != NULL && found[pass]->advance == raw_advance);
        }
        node.text = "Weight and width";
    }

    /* Variable fallback fonts must use the requested weight, not their file's
     * default (the bundled Hebrew face defaults to weight 100). */
    node.text = "שלום";
    node.style.font_weight = 400;
    kui_text_node_emit(app, &node, 0xFFFFFFFF, quads, 128);
    bool variable_hebrew = false;
    for (int i = 0; i < app->face_count; i++) {
        FT_MM_Var *v = app->face_variations[i];
        if (v && app->faces[i] != NULL && strstr(app->faces[i]->family_name, "Hebrew")) {
            FT_Fixed coords[16];
            CHECK(v->num_axis <= 16);
            CHECK(FT_Get_Var_Design_Coordinates(app->faces[i], v->num_axis, coords) == 0);
            for (FT_UInt axis = 0; axis < v->num_axis; axis++)
                if (v->axis[axis].tag == 0x77676874) CHECK(coords[axis] == 400 * 65536);
            variable_hebrew = true;
        }
    }
    CHECK(variable_hebrew);

    /* Bold text of a script that only the system has draws from the bold file of the same family, where there is
     * one. Its glyphs are not made heavier a second time. */
    char file[2][1024], name[2][256];
    int at[2];
    if (kui_platform_fallback_face(0xE01, false, file[0], sizeof(file[0]), &at[0], name[0], sizeof(name[0])) &&
        kui_platform_fallback_face(0xE01, true, file[1], sizeof(file[1]), &at[1], name[1], sizeof(name[1])) &&
        strcmp(file[0], file[1]) != 0) {
        KuiNodeRec thai = {0};
        thai.kind = KUI_TEXT;
        thai.w = 400; thai.h = 80;
        thai.style.font_size = 31;
        thai.style.font_weight = 700;
        thai.text = "\u0e01\u0e32\u0e23";
        kui_text_node_emit(app, &thai, 0xFFFFFFFF, quads, 128);
        int bold = 0, other = 0;
        for (int i = 0; i < app->glyph_count; i++) {
            const KuiGlyph *c = &app->glyphs[i];
            if (!c->used || c->size != 31 * 64 || c->font_weight != 700) continue;
            if (app->face_declared_weight[c->face_index] >= 600) bold++;
            else other++;
        }
        fprintf(stderr, "bold Thai: %d glyphs of %s, %d of %s\n", bold, name[1], other, name[0]);
        CHECK(bold > 0 && other == 0);
    }

    /* Bold monospace text draws from Menlo Bold, the second face of Menlo.ttc, where Menlo is
     * installed. Its advances match the regular face's, its glyphs carry their own outlines, and
     * it takes no synthetic emboldening. */
    if (KUI_TEST_APPLE) CHECK(app->faces[KUI_FACE_MONO_BOLD] != NULL);
    if (app->faces[KUI_FACE_MONO_BOLD] != NULL) {
        KuiNodeRec mono = {0};
        mono.kind = KUI_TEXT;
        mono.w = 400; mono.h = 80;
        mono.style.font_family = 5; /* the platform monospace face */
        mono.style.font_size = 32;
        mono.text = "lll";
        double regular_width, bold_width, mono_height;
        mono.style.font_weight = 400;
        kui_text_measure_node_width(app, &mono, 0, &regular_width, &mono_height);
        mono.style.font_weight = 700;
        kui_text_measure_node_width(app, &mono, 0, &bold_width, &mono_height);
        CHECK(fabs(bold_width - regular_width) < 0.01);

        unsigned int regular_gid = FT_Get_Char_Index(app->faces[15], 'l');
        unsigned int bold_gid = FT_Get_Char_Index(app->faces[KUI_FACE_MONO_BOLD], 'l');
        bool regular_drawn = false, bold_drawn = false, bold_on_regular = false;
        mono.style.font_weight = 400;
        kui_text_node_emit(app, &mono, 0xFFFFFFFF, quads, 128);
        for (int i = 0; i < app->glyph_count; i++) {
            const KuiGlyph *c = &app->glyphs[i];
            if (c->used && c->size == 32 * 64 && c->glyph_id == regular_gid && c->face_index == 15 &&
                c->font_weight == 400) regular_drawn = true;
        }
        mono.style.font_weight = 700;
        kui_text_node_emit(app, &mono, 0xFFFFFFFF, quads, 128);
        for (int i = 0; i < app->glyph_count; i++) {
            const KuiGlyph *c = &app->glyphs[i];
            if (!c->used || c->size != 32 * 64) continue;
            if (c->glyph_id == bold_gid && c->face_index == KUI_FACE_MONO_BOLD && c->font_weight == 700)
                bold_drawn = true;
            if (c->glyph_id == regular_gid && c->face_index == 15 && c->font_weight == 700)
                bold_on_regular = true;
        }
        CHECK(regular_drawn);
        CHECK(bold_drawn);
        CHECK(!bold_on_regular);
        CHECK(app->face_embolden[KUI_FACE_MONO_BOLD] == 0.0f);
        double regular_ink = glyph_ink(app->faces[15], regular_gid);
        double bold_ink = glyph_ink(app->faces[KUI_FACE_MONO_BOLD], bold_gid);
        fprintf(stderr, "mono l ink regular %.2f bold %.2f\n", regular_ink, bold_ink);
        CHECK(regular_ink > 0.0 && bold_ink > regular_ink * 1.2);
    }

    /* Physical projection of a 45-degree axis through a 3:1 rectangle. */
    node.used = true;
    node.kind = KUI_BOX;
    node.parent = -1;
    node.first_child = node.next_sibling = -1;
    node.style.opacity = 1;
    node.style.gradient_a = 0xFF0000FF;
    node.style.gradient_b = 0x0000FFFF;
    node.style.gradient_mode = 1;
    node.style.gradient_angle = 135;
    node.w = 300; node.h = 100;
    app->nodes[0] = node;
    app->node_count = 1; app->root = 0;
    app->width = 400; app->height = 200;
    app->focused = -1;
    CHECK(kui_render_collect(app) > 0);
    double diagonal = 0.70710678 * (300.0 + 100.0);
    CHECK(fabs(app->quads[0].gradient[0] - 0.70710678 * 300.0 / diagonal) < 0.0001);
    CHECK(fabs(app->quads[0].gradient[1] - 0.70710678 * 100.0 / diagonal) < 0.0001);
    kui_text_shutdown(app);
    free(app->quads);
    free(app);
    if (!failures) puts("typography and gradient CPU tests passed");
    return failures ? 1 : 0;
}
