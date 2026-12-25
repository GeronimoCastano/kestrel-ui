/* Shapes from SVG path data, drawn without a texture so their points can change every frame.
 *
 * The outline is flattened in device pixels and cut into vertical slabs between its corners. In a slab
 * every edge is one straight line, so a filled span is a quad with a sloping top and bottom that the
 * renderers cover analytically (kind 7 with a slab flag). Slabs start and end on whole pixel columns. A
 * column that holds a corner is summed here into its own quads, since two quads that each cover part of
 * a pixel would not add up under source-over. */
#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FLATTEN_TOLERANCE 0.04
#define MAX_PIECES 24
#define MAX_EDGES (1 << 18)

typedef struct { double x, y; } Point;
typedef struct { double x0, y0, x1, y1; int dir; } Edge;
typedef struct { double top0, top1, bottom0, bottom1; } Span;
/* The spans of one part of a pixel column. */
typedef struct { double x0, x1; int first, count; } Piece;

typedef struct {
    KuiAppRec *app;
    const float *clip;
    const float *color;
    double scale;
    double left, top, right, bottom; /* the visible area in device pixels */
    KuiTransform transform;
    Edge *edges;
    int edge_count, edge_capacity;
    Point *line, *side, *cut;
    int line_count, line_capacity, side_count, side_capacity, cut_capacity;
    Span *spans;
    int span_count, span_capacity;
    Piece pieces[MAX_PIECES];
    int piece_count;
    double column;
    bool failed;
} Shape;

static bool room(Shape *s, void **table, int *capacity, int need, size_t size) {
    if (need <= *capacity) return true;
    int next = *capacity > 0 ? *capacity : 64;
    while (next < need) next *= 2;
    void *grown = need <= MAX_EDGES ? realloc(*table, (size_t)next * size) : NULL;
    if (grown == NULL) {
        s->failed = true;
        return false;
    }
    *table = grown;
    *capacity = next;
    return true;
}

static void add_point(Shape *s, double x, double y) {
    if (s->line_count > 0 && hypot(x - s->line[s->line_count - 1].x, y - s->line[s->line_count - 1].y) < 1e-6) return;
    if (room(s, (void **)&s->line, &s->line_capacity, s->line_count + 1, sizeof(Point)))
        s->line[s->line_count++] = (Point){x, y};
}

static void add_side(Shape *s, double x, double y) {
    if (room(s, (void **)&s->side, &s->side_capacity, s->side_count + 1, sizeof(Point)))
        s->side[s->side_count++] = (Point){x, y};
}

static void add_edge(Shape *s, Point a, Point b) {
    if (!isfinite(a.x) || !isfinite(a.y) || !isfinite(b.x) || !isfinite(b.y) || a.x == b.x) return;
    Edge e = a.x < b.x ? (Edge){a.x, a.y, b.x, b.y, 1} : (Edge){b.x, b.y, a.x, a.y, -1};
    if (e.x1 <= s->left || e.x0 >= s->right) return;
    if (room(s, (void **)&s->edges, &s->edge_capacity, s->edge_count + 1, sizeof(Edge))) s->edges[s->edge_count++] = e;
}

/* Projects a closed loop of the node's own points to the screen. The part behind the viewer is cut off
 * before the divide. */
static void add_loop(Shape *s, const Point *points, int count) {
    if (count < 2 || !room(s, (void **)&s->cut, &s->cut_capacity, count * 2, sizeof(Point))) return;
    KuiTransform t = s->transform;
    const double near = 1e-3;
    int kept = 0;
    for (int i = 0; i < count; i++) {
        Point a = points[i], b = points[(i + 1) % count];
        double wa = kui_transform_w(t, a.x, a.y) - near, wb = kui_transform_w(t, b.x, b.y) - near;
        if (wa >= 0) s->cut[kept++] = a;
        if ((wa >= 0) != (wb >= 0)) {
            double u = wa / (wa - wb);
            s->cut[kept++] = (Point){a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u};
        }
    }
    for (int i = 0; i < kept; i++) {
        kui_transform_point(t, &s->cut[i].x, &s->cut[i].y);
        s->cut[i].x *= s->scale;
        s->cut[i].y *= s->scale;
        /* Corners this near a pixel edge belong to it. */
        if (fabs(s->cut[i].x - round(s->cut[i].x)) < 1e-3) s->cut[i].x = round(s->cut[i].x);
    }
    for (int i = 0; i < kept; i++) add_edge(s, s->cut[i], s->cut[(i + 1) % kept]);
}

