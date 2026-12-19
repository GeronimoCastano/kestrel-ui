/* Background paints: CSS gradient layers rasterized into a tile texture.
 *
 * A paint spec is text so the framework can describe any number of stops without a property per
 * stop. The first line sets the tile, the lines after it are layers, topmost first, as a CSS
 * background-image list reads:
 *
 *     tile <width> <height> <repeat 0|1>
 *     layer linear <angle> <stops>
 *     layer ellipse <cx> <cy> <rx> <ry> <stops> (fractions of the layer rectangle)
 *     layer radial <cx> <cy> <radius> <stops>
 *     layer conic <angle> [at <cx> <cy>] <stops>
 *
 * Append `in x y width height` to any layer to place a non-repeating
 * gradient within the tile. All four values are fractions of the tile.
 * Sizes are CSS px and centre and radius are fractions of the tile. A stop is
 * <position>:<RRGGBBAA>, with the position a fraction of the gradient line. Angles are CSS
 * degrees: 0 points up and 90 points right. Layers composite source-over in reverse list order,
 * so the first listed layer paints last.
 */
#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define KUI_PAINT_MAX_STOPS 32
/* patterns-4 stacks 27 layers; the spec lives on the stack only while a tile rasterizes. */
#define KUI_PAINT_MAX_LAYERS 32

typedef struct PaintStop {
    double position;
    uint32_t color;
} PaintStop;

typedef struct PaintLayer {
    int mode; /* 0 linear, 1 radial, 2 conic */
    double angle;
    double cx, cy, radius, radius_y;
    int count;
    PaintStop stops[KUI_PAINT_MAX_STOPS];
    /* CSS gives every background layer its own position, so a layer can start half a tile in while the
     * next one starts at the corner. */
    double offset_x;
    double offset_y;
    double x, y, width, height;
} PaintLayer;

typedef struct PaintSpec {
    int tile_width;
    int tile_height;
    bool repeat;
    /* Where the tiling starts: CSS `background-position`. */
    double offset_x;
    double offset_y;
    int count;
    PaintLayer layers[KUI_PAINT_MAX_LAYERS];
    /* Percentages follow CSS order TL, TR, BR, BL, horizontal then vertical. */
    double corners[8], polygon[64];
    int vertices, insets;
    struct { double x, y; uint32_t color; } inset[8];
    bool shaped;
} PaintSpec;

static const char *skip_space(const char *p) {
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

static bool read_double(const char **cursor, double *out) {
    char *end = NULL;
    double value = strtod(*cursor, &end);
    if (end == *cursor || !isfinite(value)) return false;
    *cursor = end;
    *out = value;
    return true;
}

static bool read_hex(const char **cursor, uint32_t *out) {
    const char *p = skip_space(*cursor);
    if (*p != '#') return false;
    p++;
    uint32_t value = 0;
    int digits = 0;
    for (; digits < 8; digits++) {
        int c = (unsigned char)p[digits];
        int d = c >= '0' && c <= '9' ? c - '0'
              : c >= 'a' && c <= 'f' ? c - 'a' + 10
              : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) break;
        value = value * 16u + (uint32_t)d;
    }
    if (digits != 6 && digits != 8) return false;
    if (digits == 6) value = value * 256u + 255u;
    *out = value;
    *cursor = p + digits;
    return true;
}

