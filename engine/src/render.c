#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static float channel(uint32_t color, int shift) {
    return (float)((color >> shift) & 0xFF) / 255.0f;
}

static bool g_light_theme;

static uint32_t light_color(uint32_t color) {
    if (!g_light_theme || (color & 0xFF) == 0) return color;
    double r = (double)((color >> 24) & 0xFF) / 255.0;
    double g = (double)((color >> 16) & 0xFF) / 255.0;
    double b = (double)((color >> 8) & 0xFF) / 255.0;
    double max = fmax(r, fmax(g, b)), min = fmin(r, fmin(g, b));
    double l = (max + min) * 0.5;
    double h = 0.0, sat = 0.0;
    if (max > min) {
        double d = max - min;
        sat = l > 0.5 ? d / (2.0 - max - min) : d / (max + min);
        if (max == r) h = (g - b) / d + (g < b ? 6.0 : 0.0);
        else if (max == g) h = (b - r) / d + 2.0;
        else h = (r - g) / d + 4.0;
        h /= 6.0;
    }
    l = 1.0 - l;
    l = fmin(0.96, fmax(0.06, l));
    sat = fmin(1.0, sat * 0.9);
    double q = l < 0.5 ? l * (1.0 + sat) : l + sat - l * sat;
    double p = 2.0 * l - q;
    double channels[3] = {h + 1.0 / 3.0, h, h - 1.0 / 3.0};
    for (int i = 0; i < 3; i++) {
        double t = channels[i];
        if (t < 0.0) t += 1.0;
        if (t > 1.0) t -= 1.0;
        channels[i] = t < 1.0 / 6.0 ? p + (q - p) * 6.0 * t
                    : t < 0.5 ? q
                    : t < 2.0 / 3.0 ? p + (q - p) * (2.0 / 3.0 - t) * 6.0 : p;
    }
    return ((uint32_t)llround(channels[0] * 255.0) << 24) |
           ((uint32_t)llround(channels[1] * 255.0) << 16) |
           ((uint32_t)llround(channels[2] * 255.0) << 8) | (color & 0xFF);
}

uint32_t kui_theme_color(uint32_t color) {
    return light_color(color);
}

/* Stores a colour as it is, for a tint that must not follow the theme. */
static void set_exact_color(float out[4], uint32_t color, double opacity) {
    out[0] = channel(color, 24);
    out[1] = channel(color, 16);
    out[2] = channel(color, 8);
    double alpha = (double)(color & 0xFF) * opacity;
    if (alpha < 0.0) {
        alpha = 0.0;
    }
    if (alpha > 255.0) {
        alpha = 255.0;
    }
    out[3] = (float)(alpha / 255.0);
}

static void set_color(float out[4], uint32_t color, double opacity) {
    set_exact_color(out, light_color(color), opacity);
}

static bool reserve_quads(KuiAppRec *app, int extra) {
    if (app->quad_count + extra <= app->quad_capacity) {
        return true;
    }
    int capacity = app->quad_capacity > 0 ? app->quad_capacity : 1024;
    while (capacity < app->quad_count + extra) {
        capacity *= 2;
    }
    app->render_allocs++;
    KuiQuad *quads = realloc(app->quads, (size_t)capacity * sizeof(KuiQuad));
    if (quads == NULL) {
        return false;
    }
    app->quads = quads;
    app->quad_capacity = capacity;
    return true;
}

/* The quads one drawing of a text starts with: a glyph per byte and its decorations, with room for the
 * carets, rules and selections of an empty one. A longer text asks for more when it fills these. */
static int text_quads(size_t bytes) {
    size_t most = (bytes + 64) * 3;
    return (int)(most < KUI_LONG_TEXT * 3 ? most : KUI_LONG_TEXT * 3);
}

/* The part of the node's own space that `clip` shows. A long text draws its visible lines only, and a
 * text with no line near `clip` draws nothing, so the first frame of a long page does not shape all of
 * its words. Anything drawn outside its line, such as a shadow or a blur, needs `reach` more pixels. */
static void open_text_window(KuiAppRec *app, const KuiNodeRec *node, const float clip[4], double reach) {
    app->text_windowed = app->text_hidden = false;
    if (node->style.vertical_lr) return;
    KuiTransform t = node->transform;
    double det = t.a * t.d - t.b * t.c;
    if (t.px != 0.0 || t.py != 0.0 || t.pw != 0.0 || fabs(det) < 1e-9) return;
    double *w = app->text_window;
    w[0] = w[1] = INFINITY;
    w[2] = w[3] = -INFINITY;
    for (int i = 0; i < 4; i++) {
        double x = clip[i & 1 ? 2 : 0] - t.tx, y = clip[i & 2 ? 3 : 1] - t.ty;
        double lx = (t.d * x - t.c * y) / det, ly = (t.a * y - t.b * x) / det;
        w[0] = fmin(w[0], lx);
        w[1] = fmin(w[1], ly);
        w[2] = fmax(w[2], lx);
        w[3] = fmax(w[3], ly);
    }
    double margin = reach + 4.0 * node->style.font_size;
    for (int i = 0; i < 2; i++) {
        w[i] -= margin;
        w[i + 2] += margin;
    }
    size_t length = strnlen(node->text, KUI_LONG_TEXT);
    if (node->kind == KUI_TEXT && length < KUI_LONG_TEXT) {
        /* The text starts at the top of its box, and it has at most one line for each byte. */
        double line = node->style.font_size * fmax(3.0, node->style.line_height);
        app->text_hidden = node->y > w[3] ||
                           node->y + node->style.padding[1] + ((double)length + 1.0) * line < w[1];
    }
    app->text_windowed = length >= KUI_LONG_TEXT;
}

/* Emits a node's text at the end of the quads, growing them until all of it fits. The caller adds the
 * returned count. */
static int emit_node_text(KuiAppRec *app, const KuiNodeRec *node, uint32_t color) {
    if (app->text_hidden) return 0;
    for (int room = text_quads(strlen(node->text) + strlen(node->preedit)); reserve_quads(app, room); room *= 2) {
        int free_quads = app->quad_capacity - app->quad_count;
        int count = kui_text_node_emit(app, node, color, app->quads + app->quad_count, free_quads);
        if (count < free_quads || room > INT_MAX / 8) return count;
        room = free_quads;
    }
    return 0;
}

/* The system accent, read once per app. KUI_ACCENT=RRGGBB stands in for it in tests. */
uint32_t kui_accent_rgba(KuiAppRec *app) {
    if (app->accent_rgba == 0) {
        const char *forced = getenv("KUI_ACCENT");
        unsigned int rgb = 0;
        app->accent_rgba = forced != NULL && sscanf(forced, "%6x", &rgb) == 1
                               ? ((uint32_t)rgb << 8) | 0xFFu : kui_platform_accent_rgba();
    }
    return app->accent_rgba;
}

static KuiQuad *next_quad(KuiAppRec *app, const float clip[4]) {
    if (!reserve_quads(app, 1)) {
        return NULL;
    }
    KuiQuad *quad = &app->quads[app->quad_count++];
    memset(quad, 0, sizeof(*quad));
    memcpy(quad->clip, clip, sizeof(quad->clip));
    quad->clip_chain = app->active_clip_chain;
    quad->mask[5] = app->quad_grayscale;
    return quad;
}

KuiQuad *kui_next_quad(KuiAppRec *app, const float clip[4]) { return next_quad(app, clip); }

/* Blink paints box backgrounds and borders on the pixel-snapped border box:
 * each edge rounds to the nearest device pixel, so a 1px border at y=163.1
 * covers exactly one row instead of smearing across two. */
static double snap_device(const KuiAppRec *app, double v) {
    double scale = app->render_scale > 0.0 ? app->render_scale : 1.0;
    return floor(v * scale + 0.5) / scale;
}

/* The translate of a node and its ancestors, summed along the parent chain. Layout has
   already moved each node by these offsets, so the sum takes it back to its layout box.
   Returns false when a transform in the chain is not a translation. A root has parent -1;
   the walk stops after node_count steps so a malformed parent chain cannot loop. */
static bool translate_chain(const KuiAppRec *app, const KuiNodeRec *node, double *tx, double *ty) {
    *tx = 0.0;
    *ty = 0.0;
    const KuiNodeRec *n = node;
    for (int depth = 0; n != NULL && depth < app->node_count; depth++) {
        if (!kui_transform_is_identity(n->transform)) return false;
        *tx += n->style.translate_x;
        *ty += n->style.translate_y;
        n = n->parent >= 0 && n->parent < app->node_count ? &app->nodes[n->parent] : NULL;
    }
    return true;
}

/* A side whose edges snap to one place still draws a device pixel, as Blink's SnapSizeToPixel, so a
 * hairline never disappears at some positions. */
static double snapped_extent(const KuiAppRec *app, double edge, double from, double size) {
    double scale = app->render_scale > 0.0 ? app->render_scale : 1.0;
    double extent = snap_device(app, edge) - from;
    return extent <= 0.0 && size * scale > 4.0 / 64.0 ? 1.0 / scale : extent;
}

static void snapped_box(const KuiAppRec *app, const KuiNodeRec *node, double box[4]) {
    /* Blink snaps the layout box to device pixels, then paints the translate on top, and the
       translate can be fractional (a hover lift of 1.82 px, mid-transition). So the layout
       edges round first and the translate is added back after. A transform that is not a
       translation keeps the exact box. */
    double tx = 0.0, ty = 0.0;
    if (!translate_chain(app, node, &tx, &ty)) {
        /* Under any other transform Blink still snaps the box in the layer's own space before the
           transform maps it: two 15.3px cells on a turned face overlap by a whole device pixel,
           which shows as a crisp seam where they are translucent. */
        double x0 = snap_device(app, node->x), y0 = snap_device(app, node->y);
        box[0] = x0;
        box[1] = y0;
        box[2] = snapped_extent(app, node->x + node->w, x0, node->w);
        box[3] = snapped_extent(app, node->y + node->h, y0, node->h);
        return;
    }
    double lx = node->x - tx, ly = node->y - ty;
    double x0 = snap_device(app, lx), y0 = snap_device(app, ly);
    box[0] = x0 + tx;
    box[1] = y0 + ty;
    box[2] = snapped_extent(app, lx + node->w, x0, node->w);
    box[3] = snapped_extent(app, ly + node->h, y0, node->h);
}

/* CSS scales all four radii by the same factor if adjacent arcs would overlap.
 * A lone corner can fill the short side, while four large corners form a pill. */
double kui_corner_scale(const double radius[4], double w, double h) {
    double horizontal = fmax(radius[0] + radius[1], radius[2] + radius[3]);
    double vertical = fmax(radius[0] + radius[2], radius[1] + radius[3]);
    double scale = 1.0;
    if (horizontal > w && horizontal > 0) scale = w / horizontal;
    if (vertical > h && vertical > 0) scale = fmin(scale, h / vertical);
    return scale;
}

static double corner_scale(const double radius[4], double w, double h) {
    double horizontal = fmax(radius[0] + radius[1], radius[2] + radius[3]);
    double vertical = fmax(radius[0] + radius[2], radius[1] + radius[3]);
    double scale = 1.0;
    if (horizontal > w && horizontal > 0) scale = w / horizontal;
    if (vertical > h && vertical > 0) scale = fmin(scale, h / vertical);
    return scale;
}

static void resolved_radii(float out[4], const double radius[4], double w, double h) {
    double scale = corner_scale(radius, w, h);
    for (int i = 0; i < 4; i++) out[i] = (float)fmax(0, radius[i] * scale);
}

/* overflow clips the padding box: the snapped border box inset by the
 * border widths, with each corner's radius reduced by its wider border. */
static void padding_box(const KuiAppRec *app, const KuiNodeRec *node, const double radius[4], double box[4], float radii[4]) {
    const KuiStyle *s = &node->style;
    snapped_box(app, node, box);
    double l = fmax(s->border[0], 0.0), t = fmax(s->border[1], 0.0);
    double r = fmax(s->border[2], 0.0), b = fmax(s->border[3], 0.0);
    resolved_radii(radii, radius, box[2], box[3]);
    double widths[4][2] = {{l, t}, {r, t}, {l, b}, {r, b}};
    for (int i = 0; i < 4; i++)
        radii[i] = (float)fmax(radii[i] - fmax(widths[i][0], widths[i][1]), 0.0);
    if (s->radius_percent_x > 0 && s->radius_percent_y > 0) {
        double radius = fmin(box[2] * fmin(s->radius_percent_x, .5),
                             box[3] * fmin(s->radius_percent_y, .5));
        for (int i = 0; i < 4; i++)
            radii[i] = (float)fmax(radius - fmax(widths[i][0], widths[i][1]), 0);
    }
    box[0] += l;
    box[1] += t;
    box[2] = fmax(box[2] - l - r, 0.0);
    box[3] = fmax(box[3] - t - b, 0.0);
}

/* clip-path: inset() clips the layout border box. The four edges are CSS
 * pixels from each side. */
static bool clip_inset_box(const KuiNodeRec *node, double box[4]) {
    const KuiStyle *s = &node->style;
    if (!s->has_clip_inset) return false;
    /* CSS clips at the layout border box, not at the pixel-snapped paint box,
     * so fractional positions stay antialiased by the clip chain. */
    box[0] = node->x;
    box[1] = node->y;
    box[2] = node->w;
    box[3] = node->h;
    double l = fmax(s->clip_inset[3], 0.0), t = fmax(s->clip_inset[0], 0.0);
    double r = fmax(s->clip_inset[1], 0.0), b = fmax(s->clip_inset[2], 0.0);
    box[0] += l;
    box[1] += t;
    box[2] = fmax(box[2] - l - r, 0.0);
    box[3] = fmax(box[3] - t - b, 0.0);
    return true;
}

/* clip-path: circle() becomes a square clip-chain record with full corner
 * radii, which the fragment shader evaluates as an exact circle. Keeping the
 * square record preserves the circle on non-square boxes; a rounded box with
 * the same radii would become an ellipse. */
static bool clip_circle_shape(const KuiNodeRec *node, double box[4], float radii[4]) {
    const KuiStyle *s = &node->style;
    if (!s->has_clip_circle) return false;
    double radius = fmax(s->clip_circle[2], 0.0);
    double cx = node->x + s->clip_circle[0];
    double cy = node->y + s->clip_circle[1];
    box[0] = cx - radius;
    box[1] = cy - radius;
    box[2] = radius * 2.0;
    box[3] = radius * 2.0;
    radii[0] = radii[1] = radii[2] = radii[3] = (float)radius;
    return true;
}

/* Extends the active chain with a rounded clip and returns the new chain.
 * Past KUI_MAX_CLIP_DEPTH the outermost record drops: inner clips cut more. */
static int push_clip_chain(KuiAppRec *app, const KuiNodeRec *node, const double box[4], const float radii[4]) {
    if (app->clip_chain_count == 0) return 0;
    if (app->clip_chain_count >= app->clip_chain_capacity) {
        int capacity = app->clip_chain_capacity > 0 ? app->clip_chain_capacity * 2 : 64;
        KuiClipChain *chains = realloc(app->clip_chains, (size_t)capacity * sizeof(KuiClipChain));
        if (chains == NULL) return app->active_clip_chain;
        app->clip_chains = chains;
        app->clip_chain_capacity = capacity;
    }
    KuiClipChain *chain = &app->clip_chains[app->clip_chain_count];
    *chain = app->clip_chains[app->active_clip_chain];
    int count = (int)chain->count[0];
    if (count == KUI_MAX_CLIP_DEPTH) {
        memmove(chain->rect[0], chain->rect[1], sizeof(chain->rect[0]) * (KUI_MAX_CLIP_DEPTH - 1));
        memmove(chain->radii[0], chain->radii[1], sizeof(chain->radii[0]) * (KUI_MAX_CLIP_DEPTH - 1));
        memmove(chain->xform[0], chain->xform[1], sizeof(chain->xform[0]) * (KUI_MAX_CLIP_DEPTH - 1));
        memmove(chain->xform2[0], chain->xform2[1], sizeof(chain->xform2[0]) * (KUI_MAX_CLIP_DEPTH - 1));
        count--;
    }
    KuiTransform t = kui_transform_is_identity(node->transform)
        ? (KuiTransform){1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0} : node->transform;
    /* A box behind the viewer shows nothing: an empty rect clips all of it. */
    double from[2];
    bool shown = kui_transform_recenter(&t, box, from);
    chain->rect[count][0] = (float)(box[0] - from[0]);
    chain->rect[count][1] = (float)(box[1] - from[1]);
    chain->rect[count][2] = shown ? (float)(box[0] + box[2] - from[0]) : chain->rect[count][0];
    chain->rect[count][3] = shown ? (float)(box[1] + box[3] - from[1]) : chain->rect[count][1];
    memcpy(chain->radii[count], radii, sizeof(chain->radii[count]));
    /* The clip test maps a device point back into the node's space, so the chain stores the inverse
     * of the linear part and the forward translation. For perspective, invert A - translation * perspective before dividing in the shader. */
    t.a -= t.tx * t.px;
    t.c -= t.tx * t.py;
    t.b -= t.ty * t.px;
    t.d -= t.ty * t.py;
    double det = t.a * t.d - t.b * t.c;
    if (fabs(det) < 1e-12) det = 1e-12;
    chain->xform[count][0] = (float)(t.d / det);
    chain->xform[count][1] = (float)(-t.b / det);
    chain->xform[count][2] = (float)(-t.c / det);
    chain->xform[count][3] = (float)(t.a / det);
    chain->xform2[count][0] = (float)t.tx;
    chain->xform2[count][1] = (float)t.ty;
    chain->xform2[count][2] = (float)t.px;
    chain->xform2[count][3] = (float)t.py;
    chain->count[0] = (float)(count + 1);
    return app->clip_chain_count++;
}

/* A mask is a linear alpha ramp along the box, in CSS angle convention. It goes on every quad the
 * box paints itself, and its children paint afterwards without it. */
static void apply_mask(KuiAppRec *app, KuiNodeRec *node, int first) {
    KuiStyle *s = &node->style;
    double angle = (s->mask_angle - 90.0) * 3.14159265358979323846 / 180.0;
    double dx = cos(angle), dy = sin(angle);
    double length = fabs(dx) * node->w + fabs(dy) * node->h;
    if (length <= 0.0) return;
    for (int i = first; i < app->quad_count; i++) {
        KuiQuad *quad = &app->quads[i];
        quad->mask[0] = (float)(dx * node->w / length);
        quad->mask[1] = (float)(dy * node->h / length);
        quad->mask[2] = (float)s->mask_start;
        quad->mask[3] = (float)s->mask_peak;
        quad->mask[4] = (float)s->mask_end;
    }
}

static void add_shadow_layer(KuiAppRec *app, KuiNodeRec *node, double opacity,
                             const float clip[4], uint32_t color, double x_offset,
                             double y_offset, double blur_amount, double spread,
                             bool inset) {
    if ((color & 0xFF) == 0) return;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    double box[4];
    snapped_box(app, node, box);
    if (inset) {
        quad->x = (float)box[0];
        quad->y = (float)box[1];
        quad->w = (float)box[2];
        quad->h = (float)box[3];
        quad->kind = 9;
        quad->points[0] = (float)(box[2] * fmin(fmax(node->style.radius_percent_x, 0), 0.5));
        quad->points[1] = (float)(box[3] * fmin(fmax(node->style.radius_percent_y, 0), 0.5));
        quad->softness = (float)fmax(blur_amount, 0.0);
        quad->gradient[0] = (float)x_offset;
        quad->gradient[1] = (float)y_offset;
        quad->border[0] = (float)spread;
    } else {
        double blur = fmax(blur_amount * 1.5, 1.0);
        quad->x = (float)(node->x + x_offset - spread - blur);
        quad->y = (float)(node->y + y_offset - spread - blur);
        quad->w = (float)(node->w + spread * 2.0 + blur * 2.0);
        quad->h = (float)(node->h + spread * 2.0 + blur * 2.0);
        quad->kind = 3;
        quad->softness = (float)fmax(blur_amount, 0.0);
    }
    set_color(quad->color, color, opacity);
    /* CSS grows the corner radius of an outer shadow by its spread, and the shape grows by the
       same amount. An inset shadow keeps the box radius. */
    double grow = inset ? 0.0 : spread;
    resolved_radii(quad->radii, node->style.radius, node->w, node->h);
    if (node->style.radius_percent_x > 0 && node->style.radius_percent_y > 0) {
        float radius = (float)fmin(node->w * fmin(node->style.radius_percent_x, .5),
                                   node->h * fmin(node->style.radius_percent_y, .5));
        for (int i = 0; i < 4; ++i) quad->radii[i] = radius;
        /* Both axes of a percentage radius, grown by the spread as CSS grows each radius. */
        if (!inset) {
            quad->points[6] = (float)(node->w * fmin(node->style.radius_percent_x, .5) + grow);
            quad->points[7] = (float)(node->h * fmin(node->style.radius_percent_y, .5) + grow);
        }
    }
    if (!inset) {
        /* Outer shadows are clipped out of the original border box even for
         * translucent fills. Preserve that box separately from the spread. */
        quad->gradient[0] = (float)x_offset;
        quad->gradient[1] = (float)y_offset;
        quad->border[0] = (float)spread;
        /* A box that lets its backdrop show through (a translucent fill, a backdrop blur) would show
         * the shadow beneath it too; CSS never paints an outer shadow there. */
        uint32_t fill_alpha = node->style.fill & 0xFFu;
        bool see_through = (fill_alpha > 0 && fill_alpha < 255) || node->style.backdrop_blur > 0.0;
        quad->border[1] = node->style.shadow_outside || see_through ? 1.0f : 0.0f;
        for (int i = 0; i < 4; ++i) {
            quad->points[i] = quad->radii[i];
            quad->radii[i] = (float)fmax(quad->radii[i] + grow, 0.0);
        }
    }
}

/* Whether a state-gated shadow layer paints now: a `:hover` layer while the node's hover scope is
 * hovered, a `:focus` layer while it (or its focus scope) holds focus. */
static uint32_t scale_alpha(uint32_t color, double factor);

static bool shadow_layer_on(KuiAppRec *app, const KuiNodeRec *node, const KuiShadowLayer *layer) {
    int index = (int)(node - app->nodes);
    if (layer->when == KUI_SHADOW_UNLESS_ACTIVE) return !kui_active_target(app, index);
    if (layer->when == KUI_SHADOW_WHEN_HOVER) return kui_hover_target(app, index);
    if (layer->when == KUI_SHADOW_WHEN_FOCUS) return app->focused == index || kui_focus_target(app, index);
    return true;
}

/* How much of a layer paints: all of an unconditional one; a state layer as far as its transition
 * has brought it in. */
static double shadow_layer_gate(KuiAppRec *app, const KuiNodeRec *node, const KuiShadowLayer *layer) {
    if (layer->when == KUI_SHADOW_WHEN_ALWAYS) return 1.0;
    if (!node->style.shadow_gates_stepped) return shadow_layer_on(app, node, layer) ? 1.0 : 0.0;
    return fmin(fmax(layer->gate, 0.0), 1.0);
}

/* A state layer part way in: CSS interpolates from `none`, a transparent layer with zero lengths. */
static void add_gated_layer(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4],
                            const KuiShadowLayer *layer, double gate, bool inset) {
    uint32_t color = app->shadow_layer_alpha != 1.0 ? scale_alpha(layer->color, app->shadow_layer_alpha)
                                                    : layer->color;
    uint32_t alpha = (uint32_t)lround((double)(color & 255) * gate);
    add_shadow_layer(app, node, opacity, clip, (color & 0xFFFFFF00u) | alpha, layer->x * gate,
                     layer->y * gate, layer->blur * gate, layer->spread * gate, inset);
}