static int arc_steps(double radius, double angle, double scale) {
    double r = fmax(radius * scale, 0.25);
    int steps = (int)ceil(fabs(angle) / (2.0 * acos(fmax(1.0 - FLATTEN_TOLERANCE * 2.0 / r, 0.0))));
    return steps < 1 ? 1 : steps > 64 ? 64 : steps;
}

static void add_arc(Shape *s, Point center, double radius, double from, double turn, double scale) {
    int steps = arc_steps(radius, turn, scale);
    for (int i = 0; i <= steps; i++) {
        double a = from + turn * i / steps;
        add_side(s, center.x + cos(a) * radius, center.y + sin(a) * radius);
    }
}

/* The outline `radius` to one side of the line, walking it in one direction. Outer corners are round. */
static void add_offset(Shape *s, bool closed, bool backward, double radius, double scale) {
    int n = s->line_count;
    for (int k = 0; k < n; k++) {
        int i = backward ? n - 1 - k : k, step = backward ? -1 : 1;
        bool first = !closed && k == 0, last = !closed && k == n - 1;
        Point p = s->line[i], before = s->line[(i - step + n) % n], after = s->line[(i + step + n) % n];
        double a = first ? 0 : atan2(p.y - before.y, p.x - before.x), b = last ? a : atan2(after.y - p.y, after.x - p.x);
        if (first) a = b;
        double turn = remainder(b - a, 2.0 * SDL_PI_D), normal = a - SDL_PI_D * 0.5;
        if (first || last) {
            add_side(s, p.x + cos(normal) * radius, p.y + sin(normal) * radius);
        } else if (fabs(turn) < 0.25) {
            double mid = normal + turn * 0.5, reach = radius / cos(turn * 0.5);
            add_side(s, p.x + cos(mid) * reach, p.y + sin(mid) * reach);
        } else if (turn > 0) {
            add_arc(s, p, radius, normal, turn, scale);
        } else {
            /* The inside of a corner goes by the corner itself, so short pieces never leave a gap. */
            add_side(s, p.x + cos(normal) * radius, p.y + sin(normal) * radius);
            add_side(s, p.x, p.y);
            add_side(s, p.x + cos(normal + turn) * radius, p.y + sin(normal + turn) * radius);
        }
        if (last) add_arc(s, p, radius, normal, SDL_PI_D, scale);
    }
}

static void add_stroke(Shape *s, bool closed, double radius, double scale) {
    if (closed && s->line_count > 1) {
        Point a = s->line[0], b = s->line[s->line_count - 1];
        if (hypot(a.x - b.x, a.y - b.y) < 1e-6) s->line_count--;
    }
    s->side_count = 0;
    if (s->line_count == 1) {
        add_arc(s, s->line[0], radius, 0, 2.0 * SDL_PI_D, scale);
    } else if (closed && s->line_count > 2) {
        add_offset(s, true, false, radius, scale);
        if (!s->failed) add_loop(s, s->side, s->side_count);
        s->side_count = 0;
        add_offset(s, true, true, radius, scale);
    } else if (s->line_count > 1) {
        add_offset(s, false, false, radius, scale);
        add_offset(s, false, true, radius, scale);
    }
    if (!s->failed) add_loop(s, s->side, s->side_count);
}