static bool parse_spec(const char *spec, PaintSpec *out) {
    memset(out, 0, sizeof(*out));
    const char *p = spec;
    bool have_tile = false;
    while (*p != '\0') {
        p = skip_space(p);
        if (*p == '\n' || *p == '\r') { p++; continue; }
        if (strncmp(p, "tile", 4) == 0 && (p[4] == ' ' || p[4] == '\t')) {
            p += 4;
            double w = 0.0, h = 0.0, repeat = 1.0;
            if (!read_double(&p, &w) || !read_double(&p, &h)) return false;
            read_double(&p, &repeat);
            if (w < 0.5 || h < 0.5 || w > 65536 || h > 65536) return false;
            out->tile_width = (int)(w + 0.5);
            out->tile_height = (int)(h + 0.5);
            out->repeat = repeat != 0.0;
            /* Two more numbers place the tiling, as CSS positions a background image. */
            double ox = 0.0, oy = 0.0;
            if (read_double(&p, &ox) && read_double(&p, &oy)) {
                out->offset_x = ox;
                out->offset_y = oy;
            }
            have_tile = true;
        } else if (strncmp(p, "corners ", 8) == 0) {
            p += 8;
            for (int i = 0; i < 8; i++) {
                if (!read_double(&p, &out->corners[i]) || out->corners[i] < 0) return false;
                out->corners[i] *= .01;
            }
            double *r = out->corners;
            double extent = fmax(1, fmax(fmax(r[0]+r[1], r[2]+r[3]), fmax(r[4]+r[7], r[5]+r[6])));
            for (int i = 0; i < 8; i++) r[i] /= extent;
            out->shaped = true;
        } else if (strncmp(p, "polygon ", 8) == 0) {
            p += 8;
            while (*p && *p != '\n' && *p != '\r') {
                int i = out->vertices++ * 2;
                if (i >= 64 || !read_double(&p, &out->polygon[i]) ||
                    !read_double(&p, &out->polygon[i+1])) return false;
                out->polygon[i] *= .01;
                out->polygon[i+1] *= .01;
                p = skip_space(p);
            }
            if (out->vertices < 3) return false;
            out->shaped = true;
        } else if (strncmp(p, "inset ", 6) == 0) {
            p += 6;
            int i = out->insets++;
            if (i >= 8 || !read_double(&p, &out->inset[i].x) || !read_double(&p, &out->inset[i].y) ||
                !read_hex(&p, &out->inset[i].color)) return false;
            out->shaped = true;
        } else if (strncmp(p, "layer", 5) == 0 && (p[5] == ' ' || p[5] == '\t')) {
            p += 5;
            p = skip_space(p);
            if (out->count >= KUI_PAINT_MAX_LAYERS) return false;
            PaintLayer *layer = &out->layers[out->count];
            memset(layer, 0, sizeof(*layer));
            layer->width = layer->height = 1.0;
            if (strncmp(p, "linear", 6) == 0) {
                layer->mode = 0;
                p += 6;
                if (!read_double(&p, &layer->angle)) return false;
            } else if (strncmp(p, "radial", 6) == 0) {
                layer->mode = 1;
                p += 6;
                if (!read_double(&p, &layer->cx) || !read_double(&p, &layer->cy) ||
                    !read_double(&p, &layer->radius)) return false;
            } else if (strncmp(p, "ellipse", 7) == 0) {
                layer->mode = 3;
                p += 7;
                if (!read_double(&p, &layer->cx) || !read_double(&p, &layer->cy) ||
                    !read_double(&p, &layer->radius) || !read_double(&p, &layer->radius_y) ||
                    layer->radius <= 0 || layer->radius_y <= 0) return false;
            } else if (strncmp(p, "conic", 5) == 0) {
                layer->mode = 2;
                p += 5;
                if (!read_double(&p, &layer->angle)) return false;
                /* `at <cx> <cy>`: the centre as fractions of the tile, CSS `at X% Y%`. */
                layer->cx = 0.5;
                layer->cy = 0.5;
                p = skip_space(p);
                if (strncmp(p, "at", 2) == 0 && (p[2] == ' ' || p[2] == '\t')) {
                    p += 2;
                    if (!read_double(&p, &layer->cx) || !read_double(&p, &layer->cy)) return false;
                }
            } else {
                return false;
            }
            /* An optional `off <x> <y>` after the stops positions this layer only. */
            /* Stops: pairs of position and colour, separated by whitespace. */
            while (true) {
                p = skip_space(p);
                if (*p == '\0' || *p == '\n' || *p == '\r') break;
                if (strncmp(p, "off", 3) == 0 && (p[3] == ' ' || p[3] == '\t')) {
                    p += 3;
                    if (!read_double(&p, &layer->offset_x) || !read_double(&p, &layer->offset_y))
                        return false;
                    continue;
                }
                if (strncmp(p, "in", 2) == 0 && (p[2] == ' ' || p[2] == '\t')) {
                    p += 2;
                    if (!read_double(&p, &layer->x) || !read_double(&p, &layer->y) ||
                        !read_double(&p, &layer->width) || !read_double(&p, &layer->height) ||
                        layer->width < 0 || layer->height < 0) return false;
                    continue;
                }
                double position = 0.0;
                uint32_t color = 0;
                if (!read_double(&p, &position)) return false;
                p = skip_space(p);
                if (!read_hex(&p, &color)) return false;
                if (layer->count < KUI_PAINT_MAX_STOPS) {
                    PaintStop *stop = &layer->stops[layer->count++];
                    stop->position = position < 0.0 ? 0.0 : (position > 1.0 ? 1.0 : position);
                    stop->color = color;
                }
            }
            out->count++;
        } else {
            return false;
        }
    }
    return have_tile && out->count > 0;
}