static void add_shadow(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    /* Layers four to eight paint first, last listed first, so the first listed layer ends on top. */
    for (int k = s->shadow_count - 1; k >= 0; k--) {
        const KuiShadowLayer *layer = kui_shadow_layer(app, s, k);
        double gate = shadow_layer_gate(app, node, layer);
        if (!layer->inset && gate > 0.0) {
            int before = app->quad_count;
            add_gated_layer(app, node, opacity, clip, layer, gate, false);
            /* A state's ring around a box that may turn clear (a focused field's transparent fill)
             * never shows under it: CSS paints an outer shadow only outside the border box. */
            if (layer->when != KUI_SHADOW_WHEN_ALWAYS && app->quad_count > before)
                app->quads[app->quad_count - 1].border[1] = 1.0f;
        }
    }
    /* CSS paints the first listed layer on top, so the third is drawn first. */
    if (!s->shadow3_inset)
        add_shadow_layer(app, node, opacity, clip, s->shadow3_color, s->shadow3_x,
                         s->shadow3_y, s->shadow3_blur, s->shadow3_spread, false);
    if (!s->shadow2_inset)
        add_shadow_layer(app, node, opacity, clip, s->shadow2_color, s->shadow2_x,
                         s->shadow2_y, s->shadow2_blur, s->shadow2_spread, false);
    if (!s->shadow_inset)
        add_shadow_layer(app, node, opacity, clip, s->shadow_color, s->shadow_x,
                         s->shadow_y, s->shadow_blur, s->shadow_spread, false);
}

static void add_inset_shadow(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    for (int k = s->shadow_count - 1; k >= 0; k--) {
        const KuiShadowLayer *layer = kui_shadow_layer(app, s, k);
        double gate = shadow_layer_gate(app, node, layer);
        if (layer->inset && gate > 0.0) add_gated_layer(app, node, opacity, clip, layer, gate, true);
    }
    if (s->shadow3_inset)
        add_shadow_layer(app, node, opacity, clip, s->shadow3_color, s->shadow3_x,
                         s->shadow3_y, s->shadow3_blur, s->shadow3_spread, true);
    if (s->shadow2_inset)
        add_shadow_layer(app, node, opacity, clip, s->shadow2_color, s->shadow2_x,
                         s->shadow2_y, s->shadow2_blur, s->shadow2_spread, true);
    if (s->shadow_inset)
        add_shadow_layer(app, node, opacity, clip, s->shadow_color, s->shadow_x,
                         s->shadow_y, s->shadow_blur, s->shadow_spread, true);
}

static void clamp_corner_radii(KuiNodeRec *node);

/* The background paint: a gradient tile the engine rasterized, tiled over the node's border box
 * under the border and the children. */
static void add_paint(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    if (node->paint == 0) return;
    KuiPaint *paint = kui_paint_find(app, node->paint);
    if (paint == NULL || paint->tile_width <= 0 || paint->tile_height <= 0) return;
    double box[4];
    snapped_box(app, node, box);
    if (box[2] <= 0.0 || box[3] <= 0.0) return;
    double scale = app->render_scale >= 1.0 ? app->render_scale : 1.0;
    int pixel_w = (int)ceil((paint->repeat ? paint->tile_width : box[2]) * scale);
    int pixel_h = (int)ceil((paint->repeat ? paint->tile_height : box[3]) * scale);
    if (pixel_w < 1) pixel_w = 1;
    if (pixel_h < 1) pixel_h = 1;
    char key[128];
    SDL_snprintf(key, sizeof(key), "paint:%016llx:%dx%d", (unsigned long long)paint->hash, pixel_w, pixel_h);
    int iw = 0, ih = 0;
    bool loading = false;
    SDL_GPUTexture *texture = kui_image_get(app, NULL, key, pixel_w, pixel_h, false, g_light_theme, &loading, &iw, &ih);
    if (texture == NULL) return;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    quad->x = (float)box[0];
    quad->y = (float)box[1];
    quad->w = (float)box[2];
    quad->h = (float)box[3];
    if (paint->repeat) {
        /* A background-position shifts where the tiling starts, so the sampled coordinates are
         * relative to the offset point rather than to the box's corner. */
        double ox = paint->offset_x + node->style.paint_shift_x;
        double oy = paint->offset_y + node->style.paint_shift_y;
        quad->u0 = (float)(-ox / (double)paint->tile_width);
        quad->v0 = (float)(-oy / (double)paint->tile_height);
        quad->u1 = (float)((box[2] - ox) / (double)paint->tile_width);
        quad->v1 = (float)((box[3] - oy) / (double)paint->tile_height);
    } else {
        quad->u0 = 0.0f;
        quad->v0 = 0.0f;
        quad->u1 = 1.0f;
        quad->v1 = 1.0f;
    }
    if (node->mirror_swapped) {
        float left = quad->u0;
        quad->u0 = quad->u1;
        quad->u1 = left;
    }
    quad->texture = texture;
    set_exact_color(quad->color, 0xFFFFFFFFu, opacity);
    double saved_radius[4] = {node->style.radius[0], node->style.radius[1],
                              node->style.radius[2], node->style.radius[3]};
    clamp_corner_radii(node);
    quad->radii[0] = (float)node->style.radius[0];
    quad->radii[1] = (float)node->style.radius[1];
    quad->radii[2] = (float)node->style.radius[2];
    quad->radii[3] = (float)node->style.radius[3];
    for (int i = 0; i < 4; i++) node->style.radius[i] = saved_radius[i];
    if (node->style.radius_percent_x > 0.0f || node->style.radius_percent_y > 0.0f) {
        quad->points[0] = (float)(box[2] * fmin(fmax(node->style.radius_percent_x, 0.0f), 0.5f));
        quad->points[1] = (float)(box[3] * fmin(fmax(node->style.radius_percent_y, 0.0f), 0.5f));
    }
    quad->kind = 5;
    quad->points[3] = 1; /* Premultiplied paint texture. */
    quad->softness = paint->repeat ? 1.0f : 0.0f;
}

static int border_style_for(const KuiStyle *s, int side);
static void side_paint_colours(KuiAppRec *app, const KuiNodeRec *node, uint32_t out[4]);

/* Keep the fill edge under the solid portion of an opaque rounded border.
 * Antialiasing both at the outside contour lets the fill leak through. */
static void inset_covered_fill(KuiAppRec *app, KuiNodeRec *node, KuiQuad *quad) {
    const KuiStyle *s = &node->style;
    if (!(quad->radii[0] || quad->radii[1] || quad->radii[2] || quad->radii[3])) return;
    double width = s->border[0];
    for (int i = 0; i < 4; i++) {
        if (s->border[i] <= 0 || border_style_for(s, i) != 0) return;
        width = fmin(width, s->border[i]);
    }
    uint32_t colors[4];
    side_paint_colours(app, node, colors);
    for (int i = 0; i < 4; i++) if ((colors[i] & 255) != 255) return;
    float inset = (float)fmin(width * 0.5, 1.0 / fmax(app->render_scale, 1.0));
    quad->x += inset;
    quad->y += inset;
    quad->w -= 2 * inset;
    quad->h -= 2 * inset;
    for (int i = 0; i < 4; i++) quad->radii[i] = fmaxf(0, quad->radii[i] - inset);
}

static void add_fill_quad(KuiAppRec *app, KuiNodeRec *node, double opacity,
                          const float clip[4], int kind, uint32_t first, uint32_t second) {
    KuiStyle *s = &node->style;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) {
        return;
    }
    double box[4];
    snapped_box(app, node, box);
    bool percent_radius = s->radius_percent_x > 0.0f || s->radius_percent_y > 0.0f;
    bool ellipse = kind == 0 && percent_radius;
    bool gradient_ellipse = percent_radius && (kind == 1 || kind == 2);
    double pad = (kind == 10 || ellipse || gradient_ellipse) ? 0.0 : 1.0;
    quad->x = (float)(box[0] - pad);
    quad->y = (float)(box[1] - pad);
    quad->w = (float)(box[2] + pad * 2.0);
    quad->h = (float)(box[3] + pad * 2.0);
    /* The vertex stage shrinks kinds below 4.5 by points1.xy. That pad must be
     * the same one the quad was expanded by above, or a fill whose pad is 0
     * (percent-radius gradients) is drawn one pixel inside its box. */
    quad->points[4] = (float)pad;
    quad->points[5] = (float)pad;
    set_color(quad->color, first, opacity);
    set_color(quad->color2, second, opacity);
    resolved_radii(quad->radii, s->radius, box[2], box[3]);
    quad->kind = kind;
    if (kind == 0 && !ellipse && opacity == 1) inset_covered_fill(app, node, quad);
    if (ellipse) {
        quad->kind = 11;
        quad->points[0] = (float)(box[2] * fmin(fmax(s->radius_percent_x, 0.0f), 0.5f));
        quad->points[1] = (float)(box[3] * fmin(fmax(s->radius_percent_y, 0.0f), 0.5f));
        quad->points[2] = 0.0f;
        quad->points[3] = 0.0f;
    } else if (gradient_ellipse) {
        /* Gradient fills keep points0/border for their colour stops.
         * points1.zw is unused there; points1.xy is the vertex pad. */
        quad->points[6] = (float)(box[2] * fmin(fmax(s->radius_percent_x, 0.0f), 0.5f));
        quad->points[7] = (float)(box[3] * fmin(fmax(s->radius_percent_y, 0.0f), 0.5f));
    }
    /* CSS gradients measure 0deg as bottom-to-top; the shader measures
     * 0deg as left-to-right. Keep the builder parameter CSS-compatible. */
    double angle = (s->gradient_angle - 90.0) * 3.14159265358979323846 / 180.0;
    double dx = cos(angle), dy = sin(angle);
    double length = fabs(dx) * node->w + fabs(dy) * node->h;
    /* Project the physical box onto the gradient axis. The shader receives
     * normalized local coordinates, so each component includes that axis's
     * size. This keeps diagonal gradients correct in non-square rectangles. */
    quad->gradient[0] = length > 0.0 ? (float)(dx * node->w / length) : 0.0f;
    quad->gradient[1] = length > 0.0 ? (float)(dy * node->h / length) : 0.0f;
    if (s->gradient_mode == 2 || s->gradient_mode == 3) {
        quad->gradient[0] = (float)s->gradient_center_x;
        quad->gradient[1] = (float)s->gradient_center_y;
    }
    if (kind == 2) {
        quad->softness = (float)(s->gradient_radial_size +
                                 (s->gradient_radial_ellipse ? 10 : 0));
    }
    if (s->gradient_mode == 3) {
        quad->softness = (float)(s->gradient_angle * 3.14159265358979323846 / 180.0);
    }
    /* A repeating gradient's period goes in points1.w. points1.xy is the vertex pad and uv.xy
     * is interpolated across the quad, so neither can carry it. Percent-radius fills keep
     * points1.w for an ellipse radius, so they stay unrepeated. Linear periods are fractions
     * of the gradient line and conic periods are fractions of a turn; radial periods stay in
     * CSS px, which the shader measures from the centre. */
    if (s->gradient_period > 0.0 && !gradient_ellipse && (kind == 1 || kind == 2 || kind == 10)) {
        double period = s->gradient_period;
        if (kind == 1) period = length > 0.0 ? period / length : 0.0;
        if (kind == 10) period = period / 360.0;
        quad->points[7] = (float)period;
    }
    if (s->gradient_c != 0) {
        set_color(quad->points, s->gradient_c, 1.0);
        set_color(quad->border, s->gradient_d, 1.0);
        quad->u1 = (float)s->gradient_c_pos;
        quad->v1 = (float)(s->gradient_d_pos > 0.0 ? s->gradient_d_pos : 1.0);
    }
}

static double cubic_bezier(double x1, double y1, double x2, double y2, double x) {
    double lo = 0.0, hi = 1.0;
    double t = x;
    for (int iteration = 0; iteration < 24; iteration++) {
        double u = 1.0 - t;
        double current = 3.0 * u * u * t * x1 + 3.0 * u * t * t * x2 + t * t * t;
        if (current < x) lo = t;
        else hi = t;
        t = (lo + hi) * 0.5;
    }
    double u = 1.0 - t;
    return 3.0 * u * u * t * y1 + 3.0 * u * t * t * y2 + t * t * t;
}

static double transition_ease(int easing, const float *bezier, int steps, int jump, double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    if (easing == KUI_EASE_LINEAR) return t;
    if (easing == 8 && bezier != NULL && bezier[0] >= KUI_SPRING_MARK) return kui_spring_at(bezier[1], t);
    if (easing == 8 && bezier != NULL)
        return cubic_bezier(bezier[0], bezier[1], bezier[2], bezier[3], t);
    if (easing == 9) {
        int n = steps > 0 ? steps : 1;
        int mode = jump & 3;
        if (mode == 1) return fmin(1.0, floor(t * n + 1.0) / n);
        if (mode == 2) return n <= 1 ? 0.0 : floor(t * n) / (n - 1);
        if (mode == 3) return floor(t * n + 1.0) / (n + 1);
        return floor(t * n) / n;
    }
    if (easing == KUI_EASE_CSS) return cubic_bezier(0.25, 0.1, 0.25, 1.0, t);
    if (easing == KUI_EASE_CSS_IN) return cubic_bezier(0.42, 0.0, 1.0, 1.0, t);
    if (easing == KUI_EASE_CSS_OUT) return cubic_bezier(0.0, 0.0, 0.58, 1.0, t);
    if (easing == KUI_EASE_CSS_IN_OUT) return cubic_bezier(0.42, 0.0, 0.58, 1.0, t);
    if (easing == KUI_EASE_IN) { double u = 1.0 - t; return 1.0 - u * u * u; }
    if (easing == KUI_EASE_IN_OUT) return t < 0.5 ? 4.0 * t * t * t : 1.0 - pow(-2.0 * t + 2.0, 3.0) / 2.0;
    { double u = 1.0 - t; return 1.0 - u * u * u; }
}

double kui_transition_ease(int easing, const float *bezier, int steps, int jump, double t) {
    return transition_ease(easing, bezier, steps, jump, t);
}


/* The caret stays solid for a moment after it moves or the text changes, then blinks
 * 530 ms on and 530 ms off, the browsers' insertion point period. The phase is read from the
 * wall clock against the last reset, never counted in frames, so it stays even at any frame rate.
 * Headless runs keep it solid so snapshots do not depend on timing. */
#define KUI_CARET_BLINK_NS 530000000ull
static bool caret_phase_on(uint64_t elapsed) {
    if (elapsed < KUI_CARET_BLINK_NS) return true;
    return ((elapsed - KUI_CARET_BLINK_NS) / KUI_CARET_BLINK_NS) % 2 == 1;
}

static bool caret_blink_on(KuiAppRec *app, const KuiNodeRec *node) {
    int index = (int)(node - app->nodes);
    size_t length = strlen(node->text);
    uint64_t now = SDL_GetTicksNS();
    if (!app->caret_blink_reset_ns || index != app->caret_blink_node || node->caret_index != app->caret_blink_index ||
        length != app->caret_blink_length) {
        app->caret_blink_node = index;
        app->caret_blink_index = node->caret_index;
        app->caret_blink_length = length;
        app->caret_blink_reset_ns = now;
    }
    app->caret_blink_drawn = true;
    if (app->headless && app->live == NULL) return true;
    bool on = caret_phase_on(now - app->caret_blink_reset_ns);
    if (on != app->caret_blink_drawn_on && getenv("KUI_FOCUS_TRACE") != NULL)
        fprintf(stderr, "caret %s %s at %llu ms\n", node->key, on ? "on" : "off",
                (unsigned long long)(now / 1000000u));
    app->caret_blink_drawn_on = on;
    return app->caret_blink_drawn_on;
}

uint64_t kui_caret_blink_wait_ns(KuiAppRec *app) {
    if (app == NULL || !app->caret_blink_drawn || (app->headless && app->live == NULL)) return UINT64_MAX;
    uint64_t elapsed = SDL_GetTicksNS() - app->caret_blink_reset_ns;
    /* An edge can pass between the animation query and entering poll.
     * Draw the pending phase before scheduling the following edge. */
    if (caret_phase_on(elapsed) != app->caret_blink_drawn_on) return 0;
    return KUI_CARET_BLINK_NS - elapsed % KUI_CARET_BLINK_NS;
}

/* True once the clock has crossed a blink edge since the caret was last drawn, so the run loop
 * treats the edge as a frame to draw; a wake with no event would otherwise draw nothing. */
bool kui_caret_blink_due(KuiAppRec *app) {
    if (app == NULL || !app->caret_blink_drawn || (app->headless && app->live == NULL)) return false;
    return caret_phase_on(SDL_GetTicksNS() - app->caret_blink_reset_ns) != app->caret_blink_drawn_on;
}

static double render_box_step(KuiBoxTransition *state, double base, double target, double now,
                              double duration, double delay, int easing, const float *bezier,
                              int steps, int jump) {
    if (!state->initialized) {
        state->initialized = true;
        state->base = base;
        state->value = base;
        state->target = target;
        state->from = base;
        state->start = now;
        state->active = duration > 0.0 && fabs(target - base) > 0.0001;
    } else if (fabs(target - state->target) > 0.0001) {
        state->from = state->active ? state->value : state->target;
        state->target = target;
        state->start = now;
        state->active = duration > 0.0 && fabs(state->target - state->from) > 0.0001;
    }
    if (state->active) {
        double elapsed = now - state->start - delay;
        double t = elapsed <= 0.0 ? 0.0 : elapsed / duration;
        if (t >= 1.0) { t = 1.0; state->active = false; }
        state->value = state->from + (state->target - state->from) * transition_ease(easing, bezier, steps, jump, t);
    } else {
        state->value = target;
    }
    return state->value;
}

static bool color_close(uint32_t a, uint32_t b, int tolerance) {
    for (int shift = 0; shift < 32; shift += 8) {
        int x = (int)((a >> shift) & 0xFFu);
        int y = (int)((b >> shift) & 0xFFu);
        if (abs(x - y) > tolerance) return false;
    }
    return true;
}

static uint32_t mix_color(uint32_t from, uint32_t to, double t) {
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        double a = (double)((from >> shift) & 0xFFu);
        double b = (double)((to >> shift) & 0xFFu);
        uint32_t v = (uint32_t)(a + (b - a) * t + 0.5);
        out |= (v & 0xFFu) << shift;
    }
    return out;
}

static uint32_t preblend_color(uint32_t color, uint32_t backdrop, double group) {
    if (group >= 0.9999) return color;
    uint32_t out = color & 0xFFu;
    for (int shift = 8; shift <= 24; shift += 8) {
        double a = (double)((color >> shift) & 0xFFu);
        double b = (double)((backdrop >> shift) & 0xFFu);
        uint32_t v = (uint32_t)(a * group + b * (1.0 - group) + 0.5);
        out |= (v & 0xFFu) << shift;
    }
    return out;
}

static uint32_t scale_alpha(uint32_t color, double factor) {
    double a = (double)(color & 0xFFu) * factor;
    return (color & 0xFFFFFF00u) | (uint32_t)fmin(fmax(a + 0.5, 0.0), 255.0);
}


/* The colour matrix of a backdrop filter: row-major 3x3 in m and the offset in o, so that each
 * blurred backdrop pixel becomes M c + o. backdropMatrix replaces backdropSaturate when it is set.
 * Saturate alone gives the matrix the CSS filter defines. */
static void backdrop_color_matrix(const KuiStyle *s, float m[9], float o[3]) {
    if (s->has_backdrop_matrix) {
        for (int i = 0; i < 9; i++) {
            m[i] = (float)s->backdrop_matrix[i];
        }
        for (int i = 0; i < 3; i++) {
            o[i] = (float)s->backdrop_matrix[9 + i];
        }
        return;
    }
    double k = s->has_backdrop_saturate ? fmax(s->backdrop_saturate, 0.0) : 1.0;
    m[0] = (float)(0.213 + 0.787 * k);
    m[1] = (float)(0.715 - 0.715 * k);
    m[2] = (float)(0.072 - 0.072 * k);
    m[3] = (float)(0.213 - 0.213 * k);
    m[4] = (float)(0.715 + 0.285 * k);
    m[5] = (float)(0.072 - 0.072 * k);
    m[6] = (float)(0.213 - 0.213 * k);
    m[7] = (float)(0.715 - 0.715 * k);
    m[8] = (float)(0.072 + 0.928 * k);
    o[0] = 0.0f;
    o[1] = 0.0f;
    o[2] = 0.0f;
}

/* backdrop-filter. The marker covers the border box plus a one-pixel pad, the same pad a fill gets
 * for anti-aliasing, and it carries the blur radius in softness. The composite needs no spare
 * fields, so the colour matrix uses them: color2 holds m00 to m10, border holds m11 to m21,
 * gradient.x holds m22, and points0.x, points0.w and points1.z hold the offset. The inverse viewport
 * size is in points0.yz and the pad in points1.xy. The GPU path blurs what is painted before the
 * marker, applies the matrix and composites the result inside the rounded box, under the node's
 * fill. Opacity fades the composite. The software path skips the marker. */
static void add_backdrop_filter(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    double blur = s->backdrop_blur > 0.0 ? s->backdrop_blur : 0.0;
    double saturate = s->has_backdrop_saturate ? fmax(s->backdrop_saturate, 0.0) : 1.0;
    if ((blur <= 0.0 && !s->has_backdrop_matrix && saturate == 1.0) || opacity <= 0.0 ||
        app->width <= 0.0 || app->height <= 0.0) {
        return;
    }
    double box[4];
    snapped_box(app, node, box);
    if (box[2] <= 0.0 || box[3] <= 0.0) {
        return;
    }
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) {
        return;
    }
    const double pad = 1.0;
    quad->x = (float)(box[0] - pad);
    quad->y = (float)(box[1] - pad);
    quad->w = (float)(box[2] + pad * 2.0);
    quad->h = (float)(box[3] + pad * 2.0);
    quad->points[4] = (float)pad;
    quad->points[5] = (float)pad;
    set_color(quad->color, 0xFFFFFFFF, opacity);
    resolved_radii(quad->radii, s->radius, box[2], box[3]);
    float m[9];
    float o[3];
    backdrop_color_matrix(s, m, o);
    quad->kind = KUI_QUAD_BACKDROP_FILTER;
    quad->softness = (float)blur;
    for (int i = 0; i < 4; i++) {
        quad->color2[i] = m[i];
        quad->border[i] = m[4 + i];
    }
    quad->gradient[0] = m[8];
    quad->points[0] = o[0];
    quad->points[1] = (float)(1.0 / app->width);
    quad->points[2] = (float)(1.0 / app->height);
    quad->points[3] = o[1];
    quad->points[6] = o[2];
}

/* A filtered node is bracketed by KUI_QUAD_FILTER_BEGIN and KUI_QUAD_FILTER_END, and everything the node
 * paints falls between them. The begin marker's softness is the blur sigma in CSS pixels. Its colour is
 * the drop-shadow colour, with alpha zero when the node has no shadow, and points0 holds the shadow
 * offset and blur radius. The device reads these fields when it lays out the span. Returns false when
 * the node has no filter, so the caller emits no end marker. */
static bool add_filter_begin_values(KuiAppRec *app, KuiNodeRec *node, double opacity,
                                    const float clip[4], double blur, uint32_t shadow_color,
                                    double shadow_x, double shadow_y, double shadow_blur) {
    bool shadowed = (shadow_color & 0xFFu) != 0;
    if ((blur <= 0.0 && !shadowed) || opacity <= 0.0 || app->width <= 0.0 || app->height <= 0.0) {
        return false;
    }
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) {
        return false;
    }
    double box[4];
    snapped_box(app, node, box);
    quad->x = (float)box[0];
    quad->y = (float)box[1];
    quad->w = (float)box[2];
    quad->h = (float)box[3];
    quad->kind = KUI_QUAD_FILTER_BEGIN;
    /* The filter pass runs on screen-space pixels after the transform.
     * Carry uniform scaling through to the filter's CSS blur radius. */
    KuiTransform t = node->transform;
    double sx = hypot(t.a, t.b), sy = hypot(t.c, t.d);
    if (t.px == 0 && t.py == 0 && t.pw == 0 && sx > 0 && fabs(sx - sy) < 1e-6 &&
        fabs(t.a * t.c + t.b * t.d) < 1e-6) blur *= sx;
    quad->softness = (float)blur;
    quad->points[0] = (float)shadow_x;
    quad->points[1] = (float)shadow_y;
    quad->points[2] = (float)shadow_blur;
    set_color(quad->color, shadowed ? shadow_color : 0u, opacity);
    return true;
}

