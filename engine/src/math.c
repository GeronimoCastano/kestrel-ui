/* The fonts of formulas. An OpenType font for mathematics says in its MATH table how high a power stands, how thick
 * the line of a fraction is, and which larger brackets and sums it has. kui/math.kes sets a formula by these numbers,
 * and gives the engine a list of glyphs and lines to draw with the glyphs of the text cache.
 *
 * All sizes here are parts of the font size. They depend on the font alone, so no app or window takes part. */
#include "internal.h"

#include <hb-ot.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FONTS (KUI_FONT_SLOT_COUNT + 1)

typedef struct {
    char *path;
    hb_font_t *font;
    double em;
    bool tried;
} MathFont;

/* The bundled font, then the slots of kui_font_load. */
static MathFont g_fonts[FONTS];

static void forget(void);

/* The last text that was shaped, since its glyphs are asked for one by one. */
static struct { char text[512]; int family, level; hb_buffer_t *buffer; } g_shaped;

void kui_math_font_path(int slot, const char *path) {
    MathFont *f = &g_fonts[slot < 0 ? 0 : slot - KUI_FONT_SLOT_FIRST + 1];
    if (f->path != NULL && strcmp(f->path, path) == 0) return;
    if (f->font != NULL) hb_font_destroy(f->font);
    free(f->path);
    *f = (MathFont){.path = SDL_strdup(path)};
    g_shaped.text[0] = '\0';
    forget();
}

static MathFont *opened(MathFont *f) {
    if (!f->tried && f->path != NULL) {
        f->tried = true;
        /* SDL reads what an Android package holds too. */
        size_t size = 0;
        void *data = SDL_LoadFile(f->path, &size);
        hb_blob_t *blob = data != NULL ? hb_blob_create(data, (unsigned)size, HB_MEMORY_MODE_READONLY, data, SDL_free) : NULL;
        hb_face_t *face = blob != NULL ? hb_face_create(blob, 0) : NULL;
        if (face != NULL && hb_ot_math_has_data(face)) {
            f->font = hb_font_create(face);
            f->em = hb_face_get_upem(face);
        }
        hb_face_destroy(face);
        hb_blob_destroy(blob);
    }
    return f->font != NULL ? f : NULL;
}

/* The font of a family, or the bundled one for a family without a MATH table. */
static MathFont *font_of(int family) {
    int slot = family - KUI_FONT_FAMILY_CUSTOM - KUI_FONT_SLOT_FIRST;
    MathFont *own = slot >= 0 && slot < KUI_FONT_SLOT_COUNT ? opened(&g_fonts[slot + 1]) : NULL;
    if (own != NULL) return own;
    if (g_fonts[0].path == NULL) {
        const char *path = kui_math_bundled_path();
        if (path != NULL) kui_math_font_path(-1, path);
    }
    return opened(&g_fonts[0]);
}

int kui_math_family(int family) {
    MathFont *f = font_of(family);
    return f == NULL || f == &g_fonts[0] ? KUI_FONT_FAMILY_MATH : family;
}

double kui_math_constant(int family, int which) {
    MathFont *f = font_of(family);
    if (f == NULL || which < 0 || which > HB_OT_MATH_CONSTANT_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT) return 0.0;
    double value = hb_ot_math_get_constant(f->font, (hb_ot_math_constant_t)which);
    bool percent = which == HB_OT_MATH_CONSTANT_SCRIPT_PERCENT_SCALE_DOWN ||
                   which == HB_OT_MATH_CONSTANT_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN ||
                   which == HB_OT_MATH_CONSTANT_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT;
    return value / (percent ? 100.0 : f->em);
}

/* Glyph `index` of a text: 0 its number, 1 its advance, 2 and 3 its offset right and up, 4 the character it began with.
 * An index below 0 gives the count of glyphs. `level` 1 and 2 take the shapes for small sizes. */