KuiPaint *kui_paint_find(KuiAppRec *app, uint64_t hash) {
    if (app == NULL || hash == 0) return NULL;
    for (int i = 0; i < app->paint_count; i++) {
        if (app->paints[i].hash == hash) return &app->paints[i];
    }
    return NULL;
}

KuiPaint *kui_paint_register(KuiAppRec *app, uint64_t hash, const char *spec) {
    KuiPaint *found = kui_paint_find(app, hash);
    if (found != NULL) return found;
    PaintSpec parsed;
    if (!parse_spec(spec, &parsed)) return NULL;
    if (app->paint_count == app->paint_capacity) {
        int capacity = app->paint_capacity > 0 ? app->paint_capacity * 2 : 8;
        KuiPaint *grown = realloc(app->paints, (size_t)capacity * sizeof(KuiPaint));
        if (grown == NULL) return NULL;
        app->paints = grown;
        app->paint_capacity = capacity;
    }
    KuiPaint *paint = &app->paints[app->paint_count++];
    memset(paint, 0, sizeof(*paint));
    paint->spec = strdup(spec);
    if (paint->spec == NULL) {
        app->paint_count--;
        return NULL;
    }
    paint->hash = hash;
    paint->tile_width = parsed.tile_width;
    paint->tile_height = parsed.tile_height;
    paint->repeat = parsed.repeat;
    paint->offset_x = parsed.offset_x;
    paint->offset_y = parsed.offset_y;
    return paint;
}

void kui_paint_shutdown(KuiAppRec *app) {
    if (app == NULL) return;
    for (int i = 0; i < app->paint_count; i++) free(app->paints[i].spec);
    free(app->paints);
    app->paints = NULL;
    app->paint_count = 0;
    app->paint_capacity = 0;
}

/* Chromium 130 interpolates legacy gradients in the display colour space on a P3 screen. Kestrel's
 * harness converts composited quads from sRGB to Display P3 before blending and back at output, so
 * the tile stores the sRGB encoding of the P3-interpolated colour; the quad's conversion restores it. */
static bool paint_p3(void) {
    const char *space = getenv("KUI_COMPOSITING_SPACE");
    return space != NULL && strcmp(space, "display-p3") == 0;
}