/* A node's filter spans. Each drop-shadow and the blur get their own span, opened outermost
 * first, so the spans close in the reverse order. Returns how many were opened. */
static int add_filter_span(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    int opened = 0;
    if (add_filter_begin_values(app, node, opacity, clip, s->filter_blur > 0.0 ? s->filter_blur : 0.0,
                                s->filter_shadow_color, s->filter_shadow_x, s->filter_shadow_y,
                                s->filter_shadow_blur)) {
        opened++;
    }
    if (add_filter_begin_values(app, node, opacity, clip, 0.0, s->filter_shadow2_color,
                                s->filter_shadow2_x, s->filter_shadow2_y, s->filter_shadow2_blur)) {
        opened++;
    }
    if (node->svg_filter > 0 && opacity > 0.0) {
        KuiQuad *quad = next_quad(app, clip);
        if (quad != NULL) {
            double box[4];
            snapped_box(app, node, box);
            quad->kind = KUI_QUAD_FILTER_BEGIN;
            quad->svg_filter = node->svg_filter;
            quad->x = (float)box[0];
            quad->y = (float)box[1];
            quad->w = (float)box[2];
            quad->h = (float)box[3];
            for (int c = 0; c < 4; c++) quad->color[c] = 1.0f;
            quad->color[3] = (float)opacity;
            quad->points[3] = (float)opacity;
            opened++;
        }
    }
    return opened;
}

static void add_filter_end(KuiAppRec *app, const float clip[4]) {
    KuiQuad *quad = next_quad(app, clip);
    if (quad != NULL) {
        quad->kind = KUI_QUAD_FILTER_END;
    }
}

/* The fill colours as the app set them, before group opacity blends them with the backdrop. A fill
 * transition follows these, so a fading node does not restart its colour transition every frame. */
typedef struct FillColors {
    uint32_t fill, hover, active, focus, backdrop;
    double group;
} FillColors;

/* An invisible node is not painted, so the paint transitions below never see their last frame
 * and would stay active, keeping the app drawing frames forever. Nothing of it shows, so its fill,
 * corner and shadow colours jump to where they were heading, as do its descendants'. */
/* True when nothing else paints inside the translucent ancestors of `index`: each ancestor up to
 * the outermost translucent one has this branch as its only shown child and paints nothing itself.
 * Then the ancestors' opacity can go into the node's own alpha. */
static bool node_paints_itself(const KuiAppRec *app, const KuiNodeRec *n) {
    const KuiStyle *s = &n->style;
    return (s->fill & 0xFFu) != 0 || s->gradient_mode || n->paint || (s->shadow_color & 0xFFu) != 0 ||
           s->border[0] > 0.0 || s->border[1] > 0.0 || s->border[2] > 0.0 || s->border[3] > 0.0 ||
           (s->shadow2_color & 0xFFu) != 0 || (s->shadow3_color & 0xFFu) != 0 ||
           (s->shadow_count > 0 && (kui_shadow_layer(app, s, 0)->color & 0xFFu) != 0) || s->backdrop_blur > 0.0;
}

static bool alone_in_translucent_groups(const KuiAppRec *app, int index) {
    bool alone = true;
    int child = index;
    for (int p = app->nodes[index].parent; p >= 0 && p < app->node_count; child = p, p = app->nodes[p].parent) {
        const KuiNodeRec *parent = &app->nodes[p];
        int shown = 0;
        for (int c = parent->first_child; c >= 0; c = app->nodes[c].next_sibling) {
            if (app->nodes[c].used && !app->nodes[c].hidden && kui_node_state(app, c)->opacity_value > 0.0) shown++;
        }
        if (shown > 1 || node_paints_itself(app, parent)) alone = false;
        if (kui_node_state(app, p)->opacity_value < 0.9999 && !alone) return false;
    }
    (void)child;
    return true;
}

static void settle_hidden_paint(KuiAppRec *app, int index) {
    if (index < 0 || index >= KUI_MAX_NODES) return;
    if (kui_node_state(app, index)->transition_active) {
        kui_node_state(app, index)->transition_active = false;
        kui_node_state(app, index)->transition_color = kui_node_state(app, index)->transition_target;
    }
    if (kui_node_state(app, index)->radius_active) {
        kui_node_state(app, index)->radius_active = false;
        memcpy(kui_node_state(app, index)->radius_value, kui_node_state(app, index)->radius_target, sizeof(kui_node_state(app, index)->radius_value));
    }
    if (kui_node_state(app, index)->shadow_color_active) {
        kui_node_state(app, index)->shadow_color_active = false;
        kui_node_state(app, index)->shadow_color_value = kui_node_state(app, index)->shadow_color_target;
    }
    kui_node_state(app, index)->text_tr.active = false;
    kui_node_state(app, index)->border_tr.active = false;
    for (int child = app->nodes[index].first_child; child >= 0 && child < app->node_count; child = app->nodes[child].next_sibling)
        settle_hidden_paint(app, child);
}

static void add_fill(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4], const FillColors *raw) {
    KuiStyle *s = &node->style;
    uint32_t fill = raw->fill;
    bool on_this_node = kui_pointer_on(app, (int)(node - app->nodes));
    if (raw->hover != 0 && kui_hover_target(app, (int)(node - app->nodes))) fill = raw->hover;
    /* `.card:hover` sits nearer the card than `.main:hover .card`, so when the pointer is on the card
     * itself its own colour wins over the one the group gave it. */
    if (on_this_node && s->hover_self_fill != 0) fill = s->hover_self_fill;
    if (raw->active != 0 && kui_active_target(app, (int)(node - app->nodes)))
        fill = raw->active;
    int focus_index = (int)(node - app->nodes);
    if (app->focused == focus_index) {
        if (s->focus_visible_fill != 0 && kui_focus_visible(app, focus_index)) fill = s->focus_visible_fill;
        else if (raw->focus != 0) fill = raw->focus;
        else if (s->focus_fill != 0) fill = s->focus_fill;
    }
    int node_index = (int)(node - app->nodes);
    if (node_index >= 0 && node_index < KUI_MAX_NODES) {
        if (!kui_node_state(app, node_index)->transition_active && kui_node_state(app, node_index)->transition_target == 0) {
            kui_node_state(app, node_index)->transition_color = fill;
            kui_node_state(app, node_index)->transition_target = fill;
        }
        double fill_ms = s->has_fill_transition_ms ? s->fill_transition_ms : s->transition_ms;
        if (fill_ms > 0.0 && s->transition_fill) {
            if (fill != kui_node_state(app, node_index)->transition_target) {
                if (kui_node_state(app, node_index)->transition_active &&
                    color_close(fill, kui_node_state(app, node_index)->transition_target, 4)) {
                    /* Group-opacity preblending drifts the target by a unit or
                     * two each frame; keep the timeline instead of restarting. */
                    kui_node_state(app, node_index)->transition_target = fill;
                } else {
                    static int traced, fill_trace = -1;
                    if (fill_trace < 0) fill_trace = getenv("KUI_ANIM_TRACE") != NULL;
                    if (fill_trace && traced++ < 40)
                        fprintf(stderr, "fill restart %s %08x -> %08x hover %d t %.0f\n", node->key, kui_node_state(app, node_index)->transition_target, fill,
                                app->hovered, app->time_ms);
                    kui_node_state(app, node_index)->transition_from = kui_node_state(app, node_index)->transition_active
                        ? kui_node_state(app, node_index)->transition_color : kui_node_state(app, node_index)->transition_target;
                    kui_node_state(app, node_index)->transition_target = fill;
                    kui_node_state(app, node_index)->transition_start = app->time_ms;
                    kui_node_state(app, node_index)->transition_active = true;
                }
            }
            if (kui_node_state(app, node_index)->transition_active) {
                double elapsed = app->time_ms - kui_node_state(app, node_index)->transition_start - s->transition_delay_ms;
                double t = elapsed <= 0.0 ? 0.0 : elapsed / fill_ms;
                if (t >= 1.0) {
                    t = 1.0;
                    kui_node_state(app, node_index)->transition_active = false;
                }
                double eased = s->has_fill_bezier
                    ? transition_ease(8 /* cubic-bezier */, s->fill_bezier, 0, 0, t)
                    : transition_ease(s->transition_easing, s->transition_bezier, s->transition_steps, s->transition_steps_jump, t);
                fill = mix_color(kui_node_state(app, node_index)->transition_from, kui_node_state(app, node_index)->transition_target, eased);
                kui_node_state(app, node_index)->transition_color = fill;
            } else {
                kui_node_state(app, node_index)->transition_active = false;
                kui_node_state(app, node_index)->transition_target = fill;
                fill = kui_node_state(app, node_index)->transition_target != 0 ? kui_node_state(app, node_index)->transition_target : fill;
            }
        } else {
            kui_node_state(app, node_index)->transition_target = fill;
            kui_node_state(app, node_index)->transition_color = fill;
            kui_node_state(app, node_index)->transition_active = false;
        }
    }
    if ((fill & 0xFFu) != 0) fill = preblend_color(fill, raw->backdrop, raw->group);
    bool gradient = s->gradient_mode > 0 && ((s->gradient_a | s->gradient_b | s->gradient_c | s->gradient_d) & 0xFF) != 0;
    bool translucent = (s->gradient_a & 0xFF) < 255 || (s->gradient_b & 0xFF) < 255;
    if ((fill & 0xFF) != 0 && (!gradient || translucent))
        add_fill_quad(app, node, opacity, clip, 0, fill, 0);
    if (gradient)
        add_fill_quad(app, node, opacity, clip,
                      s->gradient_mode == 3 ? 10 : (s->gradient_mode == 2 ? 2 : 1),
                      s->gradient_a, s->gradient_b);
}

static int border_style_for(const KuiStyle *s, int side) {
    return s->border_side_style[side] >= 0 ? s->border_side_style[side] : s->border_style;
}

/* State colours are resolved at paint time. A node follows the hover and active targets,
 * which are the pointer's path or a scope node the converter named. Text nodes carry the
 * colour they inherit, and their scope is the element that declares it. */
static bool hover_border_color(const KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    if (node->style.hover_self_border != 0 && kui_pointer_on(app, (int)(node - app->nodes))) {
        *color = node->style.hover_self_border;
        return true;
    }
    if (!node->style.has_hover_border_color) return false;
    if (!kui_hover_target(app, (int)(node - app->nodes))) return false;
    *color = node->style.hover_border_color;
    return true;
}

static bool active_border_color(KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    if (!node->style.has_active_border_color) return false;
    if (!kui_active_target(app, (int)(node - app->nodes))) return false;
    *color = node->style.active_border_color;
    return true;
}

/* An active colour wins over a hover colour, as a later :active rule does in a stylesheet. */
static bool state_border_color(KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    if (active_border_color(app, node, color)) return true;
    return hover_border_color(app, node, color);
}

static bool hover_text_color(const KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    if (!node->style.has_hover_text_color) return false;
    if (!kui_hover_target(app, (int)(node - app->nodes))) return false;
    *color = node->style.hover_text_color;
    return true;
}

static bool active_text_color(KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    if (!node->style.has_active_text_color) return false;
    if (!kui_active_target(app, (int)(node - app->nodes))) return false;
    *color = node->style.active_text_color;
    return true;
}

/* The colour a transition shows this frame on its way to `color`. The first colour a node has shows at once. */
static uint32_t ease_color(const KuiAppRec *app, const KuiStyle *s, KuiColorEase *ease, uint32_t color, double ms) {
    if (!(ms > 0.0 && s->transition_fill) || !ease->initialized) {
        *ease = (KuiColorEase){.initialized = true, .value = color, .target = color};
        return color;
    }
    if (color != ease->target) {
        /* Group-opacity preblending drifts the target slightly; keep the timeline. */
        if (!(ease->active && color_close(color, ease->target, 4))) {
            ease->from = ease->active ? ease->value : ease->target;
            ease->start = app->time_ms;
            ease->active = true;
        }
        ease->target = color;
    }
    if (!ease->active) return ease->value = color;
    double t = fmax(0.0, app->time_ms - ease->start - s->transition_delay_ms) / ms;
    if (t >= 1.0) {
        t = 1.0;
        ease->active = false;
    }
    ease->value = mix_color(ease->from, ease->target,
                            transition_ease(s->transition_easing, s->transition_bezier, s->transition_steps,
                                            s->transition_steps_jump, t));
    return ease->value;
}

/* The ink a text node paints this frame. A node that transitions its colour (the framework's
 * transitionTextColor) eases from the colour it showed toward its new state colour over the node's
 * transition, on the node's easing, as CSS transitions `color`. */
static uint32_t step_text_color(KuiAppRec *app, const KuiNodeRec *node, uint32_t color) {
    int i = (int)(node - app->nodes);
    if (i < 0 || i >= KUI_MAX_NODES) return color;
    const KuiStyle *s = &node->style;
    double ms = node->kind == KUI_TEXT && s->has_fill_transition_ms ? s->fill_transition_ms : s->transition_ms;
    return ease_color(app, s, &kui_node_state(app, i)->text_tr, color, ms);
}

static bool state_text_color(KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    if (active_text_color(app, node, color)) return true;
    return hover_text_color(app, node, color);
}

/* A per-side colour from the active or hover rule that names that side. Side indices run
 * left, top, right, bottom, as the border drawing uses them. */
static bool side_state_colour(KuiAppRec *app, const KuiNodeRec *node, int side, uint32_t *color) {
    const KuiStyle *s = &node->style;
    int index = (int)(node - app->nodes);
    if (s->has_active_border_side[side] && kui_active_target(app, index)) {
        *color = s->active_border_side_color[side];
        return true;
    }
    if (s->has_hover_border_side[side] && kui_hover_target(app, index)) {
        *color = s->hover_border_side_color[side];
        return true;
    }
    return false;
}

/* The colour each side paints: its per-side state colour, else the uniform state colour,
 * else the base side colour. */
static void side_paint_colours(KuiAppRec *app, const KuiNodeRec *node, uint32_t out[4]) {
    const KuiStyle *s = &node->style;
    uint32_t uniform = 0;
    bool has_uniform = state_border_color(app, node, &uniform);
    for (int side = 0; side < 4; side++) {
        if (side_state_colour(app, node, side, &out[side])) continue;
        if (has_uniform) out[side] = uniform;
        else out[side] = s->border_side_color[side] != 0 ? s->border_side_color[side] : s->border_color;
    }
}

/* Dashed, dotted and double borders are laid out in device pixels to match
 * Chromium's painter at the render scale. A side's pattern fits its length:
 * dashes are 2W (3W under 3 device px) with the gap count chosen so the gap is
 * nearest W; dots sit on the centreline from corner to corner, round from 3
 * device px up and square on whole pixels below that; double lines are
 * round(W/3) thick and mitre at the corners. Quads take CSS coordinates, so
 * each device value is divided by the render scale on the way out. */
typedef struct {
    double scale;
    double x, y, w, h;   /* border box in device px */
    double width[4];     /* left, top, right, bottom border widths in device px */
} BorderBox;

static void border_box_device(const KuiAppRec *app, const KuiNodeRec *node, BorderBox *bb) {
    const KuiStyle *s = &node->style;
    double box[4];
    snapped_box(app, node, box);
    bb->scale = app->render_scale > 0.0 ? app->render_scale : 1.0;
    bb->x = box[0] * bb->scale;
    bb->y = box[1] * bb->scale;
    bb->w = box[2] * bb->scale;
    bb->h = box[3] * bb->scale;
    for (int i = 0; i < 4; i++) {
        double css = s->border[i];
        double px = css > 0.0 ? floor(css * bb->scale + 0.5) : 0.0;
        bb->width[i] = css > 0.0 && px < 1.0 ? 1.0 : px;
    }
}

static void add_device_rect(KuiAppRec *app, const float clip[4], double scale,
                            double x, double y, double w, double h,
                            double radius, uint32_t color, double opacity) {
    if (w <= 0.0 || h <= 0.0) return;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    quad->x = (float)(x / scale);
    quad->y = (float)(y / scale);
    quad->w = (float)(w / scale);
    quad->h = (float)(h / scale);
    if (radius > 0.0) {
        for (int i = 0; i < 4; i++) quad->radii[i] = (float)(radius / scale);
    }
    set_color(quad->color, color, opacity);
}

/* Dashes and dots are path geometry in Chromium, covered by four MSAA samples (see
 * quadColor). The quad carries a 1 CSS px fringe on each side, as boxes do: the vertex
 * stage shrinks it back by points1.xy, so the shader sees the exact path box, and pixels
 * whose centre lies just outside the path still get shaded for their samples. */
static void add_path_rect(KuiAppRec *app, const float clip[4], double scale,
                          double x, double y, double w, double h,
                          double radius, uint32_t color, double opacity) {
    if (w <= 0.0 || h <= 0.0) return;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    quad->x = (float)(x / scale - 1.0);
    quad->y = (float)(y / scale - 1.0);
    quad->w = (float)(w / scale + 2.0);
    quad->h = (float)(h / scale + 2.0);
    if (radius > 0.0) {
        for (int i = 0; i < 4; i++) quad->radii[i] = (float)(radius / scale);
    }
    quad->points[4] = 1.0f;
    quad->points[5] = 1.0f;
    quad->points[6] = 1.0f;   /* four-sample coverage flag, read by quadColor */
    set_color(quad->color, color, opacity);
}

static double side_length(const BorderBox *bb, int side) {
    return (side == 0 || side == 2) ? bb->h : bb->w;
}

/* A run `length` device px long, starting `along` px into the side, across the
 * full border width of that side. */
static void add_side_run(KuiAppRec *app, const float clip[4], const BorderBox *bb, int side,
                         double along, double length, double radius, uint32_t color, double opacity) {
    switch (side) {
    case 0:
        add_path_rect(app, clip, bb->scale, bb->x, bb->y + along, bb->width[0], length, radius, color, opacity);
        break;
    case 1:
        add_path_rect(app, clip, bb->scale, bb->x + along, bb->y, length, bb->width[1], radius, color, opacity);
        break;
    case 2:
        add_path_rect(app, clip, bb->scale, bb->x + bb->w - bb->width[2], bb->y + along,
                      bb->width[2], length, radius, color, opacity);
        break;
    default:
        add_path_rect(app, clip, bb->scale, bb->x + along, bb->y + bb->h - bb->width[3],
                      length, bb->width[3], radius, color, opacity);
        break;
    }
}

/* Dash length and gap count for a side. The count is the one whose fitted gap
 * is nearest the nominal gap (dash minus W), ties going to more gaps. A side
 * too short for two dashes returns 0 and is drawn solid. */
static int dash_gaps(double length, double width, double *dash, double *step) {
    double d = width < 3.0 ? 3.0 * width : 2.0 * width;
    double g = d - width;
    *dash = d;
    *step = 0.0;
    if (length < 2.0 * d) return 0;
    int best = 1;
    double best_score = -1.0;
    for (int k = 1; length - (k + 1) * d >= 0.0; k++) {
        double score = fabs((length - (k + 1) * d) / k - g);
        if (best_score < 0.0 || score <= best_score + 1e-9) {
            best = k;
            best_score = score;
        }
    }
    *step = (length - d) / best;
    return best;
}

static void add_dashed_side(KuiAppRec *app, const float clip[4], const BorderBox *bb, int side,
                            uint32_t color, double opacity) {
    double dash = 0.0, step = 0.0;
    double length = side_length(bb, side);
    int gaps = dash_gaps(length, bb->width[side], &dash, &step);
    if (gaps == 0) {
        add_side_run(app, clip, bb, side, 0.0, length, 0.0, color, opacity);
        return;
    }
    for (int j = 0; j <= gaps; j++) add_side_run(app, clip, bb, side, j * step, dash, 0.0, color, opacity);
}

static void add_dotted_side(KuiAppRec *app, const float clip[4], const BorderBox *bb, int side,
                            uint32_t color, double opacity) {
    double width = bb->width[side];
    double length = side_length(bb, side);
    if (width <= 0.0) return;
    if (length <= width) {
        add_side_run(app, clip, bb, side, 0.0, length, 0.0, color, opacity);
        return;
    }
    int gaps = (int)floor((length - width) / (2.0 * width) + 0.5);
    int dots = gaps < 1 ? 1 : gaps + 1;
    for (int j = 0; j < dots; j++) {
        double centre = gaps < 1 ? length / 2.0 : width / 2.0 + j * (length - width) / gaps;
        if (width < 3.0) {
            add_side_run(app, clip, bb, side, floor(centre) - floor(width / 2.0), width, 0.0, color, opacity);
        } else {
            add_side_run(app, clip, bb, side, centre - width / 2.0, width, width / 2.0, color, opacity);
        }
    }
}

/* Outer and inner lines of round(W/3) device px. Each inner line runs between
 * its neighbours' inner edges, so the corner squares between the two lines
 * stay empty. */
static void add_double_side(KuiAppRec *app, const float clip[4], const BorderBox *bb, int side,
                            uint32_t color, double opacity) {
    double wl = bb->width[0], wt = bb->width[1], wr = bb->width[2], wb = bb->width[3];
    double tl = floor(wl / 3.0 + 0.5), tt = floor(wt / 3.0 + 0.5);
    double tr = floor(wr / 3.0 + 0.5), tb = floor(wb / 3.0 + 0.5);
    double x = bb->x, y = bb->y, w = bb->w, h = bb->h;
    switch (side) {
    case 0: add_device_rect(app, clip, bb->scale, x, y, tl, h, 0.0, color, opacity); break;
    case 1: add_device_rect(app, clip, bb->scale, x, y, w, tt, 0.0, color, opacity); break;
    case 2: add_device_rect(app, clip, bb->scale, x + w - tr, y, tr, h, 0.0, color, opacity); break;
    default: add_device_rect(app, clip, bb->scale, x, y + h - tb, w, tb, 0.0, color, opacity); break;
    }
    double left = x + wl - tl, right = x + w - wr + tr;
    double top = y + wt - tt, bottom = y + h - wb + tb;
    switch (side) {
    case 0: add_device_rect(app, clip, bb->scale, left, top, tl, bottom - top, 0.0, color, opacity); break;
    case 1: add_device_rect(app, clip, bb->scale, left, y + wt - tt, right - left, tt, 0.0, color, opacity); break;
    case 2: add_device_rect(app, clip, bb->scale, x + w - wr, top, tr, bottom - top, 0.0, color, opacity); break;
    default: add_device_rect(app, clip, bb->scale, left, y + h - wb, right - left, tb, 0.0, color, opacity); break;
    }
}

/* Rounded dashed, dotted and double borders. The border's centreline is one closed
 * loop of four straight runs and four quarter arcs, traced clockwise from the left
 * end of the top run. Dashes and dots are placed by arc length along that loop. A
 * dash that crosses a joint between two runs overlaps each run by LOOP_JOINT device
 * px, so the joint leaves no seam. The phase and counts were measured against
 * Chromium on rounded probes. */
/* Dash edges are four-sample coverage, which rounds each edge to a quarter pixel, so the
 * phase acts through that rounding. The gate's changed-pixel count is equal at -0.14 and
 * +0.02 (238 at rest), and lowest at their midpoint -0.06 (202). */
#define LOOP_PHASE (-0.06)
#define LOOP_JOINT 0.5
static const double kPi = 3.14159265358979323846;
static const double kHalfPi = 1.57079632679489661923;

