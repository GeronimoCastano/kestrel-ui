/* Paints the colour glyphs that a font describes with outlines (the COLR table, versions 0 and 1). Android's
 * emoji, Windows' emoji and Fedora's emoji are such fonts. FreeType reads the table and leaves the painting to
 * its caller. */
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_COLOR_H
#include FT_OUTLINE_H
#include "internal.h"

/* Font units, y up, to pixels of the canvas, y down. */
typedef struct { double xx, xy, dx, yx, yy, dy; } Matrix;
typedef struct { int x0, y0, x1, y1; } Box;
/* Premultiplied red, green, blue and alpha, from 0 to 1. */
typedef struct { float c[4]; } Pixel;
typedef struct { Box box; unsigned char *cover; } Mask;
typedef struct { double at; float c[4]; } Stop;

typedef struct {
    FT_Face face;
    const FT_Color *palette;
    int palette_size;
    float ink[3]; /* the colour of the text, which a font may ask for */
    int width, height;
    int steps;
    bool failed;
} Painter;

enum { MAX_DEPTH = 32, MAX_STOPS = 64, MAX_STEPS = 20000 };

static double fixed(FT_Fixed value) { return (double)value / 65536.0; }

static Matrix times(Matrix a, Matrix b) {
    return (Matrix){a.xx * b.xx + a.xy * b.yx, a.xx * b.xy + a.xy * b.yy, a.xx * b.dx + a.xy * b.dy + a.dx,
                    a.yx * b.xx + a.yy * b.yx, a.yx * b.xy + a.yy * b.yy, a.yx * b.dx + a.yy * b.dy + a.dy};
}

static Matrix around(Matrix m, double x, double y) {
    return times(times((Matrix){1, 0, x, 0, 1, y}, m), (Matrix){1, 0, -x, 0, 1, -y});
}

static bool inverse(Matrix m, Matrix *out) {
    double det = m.xx * m.yy - m.xy * m.yx;
    if (!isfinite(det) || fabs(det) < 1e-12) return false;
    *out = (Matrix){m.yy / det, -m.xy / det, (m.xy * m.dy - m.yy * m.dx) / det,
                    -m.yx / det, m.xx / det, (m.yx * m.dx - m.xx * m.dy) / det};
    return true;
}

static void color_of(const Painter *p, FT_ColorIndex index, float out[4]) {
    float alpha = (float)index.alpha / 16384.0f;
    alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
    float rgb[3] = {p->ink[0], p->ink[1], p->ink[2]};
    if (index.palette_index != 0xFFFF && p->palette != NULL && index.palette_index < p->palette_size) {
        FT_Color color = p->palette[index.palette_index];
        rgb[0] = color.red / 255.0f; rgb[1] = color.green / 255.0f; rgb[2] = color.blue / 255.0f;
        alpha *= color.alpha / 255.0f;
    }
    for (int i = 0; i < 3; i++) out[i] = rgb[i] * alpha;
    out[3] = alpha;
}