double kui_math_shaped(int family, const char *text, int level, int index, int part) {
    MathFont *f = font_of(family);
    if (f == NULL || text == NULL) return 0.0;
    if (g_shaped.buffer == NULL || g_shaped.family != family || g_shaped.level != level || strcmp(g_shaped.text, text) != 0) {
        if (g_shaped.buffer == NULL) g_shaped.buffer = hb_buffer_create();
        hb_buffer_clear_contents(g_shaped.buffer);
        SDL_strlcpy(g_shaped.text, text, sizeof(g_shaped.text));
        g_shaped.family = family;
        g_shaped.level = level;
        hb_buffer_add_utf8(g_shaped.buffer, text, -1, 0, -1);
        hb_buffer_guess_segment_properties(g_shaped.buffer);
        hb_buffer_set_script(g_shaped.buffer, HB_SCRIPT_MATH);
        hb_buffer_set_direction(g_shaped.buffer, HB_DIRECTION_LTR);
        hb_feature_t small = {HB_TAG('s', 's', 't', 'y'), (uint32_t)level, 0, (unsigned)-1};
        hb_shape(f->font, g_shaped.buffer, &small, level > 0 ? 1 : 0);
    }
    unsigned count = 0;
    const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(g_shaped.buffer, &count);
    const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(g_shaped.buffer, NULL);
    if (index < 0) return count;
    if (index >= (int)count) return 0.0;
    switch (part) {
    case 0: return info[index].codepoint;
    case 1: return pos[index].x_advance / f->em;
    case 2: return pos[index].x_offset / f->em;
    case 3: return pos[index].y_offset / f->em;
    default: {
        /* The text was not cut in the middle of a character, or this gives the sign for a broken one. */
        size_t at = info[index].cluster, length = strlen(text);
        const char *from = text + (at < length ? at : length);
        return SDL_StepUTF8(&from, NULL);
    }
    }
}

/* A size of a glyph: 0 advance, 1 height, 2 depth, 3 and 4 the left and right end of its ink, 5 its slant at the top,
 * 6 where an accent stands, 7 whether it is a part of a taller sign. */
double kui_math_glyph(int family, int glyph, int part) {
    MathFont *f = font_of(family);
    if (f == NULL) return 0.0;
    hb_codepoint_t id = (hb_codepoint_t)glyph;
    if (part == 0) return hb_font_get_glyph_h_advance(f->font, id) / f->em;
    if (part == 5) return hb_ot_math_get_glyph_italics_correction(f->font, id) / f->em;
    if (part == 6) return hb_ot_math_get_glyph_top_accent_attachment(f->font, id) / f->em;
    if (part == 7) return hb_ot_math_is_glyph_extended_shape(hb_font_get_face(f->font), id);
    hb_glyph_extents_t box = {0};
    if (!hb_font_get_glyph_extents(f->font, id, &box)) return 0.0;
    switch (part) {
    case 1: return box.y_bearing / f->em;
    case 2: return -(box.y_bearing + box.height) / f->em;
    case 3: return box.x_bearing / f->em;
    default: return (box.x_bearing + box.width) / f->em;
    }
}

/* The larger sizes of a glyph: 0 its number and 1 its length. An index below 0 gives their count. */
double kui_math_variant(int family, int glyph, bool across, int index, int part) {
    MathFont *f = font_of(family);
    if (f == NULL) return 0.0;
    hb_direction_t way = across ? HB_DIRECTION_LTR : HB_DIRECTION_BTT;
    hb_ot_math_glyph_variant_t one;
    unsigned count = 1, all = hb_ot_math_get_glyph_variants(f->font, (hb_codepoint_t)glyph, way, index < 0 ? 0 : (unsigned)index, &count, &one);
    if (index < 0) return all;
    if (count == 0) return 0.0;
    return part == 0 ? one.glyph : one.advance / f->em;
}

/* The parts that build a sign of any length, from left to right or from the bottom up: 0 its glyph, 1 and 2 how far it
 * may overlap the part before and after it, 3 its length, 4 whether it repeats. An index below 0 gives their count. */
double kui_math_part(int family, int glyph, bool across, int index, int part) {
    MathFont *f = font_of(family);
    if (f == NULL) return 0.0;
    hb_direction_t way = across ? HB_DIRECTION_LTR : HB_DIRECTION_BTT;
    hb_ot_math_glyph_part_t one;
    hb_position_t slant;
    unsigned count = 1, all = hb_ot_math_get_glyph_assembly(f->font, (hb_codepoint_t)glyph, way, index < 0 ? 0 : (unsigned)index, &count, &one, &slant);
    if (index < 0) return all;
    if (count == 0) return 0.0;
    switch (part) {
    case 0: return one.glyph;
    case 1: return one.start_connector_length / f->em;
    case 2: return one.end_connector_length / f->em;
    case 3: return one.full_advance / f->em;
    default: return (one.flags & HB_OT_MATH_GLYPH_PART_FLAG_EXTENDER) != 0;
    }
}

/* How far the parts of a built sign overlap at least. */
double kui_math_overlap(int family, bool across) {
    MathFont *f = font_of(family);
    return f != NULL ? hb_ot_math_get_min_connector_overlap(f->font, across ? HB_DIRECTION_LTR : HB_DIRECTION_BTT) / f->em : 0.0;
}