typedef struct {
    int line;        /* 1 for a straight run, 0 for a quarter arc */
    double offset;   /* arc length at the run's start */
    double length;
    double x, y;     /* straight: start point; arc: centre */
    double dx, dy;   /* straight: unit direction */
    double a0;       /* arc: angle at the run's start */
    double radius;   /* arc: centreline radius */
} LoopRun;

typedef struct {
    LoopRun run[8];
    int count;
    double length;   /* total centreline length */
    double half;     /* half the border width */
    double chord_loss; /* how much shorter Chromium's measure of the loop is than length */
} BorderLoop;

/* Dash spacing follows the loop measured with each quarter arc as four chords, which is
 * shorter than the arc by (pi/2 - 8 sin(pi/16)) r. At 2x the Chromium dash edges fit a
 * period of 5.895 CSS px. That measure gives 5.897, and the exact arc gives 5.904. */
#define DASH_ARC_LOSS 0.01007375

static void loop_line(BorderLoop *loop, double ax, double ay, double bx, double by) {
    LoopRun *run = &loop->run[loop->count++];
    double length = fabs(bx - ax) + fabs(by - ay);   /* one of the two is zero */
    run->line = 1;
    run->offset = loop->length;
    run->length = length;
    run->x = ax;
    run->y = ay;
    run->dx = length > 0.0 ? (bx - ax) / length : 0.0;
    run->dy = length > 0.0 ? (by - ay) / length : 0.0;
    loop->length += length;
}

static void loop_arc(BorderLoop *loop, double cx, double cy, double a0, double radius) {
    LoopRun *run = &loop->run[loop->count++];
    run->line = 0;
    run->offset = loop->length;
    run->length = kHalfPi * radius;
    run->x = cx;
    run->y = cy;
    run->a0 = a0;
    run->radius = radius;
    loop->length += run->length;
    loop->chord_loss += DASH_ARC_LOSS * radius;
}

/* radius[] runs top-left, top-right, bottom-left, bottom-right, as the style stores it. */
static void build_border_loop(const BorderBox *bb, const double radius[4], BorderLoop *loop) {
    double half = bb->width[0] * 0.5;
    double left = bb->x + half, top = bb->y + half;
    double right = bb->x + bb->w - half, bottom = bb->y + bb->h - half;
    double tl = radius[0] - half, tr = radius[1] - half;
    double bl = radius[2] - half, br = radius[3] - half;
    memset(loop, 0, sizeof(*loop));
    loop->half = half;
    loop_line(loop, left + tl, top, right - tr, top);
    loop_arc(loop, right - tr, top + tr, -kHalfPi, tr);
    loop_line(loop, right, top + tr, right, bottom - br);
    loop_arc(loop, right - br, bottom - br, 0.0, br);
    loop_line(loop, right - br, bottom, left + bl, bottom);
    loop_arc(loop, left + bl, bottom - bl, kHalfPi, bl);
    loop_line(loop, left, bottom - bl, left, top + tl);
    loop_arc(loop, left + tl, top + tl, kPi, tl);
}

/* Point `t` px along a run. A parameter past either end extends the run, so an
 * overlap across a joint stays on the same line or circle. */
static void run_point(const LoopRun *run, double t, double *x, double *y) {
    if (run->line) {
        *x = run->x + run->dx * t;
        *y = run->y + run->dy * t;
        return;
    }
    double angle = run->a0 + t / run->radius;
    *x = run->x + run->radius * cos(angle);
    *y = run->y + run->radius * sin(angle);
}

static void loop_point(const BorderLoop *loop, double s, double *x, double *y) {
    for (int i = 0; i < loop->count; i++) {
        const LoopRun *run = &loop->run[i];
        if (s < run->offset + run->length || i == loop->count - 1) {
            run_point(run, s - run->offset, x, y);
            return;
        }
    }
}

static double wrap_length(double s, double length) {
    return s - length * floor(s / length);
}

/* A piece of one run from t0 to t1 px along it, across the full border width. An
 * arc piece is an annular sector, which the kind-12 shader draws. */
static void add_loop_piece(KuiAppRec *app, const float clip[4], double scale, const BorderLoop *loop,
                           const LoopRun *run, double t0, double t1, uint32_t color, double opacity) {
    double half = loop->half;
    if (run->line) {
        double ax = run->x + run->dx * t0, ay = run->y + run->dy * t0;
        double bx = run->x + run->dx * t1, by = run->y + run->dy * t1;
        if (run->dy == 0.0) {
            add_path_rect(app, clip, scale, fmin(ax, bx), run->y - half, fabs(bx - ax), 2.0 * half,
                          0.0, color, opacity);
        } else {
            add_path_rect(app, clip, scale, run->x - half, fmin(ay, by), 2.0 * half, fabs(by - ay),
                          0.0, color, opacity);
        }
        return;
    }
    double outer = run->radius + half, inner = run->radius - half;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    quad->x = (float)((run->x - outer) / scale);
    quad->y = (float)((run->y - outer) / scale);
    quad->w = (float)(2.0 * outer / scale);
    quad->h = (float)(2.0 * outer / scale);
    quad->points[0] = (float)(inner / scale);
    quad->points[1] = (float)(outer / scale);
    quad->points[2] = (float)(run->a0 + t0 / run->radius);
    quad->points[3] = (float)(run->a0 + t1 / run->radius);
    quad->kind = 12;
    set_color(quad->color, color, opacity);
}

/* One dash over arc length [a, b]. b may pass the loop's end, which the second pass
 * covers. */
static void add_loop_dash(KuiAppRec *app, const float clip[4], double scale, const BorderLoop *loop,
                          double a, double b, uint32_t color, double opacity) {
    for (int pass = 0; pass < 2; pass++) {
        double shift = pass * loop->length;
        for (int i = 0; i < loop->count; i++) {
            const LoopRun *run = &loop->run[i];
            double lo = run->offset + shift, hi = lo + run->length;
            double p = fmax(a, lo), q = fmin(b, hi);
            if (q <= p) continue;
            double t0 = p - lo, t1 = q - lo;
            if (p > a) t0 -= LOOP_JOINT;
            if (q < b) t1 += LOOP_JOINT;
            add_loop_piece(app, clip, scale, loop, run, t0, t1, color, opacity);
        }
    }
}

/* A solid rounded ring `thickness` device px inside the box, drawn by the kind-4
 * quad as the solid border is. */
static void add_round_ring(KuiAppRec *app, const float clip[4], double scale, double x, double y,
                           double w, double h, const double radius[4], double thickness,
                           uint32_t color, double opacity) {
    if (w <= 0.0 || h <= 0.0 || thickness <= 0.0) return;
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    double max_radius = fmin(w, h) * 0.5;
    /* The vertex stage insets a kind-4 shape by points[4..5], a 1 CSS px fringe, so the
       quad grows by that fringe on every side to put the ring's outer edge on the box. */
    quad->x = (float)(x / scale - 1.0);
    quad->y = (float)(y / scale - 1.0);
    quad->w = (float)(w / scale + 2.0);
    quad->h = (float)(h / scale + 2.0);
    for (int i = 0; i < 4; i++) {
        quad->radii[i] = (float)(fmax(fmin(radius[i], max_radius), 0.0) / scale);
        quad->border[i] = (float)(thickness / scale);
    }
    quad->points[4] = 1.0f;
    quad->points[5] = 1.0f;
    quad->softness = -1.0f;
    quad->kind = 4;
    set_color(quad->color, color, opacity);
}

/* Chromium's dotted border at 2 CSS px (4 device px), fitted on rounded probes at 2x and
 * checked on other boxes of the same width with radii 6 to 10 CSS px. A 4 CSS px radius
 * misses the period term by 0.0009. Its dot centres sit at
 *   k * step * (1 - DOT_PERIOD_LOSS - DOT_PERIOD_CONST / P) + DOT_PHASE
 * along the loop, where step is the even spacing P / count, and each disc has DOT_DISC of
 * its nominal radius. Other widths keep the even spacing: the same correction is wrong for
 * 3 CSS px, so they stay on the even spacing until they are measured. */
#define DOT_PERIOD_LOSS 0.0013
#define DOT_PERIOD_CONST 0.384
#define DOT_PHASE (-0.075)
#define DOT_DISC 0.952

/* Dashes of 2W with gaps of W, dots of diameter W. The dash count is the one whose
 * period is nearest 3W; the dot count is round(P / 2W). Dashes start LOOP_PHASE px
 * before the loop origin. */
static void add_rounded_pattern(KuiAppRec *app, const float clip[4], const BorderBox *bb,
                                const double radius[4], int style, uint32_t color, double opacity) {
    double width = bb->width[0];
    BorderLoop loop;
    build_border_loop(bb, radius, &loop);
    double length = loop.length;
    double measure = length - loop.chord_loss;
    if (style == 1) {
        int dots = (int)floor(length / (2.0 * width) + 0.5);
        if (dots < 1) dots = 1;
        bool calibrated = fabs(width - 4.0) < 1e-6;
        double step = length / dots;
        double spacing = calibrated ? step * (1.0 - DOT_PERIOD_LOSS - DOT_PERIOD_CONST / length) : step;
        double phase = calibrated ? DOT_PHASE : LOOP_PHASE;
        double r = calibrated ? width / 2.0 * DOT_DISC : width / 2.0;
        for (int k = 0; k < dots; k++) {
            double x = 0.0, y = 0.0;
            loop_point(&loop, wrap_length(k * spacing + phase, length), &x, &y);
            add_path_rect(app, clip, bb->scale, x - r, y - r, 2.0 * r, 2.0 * r, r, color, opacity);
        }
        return;
    }
    double dash = 2.0 * width;
    int dashes = 0;
    double best = 0.0;
    for (int k = 2; k <= 400 && measure / k >= dash; k++) {
        double score = fabs(measure / k - 3.0 * width);
        if (dashes == 0 || score < best - 1e-9) {
            dashes = k;
            best = score;
        }
    }
    if (dashes == 0) {
        add_round_ring(app, clip, bb->scale, bb->x, bb->y, bb->w, bb->h, radius, width, color, opacity);
        return;
    }
    double step = measure / dashes;
    for (int k = 0; k < dashes; k++) {
        double a = wrap_length(k * step + LOOP_PHASE, length);
        add_loop_dash(app, clip, bb->scale, &loop, a, a + dash, color, opacity);
    }
}

/* Two concentric rounded rings: the outer line round(W/3) thick on the box edge and
 * the inner line round(W/3) thick, inset W minus that thickness. */
static void add_rounded_double(KuiAppRec *app, const float clip[4], const BorderBox *bb,
                               const double radius[4], uint32_t color, double opacity) {
    double width = bb->width[0];
    double line = floor(width / 3.0 + 0.5);
    add_round_ring(app, clip, bb->scale, bb->x, bb->y, bb->w, bb->h, radius, line, color, opacity);
    double inset = width - line;
    double inner[4];
    for (int i = 0; i < 4; i++) inner[i] = radius[i] - inset;
    add_round_ring(app, clip, bb->scale, bb->x + inset, bb->y + inset, bb->w - 2.0 * inset,
                   bb->h - 2.0 * inset, inner, line, color, opacity);
}

/* The one colour every side paints with, or false when the sides differ. */
static bool uniform_border_colour(KuiAppRec *app, const KuiNodeRec *node, uint32_t *color) {
    uint32_t sides[4];
    side_paint_colours(app, node, sides);
    *color = sides[0];
    for (int side = 1; side < 4; side++)
        if (sides[side] != *color) return false;
    return true;
}

/* Dashed, dotted and double borders on a box with rounded corners. Returns false when
 * the square-corner side code should draw the border instead: a dashed or dotted border
 * narrower than 3 device px, or with a corner tighter than its width, or sides of
 * unequal width or colour. */
static bool add_rounded_styled_border(KuiAppRec *app, KuiNodeRec *node, int style, double opacity,
                                      const float clip[4]) {
    const KuiStyle *s = &node->style;
    if (style != -1 && style != 1 && style != 2 && style != 3) return false;
    if (s->radius[0] <= 0.0 && s->radius[1] <= 0.0 && s->radius[2] <= 0.0 && s->radius[3] <= 0.0) return false;
    uint32_t color = 0;
    if (!uniform_border_colour(app, node, &color)) return false;
    BorderBox bb;
    border_box_device(app, node, &bb);
    double width = bb.width[0];
    if (width <= 0.0) return false;
    for (int i = 1; i < 4; i++)
        if (bb.width[i] != width) return false;
    if ((color & 0xFFu) == 0) return true;
    double radius[4];
    for (int i = 0; i < 4; i++) radius[i] = s->radius[i] * bb.scale;
    if (style == 3) {
        if (width < 3.0) add_round_ring(app, clip, bb.scale, bb.x, bb.y, bb.w, bb.h, radius, width, color, opacity);
        else add_rounded_double(app, clip, &bb, radius, color, opacity);
        return true;
    }
    if (width < 3.0) return false;
    for (int i = 0; i < 4; i++)
        if (radius[i] < width) return false;
    if (style == -1) {
        /* Split at the midpoint of each corner arc. Runs begin at the top
         * tangent, whereas the style arrays start at the left side. */
        for (int i = 0; i < 4; ++i) {
            int side = border_style_for(s, i);
            if (side != 0 && side != 2) return false;
        }
        BorderLoop loop;
        build_border_loop(&bb, radius, &loop);
        double start = 0.0, boundary[4];
        int corners = 0;
        for (int i = 0; i < loop.count; ++i)
            if (!loop.run[i].line && corners < 4)
                boundary[corners++] = loop.run[i].offset + loop.run[i].length * 0.5;
        if (corners != 4) return false;
        start = boundary[3];
        for (int i = 0; i < 4; ++i) {
            double end = boundary[i] + loop.length;
            double length = end - start;
            int side = (i + 1) % 4;
            int n = border_style_for(s, side) == 2 ? (int)fmax(1, round(length / (3 * width))) : 1;
            double step = length / n;
            double dash = n == 1 ? length : step * 2 / 3;
            for (int j = 0; j < n; ++j) {
                double a = wrap_length(start + j * step, loop.length);
                add_loop_dash(app, clip, bb.scale, &loop, a, a + dash, color, opacity);
            }
            start = end;
        }
        return true;
    }
    add_rounded_pattern(app, clip, &bb, radius, style, color, opacity);
    return true;
}

static void add_border_side(KuiAppRec *app, KuiNodeRec *node, int side, int style,
                            double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    double thickness = s->border[side];
    if (thickness <= 0.0) return;
    uint32_t sides[4];
    side_paint_colours(app, node, sides);
    uint32_t color = sides[side];
    if ((color & 0xFFu) == 0) return;
    if (style == 1 || style == 2 || style == 3) {
        BorderBox bb;
        border_box_device(app, node, &bb);
        if (style == 1) add_dotted_side(app, clip, &bb, side, color, opacity);
        else if (style == 2) add_dashed_side(app, clip, &bb, side, color, opacity);
        else if (bb.width[side] >= 3.0) add_double_side(app, clip, &bb, side, color, opacity);
        else add_side_run(app, clip, &bb, side, 0.0, side_length(&bb, side), 0.0, color, opacity);
        return;
    }
    double box[4];
    snapped_box(app, node, box);
    double x = box[0], y = box[1], w = box[2], h = box[3];
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) return;
    if (side == 0) { quad->x = (float)x; quad->y = (float)y; quad->w = (float)thickness; quad->h = (float)h; }
    else if (side == 1) { quad->x = (float)x; quad->y = (float)y; quad->w = (float)w; quad->h = (float)thickness; }
    else if (side == 2) { quad->x = (float)(x + w - thickness); quad->y = (float)y; quad->w = (float)thickness; quad->h = (float)h; }
    else { quad->x = (float)x; quad->y = (float)(y + h - thickness); quad->w = (float)w; quad->h = (float)thickness; }
    set_color(quad->color, color, opacity);
}

static void add_dashed_border(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    for (int side = 0; side < 4; side++) add_border_side(app, node, side, border_style_for(&node->style, side), opacity, clip);
}

static void add_outline_ring(KuiAppRec *app, KuiNodeRec *node, double opacity,
                             const float clip[4], double grow, double thickness,
                             double radius_grow) {
    KuiStyle *s = &node->style;
    double box[4];
    snapped_box(app, node, box);
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL || thickness <= 0.0) return;
    /* The vertex stage insets a kind-4 ring by points[4..5], a 1 CSS px fringe, so the
       quad grows by that fringe on every side, as add_border does. Without it the ring
       sits one pixel closer to the box than its outline-offset. */
    quad->x = (float)(box[0] - grow - 1.0);
    quad->y = (float)(box[1] - grow - 1.0);
    quad->w = (float)(box[2] + grow * 2.0 + 2.0);
    quad->h = (float)(box[3] + grow * 2.0 + 2.0);
    quad->border[0] = (float)thickness;
    quad->border[1] = (float)thickness;
    quad->border[2] = (float)thickness;
    quad->border[3] = (float)thickness;
    quad->points[4] = 1.0f;
    quad->points[5] = 1.0f;
    float max_radius = (float)(fmin(quad->w, quad->h) * 0.5);
    for (int i = 0; i < 4; i++)
        quad->radii[i] = (float)fmin(s->radius[i] + radius_grow, max_radius);
    quad->softness = -1.0f;
    quad->kind = 4;
    set_color(quad->color, s->outline_color, opacity);
}

static void add_outline(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    if (s->focus_visible_outline_color) {
        int index = (int)(node - app->nodes);
        s->outline_color = kui_focus_target(app, index) && kui_focus_visible(app, app->focused)
            ? s->focus_visible_outline_color : s->outline_color_base;
    }
    if (s->active_outline_color != 0)
        s->outline_color = kui_active_target(app, (int)(node - app->nodes)) ? s->active_outline_color
                                                                           : s->outline_color_base;
    double width = s->outline_width;
    if (width <= 0.0 || (s->outline_color & 0xFFu) == 0) return;
    double box[4];
    snapped_box(app, node, box);
    double x = box[0] - s->outline_offset;
    double y = box[1] - s->outline_offset;
    double w = box[2] + s->outline_offset * 2.0;
    double h = box[3] + s->outline_offset * 2.0;
    double x0 = x - width, y0 = y - width;
    double outer_w = w + width * 2.0, outer_h = h + width * 2.0;
    if (s->outline_style == 3) {
        double line = width / 3.0;
        add_outline_ring(app, node, opacity, clip, s->outline_offset + line,
                         line, s->outline_offset + line);
        add_outline_ring(app, node, opacity, clip, s->outline_offset + width,
                         line, s->outline_offset + width);
        return;
    }
    if (s->outline_style == 0 &&
        (s->radius[0] > 0.0 || s->radius[1] > 0.0 || s->radius[2] > 0.0 || s->radius[3] > 0.0)) {
        double grow = s->outline_offset + width;
        add_outline_ring(app, node, opacity, clip, grow, width, grow);
        return;
    }
    if (s->outline_style != 0) {
        double dash = s->outline_style == 1 ? fmax(width, 1.0) : fmax(width * 2.0, 3.0);
        double gap = s->outline_style == 1 ? fmax(width, 1.0) : fmax(width, 2.0);
        for (int side = 0; side < 4; side++) {
            double length = side < 2 ? outer_w : outer_h;
            for (double at = 0.0; at < length; at += dash + gap) {
                double extent = fmin(dash, length - at);
                KuiQuad *quad = next_quad(app, clip);
                if (quad == NULL) return;
                if (side == 0) { quad->x = (float)(x0 + at); quad->y = (float)y0; quad->w = (float)extent; quad->h = (float)width; }
                else if (side == 1) { quad->x = (float)(x0 + at); quad->y = (float)(y0 + outer_h - width); quad->w = (float)extent; quad->h = (float)width; }
                else if (side == 2) { quad->x = (float)x0; quad->y = (float)(y0 + at); quad->w = (float)width; quad->h = (float)extent; }
                else { quad->x = (float)(x0 + outer_w - width); quad->y = (float)(y0 + at); quad->w = (float)width; quad->h = (float)extent; }
                set_color(quad->color, s->outline_color, opacity);
            }
        }
        return;
    }
    KuiQuad *quads[4];
    for (int i = 0; i < 4; i++) {
        quads[i] = next_quad(app, clip);
        if (quads[i] == NULL) return;
        set_color(quads[i]->color, s->outline_color, opacity);
    }
    quads[0]->x = (float)x0; quads[0]->y = (float)y0;
    quads[0]->w = (float)outer_w; quads[0]->h = (float)width;
    quads[1]->x = (float)x0; quads[1]->y = (float)(y0 + outer_h - width);
    quads[1]->w = (float)outer_w; quads[1]->h = (float)width;
    quads[2]->x = (float)x0; quads[2]->y = (float)y0;
    quads[2]->w = (float)width; quads[2]->h = (float)outer_h;
    quads[3]->x = (float)(x0 + outer_w - width); quads[3]->y = (float)y0;
    quads[3]->w = (float)width; quads[3]->h = (float)outer_h;
}

static void add_border(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4]) {
    KuiStyle *s = &node->style;
    uint32_t hover = 0;
    bool hovered = state_border_color(app, node, &hover);
    if (hovered && (hover & 0xFFu) == 0) return;
    /* The sides that name a colour: the base sides, with a per-side state colour over them. */
    uint32_t explicit_side[4];
    uint32_t paint[4];
    side_paint_colours(app, node, paint);
    for (int side = 0; side < 4; side++) {
        explicit_side[side] = s->border_side_color[side];
        side_state_colour(app, node, side, &explicit_side[side]);
    }
    uint32_t base_color = hovered ? hover : s->border_color;
    if ((base_color & 0xFF) == 0) {
        for (int side = 0; side < 4; side++) {
            if ((explicit_side[side] & 0xFF) != 0) {
                base_color = explicit_side[side];
                break;
            }
        }
    }
    if ((base_color & 0xFF) == 0) {
        return;
    }
    if (s->border[0] <= 0.0 && s->border[1] <= 0.0 && s->border[2] <= 0.0 &&
        s->border[3] <= 0.0) {
        return;
    }
    int first_style = border_style_for(s, 0);
    int mixed = 0;
    for (int side = 1; side < 4; side++)
        if (border_style_for(s, side) != first_style) mixed = 1;
    if (mixed || first_style != 0) {
        if (!add_rounded_styled_border(app, node, mixed ? -1 : first_style, opacity, clip))
            add_dashed_border(app, node, opacity, clip);
        return;
    }
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) {
        return;
    }
    double box[4];
    snapped_box(app, node, box);
    quad->x = (float)box[0] - 1.0f;
    quad->y = (float)box[1] - 1.0f;
    quad->w = (float)box[2] + 2.0f;
    quad->h = (float)box[3] + 2.0f;
    quad->points[4] = 1.0f;
    quad->points[5] = 1.0f;
    /* The ring uses points0 for per-side widths. Keep the two ellipse axes
     * in the same spare pair as a gradient fill. */
    quad->points[6] = (float)(box[2] * fmin(fmax(s->radius_percent_x, 0), .5));
    quad->points[7] = (float)(box[3] * fmin(fmax(s->radius_percent_y, 0), .5));
    uint32_t border_color = base_color;
    if (app->focused == (int)(node - app->nodes)) {
        if (s->focus_visible_border_color != 0 && kui_focus_visible(app, (int)(node - app->nodes)))
            border_color = s->focus_visible_border_color;
        else if (s->focus_border_color != 0) border_color = s->focus_border_color;
    }
    if (hovered) border_color = hover;
    int widest = -1;
    if (explicit_side[0] && explicit_side[1] && explicit_side[2] && explicit_side[3]) {
        for (int i = 0; i < 4; i++)
            if (widest < 0 || s->border[i] > s->border[widest]) widest = i;
        border_color = paint[widest];
    }
    border_color = ease_color(app, s, &kui_node_state(app, (int)(node - app->nodes))->border_tr, border_color, s->transition_ms);
    set_color(quad->color, border_color, opacity);
    resolved_radii(quad->radii, s->radius, box[2], box[3]);
    quad->border[0] = (float)s->border[0];
    quad->border[1] = (float)s->border[1];
    quad->border[2] = (float)s->border[2];
    quad->border[3] = (float)s->border[3];
    quad->kind = 4;
    /* With a colour on every side, the base paints only the widest side's share of the ring.
       Painting the whole ring and overlaying the other sides lets the base's antialiased
       corner pixels show through each overlay, which shifts the corner colours. */
    quad->softness = -1.0f;
    if (widest >= 0) {
        quad->softness = (float)widest;
        for (int i = 0; i < 4; i++) quad->points[i] = (float)s->border[i];
    }
    int side_order[4] = {0, 1, 2, 3};
    for (int i = 1; i < 4; i++) {
        int side = side_order[i];
        int j = i - 1;
        while (j >= 0 && s->border[side_order[j]] > s->border[side]) {
            side_order[j + 1] = side_order[j];
            j--;
        }
        side_order[j + 1] = side;
    }
    for (int order_index = 0; order_index < 4; order_index++) {
        int side = side_order[order_index];
        if (side == widest || explicit_side[side] == 0) continue;
        KuiQuad *accent = next_quad(app, clip);
        if (accent == NULL) return;
        accent->x = (float)box[0];
        accent->y = (float)box[1];
        accent->w = (float)box[2];
        accent->h = (float)box[3];
        set_color(accent->color, paint[side], opacity);
        for (int i = 0; i < 4; i++) accent->radii[i] = quad->radii[i];
        /* With per-side colours the accent's hole is the whole inner ring, so its wedge
           ends on the true inner curve at the corners. A hole cut from this side alone
           leaves out the neighbouring widths, which moves the curve near each corner. */
        for (int i = 0; i < 4; i++) accent->border[i] = widest >= 0 ? (float)s->border[i] : 0.0f;
        accent->border[side] = (float)s->border[side];
        for (int i = 0; i < 4; i++) accent->points[i] = (float)s->border[i];
        accent->softness = (float)side;
        accent->kind = 4;
    }
}