static double ramp(double distance, double width) {
    return fmin(fmax(0.5 + distance / width, 0.0), 1.0);
}

/* A pixel sees an edge through a box one pixel high and as wide as its column. */
static double ramp_width(double rise) { return fmax(fabs(rise), 1.0) + 0.25 * fmin(fabs(rise), 1.0); }

static void emit(Shape *s, double x0, double x1, Span span, double rise_top, double rise_bottom, double share) {
    double top_ramp = ramp_width(rise_top), bottom_ramp = ramp_width(rise_bottom);
    double y0 = fmax(floor(fmin(span.top0, span.top1) - top_ramp * 0.5 - 0.5), s->top);
    double y1 = fmin(ceil(fmax(span.bottom0, span.bottom1) + bottom_ramp * 0.5 + 0.5), s->bottom);
    x0 = fmax(x0, s->left);
    if (y0 >= y1 || x0 >= x1 || share <= 0.002) return;
    KuiQuad *q = kui_next_quad(s->app, s->clip);
    if (q == NULL) return;
    double k = 1.0 / s->scale;
    q->kind = 7;
    q->gradient[0] = 1.0f;
    q->x = (float)(x0 * k);
    q->y = (float)(y0 * k);
    q->w = (float)((x1 - x0) * k);
    q->h = (float)((y1 - y0) * k);
    memcpy(q->color, s->color, sizeof(q->color));
    q->points[0] = (float)((span.top0 - y0) * k);
    q->points[1] = (float)((span.top1 - span.top0) / (x1 - x0));
    q->points[2] = (float)((span.bottom0 - y0) * k);
    q->points[3] = (float)((span.bottom1 - span.bottom0) / (x1 - x0));
    q->points[4] = (float)(top_ramp * k);
    q->points[5] = (float)(bottom_ramp * k);
    q->points[6] = (float)fmin(share, 1.0);
}

static double piece_cover(const Shape *s, const Piece *piece, double y) {
    double cover = 0;
    for (int i = 0; i < piece->count; i++) {
        Span p = s->spans[piece->first + i];
        double top = (p.top0 + p.top1) * 0.5, bottom = (p.bottom0 + p.bottom1) * 0.5;
        cover += fmax(ramp(y - top, ramp_width(p.top1 - p.top0)) +
                      ramp(bottom - y, ramp_width(p.bottom1 - p.bottom0)) - 1.0, 0.0);
    }
    return fmin(cover, 1.0) * (piece->x1 - piece->x0);
}

/* Paints the column whose parts were collected. The parts mostly continue one another, and then each
 * span is one quad with their mean height. Where the outline forks or joins, the column is summed pixel
 * by pixel and equal pixels share a quad. */