/* The part of a glyph's outline inside `clip`, or inside the canvas. An empty mask paints nothing. */
static Mask cover_of(Painter *p, FT_UInt glyph, Matrix m, const Mask *clip) {
    Mask mask = {{0, 0, 0, 0}, NULL};
    if (FT_Load_Glyph(p->face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0 ||
        p->face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) return mask;
    FT_Outline *outline = &p->face->glyph->outline;
    if (outline->n_points == 0) return mask;
    double limit = 8.0 * (p->width + p->height);
    double left = DBL_MAX, top = DBL_MAX, right = -DBL_MAX, bottom = -DBL_MAX;
    for (int i = 0; i < outline->n_points; i++) {
        double x = (double)outline->points[i].x, y = (double)outline->points[i].y;
        double px = fmin(limit, fmax(-limit, m.xx * x + m.xy * y + m.dx));
        double py = fmin(limit, fmax(-limit, m.yx * x + m.yy * y + m.dy));
        left = fmin(left, px); right = fmax(right, px); top = fmin(top, py); bottom = fmax(bottom, py);
        outline->points[i].x = (FT_Pos)lround(px * 64.0);
        outline->points[i].y = (FT_Pos)lround(-py * 64.0);
    }
    Box box = clip != NULL ? clip->box : (Box){0, 0, p->width, p->height};
    if (left > box.x0) box.x0 = (int)floor(left);
    if (top > box.y0) box.y0 = (int)floor(top);
    if (right < box.x1) box.x1 = (int)ceil(right);
    if (bottom < box.y1) box.y1 = (int)ceil(bottom);
    int w = box.x1 - box.x0, h = box.y1 - box.y0;
    if (w <= 0 || h <= 0) return mask;
    mask.cover = calloc((size_t)w, (size_t)h);
    if (mask.cover == NULL) { p->failed = true; return mask; }
    mask.box = box;
    FT_Outline_Translate(outline, -(FT_Pos)box.x0 * 64, (FT_Pos)box.y1 * 64);
    FT_Bitmap bitmap = {0};
    bitmap.width = (unsigned)w; bitmap.rows = (unsigned)h; bitmap.pitch = w;
    bitmap.buffer = mask.cover; bitmap.pixel_mode = FT_PIXEL_MODE_GRAY; bitmap.num_grays = 256;
    if (FT_Outline_Get_Bitmap(p->face->glyph->library, outline, &bitmap) != 0) {
        free(mask.cover);
        return (Mask){{0, 0, 0, 0}, NULL};
    }
    if (clip != NULL && clip->cover != NULL) {
        int stride = clip->box.x1 - clip->box.x0;
        for (int y = 0; y < h; y++) {
            const unsigned char *over = clip->cover + (size_t)(y + box.y0 - clip->box.y0) * (size_t)stride + (box.x0 - clip->box.x0);
            unsigned char *at = mask.cover + (size_t)y * (size_t)w;
            for (int x = 0; x < w; x++) at[x] = (unsigned char)((at[x] * over[x] + 127) / 255);
        }
    }
    return mask;
}

/* ---- fills ---- */

typedef struct {
    int kind; /* 0 one colour, 1 linear, 2 radial, 3 sweep */
    float color[4];
    Stop stops[MAX_STOPS];
    int count;
    FT_PaintExtend extend;
    double x0, y0, r0, x1, y1, r1; /* the circles of a radial fill; a linear fill runs from 0 to 1 */
    double from, turn;             /* degrees */
} Fill;

static int by_offset(const void *a, const void *b) {
    double x = ((const Stop *)a)->at, y = ((const Stop *)b)->at;
    return (x > y) - (x < y);
}

static bool read_stops(Painter *p, FT_ColorLine line, Fill *fill) {
    FT_ColorStop stop;
    fill->extend = line.extend;
    while (fill->count < MAX_STOPS && FT_Get_Colorline_Stops(p->face, &stop, &line.color_stop_iterator)) {
        Stop *at = &fill->stops[fill->count++];
        at->at = fixed(stop.stop_offset);
        color_of(p, stop.color, at->c);
    }
    /* Stops at one offset keep their order, which qsort does not promise. */
    for (int i = 1; i < fill->count; i++)
        if (by_offset(&fill->stops[i - 1], &fill->stops[i]) > 0) {
            for (int j = i; j > 0 && by_offset(&fill->stops[j - 1], &fill->stops[j]) > 0; j--) {
                Stop kept = fill->stops[j];
                fill->stops[j] = fill->stops[j - 1];
                fill->stops[j - 1] = kept;
            }
        }
    return fill->count > 0;
}

static void color_at(const Fill *fill, double t, float out[4]) {
    const Stop *stops = fill->stops;
    int last = fill->count - 1;
    double from = stops[0].at, span = stops[last].at - from;
    if (span > 0.0 && fill->extend != FT_COLR_PAINT_EXTEND_PAD) {
        double turn = (t - from) / span;
        if (fill->extend == FT_COLR_PAINT_EXTEND_REPEAT) turn -= floor(turn);
        else {
            turn -= 2.0 * floor(turn / 2.0);
            if (turn > 1.0) turn = 2.0 - turn;
        }
        t = from + turn * span;
    }
    if (t < stops[0].at) { memcpy(out, stops[0].c, sizeof(stops[0].c)); return; }
    int i = last;
    while (i > 0 && t < stops[i].at) i--;
    if (i == last) { memcpy(out, stops[last].c, sizeof(stops[last].c)); return; }
    float part = (float)((t - stops[i].at) / (stops[i + 1].at - stops[i].at));
    for (int c = 0; c < 4; c++) out[c] = stops[i].c[c] + (stops[i + 1].c[c] - stops[i].c[c]) * part;
}

/* The colour at a point in font units. Returns false where a radial fill paints nothing. */
static bool fill_at(const Fill *fill, double x, double y, float out[4]) {
    if (fill->kind == 0) { memcpy(out, fill->color, sizeof(fill->color)); return true; }
    double t;
    if (fill->kind == 1) {
        double dx = fill->x1 - fill->x0, dy = fill->y1 - fill->y0;
        t = ((x - fill->x0) * dx + (y - fill->y0) * dy) / (dx * dx + dy * dy);
    } else if (fill->kind == 2) {
        /* The largest t whose circle passes through the point and has a radius of at least 0. */
        double cx = fill->x1 - fill->x0, cy = fill->y1 - fill->y0, dr = fill->r1 - fill->r0;
        double px = x - fill->x0, py = y - fill->y0;
        double a = cx * cx + cy * cy - dr * dr, b = px * cx + py * cy + fill->r0 * dr;
        double c = px * px + py * py - fill->r0 * fill->r0;
        double roots[2];
        if (fabs(a) < 1e-9) {
            if (fabs(b) < 1e-9) return false;
            roots[0] = roots[1] = c / (2.0 * b);
        } else {
            double under = b * b - a * c;
            if (under < 0.0) return false;
            double root = sqrt(under);
            roots[0] = fmax((b + root) / a, (b - root) / a);
            roots[1] = fmin((b + root) / a, (b - root) / a);
        }
        if (fill->r0 + roots[0] * dr >= 0.0) t = roots[0];
        else if (fill->r0 + roots[1] * dr >= 0.0) t = roots[1];
        else return false;
    } else {
        double angle = atan2(y - fill->y0, x - fill->x0) * 180.0 / 3.14159265358979323846;
        if (angle < 0.0) angle += 360.0;
        t = fill->turn != 0.0 ? (angle - fill->from) / fill->turn : angle < fill->from ? -1.0 : 2.0;
    }
    color_at(fill, t, out);
    return true;
}

static void pour(Painter *p, const Fill *fill, Matrix m, const Mask *clip, Pixel *canvas) {
    Matrix back = {0};
    if (fill->kind != 0 && !inverse(m, &back)) return;
    Box box = clip != NULL ? clip->box : (Box){0, 0, p->width, p->height};
    int stride = box.x1 - box.x0;
    for (int y = box.y0; y < box.y1; y++)
        for (int x = box.x0; x < box.x1; x++) {
            int cover = clip != NULL ? clip->cover[(size_t)(y - box.y0) * (size_t)stride + (size_t)(x - box.x0)] : 255;
            if (cover == 0) continue;
            double px = x + 0.5, py = y + 0.5;
            float color[4];
            if (!fill_at(fill, back.xx * px + back.xy * py + back.dx, back.yx * px + back.yy * py + back.dy, color)) continue;
            float part = (float)cover / 255.0f;
            float *to = canvas[(size_t)y * (size_t)p->width + (size_t)x].c;
            for (int c = 0; c < 4; c++) to[c] = color[c] * part + to[c] * (1.0f - color[3] * part);
        }
}

/* ---- two pictures into one ---- */

static float blend(int mode, float s, float b) {
    switch (mode) {
    case FT_COLR_COMPOSITE_MULTIPLY: return s * b;
    case FT_COLR_COMPOSITE_SCREEN: return s + b - s * b;
    case FT_COLR_COMPOSITE_OVERLAY: return b <= 0.5f ? 2 * s * b : 1 - 2 * (1 - s) * (1 - b);
    case FT_COLR_COMPOSITE_HARD_LIGHT: return s <= 0.5f ? 2 * s * b : 1 - 2 * (1 - s) * (1 - b);
    case FT_COLR_COMPOSITE_DARKEN: return fminf(s, b);
    case FT_COLR_COMPOSITE_LIGHTEN: return fmaxf(s, b);
    case FT_COLR_COMPOSITE_COLOR_DODGE: return b <= 0 ? 0 : s >= 1 ? 1 : fminf(1, b / (1 - s));
    case FT_COLR_COMPOSITE_COLOR_BURN: return b >= 1 ? 1 : s <= 0 ? 0 : 1 - fminf(1, (1 - b) / s);
    case FT_COLR_COMPOSITE_SOFT_LIGHT:
        if (s <= 0.5f) return b - (1 - 2 * s) * b * (1 - b);
        return b + (2 * s - 1) * ((b <= 0.25f ? ((16 * b - 12) * b + 4) * b : sqrtf(b)) - b);
    case FT_COLR_COMPOSITE_DIFFERENCE: return fabsf(s - b);
    case FT_COLR_COMPOSITE_EXCLUSION: return s + b - 2 * s * b;
    default: return s; /* the four modes on hue and brightness, which emoji do not use */
    }
}

static void combine(int mode, const float s[4], const float b[4], float out[4]) {
    float sa = s[3], ba = b[3], fs, fb;
    switch (mode) {
    case FT_COLR_COMPOSITE_CLEAR: fs = 0; fb = 0; break;
    case FT_COLR_COMPOSITE_SRC: fs = 1; fb = 0; break;
    case FT_COLR_COMPOSITE_DEST: fs = 0; fb = 1; break;
    case FT_COLR_COMPOSITE_SRC_OVER: fs = 1; fb = 1 - sa; break;
    case FT_COLR_COMPOSITE_DEST_OVER: fs = 1 - ba; fb = 1; break;
    case FT_COLR_COMPOSITE_SRC_IN: fs = ba; fb = 0; break;
    case FT_COLR_COMPOSITE_DEST_IN: fs = 0; fb = sa; break;
    case FT_COLR_COMPOSITE_SRC_OUT: fs = 1 - ba; fb = 0; break;
    case FT_COLR_COMPOSITE_DEST_OUT: fs = 0; fb = 1 - sa; break;
    case FT_COLR_COMPOSITE_SRC_ATOP: fs = ba; fb = 1 - sa; break;
    case FT_COLR_COMPOSITE_DEST_ATOP: fs = 1 - ba; fb = sa; break;
    case FT_COLR_COMPOSITE_XOR: fs = 1 - ba; fb = 1 - sa; break;
    case FT_COLR_COMPOSITE_PLUS: fs = 1; fb = 1; break;
    default:
        for (int c = 0; c < 3; c++) {
            float mixed = sa > 0 && ba > 0 ? blend(mode, s[c] / sa, b[c] / ba) : 0;
            out[c] = s[c] * (1 - ba) + b[c] * (1 - sa) + sa * ba * mixed;
        }
        out[3] = sa + ba - sa * ba;
        return;
    }
    for (int c = 0; c < 4; c++) out[c] = fminf(1.0f, s[c] * fs + b[c] * fb);
}

static void paint(Painter *p, FT_OpaquePaint opaque, Matrix m, const Mask *clip, Pixel *canvas, int depth);

static void paint_pair(Painter *p, const FT_PaintComposite *pair, Matrix m, const Mask *clip, Pixel *canvas, int depth) {
    size_t count = (size_t)p->width * (size_t)p->height;
    Pixel *below = calloc(count, sizeof(Pixel)), *above = calloc(count, sizeof(Pixel));
    if (below == NULL || above == NULL) p->failed = true;
    else {
        paint(p, pair->backdrop_paint, m, NULL, below, depth + 1);
        paint(p, pair->source_paint, m, NULL, above, depth + 1);
        Box box = clip != NULL ? clip->box : (Box){0, 0, p->width, p->height};
        for (int y = box.y0; y < box.y1; y++)
            for (int x = box.x0; x < box.x1; x++) {
                size_t at = (size_t)y * (size_t)p->width + (size_t)x;
                float part = clip == NULL ? 1.0f
                           : (float)clip->cover[(size_t)(y - box.y0) * (size_t)(box.x1 - box.x0) + (size_t)(x - box.x0)] / 255.0f;
                float mixed[4];
                combine((int)pair->composite_mode, above[at].c, below[at].c, mixed);
                float *to = canvas[at].c;
                for (int c = 0; c < 4; c++) to[c] = mixed[c] * part + to[c] * (1.0f - mixed[3] * part);
            }
    }
    free(below);
    free(above);
}

static void paint(Painter *p, FT_OpaquePaint opaque, Matrix m, const Mask *clip, Pixel *canvas, int depth) {
    FT_COLR_Paint node;
    /* A broken font can point back at itself. */
    if (depth > MAX_DEPTH || p->failed || ++p->steps > MAX_STEPS || !FT_Get_Paint(p->face, opaque, &node)) return;
    Fill fill;
    memset(&fill, 0, sizeof(fill));
    Matrix step;
    switch (node.format) {
    case FT_COLR_PAINTFORMAT_COLR_LAYERS: {
        FT_OpaquePaint layer = {NULL, 1};
        while (FT_Get_Paint_Layers(p->face, &node.u.colr_layers.layer_iterator, &layer))
            paint(p, layer, m, clip, canvas, depth + 1);
        return;
    }
    case FT_COLR_PAINTFORMAT_SOLID:
        color_of(p, node.u.solid.color, fill.color);
        pour(p, &fill, m, clip, canvas);
        return;
    case FT_COLR_PAINTFORMAT_LINEAR_GRADIENT: {
        FT_PaintLinearGradient *g = &node.u.linear_gradient;
        if (!read_stops(p, g->colorline, &fill)) return;
        fill.kind = 1;
        fill.x0 = fixed(g->p0.x); fill.y0 = fixed(g->p0.y);
        double x1 = fixed(g->p1.x) - fill.x0, y1 = fixed(g->p1.y) - fill.y0;
        double x2 = fixed(g->p2.x) - fill.x0, y2 = fixed(g->p2.y) - fill.y0;
        double turned = x2 * x2 + y2 * y2;
        /* The colours run at right angles to the line from p0 to p2. */
        if (turned > 0.0) {
            double along = (x1 * x2 + y1 * y2) / turned;
            x1 -= along * x2; y1 -= along * y2;
        }
        if (x1 * x1 + y1 * y1 < 1e-9) return;
        fill.x1 = fill.x0 + x1; fill.y1 = fill.y0 + y1;
        pour(p, &fill, m, clip, canvas);
        return;
    }
    case FT_COLR_PAINTFORMAT_RADIAL_GRADIENT: {
        FT_PaintRadialGradient *g = &node.u.radial_gradient;
        if (!read_stops(p, g->colorline, &fill)) return;
        fill.kind = 2;
        fill.x0 = fixed(g->c0.x); fill.y0 = fixed(g->c0.y); fill.r0 = fixed(g->r0);
        fill.x1 = fixed(g->c1.x); fill.y1 = fixed(g->c1.y); fill.r1 = fixed(g->r1);
        pour(p, &fill, m, clip, canvas);
        return;
    }
    case FT_COLR_PAINTFORMAT_SWEEP_GRADIENT: {
        FT_PaintSweepGradient *g = &node.u.sweep_gradient;
        if (!read_stops(p, g->colorline, &fill)) return;
        fill.kind = 3;
        fill.x0 = fixed(g->center.x); fill.y0 = fixed(g->center.y);
        /* The table stores half turns less one, and FreeType passes them on as they are. */
        fill.from = (fixed(g->start_angle) + 1.0) * 180.0;
        fill.turn = (fixed(g->end_angle) + 1.0) * 180.0 - fill.from;
        pour(p, &fill, m, clip, canvas);
        return;
    }
    case FT_COLR_PAINTFORMAT_GLYPH: {
        Mask mask = cover_of(p, node.u.glyph.glyphID, m, clip);
        if (mask.cover != NULL) paint(p, node.u.glyph.paint, m, &mask, canvas, depth + 1);
        free(mask.cover);
        return;
    }
    case FT_COLR_PAINTFORMAT_COLR_GLYPH: {
        FT_OpaquePaint root = {NULL, 1};
        if (FT_Get_Color_Glyph_Paint(p->face, node.u.colr_glyph.glyphID, FT_COLOR_NO_ROOT_TRANSFORM, &root))
            paint(p, root, m, clip, canvas, depth + 1);
        return;
    }
    case FT_COLR_PAINTFORMAT_TRANSFORM: {
        FT_Affine23 a = node.u.transform.affine;
        step = (Matrix){fixed(a.xx), fixed(a.xy), fixed(a.dx), fixed(a.yx), fixed(a.yy), fixed(a.dy)};
        paint(p, node.u.transform.paint, times(m, step), clip, canvas, depth + 1);
        return;
    }
    case FT_COLR_PAINTFORMAT_TRANSLATE:
        step = (Matrix){1, 0, fixed(node.u.translate.dx), 0, 1, fixed(node.u.translate.dy)};
        paint(p, node.u.translate.paint, times(m, step), clip, canvas, depth + 1);
        return;
    case FT_COLR_PAINTFORMAT_SCALE: {
        FT_PaintScale *s = &node.u.scale;
        step = around((Matrix){fixed(s->scale_x), 0, 0, 0, fixed(s->scale_y), 0}, fixed(s->center_x), fixed(s->center_y));
        paint(p, s->paint, times(m, step), clip, canvas, depth + 1);
        return;
    }
    case FT_COLR_PAINTFORMAT_ROTATE: {
        FT_PaintRotate *r = &node.u.rotate;
        double angle = fixed(r->angle) * 3.14159265358979323846, c = cos(angle), s = sin(angle);
        step = around((Matrix){c, -s, 0, s, c, 0}, fixed(r->center_x), fixed(r->center_y));
        paint(p, r->paint, times(m, step), clip, canvas, depth + 1);
        return;
    }
    case FT_COLR_PAINTFORMAT_SKEW: {
        FT_PaintSkew *k = &node.u.skew;
        double x = tan(fixed(k->x_skew_angle) * 3.14159265358979323846), y = tan(fixed(k->y_skew_angle) * 3.14159265358979323846);
        step = around((Matrix){1, -x, 0, y, 1, 0}, fixed(k->center_x), fixed(k->center_y));
        paint(p, k->paint, times(m, step), clip, canvas, depth + 1);
        return;
    }
    case FT_COLR_PAINTFORMAT_COMPOSITE:
        paint_pair(p, &node.u.composite, m, clip, canvas, depth);
        return;
    default:
        return;
    }
}

bool kui_color_glyph(void *font, uint32_t glyph, double ppem, double shift, bool light, unsigned char **pixels,
                     int *width, int *height, int *left, int *top) {
    FT_Face face = font;
    if (!FT_HAS_COLOR(face) || !FT_IS_SCALABLE(face) || face->units_per_EM == 0 || ppem < 1.0) return false;
    FT_OpaquePaint root = {NULL, 1};
    bool graph = FT_Get_Color_Glyph_Paint(face, glyph, FT_COLOR_NO_ROOT_TRANSFORM, &root);
    FT_LayerIterator layers = {0};
    FT_UInt layer = 0, index = 0;
    if (!graph && !FT_Get_Color_Glyph_Layer(face, glyph, &layer, &index, &layers)) return false;

    Painter p = {.face = face};
    FT_Palette_Data palettes;
    FT_Color *palette = NULL;
    if (FT_Palette_Data_Get(face, &palettes) == 0 && palettes.num_palettes > 0 && FT_Palette_Select(face, 0, &palette) == 0) {
        p.palette = palette;
        p.palette_size = palettes.num_palette_entries;
    }
    p.ink[0] = p.ink[1] = p.ink[2] = light ? 1.0f : 0.0f;

    /* The ink may leave the advance width and the line, so the canvas has room around both. The empty edges go
     * at the end. */
    double scale = ppem / face->units_per_EM;
    if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) return false;
    double advance = fmin((double)face->glyph->metrics.horiAdvance * scale, 8.0 * ppem);
    int before = (int)ceil(ppem * 0.5), above = (int)ceil(ppem * 1.5), under = (int)ceil(ppem * 0.75);
    p.width = before * 2 + (int)ceil(advance);
    p.height = above + under;
    if ((size_t)p.width * (size_t)p.height > 16u * 1024u * 1024u) return false;
    Pixel *canvas = calloc((size_t)p.width * (size_t)p.height, sizeof(Pixel));
    if (canvas == NULL) return false;
    Matrix m = {scale, 0, before + shift, 0, -scale, above};
    if (graph) paint(&p, root, m, NULL, canvas, 0);
    else do {
        Fill fill;
        memset(&fill, 0, sizeof(fill));
        color_of(&p, (FT_ColorIndex){(FT_UInt16)index, 16384}, fill.color);
        Mask mask = cover_of(&p, layer, m, NULL);
        if (mask.cover != NULL) pour(&p, &fill, m, &mask, canvas);
        free(mask.cover);
    } while (!p.failed && FT_Get_Color_Glyph_Layer(face, glyph, &layer, &index, &layers));

    Box ink = {p.width, p.height, 0, 0};
    for (int y = 0; y < p.height; y++)
        for (int x = 0; x < p.width; x++)
            if (canvas[(size_t)y * (size_t)p.width + (size_t)x].c[3] >= 0.5f / 255.0f) {
                if (x < ink.x0) ink.x0 = x;
                if (x >= ink.x1) ink.x1 = x + 1;
                if (y < ink.y0) ink.y0 = y;
                if (y >= ink.y1) ink.y1 = y + 1;
            }
    int w = ink.x1 > ink.x0 ? ink.x1 - ink.x0 : 0, h = ink.y1 > ink.y0 ? ink.y1 - ink.y0 : 0;
    unsigned char *out = p.failed ? NULL : malloc((size_t)w * (size_t)h * 4 + 1);
    if (out != NULL) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const float *c = canvas[(size_t)(y + ink.y0) * (size_t)p.width + (size_t)(x + ink.x0)].c;
                unsigned char *at = out + ((size_t)y * (size_t)w + (size_t)x) * 4;
                for (int i = 0; i < 4; i++) at[i] = (unsigned char)lroundf(fminf(1.0f, fmaxf(0.0f, c[i == 3 ? 3 : 2 - i])) * 255.0f);
            }
        *pixels = out; *width = w; *height = h;
        *left = w > 0 ? ink.x0 - before : 0;
        *top = h > 0 ? above - ink.y0 : 0;
    }
    free(canvas);
    return out != NULL;
}