static void add_decoration_line(KuiAppRec *app, double x, double y, double w, double h,
                                uint32_t color, double opacity, int style, const float clip[4]) {
    if (style == 4) {
        /* CSS leaves the wave geometry to the UA. Draw one sine period per
         * four thickness units with a round-capped vector stroke. */
        double amplitude = fmax(h * 0.9, 1.0);
        double period = fmax(h * 4.0, 4.0);
        double radius = fmax(h * 0.5, 0.5);
        int segments = (int)ceil(w / 2.0);
        if (segments < 2) segments = 2;
        double previous_x = x;
        double previous_y = y + h * 0.5 + amplitude * sin(0.0);
        for (int i = 1; i <= segments; i++) {
            double px = x + w * (double)i / (double)segments;
            double py = y + h * 0.5 +
                        amplitude * sin((px - x) / period * 6.283185307179586);
            double left = fmin(previous_x, px) - radius;
            double top = fmin(previous_y, py) - radius;
            double right = fmax(previous_x, px) + radius;
            double bottom = fmax(previous_y, py) + radius;
            KuiQuad *quad = next_quad(app, clip);
            if (quad == NULL) return;
            quad->x = (float)left;
            quad->y = (float)top;
            quad->w = (float)(right - left);
            quad->h = (float)(bottom - top);
            quad->points[0] = (float)(previous_x - left);
            quad->points[1] = (float)(previous_y - top);
            quad->points[2] = (float)(px - left);
            quad->points[3] = (float)(py - top);
            quad->softness = (float)radius;
            quad->kind = 7;
            set_color(quad->color, color, opacity);
            previous_x = px;
            previous_y = py;
        }
        return;
    }
    if (style == 1 || style == 2) {
        double dash = style == 1 ? fmax(h, 1.5) : fmax(h * 3.0, 4.0);
        double gap = style == 1 ? fmax(h * 1.5, 2.0) : fmax(h * 2.0, 3.0);
        for (double at = x; at < x + w; at += dash + gap) {
            KuiQuad *quad = next_quad(app, clip);
            if (quad == NULL) return;
            quad->x = (float)at;
            quad->y = (float)y;
            quad->w = (float)fmin(dash, x + w - at);
            quad->h = (float)h;
            set_color(quad->color, color, opacity);
        }
        return;
    }
    int lines = style == 3 ? 2 : 1;
    for (int i = 0; i < lines; i++) {
        KuiQuad *quad = next_quad(app, clip);
        if (quad == NULL) return;
        quad->x = (float)x;
        quad->y = (float)(y + i * h * 2.5);
        quad->w = (float)w;
        quad->h = (float)(lines == 2 ? fmax(h * 0.6, 1.0) : h);
        set_color(quad->color, color, opacity);
    }
}

static void add_text(KuiAppRec *app, const char *text, double size, double x, double y,
                     double max_width, uint32_t color, double opacity, const float clip[4]) {
    if (text == NULL || text[0] == '\0') {
        return;
    }
    color = light_color(color);
    double alpha = (double)(color & 0xFF) * opacity;
    if (alpha < 0.0) {
        alpha = 0.0;
    }
    if (alpha > 255.0) {
        alpha = 255.0;
    }
    uint32_t rgba = (color & 0xFFFFFF00u) | (uint32_t)llround(alpha);
    int start = app->quad_count, produced = 0;
    for (int room = text_quads(strlen(text)); reserve_quads(app, room); room *= 2) {
        int free_quads = app->quad_capacity - start;
        produced = max_width > 0.0
                       ? kui_text_emit_wrapped(app, text, size, x, y, max_width, rgba, app->quads + start, free_quads)
                       : kui_text_emit(app, text, size, x, y, rgba, app->quads + start, free_quads);
        if (produced < free_quads || free_quads > INT_MAX / 8) break;
        room = free_quads;
    }
    for (int i = 0; i < produced; i++) {
        memcpy(app->quads[start + i].clip, clip, sizeof(app->quads[start + i].clip));
        app->quads[start + i].clip_chain = app->active_clip_chain;
    }
    app->quad_count += produced;
}

static void clamp_corner_radii(KuiNodeRec *node) {
    double w = node->w;
    double h = node->h;
    if (w <= 0.0 || h <= 0.0) return;
    double *r = node->style.radius;
    double factor = corner_scale(r, w, h);
    if (factor < 1.0 && factor > 0.0) {
        for (int i = 0; i < 4; i++) r[i] *= factor;
    }
}

/* Tile mode per axis: 0 repeat, 1 no-repeat, 2 space, 3 round.  The public
 * IMAGE_REPEAT values cover all sixteen pairs while keeping the legacy
 * repeat/repeat-x/repeat-y/no-repeat codes stable. */
static void image_repeat_axes(int mode, int *x, int *y) {
    static const signed char axes[16][2] = {
        {1, 1}, {0, 0}, {0, 1}, {1, 0},
        {2, 2}, {3, 3}, {2, 1}, {1, 2},
        {3, 1}, {1, 3}, {2, 3}, {3, 2},
        {2, 0}, {0, 2}, {3, 0}, {0, 3},
    };
    if (mode < 0 || mode > 15) mode = 0;
    *x = axes[mode][0];
    *y = axes[mode][1];
}

/* How far past the visible area, in points, a picture is made ready for a scroll to reach it. */
#define KUI_IMAGE_AHEAD 160.0
/* The most that a scaled box sharpens the drawings inside it. */
#define KUI_SVG_MAX_STRETCH 4.0

static void add_image(KuiAppRec *app, KuiNodeRec *node, double opacity, const float clip[4],
                      uint32_t backdrop, double group) {
    int iw = 0;
    int ih = 0;
    char image_key[520];
    kui_node_image_key(node, image_key, sizeof(image_key));
    int natural_iw = 0, natural_ih = 0;
    kui_image_intrinsic(app, image_key, &natural_iw, &natural_ih);
    double natural_w = natural_iw;
    double natural_h = natural_ih;
    int has_natural = natural_iw > 0 && natural_ih > 0;
    int repeat = node->style.image_repeat;
    if (repeat < 0 || repeat > 15) repeat = 0;
    int axis_x = 1, axis_y = 1;
    if (repeat != 0) image_repeat_axes(repeat, &axis_x, &axis_y);
    double tile_w = node->style.image_tile_width;
    double tile_h = node->style.image_tile_height;
    if (repeat != 0) {
        if (tile_w <= 0.0 && has_natural) tile_w = natural_w;
        if (tile_h <= 0.0 && has_natural) tile_h = natural_h;
        if (tile_w <= 0.0) tile_w = node->w;
        if (tile_h <= 0.0) tile_h = node->h;
    }
    if (repeat != 0 && (tile_w <= 0.0 || tile_h <= 0.0)) repeat = 0;
    double image_box[4];
    snapped_box(app, node, image_box);
    double box_w = image_box[2];
    double box_h = image_box[3];
    double count_x = 0.0, count_y = 0.0;
    double raster_w = node->w, raster_h = node->h;
    if (repeat != 0) {
        /* space keeps the source tile and distributes the leftover as gaps;
         * round re-quantizes the tile so a whole number fills the box. */
        raster_w = tile_w;
        raster_h = tile_h;
        if (axis_x == 2) {
            int count = (int)floor(box_w / tile_w + 1e-6);
            if (count <= 1) {
                axis_x = 1; /* one tile: position and crop like no-repeat */
            } else {
                count_x = (double)count;
            }
        } else if (axis_x == 3) {
            int count = (int)floor(box_w / tile_w + 0.5);
            if (count < 1) count = 1;
            count_x = (double)count;
            raster_w = box_w / count_x;
        }
        if (axis_y == 2) {
            int count = (int)floor(box_h / tile_h + 1e-6);
            if (count <= 1) {
                axis_y = 1;
            } else {
                count_y = (double)count;
            }
        } else if (axis_y == 3) {
            int count = (int)floor(box_h / tile_h + 0.5);
            if (count < 1) count = 1;
            count_y = (double)count;
            raster_h = box_h / count_y;
        }
    }
    int target_width = (int)ceil(raster_w * app->render_scale);
    int target_height = (int)ceil(raster_h * app->render_scale);
    if (repeat == 0 && (node->style.image_fit == 3 || node->style.image_fit == 4) && has_natural &&
        natural_w > 0.0 && natural_h > 0.0) {
        target_width = (int)ceil(natural_w * app->render_scale);
        target_height = (int)ceil(natural_h * app->render_scale);
    }
    int layout_width = target_width, layout_height = target_height;
    /* A drawing in a scaled box is drawn at the size it shows at, as its text is, so it is sharp when
     * enlarged and smooth when reduced. While the scale moves, quarter steps make a handful of rasters
     * rather than one per frame; a stretch under a twentieth does not show. */
    if (node->image_document || kui_image_vector(image_key)) {
        KuiNodeState *state = kui_node_state(app, (int)(node - app->nodes));
        double stretch = kui_transform_stretch_at(node->transform, node->x + node->w * 0.5, node->y + node->h * 0.5);
        stretch = fmin(fmax(stretch, 0.05), KUI_SVG_MAX_STRETCH);
        bool moving = state->image_stretch > 0.0f && fabs(state->image_stretch - stretch) > 1e-4;
        state->image_stretch = (float)stretch;
        if (moving) stretch = fmin(fmax(ceil((stretch - 0.05) * 4.0) / 4.0, 0.25), KUI_SVG_MAX_STRETCH);
        target_width = (int)ceil(target_width * stretch - 1e-6);
        target_height = (int)ceil(target_height * stretch - 1e-6);
    }
    if (target_width < 1) target_width = 1;
    if (target_height < 1) target_height = 1;
    /* Only the raster cache depends on dash phase. Bound the number of variants
     * per document and size, keeping the parsed paths and the intrinsic size shared. */
    if (node->image_document && node->style.svg_dash_phase > 0) {
        int phase = (int)lround(node->style.svg_dash_phase * 64.0) % 64;
        if (phase) SDL_snprintf(image_key + strlen(image_key), 5, "#%02d", phase);
    }
    if (node->image_document && node->style.svg_dash_count > 0) {
        const double *d = node->style.svg_dash;
        size_t used = strlen(image_key);
        SDL_snprintf(image_key + used, sizeof(image_key) - used, "#d%d,%.1f,%.1f,%.1f,%.1f,%.1f",
                     node->style.svg_dash_count, d[0], d[1], d[2], d[3], d[4]);
    }
    /* A picture well outside what its scroll view shows is neither decoded nor kept: a page of covers
     * holds the ones on screen and the next row or two, not every one down to its end. */
    double moved_x = 0.0, moved_y = 0.0;
    if (translate_chain(app, node, &moved_x, &moved_y) &&
        (image_box[0] > clip[2] + KUI_IMAGE_AHEAD || image_box[0] + box_w < clip[0] - KUI_IMAGE_AHEAD ||
         image_box[1] > clip[3] + KUI_IMAGE_AHEAD || image_box[1] + box_h < clip[1] - KUI_IMAGE_AHEAD)) {
        return;
    }
    /* A node whose raster size changed since last frame is resizing and takes the cache's ladder; one
     * that is new or holds its size gets a raster of its own size. */
    KuiNodeState *image_state = kui_node_state(app, (int)(node - app->nodes));
    bool resizing = image_state->image_target_w > 0 &&
                    (image_state->image_target_w != layout_width || image_state->image_target_h != layout_height);
    image_state->image_target_w = layout_width;
    image_state->image_target_h = layout_height;
    /* A white tint means the picture's own colours. The light theme then adapts the art itself, where
     * the cache draws it, and leaves a photo alone. Any other tint adapts as a text colour does. */
    uint32_t tint = node->style.text_color != 0 ? node->style.text_color : 0xFFFFFFFFu;
    bool own_colors = (tint >> 8) == 0xFFFFFFu;
    bool loading = false;
    SDL_GPUTexture *texture = kui_image_get(app, node->image_document ? node : NULL, image_key, target_width, target_height,
                                            !resizing, g_light_theme && own_colors, &loading, &iw, &ih);
    if (texture == NULL || iw <= 0 || ih <= 0) {
        /* Missing or undecodable assets paint a stable placeholder rather
         * than disappearing without a trace. A page of the web lies above its own. */
        if (!loading && !kui_web_image_name(image_key) && strncmp(image_key, "net:", 4) != 0) add_fill_quad(app, node, opacity, clip, 0, 0x334155AA, 0x334155AA);
        return;
    }
    KuiQuad *quad = next_quad(app, clip);
    if (quad == NULL) {
        return;
    }
    double qx = image_box[0];
    double qy = image_box[1];
    double qw = box_w;
    double qh = box_h;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    if (repeat != 0) {
        /* The tile origin is the background-position offset. Repeat and round
         * span the box in tile units and the shader wraps those UVs; space is
         * arranged from the local position with explicit gaps. A non-repeating
         * axis is cropped to the single tile it paints. */
        double ox = node->style.image_offset_x;
        double oy = node->style.image_offset_y;
        if (axis_x == 1) {
            double left = fmax(ox, 0.0);
            double right = fmin(ox + tile_w, box_w);
            if (right > left) {
                u0 = (float)((left - ox) / tile_w);
                u1 = (float)((right - ox) / tile_w);
                qx += left;
                qw = right - left;
            } else {
                qw = 0.0;
            }
        } else if (axis_x == 2) {
            u0 = 0.0f;
            u1 = (float)count_x;
        } else if (axis_x == 3) {
            double effective = count_x > 0.0 ? box_w / count_x : tile_w;
            if (effective <= 0.0) effective = tile_w;
            u0 = (float)(-ox / effective);
            u1 = (float)(u0 + count_x);
        } else {
            u0 = (float)(-ox / tile_w);
            u1 = (float)(u0 + box_w / tile_w);
        }
        if (axis_y == 1) {
            double top = fmax(oy, 0.0);
            double bottom = fmin(oy + tile_h, box_h);
            if (bottom > top) {
                v0 = (float)((top - oy) / tile_h);
                v1 = (float)((bottom - oy) / tile_h);
                qy += top;
                qh = bottom - top;
            } else {
                qh = 0.0;
            }
        } else if (axis_y == 2) {
            v0 = 0.0f;
            v1 = (float)count_y;
        } else if (axis_y == 3) {
            double effective = count_y > 0.0 ? box_h / count_y : tile_h;
            if (effective <= 0.0) effective = tile_h;
            v0 = (float)(-oy / effective);
            v1 = (float)(v0 + count_y);
        } else {
            v0 = (float)(-oy / tile_h);
            v1 = (float)(v0 + box_h / tile_h);
        }
    } else if (node->style.image_fit == 2) {
        /* CSS object-fit: fill stretches the source to the content box. */
    } else if ((node->style.image_fit == 3 || node->style.image_fit == 4) && has_natural &&
               natural_w > 0.0 && natural_h > 0.0) {
        int contain = node->style.image_fit == 4 && (natural_w > qw || natural_h > qh);
        if (contain) {
            double scale = qw / natural_w;
            if (qh / natural_h < scale) scale = qh / natural_h;
            double dw = natural_w * scale;
            double dh = natural_h * scale;
            qx += (qw - dw) * node->style.image_position_x;
            qy += (qh - dh) * node->style.image_position_y;
            qw = dw;
            qh = dh;
        } else {
            double dw = natural_w;
            double dh = natural_h;
            double px = qx + (qw - dw) * node->style.image_position_x;
            double py = qy + (qh - dh) * node->style.image_position_y;
            double vx0 = fmax(px, qx);
            double vy0 = fmax(py, qy);
            double vx1 = fmin(px + dw, qx + qw);
            double vy1 = fmin(py + dh, qy + qh);
            if (vx1 <= vx0 || vy1 <= vy0) {
                qw = 0.0;
                qh = 0.0;
            } else {
                u0 = (float)((vx0 - px) / dw);
                u1 = (float)((vx1 - px) / dw);
                v0 = (float)((vy0 - py) / dh);
                v1 = (float)((vy1 - py) / dh);
                qx = vx0;
                qy = vy0;
                qw = vx1 - vx0;
                qh = vy1 - vy0;
            }
        }
    } else if (node->style.image_fit == 0) {
        double scale = qw / (double)iw;
        if (qh / (double)ih < scale) {
            scale = qh / (double)ih;
        }
        double dw = (double)iw * scale;
        double dh = (double)ih * scale;
        qx += (qw - dw) * node->style.image_position_x;
        qy += (qh - dh) * node->style.image_position_y;
        qw = dw;
        qh = dh;
    } else if (node->style.image_fit == 1) {
        double box_aspect = qw / qh;
        double image_aspect = (double)iw / (double)ih;
        if (image_aspect > box_aspect) {
            double visible = box_aspect / image_aspect;
            u0 = (float)((1.0 - visible) * node->style.image_position_x);
            u1 = (float)(u0 + visible);
        } else {
            double visible = image_aspect / box_aspect;
            v0 = (float)((1.0 - visible) * node->style.image_position_y);
            v1 = (float)(v0 + visible);
        }
    }
    quad->x = (float)qx;
    quad->y = (float)qy;
    quad->w = (float)qw;
    quad->h = (float)qh;
    quad->u0 = u0;
    quad->v0 = v0;
    quad->u1 = u1;
    quad->v1 = v1;
    quad->texture = texture;
    if (own_colors) set_exact_color(quad->color, tint, opacity);
    else set_color(quad->color, tint, opacity);
    for (int channel = 0; channel < 3; channel++)
        quad->color[channel] *= (float)node->style.image_brightness;
    double saved_radius[4] = {node->style.radius[0], node->style.radius[1],
                              node->style.radius[2], node->style.radius[3]};
    clamp_corner_radii(node);
    quad->radii[0] = (float)node->style.radius[0];
    quad->radii[1] = (float)node->style.radius[1];
    quad->radii[2] = (float)node->style.radius[2];
    quad->radii[3] = (float)node->style.radius[3];
    for (int i = 0; i < 4; i++) node->style.radius[i] = saved_radius[i];
    if (node->style.radius_percent_x > 0.0f || node->style.radius_percent_y > 0.0f) {
        quad->points[0] = (float)(qw * fmin(fmax(node->style.radius_percent_x, 0.0f), 0.5f));
        quad->points[1] = (float)(qh * fmin(fmax(node->style.radius_percent_y, 0.0f), 0.5f));
    }
    quad->kind = 5;
    /* Inside a translucent group the image blends with the group's backdrop the way its
       colours do: the shader pre-blends the sampled colour and keeps the alpha. */
    quad->points[2] = 0.0f;
    for (int i = 0; i < 4; i++) quad->border[i] = 0.0f;
    if (group < 0.9999) {
        quad->points[2] = 1.0f;
        quad->border[0] = (float)((backdrop >> 24) & 0xFFu) / 255.0f;
        quad->border[1] = (float)((backdrop >> 16) & 0xFFu) / 255.0f;
        quad->border[2] = (float)((backdrop >> 8) & 0xFFu) / 255.0f;
        quad->border[3] = (float)group;
    }
    quad->softness = (float)repeat;
    if (repeat > 3) {
        /* Per-axis styles for the shader: 0 repeat, 1 no-repeat, 2 space,
         * 3 round. points1.zw are unused by image quads; params.zw carry the
         * source tile size for the space gap calculation. */
        quad->points[6] = (float)axis_x;
        quad->points[7] = (float)axis_y;
        quad->gradient[0] = axis_x == 2 ? (float)tile_w : 0.0f;
        quad->gradient[1] = axis_y == 2 ? (float)tile_h : 0.0f;
    }
}

static void intersect_clip(float clip[4], KuiTransform transform, double rect[4]) {
    if (rect[2] <= 0.0 || rect[3] <= 0.0) {
        clip[2] = clip[0];
        clip[3] = clip[1];
        return;
    }
    kui_transform_rect(transform, rect);
    clip[0] = fmaxf(clip[0], (float)rect[0]);
    clip[1] = fmaxf(clip[1], (float)rect[1]);
    clip[2] = fminf(clip[2], (float)(rect[0] + rect[2]));
    clip[3] = fminf(clip[3], (float)(rect[1] + rect[3]));
}

static void transform_quads(KuiAppRec *app, int first, KuiTransform transform) {
    if (kui_transform_is_identity(transform)) return;
    float packed[4] = {(float)transform.a, (float)transform.b, (float)transform.c, (float)transform.d};
    float packed2[4] = {(float)transform.tx, (float)transform.ty, (float)transform.px, (float)transform.py};
    for (int i = first; i < app->quad_count; i++) {
        KuiQuad *g = &app->quads[i];
        if (g->kind == 6 && g->xform[1] == 1 && g->xform[2] == -1) {
            KuiTransform composed = kui_transform_compose(transform, (KuiTransform){0,1,-1,0,g->xform2[0],g->xform2[1],0,0,0});
            memcpy(g->xform, (float[]){composed.a,composed.b,composed.c,composed.d}, sizeof(packed));
            memcpy(g->xform2, (float[]){composed.tx,composed.ty,composed.px,composed.py}, sizeof(packed2));
            g->xform_w = (float)composed.pw;
            continue;
        }
        memcpy(app->quads[i].xform, packed, sizeof(packed));
        memcpy(app->quads[i].xform2, packed2, sizeof(packed2));
        app->quads[i].xform_w = (float)transform.pw;
    }
}

/* A quiet scrollbar thumb (app.c has the geometry). It is drawn in the scrollbar colour at 38 percent, or at 58
 * percent while the thumb is hovered or dragged, as Electron's quiet thumb is. */
static void add_quiet_scrollbar(KuiAppRec *app, const KuiNodeRec *node, int index, const float clip[4],
                                double opacity) {
    double track[4], thumb[4], range = 0.0, offset = 0.0, travel = 0.0;
    if (!kui_scrollbar_metrics(app, index, track, thumb, &range, &offset, &travel)) return;
    if (!kui_scrollbar_shown(app, index)) return;
    double scale = app->render_scale > 0.0 ? app->render_scale : 1.0;
    double alpha = kui_scrollbar_active(app, index) ? 0.58 : 0.38;
    double x = floor(thumb[0] * scale + 0.5), y = floor(thumb[1] * scale + 0.5);
    double w = floor(thumb[2] * scale + 0.5), h = floor(thumb[3] * scale + 0.5);
    add_device_rect(app, clip, scale, x, y, w, h, w / 2.0, node->style.scrollbar_color, opacity * alpha);
}