static void flush_column(Shape *s) {
    int count = s->piece_count;
    s->piece_count = 0;
    if (count == 0) return;
    const Piece *p = s->pieces;
    bool chained = true;
    for (int i = 1; i < count && chained; i++) {
        chained = p[i].count == p[0].count;
        for (int j = 0; j < p[i].count && chained; j++) {
            Span a = s->spans[p[i - 1].first + j], b = s->spans[p[i].first + j];
            chained = fabs(a.top1 - b.top0) < 0.01 && fabs(a.bottom1 - b.bottom0) < 0.01;
        }
    }
    if (chained) {
        for (int j = 0; j < p[0].count; j++) {
            double width = 0, top = 0, bottom = 0;
            for (int i = 0; i < count; i++) {
                Span a = s->spans[p[i].first + j];
                double w = p[i].x1 - p[i].x0;
                width += w;
                top += w * (a.top0 + a.top1) * 0.5;
                bottom += w * (a.bottom0 + a.bottom1) * 0.5;
            }
            if (width <= 0) continue;
            Span first = s->spans[p[0].first + j], last = s->spans[p[count - 1].first + j];
            Span mean = {top / width, top / width, bottom / width, bottom / width};
            emit(s, s->column, s->column + 1, mean, last.top1 - first.top0, last.bottom1 - first.bottom0, width);
        }
    } else {
        double low = INFINITY, high = -INFINITY;
        for (int i = 0; i < count; i++)
            for (int j = 0; j < p[i].count; j++) {
                Span a = s->spans[p[i].first + j];
                low = fmin(low, fmin(a.top0, a.top1));
                high = fmax(high, fmax(a.bottom0, a.bottom1));
            }
        low = fmax(floor(low - 1), s->top);
        high = fmin(ceil(high + 1), s->bottom);
        int run = 0;
        double from = low;
        for (double y = low; y <= high; y++) {
            double cover = 0;
            if (y < high) for (int i = 0; i < count; i++) cover += piece_cover(s, &p[i], y + 0.5);
            int level = y < high ? (int)lround(fmin(cover, 1.0) * 255.0) : -1;
            if (level == run) continue;
            /* The ramps end inside the row, so whole rows need their edges half a pixel out. */
            if (run > 0) {
                KuiQuad *q = kui_next_quad(s->app, s->clip);
                if (q == NULL) return;
                double k = 1.0 / s->scale;
                q->kind = 7;
                q->gradient[0] = 1.0f;
                q->x = (float)(s->column * k);
                q->y = (float)(from * k);
                q->w = (float)k;
                q->h = (float)((y - from) * k);
                memcpy(q->color, s->color, sizeof(q->color));
                q->points[0] = (float)(-2.0 * k);
                q->points[2] = (float)((y - from + 2.0) * k);
                q->points[4] = q->points[5] = (float)k;
                q->points[6] = (float)run / 255.0f;
            }
            from = y;
            run = level;
        }
    }
    s->span_count = 0;
}

static void add_piece(Shape *s, double column, double x0, double x1, const Span *spans, int count, double from, double to) {
    if (s->piece_count > 0 && s->column != column) flush_column(s);
    if (s->piece_count == 0) s->span_count = 0;
    s->column = column;
    if (count == 0 || x1 - x0 < 1e-9 || column < s->left || column >= s->right) return;
    if (s->piece_count == MAX_PIECES) return;
    if (!room(s, (void **)&s->spans, &s->span_capacity, s->span_count + count, sizeof(Span))) return;
    double u = (x0 - from) / (to - from), v = (x1 - from) / (to - from);
    s->pieces[s->piece_count++] = (Piece){x0, x1, s->span_count, count};
    for (int i = 0; i < count; i++) {
        Span a = spans[i];
        s->spans[s->span_count++] = (Span){a.top0 + (a.top1 - a.top0) * u, a.top0 + (a.top1 - a.top0) * v,
                                           a.bottom0 + (a.bottom1 - a.bottom0) * u, a.bottom0 + (a.bottom1 - a.bottom0) * v};
    }
}

/* Paints what lies between xa and xb, where the spans have straight sides. */
static void paint_slab(Shape *s, double xa, double xb, const Span *spans, int count) {
    double whole = ceil(xa), end = floor(xb);
    if (whole > end) { /* inside one column */
        add_piece(s, end, xa, xb, spans, count, xa, xb);
        return;
    }
    if (whole > xa) add_piece(s, whole - 1, xa, whole, spans, count, xa, xb);
    if (end > whole) {
        flush_column(s);
        for (int i = 0; i < count; i++) {
            Span a = spans[i];
            double top = (a.top1 - a.top0) / (xb - xa), bottom = (a.bottom1 - a.bottom0) / (xb - xa);
            double x0 = fmax(whole, s->left), x1 = fmin(end, s->right);
            if (x0 >= x1) continue;
            Span part = {a.top0 + top * (x0 - xa), a.top0 + top * (x1 - xa),
                         a.bottom0 + bottom * (x0 - xa), a.bottom0 + bottom * (x1 - xa)};
            emit(s, x0, x1, part, top, bottom, 1.0);
        }
    }
    if (xb > end) add_piece(s, end, end, xb, spans, count, xa, xb);
}