bool kui_color_strike(const unsigned char *from, int pitch, int w, int h, double shrink, int from_left, int from_top,
                      unsigned char **pixels, int *width, int *height, int *left, int *top) {
    if (w <= 0 || h <= 0 || shrink <= 1.0) return false;
    /* Whole pixels of the small picture, so its edges stay where the font puts them. */
    int x0 = (int)floor(from_left / shrink), x1 = (int)ceil((from_left + w) / shrink);
    int y0 = (int)floor(-from_top / shrink), y1 = (int)ceil((h - from_top) / shrink);
    int tw = x1 - x0, th = y1 - y0;
    unsigned char *out = malloc((size_t)tw * (size_t)th * 4);
    if (out == NULL) return false;
    for (int y = 0; y < th; y++) {
        double top_edge = (y + y0) * shrink + from_top, bottom_edge = top_edge + shrink;
        for (int x = 0; x < tw; x++) {
            double left_edge = (x + x0) * shrink - from_left, right_edge = left_edge + shrink;
            double sum[4] = {0};
            for (int sy = (int)fmax(0, floor(top_edge)); sy < h && sy < bottom_edge; sy++) {
                double tall = fmin(sy + 1, bottom_edge) - fmax(sy, top_edge);
                for (int sx = (int)fmax(0, floor(left_edge)); sx < w && sx < right_edge; sx++) {
                    double part = tall * (fmin(sx + 1, right_edge) - fmax(sx, left_edge));
                    const unsigned char *at = from + (ptrdiff_t)sy * pitch + (ptrdiff_t)sx * 4;
                    for (int c = 0; c < 4; c++) sum[c] += at[c] * part;
                }
            }
            for (int c = 0; c < 4; c++)
                out[((size_t)y * (size_t)tw + (size_t)x) * 4 + (size_t)c] = (unsigned char)lround(fmin(255.0, sum[c] / (shrink * shrink)));
        }
    }
    *pixels = out; *width = tw; *height = th; *left = x0; *top = -y0;
    return true;
}