static void collect_node_body(KuiAppRec *app, int index, const float parent_clip[4],
                              double parent_opacity, uint32_t parent_backdrop, uint32_t parent_outer,
                              const float *path_clip, int path_chain);

static bool g_collect_trace;
static int g_collect_depth;

/* KUI_COLLECT_TRACE=1 reports the nodes whose collection costs more than 0.3 ms, indented by
 * subtree depth, so a slow page can be attributed to an element rather than guessed at. */
static void collect_node(KuiAppRec *app, int index, const float parent_clip[4],
                         double parent_opacity, uint32_t parent_backdrop, uint32_t parent_outer,
                         const float *path_clip, int path_chain) {
    /* filter: grayscale() on a group: nested amounts compose as 1 - (1 - a)(1 - b), since greying an
     * already greyed colour toward the same luma only goes further. Every quad this node and its
     * subtree emit carries the amount; the shader blends toward Rec. 709 luma as CSS does. */
    float outer_gray = app->nodes[index].parent >= 0 ? app->quad_grayscale : 0.0f;
    double own_gray = app->nodes[index].style.grayscale;
    app->quad_grayscale = own_gray > 0.0 ? (float)(1.0 - (1.0 - outer_gray) * (1.0 - own_gray)) : outer_gray;
    app->nodes[index].style.grayscale_now = app->quad_grayscale;
    if (!g_collect_trace) {
        collect_node_body(app, index, parent_clip, parent_opacity, parent_backdrop, parent_outer,
                          path_clip, path_chain);
        app->quad_grayscale = outer_gray;
        return;
    }
    Uint64 started = SDL_GetPerformanceCounter();
    g_collect_depth++;
    collect_node_body(app, index, parent_clip, parent_opacity, parent_backdrop, parent_outer,
                      path_clip, path_chain);
    g_collect_depth--;
    double ms = (double)(SDL_GetPerformanceCounter() - started) * 1000.0 /
                (double)SDL_GetPerformanceFrequency();
    if (ms > 0.3)
        fprintf(stderr, "collect %*s%s kind %d %.2f ms\n", g_collect_depth * 2, "",
                app->nodes[index].key, app->nodes[index].kind, ms);
    app->quad_grayscale = outer_gray;
}

/* A plane turned about X can cross several parallel siblings. Its local
 * depth is sin(angle) * (y - origin), so split its paint at the intersections
 * and composite the strips in depth order. Collect its subtree only once:
 * animations, text and filter state must not depend on the number of cuts. */
static void paint_depth_slice(KuiAppRec *app, const KuiNodeRec *plane, const KuiQuad *source, int count,
                              double low, double high) {
    if (low >= high || !reserve_quads(app, count)) return;
    double origin = plane->y + (isnan(plane->style.transform_origin_y_px)
        ? plane->h * plane->style.transform_origin_y : plane->style.transform_origin_y_px);
    double slope = sin(plane->style.rotate_x);
    double y0 = origin + low / slope, y1 = origin + high / slope;
    double left = plane->x, right = left + plane->w, top = plane->y, bottom = top + plane->h;
    /* Include visible overflow (e.g. labels outside the plane). */
    for (int corner = 0; corner < 4; corner++) {
        double x = corner & 1 ? app->width : 0, y = corner & 2 ? app->height : 0;
        if (!kui_transform_inverse(plane->transform, &x, &y)) {
            /* The plane recedes past its horizon before this corner, so it has no edge there. */
            left -= app->width; right += app->width;
            top -= app->height; bottom += app->height;
            continue;
        }
        left = fmin(left, x); right = fmax(right, x);
        top = fmin(top, y); bottom = fmax(bottom, y);
    }
    top = fmax(top - 1, fmin(y0, y1));
    bottom = fmin(bottom + 1, fmax(y0, y1));
    if (top >= bottom) return;
    double rect[] = {left - 1, top, right - left + 2, bottom - top};
    int saved = app->active_clip_chain, last = -1, chain = 0;
    for (int i = 0; i < count; i++) {
        if (source[i].clip_chain != last) {
            app->active_clip_chain = last = source[i].clip_chain;
            chain = push_clip_chain(app, plane, rect, (float[4]){0});
        }
        app->quads[app->quad_count] = source[i];
        app->quads[app->quad_count++].clip_chain = chain;
    }
    app->active_clip_chain = saved;
}

static void add_focus_ring(KuiAppRec *app, double x, double y, double w, double h, const double radius[4],
                           double opacity, const float clip[4]) {
    KuiQuad *ring = next_quad(app, clip);
    if (ring == NULL) return;
    ring->x = (float)(x - 2.0);
    ring->y = (float)(y - 2.0);
    ring->w = (float)(w + 4.0);
    ring->h = (float)(h + 4.0);
    set_color(ring->color, 0x2F6BFFFFu, opacity);
    for (int i = 0; i < 4; i++) {
        ring->border[i] = 2.0f;
        ring->radii[i] = (float)(radius[i] + 2.0);
    }
    ring->kind = 4;
}