/* How much closer a power or an index comes to a glyph at a height. Corners: 0 top right, 1 top left, 2 bottom right,
 * 3 bottom left. */
double kui_math_kern(int family, int glyph, int corner, double height) {
    MathFont *f = font_of(family);
    if (f == NULL || corner < 0 || corner > 3) return 0.0;
    return hb_ot_math_get_glyph_kerning(f->font, (hb_codepoint_t)glyph, (hb_ot_math_kern_t)corner,
                                        (hb_position_t)lround(height * f->em)) / f->em;
}

/* The formulas that were set lately, so a page sets each one once. A full table starts over. */
#define FORMULAS 1024
static struct { char *tex; int family; bool display; KuiFormula made; } g_formulas[FORMULAS];
static int g_formula_count;

static void forget(void) {
    for (int i = 0; i < FORMULAS; i++) {
        free(g_formulas[i].tex);
        free(g_formulas[i].made.marks);
    }
    memset(g_formulas, 0, sizeof(g_formulas));
    g_formula_count = 0;
}

static int place_of(const char *tex, int family, bool display) {
    unsigned long long hash = kui_hash_block(1469598103934665603ull, tex, strlen(tex));
    int at = (int)((hash ^ (unsigned)family * 31u ^ display) % FORMULAS);
    while (g_formulas[at].tex != NULL && (g_formulas[at].family != family || g_formulas[at].display != display ||
                                          strcmp(g_formulas[at].tex, tex) != 0)) at = (at + 1) % FORMULAS;
    return at;
}

const KuiFormula *kui_math_known(const char *tex, int family, bool display) {
    int at = place_of(tex, family, display);
    return g_formulas[at].tex != NULL ? &g_formulas[at].made : NULL;
}

/* Keeps a formula that was set for the font size 1: its marks as numbers with spaces between them, and its size. */
void kui_math_keep(const char *tex, int family, bool display, const char *marks, double width, double up, double down) {
    if (tex == NULL || marks == NULL) return;
    if (g_formula_count >= FORMULAS * 3 / 4) forget();
    int at = place_of(tex, family, display);
    if (g_formulas[at].tex != NULL) return;
    int count = 0;
    float *into = malloc((strlen(marks) / 2 + 1) * sizeof(*into));
    char *copy = SDL_strdup(tex);
    if (into == NULL || copy == NULL) { free(into); free(copy); return; }
    for (const char *from = marks;; count++) {
        char *end;
        double value = SDL_strtod(from, &end);
        if (end == from) break;
        into[count] = (float)value;
        from = end;
    }
    g_formulas[at].tex = copy;
    g_formulas[at].family = family;
    g_formulas[at].display = display;
    g_formulas[at].made = (KuiFormula){count - count % 5, width, up, down, into};
    g_formula_count++;
}

/* Draws a formula: five numbers a mark. A glyph is 0, its number, x, y of its base line and its size. A character that
 * the font lacks is 1, the character, x, y and size. A line is 2, its height, x, y of its top and its
 * width. Add 4 for a part that the reader did not understand. */
void kui_math_draw(KuiAppRec *app, const KuiNodeRec *node, const float clip[4], uint32_t color, uint32_t wrong) {
    const float *mark = app->shape_data + node->shape_first, *end = mark + node->shape_count;
    double density = app->render_scale > 0.0 ? app->render_scale : 1.0;
    for (; mark < end; mark += 5) {
        int kind = (int)mark[0];
        uint32_t ink = kind & 4 ? wrong : color;
        double x = node->x + mark[2], y = node->y + node->shape_up + mark[3];
        if ((kind & 3) == 0) kui_text_glyph_draw(app, node->shape_family, (unsigned)mark[1], mark[4], x, y, ink, clip);
        else if ((kind & 3) == 1) kui_text_letter_draw(app, (uint32_t)mark[1], mark[4], x, y, ink, clip);
        else {
            KuiQuad *q = kui_next_quad(app, clip);
            if (q == NULL) return;
            q->x = (float)x;
            q->y = (float)y;
            q->w = mark[4];
            q->h = mark[1];
            /* The thin side is as thick everywhere, and never thinner than a pixel. */
            float *at = q->h <= q->w ? &q->y : &q->x, *thick = q->h <= q->w ? &q->h : &q->w;
            double pixels = fmax(round(*thick * density), 1.0);
            *at = (float)(round((*at + *thick * 0.5) * density - pixels * 0.5) / density);
            *thick = (float)(pixels / density);
            for (int c = 0; c < 4; c++) q->color[c] = (float)(((ink >> (24 - c * 8)) & 0xFF) / 255.0);
        }
    }
}