typedef struct { double y0, y1; int dir; } Crossing;

static int by_left(const void *a, const void *b) {
    double d = ((const Edge *)a)->x0 - ((const Edge *)b)->x0;
    return d < 0 ? -1 : d > 0;
}

static int by_value(const void *a, const void *b) {
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0;
}

/* Fills the collected edges by the nonzero rule, and forgets them. */
static void fill_edges(Shape *s) {
    int n = s->edge_count;
    s->edge_count = 0;
    if (n == 0 || s->failed) return;
    qsort(s->edges, (size_t)n, sizeof(Edge), by_left);
    double *stops = malloc(sizeof(double) * (size_t)n * 2);
    int *active = malloc(sizeof(int) * (size_t)n);
    Crossing *lines = malloc(sizeof(Crossing) * (size_t)n);
    Span *spans = malloc(sizeof(Span) * (size_t)n);
    if (stops != NULL && active != NULL && lines != NULL && spans != NULL) {
        for (int i = 0; i < n; i++) {
            stops[i * 2] = fmax(s->edges[i].x0, s->left);
            stops[i * 2 + 1] = fmin(s->edges[i].x1, s->right);
        }
        qsort(stops, (size_t)n * 2, sizeof(double), by_value);
        int live = 0, next = 0;
        for (int i = 0; i + 1 < n * 2; i++) {
            double xa = stops[i], end = stops[i + 1];
            if (end - xa < 1e-9) continue;
            int kept = 0;
            for (int j = 0; j < live; j++)
                if (s->edges[active[j]].x1 >= end) active[kept++] = active[j];
            live = kept;
            for (; next < n && s->edges[next].x0 <= xa; next++)
                if (s->edges[next].x1 >= end) active[live++] = next;
            while (xa < end) {
                double xb = end;
                for (int j = 0; j < live; j++) {
                    Edge e = s->edges[active[j]];
                    double slope = (e.y1 - e.y0) / (e.x1 - e.x0);
                    Crossing c = {e.y0 + slope * (xa - e.x0), e.y0 + slope * (end - e.x0), e.dir};
                    int k = j;
                    for (; k > 0 && (lines[k - 1].y0 > c.y0 + 1e-9 ||
                                     (lines[k - 1].y0 > c.y0 - 1e-9 && lines[k - 1].y1 > c.y1)); k--) lines[k] = lines[k - 1];
                    lines[k] = c;
                }
                /* The first place where two neighbours cross ends this slab. */
                for (int j = 0; j + 1 < live; j++) {
                    double apart = lines[j + 1].y0 - lines[j].y0, later = lines[j + 1].y1 - lines[j].y1;
                    if (later >= -1e-6) continue;
                    double x = xa + (end - xa) * fmax(apart, 0.0) / (fmax(apart, 0.0) - later);
                    xb = fmin(xb, fmax(x, xa + 1e-3));
                }
                double u = (xb - xa) / (end - xa);
                int winding = 0, count = 0;
                for (int j = 0; j < live; j++) {
                    double y1 = lines[j].y0 + (lines[j].y1 - lines[j].y0) * u;
                    int before = winding;
                    winding += lines[j].dir;
                    if (before == 0 && winding != 0) {
                        /* A span that starts where the last one ended continues it. */
                        if (count > 0 && lines[j].y0 - spans[count - 1].bottom0 < 1e-6 && y1 - spans[count - 1].bottom1 < 1e-6) {
                            count--;
                            continue;
                        }
                        spans[count].top0 = lines[j].y0;
                        spans[count].top1 = y1;
                    } else if (before != 0 && winding == 0) {
                        spans[count].bottom0 = lines[j].y0;
                        spans[count++].bottom1 = y1;
                    }
                }
                paint_slab(s, xa, xb, spans, count);
                xa = xb;
            }
        }
        flush_column(s);
    }
    free(stops);
    free(active);
    free(lines);
    free(spans);
}