static void collect_node_body(KuiAppRec *app, int index, const float parent_clip[4],
                              double parent_opacity, uint32_t parent_backdrop, uint32_t parent_outer,
                              const float *path_clip, int path_chain) {
    KuiNodeRec *node = &app->nodes[index];
    if (!node->used || node->hidden || node->style.backface_culled || node->transform_collapsed) {
        if (node->used) settle_hidden_paint(app, index);
        return;
    }
    float containing_clip[4];
    if (node->style.position == 1) {
        int containing = -1;
        for (int ancestor = node->parent; ancestor >= 0; ancestor = app->nodes[ancestor].parent) {
            int position = app->nodes[ancestor].style.position;
            if (position == 1 || position == 3 || position == 4) {
                containing = ancestor;
                break;
            }
        }
        if (containing >= 0) {
            memcpy(containing_clip, app->nodes[containing].render_clip, sizeof(containing_clip));
            parent_clip = containing_clip;
            app->active_clip_chain = app->nodes[containing].render_clip_chain;
        } else {
            containing_clip[0] = 0.0f;
            containing_clip[1] = 0.0f;
            containing_clip[2] = (float)app->width;
            containing_clip[3] = (float)app->height;
            parent_clip = containing_clip;
            app->active_clip_chain = 0;
        }
        if (path_clip != NULL) {
            /* clip-path clips every descendant, including an absolutely
             * positioned box whose containing block escapes the ancestor's
             * overflow clip. */
            float merged[4];
            memcpy(merged, parent_clip, sizeof(merged));
            merged[0] = fmaxf(merged[0], path_clip[0]);
            merged[1] = fmaxf(merged[1], path_clip[1]);
            merged[2] = fminf(merged[2], path_clip[2]);
            merged[3] = fminf(merged[3], path_clip[3]);
            memcpy(containing_clip, merged, sizeof(containing_clip));
            parent_clip = containing_clip;
            app->active_clip_chain = path_chain;
        }
    }
    /* A node that takes an index another node held starts its paint transitions fresh, so it never
     * inherits the colour, radius, opacity or shadow motion of the element it replaced. */
    uint64_t identity = layout_identity_of(app, index);
    bool identity_changed = kui_node_state(app, index)->paint_identity != identity;
    if (identity_changed) {
        kui_node_state(app, index)->paint_identity = identity;
        kui_node_state(app, index)->opacity_initialized = false;
        kui_node_state(app, index)->opacity_active = false;
        kui_node_state(app, index)->radius_initialized = false;
        kui_node_state(app, index)->radius_active = false;
        kui_node_state(app, index)->transition_active = false;
        /* The fill target belongs to the replaced node too: a zero target makes the next paint
         * start from this node's own colour instead of fading up from the old element's. */
        kui_node_state(app, index)->transition_target = 0;
        kui_node_state(app, index)->transition_color = 0;
        kui_node_state(app, index)->transition_from = 0;
        kui_node_state(app, index)->text_tr.initialized = false;
        kui_node_state(app, index)->border_tr.initialized = false;
        kui_node_state(app, index)->shadow_color_initialized = false;
        kui_node_state(app, index)->shadow_color_active = false;
        kui_node_state(app, index)->entered = false;
    }
    KuiStyle *style = &node->style;
    double target_opacity = style->opacity;
    if (style->has_focus_opacity && kui_focus_target(app, index)) target_opacity = style->focus_opacity;
    if (kui_hover_target(app, index) && style->has_hover_opacity) target_opacity = style->hover_opacity;
    if (kui_active_target(app, index) && style->has_active_opacity) target_opacity = style->active_opacity;
    /* A node that is new this frame, or that took over another node's index, starts its opacity again:
     * from its starting style when it has one, as CSS @starting-style does. */
    if (!kui_node_state(app, index)->entered) {
        kui_node_state(app, index)->entered = true;
        kui_node_state(app, index)->opacity_initialized = false;
        if (style->has_start_opacity && style->transition_ms > 0.0 && style->transition_opacity) {
            kui_node_state(app, index)->opacity_initialized = true;
            kui_node_state(app, index)->opacity_value = style->start_opacity;
            kui_node_state(app, index)->opacity_from = style->start_opacity;
            kui_node_state(app, index)->opacity_target = target_opacity;
            kui_node_state(app, index)->opacity_start = app->time_ms;
            kui_node_state(app, index)->opacity_active = style->start_opacity != target_opacity;
        }
    }
    if (!kui_node_state(app, index)->opacity_initialized) {
        kui_node_state(app, index)->opacity_initialized = true;
        kui_node_state(app, index)->opacity_value = style->opacity;
        kui_node_state(app, index)->opacity_target = target_opacity;
        kui_node_state(app, index)->opacity_from = style->opacity;
        kui_node_state(app, index)->opacity_start = app->time_ms;
        kui_node_state(app, index)->opacity_active = target_opacity != style->opacity && style->transition_ms > 0.0;
    }
    bool animated_opacity = kui_node_state(app, index)->opacity_anim_ms == app->time_ms;
    if (style->transition_ms > 0.0 && style->transition_opacity && !animated_opacity) {
        if (target_opacity != kui_node_state(app, index)->opacity_target) {
            kui_node_state(app, index)->opacity_from = kui_node_state(app, index)->opacity_active ? kui_node_state(app, index)->opacity_value : kui_node_state(app, index)->opacity_target;
            kui_node_state(app, index)->opacity_target = target_opacity;
            kui_node_state(app, index)->opacity_start = app->time_ms;
            kui_node_state(app, index)->opacity_active = true;
        }
        if (kui_node_state(app, index)->opacity_active) {
            double elapsed = app->time_ms - kui_node_state(app, index)->opacity_start - style->transition_delay_ms;
            double t = elapsed <= 0.0 ? 0.0 : elapsed / style->transition_ms;
            if (t >= 1.0) { t = 1.0; kui_node_state(app, index)->opacity_active = false; }
            kui_node_state(app, index)->opacity_value = kui_node_state(app, index)->opacity_from +
                (kui_node_state(app, index)->opacity_target - kui_node_state(app, index)->opacity_from) * transition_ease(style->transition_easing, style->transition_bezier, style->transition_steps, style->transition_steps_jump, t);
        } else {
            kui_node_state(app, index)->opacity_value = target_opacity;
        }
    } else {
        kui_node_state(app, index)->opacity_value = target_opacity;
        kui_node_state(app, index)->opacity_target = target_opacity;
        kui_node_state(app, index)->opacity_active = false;
    }
    {
        static const char *trace_key = NULL;
        static int trace_ready = 0;
        if (!trace_ready) { trace_key = getenv("KUI_OPACITY_TRACE"); trace_ready = 1; }
        if (trace_key != NULL && node->key[0] != '\0' && strcmp(node->key, trace_key) == 0)
            fprintf(stderr, "opacity %s %.3f target %.3f active %d at %.0f\n", node->key,
                    kui_node_state(app, index)->opacity_value, kui_node_state(app, index)->opacity_target,
                    kui_node_state(app, index)->opacity_active ? 1 : 0, app->time_ms);
    }
    if (kui_node_state(app, index)->opacity_value <= 0.0) {
        settle_hidden_paint(app, index);
        return;
    }
    /* The corners share a clock but each one has its own endpoints. A
     * shorthand hover radius may leave the first corner unchanged. */
    double override_radius = -1.0;
    if (style->has_hover_radius && kui_hover_target(app, index)) override_radius = style->hover_radius;
    if (style->has_active_radius && kui_active_target(app, index)) override_radius = style->active_radius;
    if (app->focused == index) {
        if (style->focus_visible_radius >= 0.0 && kui_focus_visible(app, index)) override_radius = style->focus_visible_radius;
        else if (style->focus_radius >= 0.0) override_radius = style->focus_radius;
    }
    double *value = kui_node_state(app, index)->radius_value, *target = kui_node_state(app, index)->radius_target;
    double *from = kui_node_state(app, index)->radius_from;
    size_t radii_size = sizeof(style->radius);
    if (!kui_node_state(app, index)->radius_initialized) {
        kui_node_state(app, index)->radius_initialized = true;
        memcpy(value, style->radius, radii_size);
        memcpy(target, style->radius, radii_size);
    }
    double uniform[4] = {override_radius, override_radius, override_radius, override_radius};
    const double *next = override_radius >= 0.0 ? uniform : style->radius;
    if (memcmp(target, next, radii_size) != 0) {
        memcpy(from, value, radii_size);
        memcpy(target, next, radii_size);
        kui_node_state(app, index)->radius_start = app->time_ms;
        kui_node_state(app, index)->radius_active = true;
    }
    if (!style->transition_radius || style->transition_ms <= 0.0 || app->reduced_motion) kui_node_state(app, index)->radius_active = false;
    if (kui_node_state(app, index)->radius_active) {
        double elapsed = app->time_ms - kui_node_state(app, index)->radius_start - style->transition_delay_ms;
        double t = fmax(0.0, elapsed / style->transition_ms);
        if (t >= 1.0) kui_node_state(app, index)->radius_active = false;
        else {
            double progress = transition_ease(style->transition_easing, style->transition_bezier,
                                              style->transition_steps, style->transition_steps_jump, t);
            for (int i = 0; i < 4; i++) value[i] = fmax(0, from[i] + (target[i] - from[i]) * progress);
        }
    }
    if (!kui_node_state(app, index)->radius_active) memcpy(value, target, radii_size);
    double saved_line_height = app->text_line_height;
    double saved_letter_spacing = app->text_letter_spacing;
    double saved_word_spacing = app->text_word_spacing;
    double saved_text_indent = app->text_indent;
    int saved_weight = app->text_font_weight;
    int saved_italic = app->text_italic;
    app->text_line_height = node->style.line_height;
    app->text_letter_spacing = node->style.letter_spacing;
    app->text_word_spacing = node->style.word_spacing;
    app->text_indent = node->style.text_indent;
    app->text_font_weight = node->style.font_weight;
    app->text_italic = node->style.italic;
    float clip[4];
    if (node->style.position == 4) {
        if (path_clip != NULL) {
            memcpy(clip, path_clip, sizeof(clip));
            app->active_clip_chain = path_chain;
        } else {
            clip[0] = 0.0f;
            clip[1] = 0.0f;
            clip[2] = (float)app->width;
            clip[3] = (float)app->height;
        }
    } else {
        memcpy(clip, parent_clip, sizeof(clip));
    }
    /* The node paints its own shadow, background and border under the
     * parent's clip; overflow clips only its content and children. */
    int saved_clip_chain = app->active_clip_chain;
    int content_clip_chain = (node->style.position == 4 && path_clip == NULL)
        ? 0 : saved_clip_chain;
    if (node->clip) {
        double pad[4];
        float pad_radii[4];
        padding_box(app, node, kui_node_state(app, index)->radius_value, pad, pad_radii);
        intersect_clip(clip, node->transform, (double[4]){pad[0], pad[1], pad[2], pad[3]});
        /* The scissor bounds every clip. A scissor is exact for an
         * axis-aligned rect; rounded corners and rotated edges go to the
         * shader's clip chain, which antialiases them. */
        bool rounded = pad_radii[0] > 0.0f || pad_radii[1] > 0.0f || pad_radii[2] > 0.0f || pad_radii[3] > 0.0f;
        if (rounded || !kui_transform_is_identity(node->transform))
            content_clip_chain = push_clip_chain(app, node, pad, pad_radii);
    }
    /* clip-path clips the element itself as well as its content: the inset
     * narrows the scissor handed to descendants and joins both the content
     * and the own-paint clip chains so fractional edges antialias. */
    double path_box[4];
    float path_radii[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    bool has_clip_inset = clip_inset_box(node, path_box);
    if (has_clip_inset) {
        intersect_clip(clip, node->transform, path_box);
        content_clip_chain = push_clip_chain(app, node, path_box, path_radii);
    }
    double circle_box[4];
    float circle_radii[4];
    bool has_clip_circle = clip_circle_shape(node, circle_box, circle_radii);
    if (has_clip_circle) {
        intersect_clip(clip, node->transform, circle_box);
        int restore_chain = app->active_clip_chain;
        app->active_clip_chain = content_clip_chain;
        content_clip_chain = push_clip_chain(app, node, circle_box, circle_radii);
        app->active_clip_chain = restore_chain;
    }
    /* Own paint keeps the parent chain plus the clip-path shapes only;
     * overflow still clips content, not the element's own background. */
    int paint_clip_chain = saved_clip_chain;
    if (has_clip_inset || has_clip_circle) {
        int restore_chain = app->active_clip_chain;
        app->active_clip_chain = (node->style.position == 4 && path_clip == NULL)
            ? 0 : saved_clip_chain;
        if (has_clip_inset)
            paint_clip_chain = push_clip_chain(app, node, path_box, path_radii);
        if (has_clip_circle) {
            app->active_clip_chain = paint_clip_chain;
            paint_clip_chain = push_clip_chain(app, node, circle_box, circle_radii);
        }
        app->active_clip_chain = restore_chain;
    }
    memcpy(node->render_clip, clip, sizeof(node->render_clip));
    node->render_clip_chain = content_clip_chain;
    int first_quad = app->quad_count;

    double node_opacity = kui_node_state(app, index)->opacity_value;
    double opacity = node_opacity;
    /* `visibility: hidden` skips the paint after the opacity step above, so a fade keeps running
     * while the box is hidden, as CSS transitions do. */
    if (opacity <= 0.0 || parent_opacity <= 0.0 || kui_node_invisible(app, index)) {
        settle_hidden_paint(app, index);
        return;
    }

    /* A positioned group can cross siblings while fading. Its combined pixels
     * need to blend once over the actual framebuffer, including colour glyphs.
     * A lone box whose fill sits over its own shadow is such a group too: the
     * flat parent colour need not be what lies beneath it. */
    bool shadowed = (style->shadow_color & 255) ||
                    (style->shadow_count > 0 && (kui_shadow_layer(app, style, 0)->color & 255));
    bool isolate = node_opacity < .9999 && (style->position == 1 || style->position == 4) &&
                   (node->first_child >= 0
                        ? (style->fill & 255) || node->first_child != node->last_child
                        : node->kind == KUI_BOX && (style->fill & 255) && shadowed && !node->paint);
    isolate = isolate || style->brightness_delta != 0 || style->mix_blend_mode != 0;
    if (isolate) {
        KuiQuad *layer = next_quad(app, parent_clip);
        if (layer) {
            layer->kind = KUI_QUAD_FILTER_BEGIN;
            layer->points[3] = (float)node_opacity;
            layer->points[4] = style->brightness_delta;
            layer->points[5] = (float)style->mix_blend_mode;
            opacity = node_opacity = 1;
        } else isolate = false;
    }
    const float *child_path_clip = path_clip;
    int child_path_chain = path_chain;
    if (has_clip_inset || has_clip_circle ||
        (node->clip && node->style.clip_path_clip)) {
        child_path_clip = clip;
        child_path_chain = content_clip_chain;
    }
    /* Sort small sibling lists inline, growing only for wider trees. Coplanar
     * children retain CSS stacking order. A negative local Z puts the child
     * behind this box's own plane, even when the parent itself is tilted. */
    int small[16], paint_count = 0;
    for (int c = node->first_child; c >= 0; c = app->nodes[c].next_sibling) paint_count++;
    int *paint_order = paint_count <= 16 ? small : malloc(sizeof(int) * (size_t)paint_count);
    bool spatial = style->preserve_3d && app->space3d_active;
    int behind = 0;
    if (paint_order) {
        int count = 0;
        for (int c = node->first_child; c >= 0; c = app->nodes[c].next_sibling) {
            bool back = spatial && app->nodes[c].style.translate_z < 0;
            behind += back;
            int j = count++;
            while (j > 0) {
                int prev = paint_order[j - 1];
                bool prev_back = spatial && app->nodes[prev].style.translate_z < 0;
                bool earlier = app->nodes[c].style.z_index < app->nodes[prev].style.z_index;
                if (spatial) {
                    const KuiStyle *a = &app->nodes[c].style, *b = &app->nodes[prev].style;
                    /* Tilting the whole stack changes the world depth of each
                     * centre, but coplanar sheets still follow stacking order. */
                    if (!a->rotate_x && !b->rotate_x && !a->rotate_y_now && !b->rotate_y_now) {
                        if (a->translate_z != b->translate_z) earlier = a->translate_z < b->translate_z;
                    } else if (app->space3d[c].depth != app->space3d[prev].depth)
                        earlier = app->space3d[c].depth < app->space3d[prev].depth;
                }
                if (prev_back != back) earlier = back;
                if (!earlier) break;
                paint_order[j--] = prev;
            }
            paint_order[j] = c;
        }
        for (int j = 0; j < behind; j++)
            collect_node(app, paint_order[j], clip, parent_opacity * node_opacity, parent_backdrop,
                         parent_outer, child_path_clip, child_path_chain);
        if (behind) first_quad = app->quad_count;
    }
    uint32_t saved_fill = style->fill;
    uint32_t saved_hover_fill = style->hover_fill;
    uint32_t saved_active_fill = style->active_fill;
    uint32_t saved_text = style->text_color;
    uint32_t saved_border = style->border_color;
    uint32_t saved_gradient_a = style->gradient_a;
    uint32_t saved_gradient_b = style->gradient_b;
    uint32_t saved_gradient_c = style->gradient_c;
    uint32_t saved_gradient_d = style->gradient_d;
    uint32_t saved_focus_fill = style->focus_fill;
    uint32_t saved_focus_border = style->focus_border_color;
    uint32_t saved_focus_visible_fill = style->focus_visible_fill;
    uint32_t saved_focus_visible_border = style->focus_visible_border_color;
    uint32_t saved_border_colors[4] = {
        style->border_side_color[0], style->border_side_color[1],
        style->border_side_color[2], style->border_side_color[3]};
    if (style->accent_paint != 0) {
        uint32_t accent = kui_accent_rgba(app);
        if (style->accent_paint & 1) style->fill = accent;
        if (style->accent_paint & 2) {
            style->border_color = accent;
            for (int side = 0; side < 4; side++)
                if (style->border_side_color[side] != 0) style->border_side_color[side] = accent;
        }
    }
    /* Colours are preblended against the backdrop by every opacity at and above the
       node, so a child keeps its own opacity inside a translucent parent. */
    double group_factor = parent_opacity * node_opacity;
    /* A fading label can cross an animated sibling. Blend the glyphs with
     * those actual pixels instead of painting the parent's flat colour over them. */
    /* A label or a lone image is one layer. When it is the only thing painted inside every
     * translucent ancestor, the group's opacity in its alpha is exact; blending it with the
     * parent's flat colour instead would paint that colour over whatever lies beneath it. */
    bool alone = parent_opacity >= 0.9999 || alone_in_translucent_groups(app, index);
    bool plain_label = node->kind == KUI_TEXT && !node->span_count &&
                       !(style->fill & 0xFFu) && !style->gradient_mode && alone;
    bool plain_image = node->kind == KUI_IMAGE && node->first_child < 0 && !(style->fill & 0xFFu) &&
                       !style->gradient_mode && !node->paint && (style->shadow_color & 0xFFu) == 0 &&
                       style->border[0] == 0.0 && style->border[1] == 0.0 && style->border[2] == 0.0 &&
                       style->border[3] == 0.0 && alone;
    /* A blurred box spreads past its own area over whatever siblings lie beneath it, so a flat
     * preblended colour would cover them: it keeps its opacity in its alpha instead. */
    bool plain_blur = node->kind == KUI_BOX && node->first_child < 0 && style->filter_blur > 0.0 &&
                      !node->paint && alone;
    /* A single fill must blend against the pixels actually behind it, including
     * gradient fills and overlapping siblings. */
    bool plain_fill = node->kind == KUI_BOX && node->first_child < 0 && !node->paint &&
                      !shadowed && !style->gradient_mode && alone &&
                      !style->border[0] && !style->border[1] && !style->border[2] && !style->border[3];
    /* A shape leaves most of its box open, so it blends with what is there. */
    bool plain_shape = node->kind == KUI_PATH && node->shape_count > 0 && node->first_child < 0;
    bool preblend = group_factor < 0.9999 && !plain_fill && !plain_label && !plain_image && !plain_blur && !plain_shape;
    if ((plain_fill || plain_label || plain_image || plain_blur || plain_shape) && parent_opacity < 0.9999) opacity = group_factor;
    /* A node's colours blend with what is visible beneath it in its layer. An opaque node
       inside a translucent group covers that layer, and the group is composed over its own
       backdrop, so such a node blends with the group's backdrop instead. */
    uint32_t own_backdrop = (node_opacity < 0.9999 || parent_opacity >= 0.9999) ? parent_backdrop : parent_outer;
    if (preblend) {
        uint32_t backdrop = own_backdrop;
        style->fill = (style->fill & 0xFFu) == 0 ? style->fill
            : preblend_color(style->fill, backdrop, group_factor);
        if (style->hover_fill != 0)
            style->hover_fill = preblend_color(style->hover_fill, backdrop, group_factor);
        if (style->active_fill != 0)
            style->active_fill = preblend_color(style->active_fill, backdrop, group_factor);
        /* An image's text colour is its tint. The shader blends the sampled image with the
           backdrop itself, so the tint stays unblended here to avoid applying it twice. */
        if (node->kind != KUI_IMAGE) {
            style->text_color = preblend_color(style->text_color, backdrop, group_factor);
        }
        if (style->placeholder_color != 0)
            style->placeholder_color = preblend_color(style->placeholder_color, backdrop, group_factor);
        if ((style->focus_placeholder_color & 0xFFu) != 0)
            style->focus_placeholder_color = preblend_color(style->focus_placeholder_color, backdrop, group_factor);
        style->border_color = preblend_color(style->border_color, backdrop, group_factor);
        style->gradient_a = preblend_color(style->gradient_a, backdrop, group_factor);
        style->gradient_b = preblend_color(style->gradient_b, backdrop, group_factor);
        if (style->gradient_c != 0)
            style->gradient_c = preblend_color(style->gradient_c, backdrop, group_factor);
        if (style->gradient_d != 0)
            style->gradient_d = preblend_color(style->gradient_d, backdrop, group_factor);
        if (style->focus_fill != 0)
            style->focus_fill = preblend_color(style->focus_fill, backdrop, group_factor);
        if (style->focus_border_color != 0)
            style->focus_border_color = preblend_color(style->focus_border_color, backdrop, group_factor);
        if (style->focus_visible_fill != 0)
            style->focus_visible_fill = preblend_color(style->focus_visible_fill, backdrop, group_factor);
        if (style->focus_visible_border_color != 0)
            style->focus_visible_border_color = preblend_color(style->focus_visible_border_color, backdrop, group_factor);
        for (int side = 3; side >= 0; side--) {
            if (style->border_side_color[side] != 0)
                style->border_side_color[side] = preblend_color(style->border_side_color[side], backdrop, group_factor);
        }
        opacity = 1.0;
    }
    double saved_radius[4] = {style->radius[0], style->radius[1], style->radius[2], style->radius[3]};
    memcpy(style->radius, kui_node_state(app, index)->radius_value, sizeof(style->radius));
    clamp_corner_radii(node);
    uint32_t saved_shadow_color = style->shadow_color;
    double saved_shadow_x = style->shadow_x, saved_shadow_y = style->shadow_y;
    double saved_shadow_blur = style->shadow_blur, saved_shadow_spread = style->shadow_spread;
    if (style->has_hover_shadow || style->has_active_shadow) {
        double shadow_ms = style->transition_shadow ? style->transition_ms : 0.0;
        uint32_t target_color = style->shadow_color;
        double target_x = style->shadow_x, target_y = style->shadow_y;
        double target_blur = style->shadow_blur, target_spread = style->shadow_spread;
        if (kui_hover_target(app, index) && style->has_hover_shadow) {
            target_color = style->hover_shadow_color;
            target_x = style->hover_shadow_x; target_y = style->hover_shadow_y;
            target_blur = style->hover_shadow_blur; target_spread = style->hover_shadow_spread;
        }
        if (kui_active_target(app, index) && style->has_active_shadow) {
            target_color = style->active_shadow_color;
            target_x = style->active_shadow_x; target_y = style->active_shadow_y;
            target_blur = style->active_shadow_blur; target_spread = style->active_shadow_spread;
        }
        if (!kui_node_state(app, index)->shadow_color_initialized) {
            kui_node_state(app, index)->shadow_color_initialized = true;
            kui_node_state(app, index)->shadow_color_value = style->shadow_color;
            kui_node_state(app, index)->shadow_color_from = style->shadow_color;
            kui_node_state(app, index)->shadow_color_target = target_color;
            kui_node_state(app, index)->shadow_color_start = app->time_ms;
            kui_node_state(app, index)->shadow_color_active = target_color != style->shadow_color && shadow_ms > 0.0;
        } else if (target_color != kui_node_state(app, index)->shadow_color_target) {
            kui_node_state(app, index)->shadow_color_from = kui_node_state(app, index)->shadow_color_active
                ? kui_node_state(app, index)->shadow_color_value : kui_node_state(app, index)->shadow_color_target;
            kui_node_state(app, index)->shadow_color_target = target_color;
            kui_node_state(app, index)->shadow_color_start = app->time_ms;
            kui_node_state(app, index)->shadow_color_active = shadow_ms > 0.0 &&
                kui_node_state(app, index)->shadow_color_from != target_color;
        }
        if (kui_node_state(app, index)->shadow_color_active) {
            double elapsed = app->time_ms - kui_node_state(app, index)->shadow_color_start - style->transition_delay_ms;
            double t = elapsed <= 0.0 ? 0.0 : elapsed / shadow_ms;
            if (t >= 1.0) { t = 1.0; kui_node_state(app, index)->shadow_color_active = false; }
            kui_node_state(app, index)->shadow_color_value = mix_color(kui_node_state(app, index)->shadow_color_from,
                kui_node_state(app, index)->shadow_color_target, transition_ease(style->transition_easing, style->transition_bezier, style->transition_steps, style->transition_steps_jump, t));
        } else {
            kui_node_state(app, index)->shadow_color_value = target_color;
        }
        style->shadow_color = kui_node_state(app, index)->shadow_color_value;
        KuiBoxTransition *shadow_slots = kui_node_box(app, index);
        KuiBoxTransition shadow_scratch[4];
        if (shadow_slots == NULL) memset(shadow_scratch, 0, sizeof(shadow_scratch));
        KuiBoxTransition *shadow = shadow_slots != NULL ? &shadow_slots[18] : shadow_scratch;
        style->shadow_x = render_box_step(&shadow[0], saved_shadow_x, target_x,
            app->time_ms, shadow_ms, style->transition_delay_ms, style->transition_easing,
            style->transition_bezier, style->transition_steps, style->transition_steps_jump);
        style->shadow_y = render_box_step(&shadow[1], saved_shadow_y, target_y,
            app->time_ms, shadow_ms, style->transition_delay_ms, style->transition_easing,
            style->transition_bezier, style->transition_steps, style->transition_steps_jump);
        style->shadow_blur = render_box_step(&shadow[2], saved_shadow_blur, target_blur,
            app->time_ms, shadow_ms, style->transition_delay_ms, style->transition_easing,
            style->transition_bezier, style->transition_steps, style->transition_steps_jump);
        style->shadow_spread = render_box_step(&shadow[3], saved_shadow_spread, target_spread,
            app->time_ms, shadow_ms, style->transition_delay_ms, style->transition_easing,
            style->transition_bezier, style->transition_steps, style->transition_steps_jump);
    }
    if (preblend && (style->shadow_color & 0xFFu) != 0)
        style->shadow_color = preblend_color(style->shadow_color, own_backdrop, group_factor);
    bool fixed_node = node->style.position == 4;
    const float *own_clip = fixed_node ? clip : parent_clip;
    /* The element's own paint follows the clip-path rectangle and circle even
     * though overflow leaves it under the parent clip. */
    float paint_clip[4];
    if (has_clip_inset || has_clip_circle) {
        memcpy(paint_clip, own_clip, sizeof(paint_clip));
        if (has_clip_inset) intersect_clip(paint_clip, node->transform, path_box);
        if (has_clip_circle) intersect_clip(paint_clip, node->transform, circle_box);
        own_clip = paint_clip;
    }
    if (has_clip_inset || has_clip_circle) app->active_clip_chain = paint_clip_chain;
    else if (fixed_node) app->active_clip_chain = path_clip != NULL ? saved_clip_chain : 0;
    int filter_spans = add_filter_span(app, node, group_factor, own_clip);
    int own_first = app->quad_count;
    /* Under a fading group the other shadow layers fade with it. A shadow only darkens or lightens
     * what is beneath, so the group's opacity goes into each layer's alpha. */
    uint32_t saved_layer_colors[2] = {style->shadow2_color, style->shadow3_color};
    if (preblend) {
        style->shadow2_color = scale_alpha(style->shadow2_color, group_factor);
        style->shadow3_color = scale_alpha(style->shadow3_color, group_factor);
        app->shadow_layer_alpha = group_factor;
    }
    add_shadow(app, node, opacity, own_clip);
    style->shadow_color = saved_shadow_color;
    if (preblend && style->shadow_inset) style->shadow_color = scale_alpha(saved_shadow_color, group_factor);
    style->shadow_x = saved_shadow_x; style->shadow_y = saved_shadow_y;
    style->shadow_blur = saved_shadow_blur; style->shadow_spread = saved_shadow_spread;
    /* Preblend sets opacity to 1 for the colours it has already blended. The composite is not a
     * colour, so it takes the group factor, which also carries any translucent ancestor. */
    add_backdrop_filter(app, node, group_factor, own_clip);
    if (node->kind != KUI_VECTOR && node->kind != KUI_TRIANGLE && node->kind != KUI_PATH) {
        uint32_t own_fill = (style->accent_paint & 1) ? kui_accent_rgba(app) : saved_fill;
        FillColors raw = {own_fill, saved_hover_fill, saved_active_fill, saved_focus_fill, own_backdrop,
                          preblend ? group_factor : 1.0};
        add_fill(app, node, opacity, own_clip, &raw);
        if (node->kind != KUI_TEXT) add_paint(app, node, group_factor, own_clip);
    }
    if (node->kind == KUI_IMAGE) {
        add_image(app, node, opacity, own_clip, own_backdrop, preblend ? group_factor : 1.0);
    }
    add_border(app, node, opacity, own_clip);
    add_outline(app, node, opacity, own_clip);
    add_inset_shadow(app, node, opacity, own_clip);
    style->shadow_color = saved_shadow_color;
    style->shadow2_color = saved_layer_colors[0];
    style->shadow3_color = saved_layer_colors[1];
    app->shadow_layer_alpha = 1.0;
    if (node->style.mask_mode != 0) apply_mask(app, node, own_first);
    for (int i = 0; i < 4; i++) style->radius[i] = saved_radius[i];
    app->active_clip_chain = content_clip_chain;
    if (node->kind == KUI_TEXT || node->kind == KUI_INPUT) {
        /* Single-line inputs clip long values instead of wrapping them. */
        float text_clip[4];
        memcpy(text_clip, clip, sizeof(text_clip));
        if (node->kind == KUI_INPUT) {
            double pad_left = kui_input_inset(node, 0);
            double pad_right = kui_input_inset(node, 2);
            if (node->multiline && style->gutter_width > 0.0) pad_left = 0.0; /* the gutter is inside the clip */
            intersect_clip(text_clip, node->transform,
                           (double[4]){node->x + pad_left, node->y,
                                       fmax(node->w - pad_left - pad_right, 1.0), node->h});
        }
        double reach = fmax(fabs(style->text_shadow_x), fabs(style->text_shadow_y)) + 3.0 * fmax(0.0, style->text_shadow_blur) +
                       fmax(fabs(style->text_shadow2_x), fabs(style->text_shadow2_y)) + 3.0 * fmax(0.0, style->text_shadow2_blur);
        open_text_window(app, node, text_clip, reach + style->text_stroke_width);
        int sel_start = 0, sel_end = 0;
#if defined(SDL_PLATFORM_IOS)
        /* The text view of the system shows the text, the selection and the caret. */
        bool lent = kui_uikit_text_shows(app, node);
        if (lent) node->caret_visible = false;
#else
        const bool lent = false;
#endif
        int rectangles = !lent && node->preedit[0] == '\0' && kui_text_selection_range(app, node, &sel_start, &sel_end)
                             ? kui_text_node_ranges(app, node, sel_start, sel_end) : 0;
        for (int i = 0; i < rectangles; i++) {
            KuiQuad *selection = next_quad(app, text_clip);
            if (selection != NULL) {
                selection->x = app->range_rects[i][0];
                selection->y = app->range_rects[i][1];
                selection->w = app->range_rects[i][2];
                selection->h = app->range_rects[i][3];
                set_color(selection->color, kui_platform_selection_color(app), opacity);
            }
        }
        double cx = 0.0, cy = 0.0, ch = 0.0;
        int insertion = node->caret_index;
        if (node->preedit[0] != '\0' && node->selection_start != node->selection_end)
            insertion = node->selection_start < node->selection_end ? node->selection_start : node->selection_end;
        if (node->caret_visible || node->preedit[0] != '\0')
            kui_text_node_caret(app, node, insertion, &cx, &cy, &ch);
        if (node->caret_visible && node->preedit[0] == '\0' && caret_blink_on(app, node)) {
            KuiQuad *caret = next_quad(app, text_clip);
            if (caret != NULL) {
                caret->x = (float)cx;
                caret->y = (float)cy;
                caret->w = 1.5f;
                caret->h = (float)ch;
                set_color(caret->color, node->style.text_color, opacity);
            }
        }
        if (node->preedit[0] != '\0') {
            int ranges = kui_text_node_preedit_geometry(app, node, &cx, &cy, &ch);
            if (node->caret_visible) {
                KuiQuad *caret = next_quad(app, text_clip);
                if (caret != NULL) {
                    caret->x = (float)cx;
                    caret->y = (float)cy;
                    caret->w = 1.5f;
                    caret->h = (float)ch;
                    set_color(caret->color, node->style.text_color, opacity);
                }
            }
            for (int r = 0; r < ranges; r++) {
                KuiQuad *underline = next_quad(app, text_clip);
                if (underline != NULL) {
                    underline->x = app->range_rects[r][0];
                    underline->y = app->range_rects[r][1] + app->range_rects[r][3] - 1.0f;
                    underline->w = app->range_rects[r][2];
                    underline->h = 1.0f;
                    set_color(underline->color, 0x7C9CFFFFu, opacity);
                }
            }
        }
        /* Text inside a box scaled up past its layout size rasterises at the size it is shown at,
         * as the browser re-rasterises a scaled layer; stretching a 1x atlas glyph 2x blurs it. The
         * boost rounds up to quarter steps, so an animating scale makes a handful of glyph sizes
         * rather than one per frame, and stops at 3x. */
        double shown = kui_transform_scale_at(node->transform, node->x + node->w * 0.5, node->y + node->h * 0.5);
        app->text_raster_boost = !kui_transform_is_identity(node->transform) && shown > 1.05
                                     ? fmin(3.0, ceil(shown * 4.0 - 1e-6) / 4.0) : 1.0;
        uint32_t text_color = node->style.text_color;
        uint32_t hovered_text = 0;
        if (state_text_color(app, node, &hovered_text)) text_color = hovered_text;
        text_color = step_text_color(app, node, text_color);
        uint32_t rgba = (text_color & 0xFFFFFF00u) |
                        (uint32_t)llround((text_color & 0xFF) * opacity);
        rgba = light_color(rgba);
        if (node->kind == KUI_INPUT && node->placeholder && node->text[0] == '\0' && node->preedit[0] == '\0') {
            uint32_t placeholder_color = node->style.placeholder_color != 0
                                             ? node->style.placeholder_color
                                             : (node->style.text_color & 0xFFFFFF00u) |
                                               (uint32_t)((node->style.text_color & 0xFFu) * 3 / 5);
            /* `input:focus::placeholder` is a colour the field itself carries; alpha 0 hides the
             * hint without the renderer mistaking it for an unnamed placeholder colour. */
            if (app->focused == (int)(node - app->nodes) && style->has_focus_placeholder_color)
                placeholder_color = style->focus_placeholder_color;
            int saved_face = app->text_face;
            app->text_face = kui_family_face_for(app, style->font_family, style->italic);
            double pad_left = kui_input_inset(node, 0);
            double label_width = 0.0, label_height = 0.0;
            const char *hint = node->hint[0] != '\0' ? node->hint : node->label;
            kui_text_label_measure(app, node, hint, &label_width, &label_height);
            /* A hint that fits stands where the text will. */
            double spare = fmax(0.0, node->w - pad_left - kui_input_inset(node, 2) - label_width);
            double aside = style->text_align == 2 ? spare : style->text_align == 1 ? spare * 0.5 : 0.0;
            add_text(app, hint, node->style.font_size, node->x + pad_left + aside,
                     node->multiline ? node->y + kui_field_top(node, label_height)
                                     : node->y + fmax((node->h - label_height) * 0.5, 0.0),
                     0, placeholder_color, opacity, text_clip);
            app->text_face = saved_face;
        }
        /* The second shadow paints first, behind the first, as a CSS `text-shadow: a, b` list does. */
        if (!lent && (style->text_shadow2_color & 0xFFu) != 0) {
            uint32_t shadow_rgba = (style->text_shadow2_color & 0xFFFFFF00u) |
                                   (uint32_t)llround((style->text_shadow2_color & 0xFF) * opacity);
            int shadow_start = app->quad_count;
            app->text_blur_q = (int)lround(fmax(0.0, style->text_shadow2_blur) * 4.0);
            int shadow_count = emit_node_text(app, node, shadow_rgba);
            app->text_blur_q = 0;
            for (int i = 0; i < shadow_count; i++) {
                KuiQuad *shadow = &app->quads[shadow_start + i];
                shadow->x += style->text_shadow2_x;
                shadow->y += style->text_shadow2_y;
                if (shadow->points[2] > 0.5f) {
                    shadow->points[2] = 0.0f;
                    shadow->color[0] = (float)((shadow_rgba >> 24) & 0xFF) / 255.0f;
                    shadow->color[1] = (float)((shadow_rgba >> 16) & 0xFF) / 255.0f;
                    shadow->color[2] = (float)((shadow_rgba >> 8) & 0xFF) / 255.0f;
                }
                memcpy(shadow->clip, text_clip, sizeof(text_clip));
            }
            app->quad_count += shadow_count;
        }
        if (!lent && (style->text_shadow_color & 0xFFu) != 0) {
            uint32_t shadow_rgba = (style->text_shadow_color & 0xFFFFFF00u) |
                                   (uint32_t)llround((style->text_shadow_color & 0xFF) * opacity);
            int shadow_start = app->quad_count;
            /* A blurred shadow draws pre-blurred glyph masks, cached in the atlas like any glyph. */
            app->text_blur_q = (int)lround(fmax(0.0, style->text_shadow_blur) * 4.0);
            int shadow_count = emit_node_text(app, node, shadow_rgba);
            app->text_blur_q = 0;
            for (int i = 0; i < shadow_count; i++) {
                KuiQuad *shadow = &app->quads[shadow_start + i];
                shadow->x += style->text_shadow_x;
                shadow->y += style->text_shadow_y;
                if (shadow->points[2] > 0.5f) {
                    shadow->points[2] = 0.0f;
                    shadow->color[0] = (float)((shadow_rgba >> 24) & 0xFF) / 255.0f;
                    shadow->color[1] = (float)((shadow_rgba >> 16) & 0xFF) / 255.0f;
                    shadow->color[2] = (float)((shadow_rgba >> 8) & 0xFF) / 255.0f;
                }
                memcpy(shadow->clip, text_clip, sizeof(text_clip));
            }
            app->quad_count += shadow_count;
        }
        if (node->kind == KUI_INPUT && node->multiline && style->gutter_width > 0.0) {
            KuiQuad *gutter = next_quad(app, text_clip);
            if (gutter != NULL) {
                gutter->x = (float)node->x;
                gutter->y = (float)node->y;
                gutter->w = (float)style->gutter_width;
                gutter->h = (float)node->h;
                set_color(gutter->color, style->gutter_fill, opacity);
            }
        }
        {
            int start = app->quad_count;
            int count = lent ? 0 : emit_node_text(app, node, rgba);
            for (int i = 0; i < count; i++) {
                KuiQuad *quad = &app->quads[start + i];
                memcpy(quad->clip, text_clip, sizeof(text_clip));
                quad->mask[5] = app->quad_grayscale;
                /* An emoji keeps its own picture: its colours end at its edge, so there are none to line it with. */
                if (style->text_stroke_width > 0 && quad->kind == 6 && quad->points[2] < 0.5f && quad->w > 0 && quad->h > 0) {
                    /* The stroke straddles the outline, so half of it lies outside the glyph's
                     * box: grow the quad by that half and keep the glyph's own cell for the shader. The cell
                     * ends at the middle of the clear pixels around the glyph, where its ink has faded out. */
                    float half = style->text_stroke_width * 0.5f;
                    float du = (quad->u1 - quad->u0) / quad->w, dv = (quad->v1 - quad->v0) / quad->h;
                    quad->points[4] = half * du;
                    quad->points[5] = half * dv;
                    float rim_u = 0.5f / (float)app->atlas_width, rim_v = 0.5f / (float)app->atlas_height;
                    quad->points[6] = quad->u0 - rim_u;
                    quad->points[7] = quad->v0 - rim_v;
                    quad->mask[6] = quad->u1 + rim_u;
                    quad->mask[7] = quad->v1 + rim_v;
                    quad->x -= half;
                    quad->y -= half;
                    quad->w += 2.0f * half;
                    quad->h += 2.0f * half;
                    quad->u0 -= half * du;
                    quad->u1 += half * du;
                    quad->v0 -= half * dv;
                    quad->v1 += half * dv;
                }
                /* Span boxes are not glyphs, so they take the node's opacity in their own alpha. */
                if (quad->kind != 6 && opacity < 1.0) {
                    quad->color[3] *= (float)opacity;
                    quad->color2[3] *= (float)opacity;
                }
            }
            if (node->paint && style->vertical_lr)
                kui_paint_vertical_glyphs(kui_paint_find(app, node->paint), app->quads + start, count, node->y, node->h);
            else if (node->paint && !(style->has_hover_text_color && kui_hover_target(app, index)))
                kui_paint_glyphs(kui_paint_find(app, node->paint), app->quads + start, count, node->x + style->text_paint_x);
            app->quad_count += count;
        }
        app->text_windowed = app->text_hidden = false;
        app->text_raster_boost = 1.0;
        if (style->text_decoration != 0 && node->text[0] != '\0') {
            double tw = 0.0, th = 0.0;
            kui_text_label_measure(app, node, node->text, &tw, &th);
            double pad_left = style->explicit_left || style->padding[0] > 0.0 ? style->padding[0] : 0.0;
            double pad_right = style->explicit_right || style->padding[2] > 0.0 ? style->padding[2] : 0.0;
            double line_w = fmin(tw, fmax(node->w - pad_left - pad_right, 0.0));
            double thickness = style->decoration_thickness > 0.0
                                   ? style->decoration_thickness
                                   : fmax(node->style.font_size / 14.0, 1.0);
            double offset = style->decoration_offset;
            uint32_t decor_rgba = style->decoration_color != 0 ? style->decoration_color : rgba;
            if ((style->text_decoration & 1) != 0)
                add_decoration_line(app, node->x + pad_left, node->y + node->style.font_size * 0.92 + offset,
                                    line_w, thickness, decor_rgba, opacity, style->decoration_style, text_clip);
            if ((style->text_decoration & 2) != 0)
                add_decoration_line(app, node->x + pad_left, node->y + node->style.font_size * 0.55 + offset,
                                    line_w, thickness, decor_rgba, opacity, style->decoration_style, text_clip);
            if ((style->text_decoration & 4) != 0)
                add_decoration_line(app, node->x + pad_left, node->y + fmax(node->style.font_size * 0.10, 1.0) + offset,
                                    line_w, thickness, decor_rgba, opacity, style->decoration_style, text_clip);
        }
    } else if (node->kind == KUI_BUTTON && node->text[0] != '\0') {
        int saved_face = app->text_face;
        app->text_face = kui_family_face_for(app, style->font_family, style->italic);
        double tw = 0.0;
        double th = 0.0;
        kui_text_label_measure(app, node, node->text, &tw, &th);
        double tx = node->x + (node->w - tw) * 0.5;
        double ty = node->y + (node->h - th) * 0.5;
        uint32_t button_color = node->style.text_color;
        uint32_t hovered_text = 0;
        if (state_text_color(app, node, &hovered_text)) button_color = hovered_text;
        add_text(app, node->text, node->style.font_size, tx, ty, 0.0, button_color,
                 opacity, clip);
        app->text_face = saved_face;
    }
    app->text_line_height = saved_line_height;
    app->text_letter_spacing = saved_letter_spacing;
    app->text_word_spacing = saved_word_spacing;
    app->text_indent = saved_text_indent;
    app->text_font_weight = saved_weight;
    app->text_italic = saved_italic;
    if (node->kind == KUI_PATH) {
        int line = node->path_first;
        for (int i = 0; i < node->path_count && line >= 0 && line < app->path_count; i++) {
            const KuiPathLine *segment = &app->path_lines[line];
            KuiQuad *quad = next_quad(app, clip);
            if (quad == NULL) break;
            quad->x = (float)node->x; quad->y = (float)node->y;
            quad->w = (float)node->w; quad->h = (float)node->h;
            set_color(quad->color, node->style.fill, opacity);
            quad->kind = 7;
            memcpy(quad->points, segment->points, sizeof(float) * 4);
            quad->softness = segment->points[4];
            line = segment->next;
        }
    } else if (node->kind == KUI_VECTOR || node->kind == KUI_TRIANGLE) {
        KuiQuad *quad = next_quad(app, clip);
        if (quad != NULL) {
            quad->x = (float)node->x;
            quad->y = (float)node->y;
            quad->w = (float)node->w;
            quad->h = (float)node->h;
            set_color(quad->color, node->style.fill, opacity);
            quad->kind = node->kind == KUI_VECTOR ? 7 : 8;
            double layout_x = kui_mirror_layout_x(node) + node->ancestor_scroll_x;
            double layout_y = node->y + node->ancestor_scroll_y;
            int vertices = node->kind == KUI_VECTOR ? 2 : 3;
            for (int v = 0; v < vertices; v++) {
                quad->points[v * 2] = (float)(node->vector_points[v * 2] - layout_x);
                quad->points[v * 2 + 1] = (float)(node->vector_points[v * 2 + 1] - layout_y);
            }
            if (node->kind == KUI_VECTOR) quad->softness = (float)node->vector_points[4];
        }
    }
    if (node->kind == KUI_PATH && node->shape_count > 0 && node->shape_family > 0) {
        uint32_t inks[2] = {style->fill, style->border_color};
        for (int i = 0; i < 2; i++) {
            if (preblend) inks[i] = preblend_color(inks[i], own_backdrop, group_factor);
            inks[i] = (inks[i] & 0xFFFFFF00u) | (uint32_t)lround(fmin((inks[i] & 0xFF) * opacity, 255.0));
        }
        kui_math_draw(app, node, clip, inks[0], inks[1]);
    }
    transform_quads(app, first_quad, node->transform);
    if (node->kind == KUI_PATH && node->shape_count > 0 && node->shape_family == 0) {
        float fill[4], stroke[4];
        uint32_t line = style->border_color;
        if (state_border_color(app, node, &line)) line = preblend ? preblend_color(line, own_backdrop, group_factor) : line;
        set_color(fill, style->fill, opacity);
        set_color(stroke, line, opacity);
        kui_shape_draw(app, node, clip, fill, stroke);
    }
    style->fill = saved_fill;
    style->hover_fill = saved_hover_fill;
    style->active_fill = saved_active_fill;
    style->text_color = saved_text;
    style->border_color = saved_border;
    style->gradient_a = saved_gradient_a;
    style->gradient_b = saved_gradient_b;
    style->gradient_c = saved_gradient_c;
    style->gradient_d = saved_gradient_d;
    style->focus_fill = saved_focus_fill;
    style->focus_border_color = saved_focus_border;
    style->focus_visible_fill = saved_focus_visible_fill;
    style->focus_visible_border_color = saved_focus_visible_border;
    for (int side = 0; side < 4; side++) style->border_side_color[side] = saved_border_colors[side];
    /* Children are composited over the fill this node shows in its current state, which the
       group factor has already preblended. Children blend with that fill, except children
       that are opaque inside a translucent group: they blend with the group's backdrop. */
    uint32_t shown_fill = style->fill;
    for (int hovered = app->hovered; hovered >= 0 && hovered < app->node_count; hovered = app->nodes[hovered].parent) {
        if (hovered == index) {
            if (style->hover_fill != 0) shown_fill = style->hover_fill;
            break;
        }
    }
    if (style->active_fill != 0 && kui_active_target(app, index))
        shown_fill = style->active_fill;
    if (app->focused == index) {
        if (style->focus_visible_fill != 0 && kui_focus_visible(app, index)) shown_fill = style->focus_visible_fill;
        else if (style->focus_fill != 0) shown_fill = style->focus_fill;
    }
    /* A translucent fill shows the backdrop through it: children blend with the two composited,
       not with the fill's own colour (checkboxes-5's 10% green fill under its glow). */
    uint32_t child_below = (shown_fill & 0xFFu) == 0 ? parent_backdrop
        : (mix_color(parent_backdrop, shown_fill, (double)(shown_fill & 0xFFu) / 255.0) & 0xFFFFFF00u) | 0xFFu;
    uint32_t child_outer = node_opacity < 0.9999 ? parent_backdrop : parent_outer;
    int tilt = -1, slice_count = 0;
    KuiQuad *slices = NULL;
    if (spatial && paint_order && paint_count - behind > 1) {
        for (int j = behind; j < paint_count; j++) {
            const KuiStyle *child = &app->nodes[paint_order[j]].style;
            if (child->rotate_y_now != 0) { tilt = -1; break; }
            if (child->rotate_x == 0) continue;
            if (tilt >= 0 || child->translate_z || child->rotate || child->scale_y != 1 ||
                child->visual_scale != 1 || fabs(sin(child->rotate_x)) < 1e-6) { tilt = -1; break; }
            tilt = paint_order[j];
        }
        if (tilt >= 0) {
            int start = app->quad_count;
            collect_node(app, tilt, clip, parent_opacity * node_opacity, child_below, child_outer,
                         child_path_clip, child_path_chain);
            slice_count = app->quad_count - start;
            if (slice_count > 0) {
                slices = malloc((size_t)slice_count * sizeof(*slices));
                if (slices) memcpy(slices, app->quads + start, (size_t)slice_count * sizeof(*slices));
                app->quad_count = start;
            }
            if (!slices) tilt = -1;
        }
    }
    double previous_z = -INFINITY;
    int next_child = node->first_child;
    for (int pass = behind; pass < paint_count; pass++) {
        int child = paint_order ? paint_order[pass] : next_child;
        next_child = app->nodes[child].next_sibling;
        if (child == tilt) continue;
        if (slices) {
            double z = app->nodes[child].style.translate_z;
            paint_depth_slice(app, &app->nodes[tilt], slices, slice_count, previous_z, z);
            previous_z = z;
        }
        collect_node(app, child, clip, parent_opacity * node_opacity, child_below, child_outer,
                     child_path_clip, child_path_chain);
    }
    if (slices) {
        paint_depth_slice(app, &app->nodes[tilt], slices, slice_count, previous_z, INFINITY);
        free(slices);
    }
    if (paint_order != small) free(paint_order);
    /* A quiet scrollbar paints over the content it scrolls. */
    if (node->style.scrollbar == KUI_SCROLLBAR_QUIET) {
        add_quiet_scrollbar(app, node, index, clip, parent_opacity * node_opacity);
    }
    app->active_clip_chain = saved_clip_chain;
    /* The ring shows for :focus-visible only, so a pointer press leaves no ring on a button. Fields of iOS have none
     * either, except for somebody who moves with the keys of a keyboard. */
#if defined(SDL_PLATFORM_IOS)
    const bool rings = app->focus_keyboard;
#else
    const bool rings = true;
#endif
    if (rings && app->focused >= 0 && !app->nodes[app->focused].no_focus_ring && kui_focus_visible(app, app->focused)) {
        const KuiNodeRec *focused = &app->nodes[app->focused];
        first_quad = app->quad_count;
        if (focused == node) {
            add_focus_ring(app, node->x, node->y, node->w, node->h, node->style.radius, opacity, parent_clip);
        } else if (kui_is_link(focused) && focused->parent == index) {
            /* A link that wraps gets a ring on each of its lines. */
            static const double round[4] = {2.0, 2.0, 2.0, 2.0};
            int lines = kui_text_node_ranges(app, node, focused->link_start, focused->link_end);
            for (int i = 0; i < lines; i++) {
                const float *line = app->range_rects[i];
                if (line[2] > 0.0f) add_focus_ring(app, line[0], line[1], line[2], line[3], round, opacity, parent_clip);
            }
        }
        transform_quads(app, first_quad, node->transform);
    }
    for (int span = 0; span < filter_spans + (int)isolate; span++) add_filter_end(app, parent_clip);
}

static bool covers_window(const KuiAppRec *app, const KuiNodeRec *node) {
    return node->used && !node->hidden && node->x <= 0.5 && node->y <= 0.5 &&
           node->x + node->w >= app->width - 0.5 && node->y + node->h >= app->height - 0.5;
}

/* The colour under a phone's bars: what the scene fills, or the page that lies over all of it. */
static uint32_t visible_page_fill(const KuiAppRec *app) {
    const KuiNodeRec *root = &app->nodes[app->root];
    uint32_t fill = root->style.fill;
    for (int i = root->first_child; i >= 0; i = app->nodes[i].next_sibling) {
        const KuiNodeRec *layer = &app->nodes[i];
        if (layer->style.position != 4 || !covers_window(app, layer)) continue;
        if ((layer->style.fill & 0xFFu) == 0xFFu) fill = layer->style.fill;
        for (int j = layer->first_child; j >= 0; j = app->nodes[j].next_sibling)
            if (covers_window(app, &app->nodes[j]) && (app->nodes[j].style.fill & 0xFFu) == 0xFFu) fill = app->nodes[j].style.fill;
    }
    return fill;
}

static int collect_once(KuiAppRec *app) {
    g_collect_trace = getenv("KUI_COLLECT_TRACE") != NULL;
    app->quad_count = 0;
    app->clip_chain_count = 0;
    app->active_clip_chain = 0;
    if (app->clip_chain_capacity == 0) {
        app->clip_chains = calloc(64, sizeof(KuiClipChain));
        app->clip_chain_capacity = app->clip_chains != NULL ? 64 : 0;
    }
    if (app->clip_chain_capacity > 0) {
        memset(&app->clip_chains[0], 0, sizeof(KuiClipChain));
        app->clip_chain_count = 1;
    }
    if (app->root >= 0) {
        float clip[4] = {0.0f, 0.0f, (float)app->width, (float)app->height};
        if (app->pdf != NULL) {
            /* A shadow may reach into the margins at the sides, and the page cuts the rest. */
            clip[0] = -10000.0f;
            clip[2] = 10000.0f;
            clip[1] = (float)app->sheet_top;
            clip[3] = (float)app->sheet_bottom;
        }
        uint32_t root_backdrop = 0x0B0F14FFu;
        if (app->root >= 0 && app->root < app->node_count) {
            uint32_t fill = app->nodes[app->root].style.fill;
            if ((fill & 0xFFu) != 0) root_backdrop = fill;
            uint32_t page = visible_page_fill(app);
            if ((page & 0xFFu) == 0xFFu && page != app->page_color) {
                app->page_color = page;
                if (app->bar_color == 0) kui_platform_apply_chrome(app);
            }
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
            // Paint behind safe content in the same frame, so the status bar and gesture areas
            // show the app's colour. UIKit overlays can obscure controls when the window changes
            // size or opts out of insets.
            uint32_t backdrop = app->bar_color ? app->bar_color : fill;
            if (!app->headless && (backdrop & 0xFFu) == 255 &&
                (app->inset_top || app->inset_bottom || app->inset_left || app->inset_right))
                add_device_rect(app, clip, 1, 0, 0, app->width, app->height, 0, backdrop, 1);
#endif
        }
        app->caret_blink_drawn = false;
        collect_node(app, app->root, clip, 1.0, root_backdrop, root_backdrop, NULL, 0);
        /* Re-focusing the same unedited field starts with a visible caret. */
        if (!app->caret_blink_drawn) app->caret_blink_node = -1;
        if (app->edit_handles && app->pdf == NULL) kui_edit_draw(app);
    }
    const char *text_only = getenv("KUI_TEXT_ONLY");
    if (text_only != NULL && atoi(text_only) != 0) {
        int keep = 0;
        for (int i = 0; i < app->quad_count; i++) {
            if (app->quads[i].kind == 6) app->quads[keep++] = app->quads[i];
        }
        app->quad_count = keep;
    }
    return app->quad_count;
}

int kui_render_collect(KuiAppRec *app) {
    // Growing the atlas invalidates every UV. Recollect before presenting:
    // an idle screen may never receive a second frame to fill missing glyphs.
    kui_text_frame_begin(app);
    kui_mirror_draw(app, true);
    app->text_moving = false;
    int count = collect_once(app);
    while (app->atlas_grow) {
        if (!kui_text_frame_begin(app)) break;
        count = collect_once(app);
    }
    kui_mirror_draw(app, false);
    return count;
}

bool kui_software_target(KuiAppRec *app) {
    int width = (int)(app->width * app->render_scale);
    int height = (int)(app->height * app->render_scale);
    if (app->soft_target != NULL && app->soft_target->w == width && app->soft_target->h == height)
        return true;
    SDL_Surface *target = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (target == NULL) return false;
    SDL_Renderer *renderer = SDL_CreateSoftwareRenderer(target);
    if (renderer == NULL) {
        SDL_DestroySurface(target);
        return false;
    }
    if (app->soft_frame != NULL) SDL_DestroyTexture(app->soft_frame);
    if (app->renderer != NULL) {
        kui_slide_forget(app);
        SDL_DestroyRenderer(app->renderer);
    }
    if (app->soft_target != NULL) SDL_DestroySurface(app->soft_target);
    app->renderer = renderer;
    app->soft_target = target;
    app->soft_frame = NULL;
    return true;
}

/* The software path: every quad is rasterized on the CPU into one frame (raster.c), which the
 * SDL renderer then draws as a single texture. */
/* The two pages of a swipe back, as the GPU draws them. */
static void software_slide(KuiAppRec *app, float width, float height) {
    KuiSlidePlace place = kui_slide_place(app);
    KuiSlide *slide = &app->slide;
    float scale = app->width > 0 ? width / (float)app->width : 1.0f;
    float upper = (float)place.upper * scale, lower = (float)place.lower * scale;
    SDL_Texture *below = place.leaves ? app->soft_frame : slide->depth > 0 ? slide->below[slide->depth - 1].soft : NULL;
    SDL_Texture *above = place.leaves ? slide->leaving.soft : app->soft_frame;
    SDL_SetRenderDrawColor(app->renderer, 15, 18, 26, 255);
    SDL_RenderClear(app->renderer);
    /* What is above a sheet with pages stays. */
    SDL_Rect sheet = {0, (int)(slide->top * scale), (int)width, (int)(height - slide->top * scale)};
    if (slide->top > 0.0) {
        SDL_RenderTexture(app->renderer, app->soft_frame, NULL, NULL);
        SDL_SetRenderClipRect(app->renderer, &sheet);
    }
    if (below != NULL) SDL_RenderTexture(app->renderer, below, NULL, &(SDL_FRect){lower, 0.0f, width, height});
    SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColorFloat(app->renderer, 0.0f, 0.0f, 0.0f, KUI_SLIDE_SHADE * (float)place.left);
    SDL_RenderFillRect(app->renderer, NULL);
    for (int i = 0; i < (int)KUI_SLIDE_BLUR; i++) {
        float part = 1.0f - ((float)i + 0.5f) / KUI_SLIDE_BLUR;
        float x = upper >= 0.0f ? upper - (float)(i + 1) * scale : upper + width + (float)i * scale;
        SDL_SetRenderDrawColorFloat(app->renderer, 0.0f, 0.0f, 0.0f, 0.5f * KUI_SLIDE_SHADOW * part * part * (float)place.left);
        SDL_RenderFillRect(app->renderer, &(SDL_FRect){x, 0.0f, scale, height});
    }
    SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_NONE);
    if (above != NULL) SDL_RenderTexture(app->renderer, above, NULL, &(SDL_FRect){upper, 0.0f, width, height});
    SDL_SetRenderClipRect(app->renderer, NULL);
}