static double srgb_linear(double c) {
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double srgb_encoded(double c) {
    c = fmin(1.0, fmax(0.0, c));
    return c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

static void paint_to_p3(double rgb[3]) {
    double r = srgb_linear(rgb[0]), g = srgb_linear(rgb[1]), b = srgb_linear(rgb[2]);
    rgb[0] = srgb_encoded(0.822462 * r + 0.177538 * g);
    rgb[1] = srgb_encoded(0.033194 * r + 0.966806 * g);
    rgb[2] = srgb_encoded(0.017083 * r + 0.072397 * g + 0.910520 * b);
}

static void paint_from_p3(double rgb[3]) {
    double r = srgb_linear(rgb[0]), g = srgb_linear(rgb[1]), b = srgb_linear(rgb[2]);
    rgb[0] = srgb_encoded(1.224940 * r - 0.224940 * g);
    rgb[1] = srgb_encoded(-0.042057 * r + 1.042057 * g);
    rgb[2] = srgb_encoded(-0.019638 * r - 0.078636 * g + 1.098274 * b);
}

/* Colour interpolation with premultiplied alpha. Legacy CSS gradients on a Display P3 screen
 * interpolate in P3; elsewhere sRGB interpolation is unchanged. */
static uint32_t mix_stop(uint32_t a, uint32_t b, double t, bool p3) {
    double ac[3] = {(double)((a >> 24) & 0xFFu) / 255.0, (double)((a >> 16) & 0xFFu) / 255.0,
                    (double)((a >> 8) & 0xFFu) / 255.0};
    double bc[3] = {(double)((b >> 24) & 0xFFu) / 255.0, (double)((b >> 16) & 0xFFu) / 255.0,
                    (double)((b >> 8) & 0xFFu) / 255.0};
    double aa = (double)(a & 0xFFu) / 255.0, ba = (double)(b & 0xFFu) / 255.0;
    if (p3) {
        paint_to_p3(ac);
        paint_to_p3(bc);
    }
    double alpha = aa + (ba - aa) * t;
    if (alpha <= 1.0 / 510.0) return 0;
    double rgb[3];
    for (int i = 0; i < 3; i++) rgb[i] = (ac[i] * aa + (bc[i] * ba - ac[i] * aa) * t) / alpha;
    if (p3) paint_from_p3(rgb);
    uint32_t out_alpha = (uint32_t)lround(alpha * 255.0);
    uint32_t out_r = (uint32_t)lround(fmin(1.0, fmax(0.0, rgb[0])) * 255.0);
    uint32_t out_g = (uint32_t)lround(fmin(1.0, fmax(0.0, rgb[1])) * 255.0);
    uint32_t out_b = (uint32_t)lround(fmin(1.0, fmax(0.0, rgb[2])) * 255.0);
    return (out_r << 24) | (out_g << 16) | (out_b << 8) | out_alpha;
}

static uint32_t sample_layer(const PaintLayer *layer, double x, double y, double width, double height,
                             bool p3) {
    if (layer->count == 0) return 0;
    double t = 0.0;
    if (layer->mode == 0) {
        double angle = layer->angle * 3.14159265358979323846 / 180.0;
        double dx = sin(angle), dy = -cos(angle);
        double length = fabs(width * dx) + fabs(height * dy);
        if (length <= 0.0) return layer->stops[0].color;
        t = 0.5 + ((x - width * 0.5) * dx + (y - height * 0.5) * dy) / length;
    } else if (layer->mode == 3) {
        double dx = (x / width - layer->cx) / layer->radius;
        double dy = (y / height - layer->cy) / layer->radius_y;
        t = sqrt(dx * dx + dy * dy);
    } else if (layer->mode == 1) {
        double cx = layer->cx * width, cy = layer->cy * height;
        double farthest = 0.0;
        const double corners[4][2] = {{0.0, 0.0}, {width, 0.0}, {0.0, height}, {width, height}};
        for (int i = 0; i < 4; i++) {
            double ddx = corners[i][0] - cx, ddy = corners[i][1] - cy;
            double distance = sqrt(ddx * ddx + ddy * ddy);
            if (distance > farthest) farthest = distance;
        }
        double radius = layer->radius > 0.0 ? layer->radius * farthest : farthest;
        if (radius <= 0.0) return layer->stops[0].color;
        double ddx = x - cx, ddy = y - cy;
        t = sqrt(ddx * ddx + ddy * ddy) / radius;
    } else {
        /* CSS conic-gradient(from <angle>): zero points up and the turn runs clockwise. atan2 gives
         * zero to the right in y-down space, so a quarter turn moves it up. */
        double angle = atan2(y - layer->cy * height, x - layer->cx * width) / (2.0 * 3.14159265358979323846) + 0.25;
        t = angle - layer->angle / 360.0;
        t = t - floor(t);
    }
    if (t <= layer->stops[0].position) return layer->stops[0].color;
    for (int i = 0; i + 1 < layer->count; i++) {
        const PaintStop *a = &layer->stops[i];
        const PaintStop *b = &layer->stops[i + 1];
        if (t <= b->position) {
            double span = b->position - a->position;
            double local = span > 0.0 ? (t - a->position) / span : 1.0;
            return mix_stop(a->color, b->color, local, p3);
        }
    }
    return layer->stops[layer->count - 1].color;
}

/* Source-over of one sRGB colour onto an accumulating pixel. */
/* Horizontal text gradients use the two ends of each glyph. Interpolate between
 * them in the glyph shader, preserving atlas coverage and the text's opacity.
 * Scrolling the paint only changes the sample coordinates, never the atlas. */
void kui_paint_glyphs(KuiPaint *paint, KuiQuad *glyphs, int count, double origin) {
    PaintSpec spec;
    if (!paint || !parse_spec(paint->spec, &spec) || spec.count != 1 || spec.layers[0].mode != 0) return;
    for (int i = 0; i < count; ++i) {
        KuiQuad *g = &glyphs[i];
        if (g->kind != 6 || g->points[2] > 0.5f) continue;
        for (int end = 0; end < 2; ++end) {
            double x = g->x - origin - spec.offset_x + end * g->w;
            uint32_t c = sample_layer(spec.layers, x, spec.tile_height * 0.5, spec.tile_width, spec.tile_height, paint_p3());
            float *rgb = end ? g->color2 : g->color;
            rgb[0] = (c >> 24) / 255.0f;
            rgb[1] = ((c >> 16) & 255) / 255.0f;
            rgb[2] = ((c >> 8) & 255) / 255.0f;
        }
        g->points[3] = 1.0f;
    }
}

/* For vertical writing the paint spans the full shaped advance, including
 * proportional sideways runs. Sample along the glyph's inline axis. */
void kui_paint_vertical_glyphs(KuiPaint *paint, KuiQuad *glyphs, int count, double origin, double extent) {
    PaintSpec spec;
    if (!paint || extent <= 0 || !parse_spec(paint->spec, &spec) || spec.count != 1) return;
    for (int i = 0; i < count; i++) {
        KuiQuad *g = &glyphs[i];
        if (g->kind != 6 || g->points[2] > 0.5f) continue;
        bool sideways = g->xform[1] == 1;
        double y = (sideways ? g->x + g->xform2[1] : g->y) - origin;
        float alpha = g->color[3];
        for (int end = 0; end < 2; end++) {
            double at = y + end * (sideways ? g->w : g->h);
            uint32_t c = sample_layer(spec.layers, spec.tile_width * 0.5, at, spec.tile_width, extent, paint_p3());
            float *rgba = end ? g->color2 : g->color;
            rgba[0] = (c >> 24) / 255.0f;
            rgba[1] = ((c >> 16) & 255) / 255.0f;
            rgba[2] = ((c >> 8) & 255) / 255.0f;
            rgba[3] = alpha * (c & 255) / 255.0f;
        }
        g->points[3] = sideways ? 3.0f : 2.0f;
    }
}

static void blend_over(uint8_t *dst, uint32_t color) {
    double sa = (double)(color & 0xFFu) / 255.0;
    if (sa <= 0.0) return;
    double da = (double)dst[3] / 255.0;
    double out_a = sa + da * (1.0 - sa);
    if (out_a <= 0.0) {
        dst[0] = dst[1] = dst[2] = dst[3] = 0;
        return;
    }
    const double src[3] = {(double)((color >> 24) & 0xFFu), (double)((color >> 16) & 0xFFu),
                           (double)((color >> 8) & 0xFFu)};
    for (int c = 0; c < 3; c++) {
        double out = (src[c] * sa + (double)dst[c] * da * (1.0 - sa)) / out_a;
        dst[c] = (uint8_t)lround(fmin(255.0, fmax(0.0, out)));
    }
    dst[3] = (uint8_t)lround(out_a * 255.0);
}

static bool inside_corners(const double r[8], double x, double y) {
    if (x < 0 || y < 0 || x > 1 || y > 1) return false;
    for (int i = 0; i < 4; i++) {
        double dx = i == 1 || i == 2 ? 1 - x : x;
        double dy = i >= 2 ? 1 - y : y;
        if (dx >= r[i] || dy >= r[i+4]) continue;
        dx = 1 - dx / r[i];
        dy = 1 - dy / r[i+4];
        if (dx * dx + dy * dy > 1) return false;
    }
    return true;
}

static bool inside_polygon(const PaintSpec *spec, double x, double y) {
    const double *p = spec->polygon;
    bool inside = !spec->vertices;
    for (int i = 0, j = 2 * (spec->vertices - 1); i < 2 * spec->vertices; j = i, i += 2) {
        if ((p[i+1] > y) != (p[j+1] > y) &&
            x < p[i] + (p[j]-p[i]) * (y-p[i+1]) / (p[j+1]-p[i+1])) inside = !inside;
    }
    return inside;
}

static void mask_texel(const PaintSpec *spec, uint8_t *dst, int px, int py, int w, int h) {
    unsigned sum[4] = {0};
    for (int i = 0; i < 16; i++) {
        double x = (px + ((i % 4) + .5) * .25) / w;
        double y = (py + ((i / 4) + .5) * .25) / h;
        if (!inside_corners(spec->corners, x, y) || !inside_polygon(spec, x, y)) continue;
        uint8_t rgba[4];
        memcpy(rgba, dst, 4);
        for (int j = spec->insets - 1; j >= 0; j--) {
            if (!inside_corners(spec->corners, x - spec->inset[j].x / spec->tile_width,
                                y - spec->inset[j].y / spec->tile_height))
                blend_over(rgba, spec->inset[j].color);
        }
        for (int k = 0; k < 3; k++) sum[k] += rgba[k] * rgba[3];
        sum[3] += rgba[3];
    }
    if (sum[3]) for (int k = 0; k < 3; k++) dst[k] = (uint8_t)(sum[k] / sum[3]);
    dst[3] = (uint8_t)((sum[3] + 8) / 16);
}

unsigned char *kui_paint_pixels(KuiPaint *paint, int width, int height) {
    if (paint == NULL || paint->spec == NULL || width <= 0 || height <= 0) return NULL;
    PaintSpec spec;
    if (!parse_spec(paint->spec, &spec)) return NULL;
    unsigned char *pixels = calloc((size_t)width * (size_t)height * 4, 1);
    if (pixels == NULL) return NULL;
    bool p3 = paint_p3();
    for (int py = 0; py < height; py++) {
        for (int px = 0; px < width; px++) {
            double x = (double)px + 0.5, y = (double)py + 0.5;
            uint8_t *dst = pixels + ((size_t)py * (size_t)width + (size_t)px) * 4;
            for (int layer = spec.count - 1; layer >= 0; layer--) {
                /* The texture is exactly one tile, so its pixel coordinates are the layer's. */
                /* The offset is CSS px and this raster is device px, so it scales with the tile. */
                double unit = (double)width / (double)(spec.tile_width > 0 ? spec.tile_width : width);
                double lx = x - spec.layers[layer].offset_x * unit;
                double ly = y - spec.layers[layer].offset_y * unit;
                if (spec.repeat) {
                    lx = fmod(lx, (double)width);
                    ly = fmod(ly, (double)height);
                    if (lx < 0.0) lx += (double)width;
                    if (ly < 0.0) ly += (double)height;
                }
                const PaintLayer *l = &spec.layers[layer];
                double w = l->width * width, h = l->height * height;
                lx -= l->x * width;
                ly -= l->y * height;
                if (lx < 0 || ly < 0 || lx >= w || ly >= h) continue;
                uint32_t color = sample_layer(l, lx, ly, w, h, p3);
                blend_over(dst, color);
            }
            if (spec.shaped) mask_texel(&spec, dst, px, py, width, height);
        }
    }
    return pixels;
}