static void flatten(Shape *s, const float *points, int count, double x, double y, double scale) {
    s->line_count = 0;
    add_point(s, x + points[0], y + points[1]);
    for (int i = 0; i + 3 < count; i += 3) {
        const float *p = points + i * 2;
        double bend = fmax(hypot(p[0] - 2.0 * p[2] + p[4], p[1] - 2.0 * p[3] + p[5]),
                           hypot(p[2] - 2.0 * p[4] + p[6], p[3] - 2.0 * p[5] + p[7]));
        /* nanosvg writes a straight line as a cubic with its handles at the thirds. */
        double steps = bend * scale < 0.01 ? 1 : fmin(ceil(sqrt(0.75 * bend * scale / FLATTEN_TOLERANCE)), 200);
        for (int k = 1; k <= (int)steps; k++) {
            double t = k / steps, r = 1 - t;
            double a = r * r * r, b = 3 * r * r * t, c = 3 * r * t * t, d = t * t * t;
            add_point(s, x + a * p[0] + b * p[2] + c * p[4] + d * p[6], y + a * p[1] + b * p[3] + c * p[5] + d * p[7]);
        }
    }
}

void kui_shape_draw(KuiAppRec *app, const KuiNodeRec *node, const float clip[4], const float fill[4],
                    const float stroke[4]) {
    if (node->shape_count == 0 || clip[2] <= clip[0] || clip[3] <= clip[1]) return;
    if (app->pdf != NULL) {
        /* A PDF takes the curves themselves. */
        KuiQuad *q = kui_next_quad(app, clip);
        if (q == NULL) return;
        q->kind = KUI_QUAD_SHAPE;
        q->x = (float)node->x;
        q->y = (float)node->y;
        q->points[0] = (float)node->shape_first;
        q->points[1] = (float)node->shape_count;
        memcpy(q->color, fill, sizeof(q->color));
        memcpy(q->color2, stroke, sizeof(q->color2));
        q->softness = (float)node->shape_stroke;
        KuiTransform t = node->transform;
        if (!kui_transform_is_identity(t)) {
            memcpy(q->xform, (float[]){(float)t.a, (float)t.b, (float)t.c, (float)t.d}, sizeof(q->xform));
            memcpy(q->xform2, (float[]){(float)t.tx, (float)t.ty, 0, 0}, sizeof(q->xform2));
        }
        return;
    }
    Shape s = {.app = app, .clip = clip, .scale = app->render_scale > 0.0 ? app->render_scale : 1.0,
               .transform = node->transform};
    s.left = floor(fmax(clip[0], 0.0) * s.scale);
    s.top = floor(fmax(clip[1], 0.0) * s.scale);
    s.right = ceil(fmin(clip[2], app->width) * s.scale);
    s.bottom = ceil(fmin(clip[3], app->height) * s.scale);
    double scale = fmin(s.scale * kui_transform_stretch_at(node->transform, node->x + node->w * 0.5, node->y + node->h * 0.5), 64.0);
    const float *end = app->shape_data + node->shape_first + node->shape_count;
    for (int pass = 0; pass < 2; pass++) {
        s.color = pass == 0 ? fill : stroke;
        if (s.color[3] <= 0.0f || (pass == 1 && node->shape_stroke <= 0.0)) continue;
        for (const float *p = app->shape_data + node->shape_first; p < end; p += 2 + (int)p[0] * 2) {
            flatten(&s, p + 2, (int)p[0], node->x, node->y, scale);
            if (pass == 1) add_stroke(&s, p[1] != 0.0f, node->shape_stroke * 0.5, scale);
            else if (!s.failed) add_loop(&s, s.line, s.line_count);
        }
        fill_edges(&s);
    }
    free(s.edges);
    free(s.line);
    free(s.side);
    free(s.cut);
    free(s.spans);
}