static void software_render(KuiAppRec *app, const KuiQuad *quads, int count) {
    int width = 0, height = 0;
    SDL_SetRenderLogicalPresentation(app->renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    if (!SDL_GetRenderOutputSize(app->renderer, &width, &height) || width <= 0 || height <= 0) return;
    size_t size = (size_t)width * (size_t)height * 4;
    if (app->soft_pixels_size != size) {
        unsigned char *pixels = realloc(app->soft_pixels, size);
        if (pixels == NULL) return;
        app->soft_pixels = pixels;
        app->soft_pixels_size = size;
    }
    float tex_w = 0.0f, tex_h = 0.0f;
    if (app->soft_frame != NULL && (!SDL_GetTextureSize(app->soft_frame, &tex_w, &tex_h) ||
                                    (int)tex_w != width || (int)tex_h != height)) {
        SDL_DestroyTexture(app->soft_frame);
        app->soft_frame = NULL;
    }
    if (app->soft_frame == NULL) {
        app->soft_frame = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                            width, height);
        if (app->soft_frame == NULL) return;
        SDL_SetTextureBlendMode(app->soft_frame, SDL_BLENDMODE_NONE);
    }
    for (size_t i = 0; i < size; i += 4) {
        app->soft_pixels[i] = 15;
        app->soft_pixels[i + 1] = 18;
        app->soft_pixels[i + 2] = 26;
        app->soft_pixels[i + 3] = 255;
    }
    kui_raster_quads(app, app->soft_pixels, width, height, quads, count);
    SDL_UpdateTexture(app->soft_frame, NULL, app->soft_pixels, width * 4);
    SDL_SetRenderClipRect(app->renderer, NULL);
    if (app->slide.phase == KUI_SLIDE_NONE) SDL_RenderTexture(app->renderer, app->soft_frame, NULL, NULL);
    else software_slide(app, (float)width, (float)height);
    if (SDL_RenderPresent(app->renderer)) app->shown_frame = app->drawing_frame;
}

/* Everything the drawing below reads: the quads, their clips, the size of the target and the pixels
 * of the textures. A timer or a state change that alters nothing visible repeats the last signature. */
static uint64_t frame_signature(KuiAppRec *app, int count) {
    int pixels_w = 0, pixels_h = 0;
    if (app->window != NULL && !app->headless) SDL_GetWindowSizeInPixels(app->window, &pixels_w, &pixels_h);
    double shape[] = {app->width, app->height, app->render_scale, pixels_w, pixels_h, app->texture_epoch, count};
    _Static_assert(sizeof(KuiQuad) % 8 == 0 && sizeof(KuiClipChain) % 8 == 0, "kui_hash_words reads whole words");
    uint64_t hash = kui_hash_words(1469598103934665603ull, shape, sizeof(shape));
    hash = kui_hash_words(hash, app->clip_chains, (size_t)app->clip_chain_count * sizeof(KuiClipChain));
    hash = kui_hash_words(hash, app->quads, (size_t)count * sizeof(KuiQuad));
    return hash != 0 ? hash : 1;
}

void kui_render(KuiAppRec *app) {
    /* A sheet has no pixels: pdf.c asks for its quads page by page. */
    if (app == NULL || app->pdf != NULL) {
        return;
    }
    /* iOS refuses the GPU to an app that is behind another one, and Android has taken its window away. */
    if (kui_player_away() || kui_app_behind()) {
        app->shown_frame = 0;
        return;
    }
    g_light_theme = app->light_theme && app->light_adapt;
    /* After sustained low use, replace the previous frame's scratch space
     * before collection. No quad needs to be copied into the new buffer. */
    if (app->quad_capacity > 1024 && app->quad_count <= app->quad_capacity / 4) {
        if (++app->sparse_quad_frames >= 8) {
            int capacity = 1024;
            while (capacity < app->quad_count * 2) capacity *= 2;
            KuiQuad *smaller = malloc((size_t)capacity * sizeof(*smaller));
            if (smaller) {
                free(app->quads);
                app->quads = smaller;
                app->quad_capacity = capacity;
            }
            app->sparse_quad_frames = 0;
        }
    } else {
        app->sparse_quad_frames = 0;
    }
    int count = kui_render_collect(app);
    app->frame_kept = false;
#if !defined(SDL_PLATFORM_IOS)
    /* The window still holds the pixels of its last frame, so an identical one needs no GPU work and
     * no new drawable. UIKit presents a drawable in step with the native views, so it always draws.
     * KUI_REDRAW and KUI_FRAME_METRICS draw every frame, to compare and to measure. */
    static int redraw = -1;
    if (redraw < 0) redraw = getenv("KUI_REDRAW") != NULL || getenv("KUI_FRAME_METRICS") != NULL;
    app->drawing_frame = frame_signature(app, count);
    app->frame_kept = !redraw && app->drawing_frame == app->shown_frame && app->atlas_staged_count == 0 &&
                      app->slide.phase == KUI_SLIDE_NONE;
    if (app->frame_kept) {
        kui_gpu_keep_frame(app);
        return;
    }
#endif
    app->shown_frame = 0;
    if (app->software) {
        if (app->headless && !kui_software_target(app)) return;
        software_render(app, app->quads, count);
        return;
    }
    if (app->gpu == NULL) {
        return;
    }
    SDL_GPUCommandBuffer *command = NULL;
    if (!kui_gpu_begin(app, &command)) {
        return;
    }
    kui_gpu_draw(app, command, app->quads, count);
}
