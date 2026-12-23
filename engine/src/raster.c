/* The software renderer's rasterizer: draws the frame's quads into a CPU framebuffer when there
 * is no GPU device (a virtual machine or remote session without Vulkan, Metal or D3D12, or Wine).
 *
 * Each quad is evaluated per pixel the way gpu/shaders/quad.frag evaluates it: the same signed
 * distances, gradient stops, shadow integrals and image sampling, with coverage antialiasing in
 * place of the shader's fwidth. Kinds 0-12 (boxes, gradients, shadows, borders, images, glyphs,
 * lines, triangles, sectors) draw; backdrop, filter and layer passes (13 and up) are skipped, so
 * their content draws unfiltered. Blending matches the GPU pipeline: straight-alpha source over. */
#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float maxf(float a, float b) { return a > b ? a : b; }
static float minf(float a, float b) { return a < b ? a : b; }
static float mixf(float a, float b, float t) { return a + (b - a) * t; }
static float coverage(float d, float aa) { return clampf(0.5f - d / aa, 0.0f, 1.0f); }

static float sd_round_box(float px, float py, float bx, float by, const float r[4]) {
    if (maxf(maxf(r[0], r[1]), maxf(r[2], r[3])) > minf(bx, by)) {
        float tlx = px + bx, tly = py + by, brx = bx - px, bry = by - py;
        if (maxf(tlx, tly) < r[0]) return hypotf(tlx - r[0], tly - r[0]) - r[0];
        if (maxf(brx, tly) < r[1]) return hypotf(brx - r[1], tly - r[1]) - r[1];
        if (maxf(tlx, bry) < r[2]) return hypotf(tlx - r[2], bry - r[2]) - r[2];
        if (maxf(brx, bry) < r[3]) return hypotf(brx - r[3], bry - r[3]) - r[3];
        return maxf(fabsf(px) - bx, fabsf(py) - by);
    }
    float rx = px < 0.0f ? (py < 0.0f ? r[0] : r[2]) : (py < 0.0f ? r[1] : r[3]);
    float qx = fabsf(px) - bx + rx, qy = fabsf(py) - by + rx;
    return minf(maxf(qx, qy), 0.0f) + hypotf(maxf(qx, 0.0f), maxf(qy, 0.0f)) - rx;
}

static float sd_round_box_ellipse(float px, float py, float bx, float by, float ex, float ey) {
    float rx = maxf(ex, 0.0001f), ry = maxf(ey, 0.0001f);
    float qx = fabsf(px) - bx + rx, qy = fabsf(py) - by + ry;
    float m = minf(rx, ry);
    if (qx > 0.0f && qy > 0.0f) {
        float l = hypotf(qx / rx, qy / ry);
        float g = hypotf(qx / (rx * rx), qy / (ry * ry));
        return g > 1e-6f ? (l - 1.0f) * l / g : -m;
    }
    if (qx > 0.0f) return qx - rx;
    if (qy > 0.0f) return qy - ry;
    return maxf(qx, qy) - m;
}

static float gaussian_cdf(float x) {
    float t = 1.0f / (1.0f + 0.2316419f * fabsf(x));
    float tail = 0.39894228f * expf(-0.5f * x * x) * t *
                 (0.319381530f + t * (-0.356563782f + t * (1.781477937f + t * (-1.821255978f + t * 1.330274429f))));
    return x < 0.0f ? tail : 1.0f - tail;
}

/* A blurred rounded box's coverage: the Gaussian integrated across x in closed form and along y
 * by eight-point Gauss-Legendre, as in the shader. */
static float shadow_coverage(float px, float py, float bx, float by, const float radii[4], float blur,
                             float ex, float ey, float aa) {
    bool oval = ex > 0.0f && ey > 0.0f;
    if (blur <= 0.0f) {
        float sd = oval ? sd_round_box_ellipse(px, py, bx, by, ex, ey) : sd_round_box(px, py, bx, by, radii);
        return coverage(sd, aa);
    }
    static const float q[8] = {-0.960289856f, -0.796666477f, -0.525532410f, -0.183434642f,
                               0.183434642f, 0.525532410f, 0.796666477f, 0.960289856f};
    static const float w[8] = {0.101228536f, 0.222381034f, 0.313706646f, 0.362683783f,
                               0.362683783f, 0.313706646f, 0.222381034f, 0.101228536f};
    float sigma = maxf(blur * 0.5f, 0.01f);
    float lo = maxf(-by, py - 3.0f * sigma), hi = minf(by, py + 3.0f * sigma);
    if (hi <= lo) return 0.0f;
    float sum = 0.0f;
    for (int i = 0; i < 8; i++) {
        float y = (lo + hi) * 0.5f + (hi - lo) * 0.5f * q[i];
        float top = y + by, bottom = by - y;
        float rl = top < radii[0] ? radii[0] : radii[2], rr = top < radii[1] ? radii[1] : radii[3];
        float dl = maxf(rl - (top < radii[0] ? top : bottom), 0.0f);
        float dr = maxf(rr - (top < radii[1] ? top : bottom), 0.0f);
        float left = -bx + rl - sqrtf(maxf(rl * rl - dl * dl, 0.0f));
        float right = bx - rr + sqrtf(maxf(rr * rr - dr * dr, 0.0f));
        if (oval) {
            float d = maxf(ey - minf(top, bottom), 0.0f);
            float span = ex * sqrtf(maxf(1.0f - d * d / (ey * ey), 0.0f));
            left = -bx + ex - span;
            right = bx - ex + span;
        }
        float horizontal = gaussian_cdf((px - left) / sigma) - gaussian_cdf((px - right) / sigma);
        float dy = (py - y) / sigma;
        sum += w[i] * horizontal * expf(-0.5f * dy * dy) * 0.39894228f / sigma;
    }
    return clampf(sum * (hi - lo) * 0.5f, 0.0f, 1.0f);
}

static float periodic_t(float v, float p) { return (v - p * floorf(v / p)) / p; }

/* Up to four stops, mixed premultiplied and returned straight, as gradientColor does. */
static void gradient_color(const KuiQuad *q, float t, float out[4]) {
    float a[4], b[4], c[4], d[4];
    for (int i = 0; i < 3; i++) {
        a[i] = q->color[i] * q->color[3];
        b[i] = q->color2[i] * q->color2[3];
        c[i] = q->points[i] * q->points[3];
        d[i] = q->border[i] * q->border[3];
    }
    a[3] = q->color[3]; b[3] = q->color2[3]; c[3] = q->points[3]; d[3] = q->border[3];
    float pc = q->u1, pd = q->v1;
    const float *from = a, *to = b;
    float s = t;
    if (pc > 0.0f && pc < 1.0f) {
        if (pd < pc || pd >= 1.0f) {
            if (t < pc) { to = c; s = t / pc; }
            else { from = c; s = (t - pc) / maxf(1.0f - pc, 0.0001f); }
        } else if (t < pc) { to = c; s = t / pc; }
        else if (t < pd) { from = c; to = d; s = (t - pc) / maxf(pd - pc, 0.0001f); }
        else { from = d; s = (t - pd) / maxf(1.0f - pd, 0.0001f); }
    }
    for (int i = 0; i < 4; i++) out[i] = mixf(from[i], to[i], s);
    if (out[3] > 0.0f) for (int i = 0; i < 3; i++) out[i] /= out[3];
    else out[0] = out[1] = out[2] = 0.0f;
}

static float mask_coverage(const KuiQuad *q, float lx, float ly, float sw, float sh) {
    float dx = q->mask[0], dy = q->mask[1];
    if (dx == 0.0f && dy == 0.0f) return 1.0f;
    float t = (lx / maxf(sw, 1.0f) - 0.5f) * dx + (ly / maxf(sh, 1.0f) - 0.5f) * dy + 0.5f;
    float p0 = q->mask[2], p1 = q->mask[3], p2 = q->mask[4];
    if (t <= p0 || t >= p2) return 0.0f;
    if (t < p1) return (t - p0) / maxf(p1 - p0, 0.0001f);
    return (p2 - t) / maxf(p2 - p1, 0.0001f);
}

static float clip_coverage(const KuiClipChain *chain, float px, float py, float css_per_pixel) {
    if (chain == NULL) return 1.0f;
    float cov = 1.0f;
    int n = (int)(chain->count[0] + 0.5f);
    for (int i = 0; i < n && i < KUI_MAX_CLIP_DEPTH; i++) {
        const float *t = chain->xform[i];
        float rx = px - chain->xform2[i][0], ry = py - chain->xform2[i][1];
        float qx = t[0] * rx + t[2] * ry, qy = t[1] * rx + t[3] * ry;
        float wdiv = maxf(0.000001f, 1.0f - (qx * chain->xform2[i][2] + qy * chain->xform2[i][3]));
        qx /= wdiv; qy /= wdiv;
        float s = 1.0f / sqrtf(maxf(fabsf(t[0] * t[3] - t[1] * t[2]), 0.000001f));
        const float *r = chain->rect[i];
        float hx = (r[2] - r[0]) * 0.5f, hy = (r[3] - r[1]) * 0.5f;
        float d = sd_round_box(qx - r[0] - hx, qy - r[1] - hy, hx, hy, chain->radii[i]);
        cov *= clampf(0.5f - d * s / css_per_pixel, 0.0f, 1.0f);
        if (cov <= 0.0f) break;
    }
    return cov;
}

/* Bilinear texel fetch from straight RGBA8, clamped to the edge. */
static void bilinear(const unsigned char *px, int w, int h, float u, float v, float out[4]) {
    float x = u * (float)w - 0.5f, y = v * (float)h - 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - (float)x0, fy = y - (float)y0;
    int xs[2] = {x0 < 0 ? 0 : (x0 >= w ? w - 1 : x0), x0 + 1 < 0 ? 0 : (x0 + 1 >= w ? w - 1 : x0 + 1)};
    int ys[2] = {y0 < 0 ? 0 : (y0 >= h ? h - 1 : y0), y0 + 1 < 0 ? 0 : (y0 + 1 >= h ? h - 1 : y0 + 1)};
    float wts[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    for (int c = 0; c < 4; c++) out[c] = 0.0f;
    for (int k = 0; k < 4; k++) {
        const unsigned char *p = px + ((size_t)ys[k >> 1] * (size_t)w + (size_t)xs[k & 1]) * 4;
        for (int c = 0; c < 4; c++) out[c] += wts[k] * (float)p[c] / 255.0f;
    }
}

/* An image sample. A texture drawn smaller than it is averages a grid over the pixel's footprint,
 * standing in for the GPU's mip chain. */
static void sample_image(const KuiSoftImage *image, float u, float v, float du, float dv, float out[4]) {
    int nx = (int)ceilf(du * (float)image->width), ny = (int)ceilf(dv * (float)image->height);
    nx = nx < 1 ? 1 : (nx > 6 ? 6 : nx);
    ny = ny < 1 ? 1 : (ny > 6 ? 6 : ny);
    if (nx == 1 && ny == 1) {
        bilinear(image->rgba, image->width, image->height, u, v, out);
        return;
    }
    float acc[4] = {0}, tap[4];
    for (int j = 0; j < ny; j++) {
        for (int i = 0; i < nx; i++) {
            bilinear(image->rgba, image->width, image->height, u + du * (((float)i + 0.5f) / nx - 0.5f),
                     v + dv * (((float)j + 0.5f) / ny - 0.5f), tap);
            for (int c = 0; c < 3; c++) acc[c] += tap[c] * tap[3];
            acc[3] += tap[3];
        }
    }
    float n = (float)(nx * ny);
    out[3] = acc[3] / n;
    for (int c = 0; c < 3; c++) out[c] = acc[3] > 0.0f ? acc[c] / acc[3] : 0.0f;
}

static float glyph_tap(const KuiAppRec *app, float u, float v, const float cell[4]) {
    if (u < cell[0] || v < cell[1] || u > cell[2] || v > cell[3]) return 0.0f;
    float s[4];
    bilinear(app->atlas_pixels, app->atlas_width, app->atlas_height, u, v, s);
    return s[3];
}

static float space_axis(float count, float tile, float local, float size, float aa, float *cover) {
    float n = maxf(1.0f, floorf(count + 0.5f));
    float gap = n > 1.0f ? maxf((size - n * tile) / (n - 1.0f), 0.0f) : 0.0f;
    float stride = tile + gap;
    float index = floorf(local / maxf(stride, 0.0001f));
    float within = local - index * stride;
    *cover *= clampf((tile - within) / aa + 0.5f, 0.0f, 1.0f) * clampf(within / aa + 0.5f, 0.0f, 1.0f);
    return within / maxf(tile, 0.0001f);
}

static float fractf(float v) { return v - floorf(v); }

/* One pixel of one quad, as quadColor computes it: straight RGB and alpha. */
static void shade(const KuiAppRec *app, const KuiQuad *q, float lx, float ly, float sw, float sh,
                  float u, float v, float du, float dv, float aa, float out[4]) {
    int kind = q->kind;
    float hx = sw * 0.5f, hy = sh * 0.5f;
    float px = lx - hx, py = ly - hy;
    bool gradient_ellipse = (kind == 1 || kind == 2) && q->points[6] > 0.0f;
    bool elliptical = kind == 11 || gradient_ellipse || ((kind == 5 || kind == 9) && q->points[0] > 0.0f);
    float ex = gradient_ellipse ? q->points[6] : q->points[0];
    float ey = gradient_ellipse ? q->points[7] : q->points[1];
    float d = elliptical ? sd_round_box_ellipse(px, py, hx, hy, ex, ey) : sd_round_box(px, py, hx, hy, q->radii);
    float inside = coverage(d, aa);
    if (inside < 0.999f) inside *= 0.99f;
    float color[4] = {q->color[0], q->color[1], q->color[2], q->color[3]};
    float periodic = q->points[6] <= 0.0f && q->points[7] > 0.0f ? q->points[7] : 0.0f;
    if (kind == 1) {
        float t = (lx / maxf(sw, 1.0f) - 0.5f) * q->gradient[0] + (ly / maxf(sh, 1.0f) - 0.5f) * q->gradient[1] + 0.5f;
        t = periodic > 0.0f ? periodic_t(t, periodic) : clampf(t, 0.0f, 1.0f);
        gradient_color(q, t, color);
    } else if (kind == 2) {
        float cx = q->gradient[0] * sw, cy = q->gradient[1] * sh;
        float corner_max = maxf(maxf(hypotf(cx, cy), hypotf(sw - cx, sh - cy)),
                                maxf(hypotf(cx, sh - cy), hypotf(sw - cx, cy)));
        int radial_size = (int)q->softness % 10;
        bool ellipse = q->softness >= 9.5f;
        float nearx = minf(cx, sw - cx), neary = minf(cy, sh - cy);
        float farx = maxf(cx, sw - cx), fary = maxf(cy, sh - cy);
        bool near = radial_size == 1 || radial_size == 2;
        bool corner = radial_size == 0 || radial_size == 2;
        float t;
        if (ellipse) {
            float rx = near ? nearx : farx, ry = near ? neary : fary;
            float et = hypotf(fabsf(lx - cx) / maxf(rx, 0.001f), fabsf(ly - cy) / maxf(ry, 0.001f)) / (corner ? 1.41421356f : 1.0f);
            t = periodic > 0.0f ? periodic_t(et, periodic) : clampf(et, 0.0f, 1.0f);
        } else {
            float radius = corner_max;
            if (near) {
                float near_corner = minf(minf(hypotf(cx, cy), hypotf(sw - cx, sh - cy)),
                                         minf(hypotf(cx, sh - cy), hypotf(sw - cx, cy)));
                radius = radial_size == 1 ? minf(minf(cx, sw - cx), minf(cy, sh - cy)) : near_corner;
            } else if (radial_size == 3) {
                radius = maxf(maxf(cx, sw - cx), maxf(cy, sh - cy));
            }
            float dist = hypotf(lx - cx, ly - cy);
            t = periodic > 0.0f ? periodic_t(dist, periodic) : clampf(dist / maxf(radius, 1.0f), 0.0f, 1.0f);
        }
        gradient_color(q, t, color);
    } else if (kind == 3) {
        float blur = q->softness;
        float cx = maxf(hx - maxf(blur * 1.5f, 1.0f), 0.0f), cy = maxf(hy - maxf(blur * 1.5f, 1.0f), 0.0f);
        bool oval = q->points[6] > 0.0f && q->points[7] > 0.0f;
        float s = shadow_coverage(px, py, cx, cy, q->radii, blur, oval ? q->points[6] : 0.0f,
                                  oval ? q->points[7] : 0.0f, aa);
        if (q->border[1] == 0.0f) {
            out[0] = color[0]; out[1] = color[1]; out[2] = color[2]; out[3] = color[3] * s;
            return;
        }
        float ox = maxf(cx - q->border[0], 0.0f), oy = maxf(cy - q->border[0], 0.0f);
        float bxp = px + q->gradient[0], byp = py + q->gradient[1];
        float outside = oval ? sd_round_box_ellipse(bxp, byp, ox, oy, maxf(q->points[6] - q->border[0], 0.0f),
                                                    maxf(q->points[7] - q->border[0], 0.0f))
                             : sd_round_box(bxp, byp, ox, oy, q->points);
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2];
        out[3] = color[3] * s * clampf(outside + 0.5f, 0.0f, 1.0f);
        return;
    } else if (kind == 4) {
        bool oval = q->points[6] > 0.0f && q->points[7] > 0.0f;
        float grown[4] = {maxf(q->radii[0] + 0.1f, 0.0f), maxf(q->radii[1] + 0.1f, 0.0f),
                          maxf(q->radii[2] + 0.1f, 0.0f), maxf(q->radii[3] + 0.1f, 0.0f)};
        d = oval ? sd_round_box_ellipse(px, py, hx, hy, q->points[6], q->points[7]) : sd_round_box(px, py, hx, hy, grown);
        float wl = maxf(q->border[0], 0.0f), wt = maxf(q->border[1], 0.0f);
        float wr = maxf(q->border[2], 0.0f), wb = maxf(q->border[3], 0.0f);
        float ihx = (sw - wr - wl) * 0.5f, ihy = (sh - wb - wt) * 0.5f;
        float hole = 0.0f;
        if (ihx > 0.0f && ihy > 0.0f) {
            float ipx = lx - wl - ihx, ipy = ly - wt - ihy;
            float irx, iry;
            if (ipx <= 0.0f) {
                irx = ipy <= 0.0f ? q->radii[0] - wl : q->radii[2] - wl;
                iry = ipy <= 0.0f ? q->radii[0] - wt : q->radii[2] - wb;
            } else {
                irx = ipy <= 0.0f ? q->radii[1] - wr : q->radii[3] - wr;
                iry = ipy <= 0.0f ? q->radii[1] - wt : q->radii[3] - wb;
            }
            if (oval) {
                irx = q->points[6] - (ipx <= 0.0f ? wl : wr);
                iry = q->points[7] - (ipy <= 0.0f ? wt : wb);
            }
            float di = sd_round_box_ellipse(ipx, ipy, ihx, ihy, maxf(irx, 0.0f), maxf(iry, 0.0f));
            hole = coverage(di, aa);
        }
        float keep = 1.0f;
        int side = (int)q->softness;
        const float *aw = q->points;
        if (side >= 0 && side < 4 && aw[0] > 0.0f && aw[1] > 0.0f && aw[2] > 0.0f && aw[3] > 0.0f) {
            /* One side of a dashed or dotted border: the wedge between its two corner diagonals. */
            float dl = lx / aw[0], dr = (sw - lx) / aw[2], dt = ly / aw[1], db = (sh - ly) / aw[3];
            float d0, d1;
            if (side == 0) { d0 = dt - dl; d1 = db - dl; }
            else if (side == 1) { d0 = dl - dt; d1 = dr - dt; }
            else if (side == 2) { d0 = dt - dr; d1 = db - dr; }
            else { d0 = dl - db; d1 = dr - db; }
            float a0 = maxf(aa / minf(minf(aw[0], aw[1]), minf(aw[2], aw[3])), 0.001f);
            keep = clampf(d0 / a0 + 0.5f, 0.0f, 1.0f) * clampf(d1 / a0 + 0.5f, 0.0f, 1.0f);
        }
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2];
        out[3] = color[3] * maxf(coverage(d, aa) - hole, 0.0f) * keep;
        return;
    } else if (kind == 5) {
        const KuiSoftImage *image = (const KuiSoftImage *)q->texture;
        if (image == NULL || image->rgba == NULL) { out[3] = 0.0f; return; }
        float tex[4], cover = 1.0f;
        float su, sv;
        if (q->softness > 3.5f) {
            int xmode = (int)(q->points[6] + 0.5f), ymode = (int)(q->points[7] + 0.5f);
            su = xmode == 2 ? space_axis(q->u1, q->gradient[0], lx, sw, aa, &cover)
                            : (xmode == 1 ? clampf(u, 0.0f, 1.0f) : fractf(u));
            sv = ymode == 2 ? space_axis(q->v1, q->gradient[1], ly, sh, aa, &cover)
                            : (ymode == 1 ? clampf(v, 0.0f, 1.0f) : fractf(v));
        } else {
            int repeat = (int)(q->softness + 0.5f);
            su = repeat == 1 || repeat == 2 ? fractf(u) : u;
            sv = repeat == 1 || repeat == 3 ? fractf(v) : v;
        }
        sample_image(image, su, sv, du, dv, tex);
        if (q->softness <= 3.5f && q->points[3] > 0.5f && tex[3] > 0.0f)
            for (int c = 0; c < 3; c++) tex[c] = minf(tex[c] / tex[3], 1.0f);
        for (int c = 0; c < 3; c++) {
            float rgb = tex[c] * color[c];
            if (q->points[2] > 0.5f) rgb = rgb * q->border[3] + q->border[c] * (1.0f - q->border[3]);
            out[c] = rgb;
        }
        out[3] = tex[3] * color[3] * inside * cover;
        return;
    } else if (kind == 6) {
        if (app->atlas_pixels == NULL) { out[3] = 0.0f; return; }
        float s[4];
        bilinear(app->atlas_pixels, app->atlas_width, app->atlas_height, u, v, s);
        float a = s[3];
        float ink[3] = {color[0], color[1], color[2]};
        if (q->points[2] > 0.5f) { ink[0] = s[0]; ink[1] = s[1]; ink[2] = s[2]; }
        if (q->points[3] > 1.5f) {
            float phase = q->points[3] > 2.5f ? lx / maxf(0.001f, sw) : ly / maxf(0.001f, sh);
            for (int c = 0; c < 3; c++) ink[c] = mixf(ink[c], q->color2[c], phase);
            color[3] = mixf(color[3], q->color2[3], phase);
        } else if (q->points[3] > 0.5f) {
            for (int c = 0; c < 3; c++) ink[c] = mixf(ink[c], q->color2[c], lx / maxf(0.001f, sw));
        }
        if (q->points[4] > 0.0f && q->points[5] > 0.0f) {
            /* -webkit-text-stroke: dilation minus erosion over nine taps, inside the glyph's cell. */
            float cell[4] = {q->points[6], q->points[7], q->mask[6], q->mask[7]};
            float sx = q->points[4], sy = q->points[5], ox = sx * 0.7071f, oy = sy * 0.7071f;
            float taps[9] = {glyph_tap(app, u, v, cell), glyph_tap(app, u - sx, v, cell), glyph_tap(app, u + sx, v, cell),
                             glyph_tap(app, u, v - sy, cell), glyph_tap(app, u, v + sy, cell),
                             glyph_tap(app, u - ox, v - oy, cell), glyph_tap(app, u + ox, v + oy, cell),
                             glyph_tap(app, u - ox, v + oy, cell), glyph_tap(app, u + ox, v - oy, cell)};
            float hi = 0.0f, lo = 1.0f;
            for (int k = 0; k < 9; k++) { hi = maxf(hi, taps[k]); lo = minf(lo, taps[k]); }
            a = hi - lo;
        }
        out[0] = ink[0]; out[1] = ink[1]; out[2] = ink[2]; out[3] = color[3] * a;
        return;
    } else if (kind == 7 && q->gradient[0] > 0.5f) {
        float top = clampf(0.5f + (ly - q->points[0] - q->points[1] * lx) / q->points[4], 0.0f, 1.0f);
        float bottom = clampf(0.5f + (q->points[2] + q->points[3] * lx - ly) / q->points[5], 0.0f, 1.0f);
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2];
        out[3] = color[3] * maxf(top + bottom - 1.0f, 0.0f) * q->points[6];
        return;
    } else if (kind == 7) {
        float ax = q->points[0], ay = q->points[1], bx = q->points[2], by = q->points[3];
        float pax = lx - ax, pay = ly - ay, bax = bx - ax, bay = by - ay;
        float h = clampf((pax * bax + pay * bay) / maxf(bax * bax + bay * bay, 0.000001f), 0.0f, 1.0f);
        float dist = hypotf(pax - bax * h, pay - bay * h) - q->softness;
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2]; out[3] = color[3] * coverage(dist, aa);
        return;
    } else if (kind == 8) {
        float p0x = q->points[0], p0y = q->points[1];
        float v0x = q->points[2] - p0x, v0y = q->points[3] - p0y;
        float v1x = q->points[4] - p0x, v1y = q->points[5] - p0y;
        float v2x = lx - p0x, v2y = ly - p0y;
        float denom = v0x * v1y - v1x * v0y;
        if (fabsf(denom) < 1e-9f) { out[3] = 0.0f; return; }
        float a = (v2x * v1y - v1x * v2y) / denom;
        float b = (v0x * v2y - v2x * v0y) / denom;
        float c = 1.0f - a - b;
        /* Each barycentric weight is linear: its change per pixel is its gradient times the
         * pixel's size, the shader's fwidth. */
        float ga = (fabsf(v1y) + fabsf(v1x)) / fabsf(denom), gb = (fabsf(v0y) + fabsf(v0x)) / fabsf(denom);
        float gc = (fabsf(v1y - v0y) + fabsf(v1x - v0x)) / fabsf(denom);
        float m = a, g = ga;
        if (b < m) { m = b; g = gb; }
        if (c < m) { m = c; g = gc; }
        float fw = maxf(g * aa, 1e-6f);
        float t = clampf((m + fw) / (2.0f * fw), 0.0f, 1.0f);
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2]; out[3] = color[3] * t * t * (3.0f - 2.0f * t);
        return;
    } else if (kind == 10) {
        float cx = q->gradient[0] * sw, cy = q->gradient[1] * sh;
        float angle = atan2f(lx - cx, cy - ly);
        float t = fractf((angle - q->softness) / 6.283185307f + 1.0f);
        if (periodic > 0.0f) t = periodic_t(t, periodic);
        gradient_color(q, t, color);
    } else if (kind == 9) {
        /* A negative spread widens the hole past the box, and its corners grow with it. */
        float spread = q->border[0], grow = maxf(-spread, 0.0f);
        float hole[4];
        for (int i = 0; i < 4; i++) hole[i] = q->radii[i] > 0.0f ? q->radii[i] + grow : 0.0f;
        float ihx = maxf(hx - spread, 0.0f), ihy = maxf(hy - spread, 0.0f);
        float qx = px - q->gradient[0], qy = py - q->gradient[1];
        float d2 = elliptical ? sd_round_box_ellipse(qx, qy, ihx, ihy, maxf(q->points[0] - spread, 0.0f),
                                                      maxf(q->points[1] - spread, 0.0f))
                              : sd_round_box(qx, qy, ihx, ihy, hole);
        float shade_v;
        if (q->softness <= 0.0f) shade_v = clampf(0.5f + d2 / aa, 0.0f, 1.0f);
        else {
            float sigma = q->softness * 0.5f * (1.0f + (q->softness * q->softness) / 22500.0f);
            shade_v = gaussian_cdf(d2 / maxf(sigma, 0.01f));
        }
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2]; out[3] = color[3] * shade_v * inside;
        return;
    } else if (kind == 12) {
        float r = hypotf(px, py);
        float ring = coverage(maxf(q->points[0] - r, r - q->points[1]), aa);
        float side0 = cosf(q->points[2]) * py - sinf(q->points[2]) * px;
        float side1 = px * sinf(q->points[3]) - py * cosf(q->points[3]);
        float c0 = clampf(0.5f + side0 / aa, 0.0f, 1.0f), c1 = clampf(0.5f + side1 / aa, 0.0f, 1.0f);
        out[0] = color[0]; out[1] = color[1]; out[2] = color[2]; out[3] = color[3] * ring * c0 * c1;
        return;
    }
    out[0] = color[0]; out[1] = color[1]; out[2] = color[2]; out[3] = color[3] * inside;
}

/* The forward transform of a quad as a 3x3 homography, and its inverse. */
typedef struct { double m[9]; } Homography;

static bool quad_homography(const KuiQuad *q, Homography *forward) {
    bool has = q->xform[0] != 0.0f || q->xform[1] != 0.0f || q->xform[2] != 0.0f || q->xform[3] != 0.0f;
    if (!has) return false;
    *forward = (Homography){{q->xform[0], q->xform[2], q->xform2[0],
                             q->xform[1], q->xform[3], q->xform2[1],
                             q->xform2[2], q->xform2[3], 1.0 + q->xform_w}};
    return true;
}

static bool invert(const Homography *h, Homography *out) {
    const double *m = h->m;
    double c00 = m[4] * m[8] - m[5] * m[7], c01 = m[5] * m[6] - m[3] * m[8], c02 = m[3] * m[7] - m[4] * m[6];
    double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (fabs(det) < 1e-12) return false;
    double inv = 1.0 / det;
    out->m[0] = c00 * inv; out->m[1] = (m[2] * m[7] - m[1] * m[8]) * inv; out->m[2] = (m[1] * m[5] - m[2] * m[4]) * inv;
    out->m[3] = c01 * inv; out->m[4] = (m[0] * m[8] - m[2] * m[6]) * inv; out->m[5] = (m[2] * m[3] - m[0] * m[5]) * inv;
    out->m[6] = c02 * inv; out->m[7] = (m[1] * m[6] - m[0] * m[7]) * inv; out->m[8] = (m[0] * m[4] - m[1] * m[3]) * inv;
    return true;
}

/* Returns the divisor: positive for a point in front of the viewer, through the inverse too. */
static double apply(const Homography *h, double x, double y, double *ox, double *oy) {
    const double *m = h->m;
    double w = m[6] * x + m[7] * y + m[8];
    if (fabs(w) < 1e-9) w = 1e-9;
    *ox = (m[0] * x + m[1] * y + m[2]) / w;
    *oy = (m[3] * x + m[4] * y + m[5]) / w;
    return w;
}

static void raster_quad(KuiAppRec *app, unsigned char *fb, int fw, int fh, float sx, float sy, SDL_Rect scissor,
                        const KuiQuad *q) {
    if (q->w <= 0.0f || q->h <= 0.0f) return;
    Homography forward, inverse;
    bool transformed = quad_homography(q, &forward);
    if (transformed && !invert(&forward, &inverse)) return;
    /* The quad's bounds on screen, in device pixels. */
    double minx = 1e30, miny = 1e30, maxx = -1e30, maxy = -1e30;
    int behind = 0;
    for (int i = 0; i < 4; i++) {
        double x = q->x + ((i & 1) ? q->w : 0.0f), y = q->y + ((i & 2) ? q->h : 0.0f);
        if (transformed && apply(&forward, x, y, &x, &y) <= 1e-9) behind++;
        minx = fmin(minx, x * sx); maxx = fmax(maxx, x * sx);
        miny = fmin(miny, y * sy); maxy = fmax(maxy, y * sy);
    }
    if (behind == 4) return;
    /* A quad that passes the viewer has no far edge on screen. */
    if (behind > 0) minx = miny = 0.0, maxx = fw, maxy = fh;
    int x0 = (int)floor(minx), y0 = (int)floor(miny), x1 = (int)ceil(maxx), y1 = (int)ceil(maxy);
    if (x0 < scissor.x) x0 = scissor.x;
    if (y0 < scissor.y) y0 = scissor.y;
    if (x1 > scissor.x + scissor.w) x1 = scissor.x + scissor.w;
    if (y1 > scissor.y + scissor.h) y1 = scissor.y + scissor.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fw) x1 = fw;
    if (y1 > fh) y1 = fh;
    if (x0 >= x1 || y0 >= y1) return;
    /* A device pixel's size in the quad's own units: the shader's fwidth for a distance field. */
    double scale = 1.0;
    if (transformed) {
        KuiTransform t = {q->xform[0], q->xform[1], q->xform[2], q->xform[3], q->xform2[0],
                          q->xform2[1], q->xform2[2], q->xform2[3], q->xform_w};
        double grows = kui_transform_scale_at(t, q->x + q->w * 0.5, q->y + q->h * 0.5);
        scale = grows > 1e-6 ? 1.0 / grows : 1.0;
    }
    float aa = (float)fmax(scale / ((sx + sy) * 0.5), 0.001);
    bool padded = q->kind < 5;
    float padx = padded ? q->points[4] : 0.0f, pady = padded ? q->points[5] : 0.0f;
    float sw = q->w - 2.0f * padx, sh = q->h - 2.0f * pady;
    float du = fabsf(q->u1 - q->u0) / q->w * aa, dv = fabsf(q->v1 - q->v0) / q->h * aa;
    const KuiClipChain *chain = q->clip_chain > 0 && q->clip_chain < app->clip_chain_count
                                    ? &app->clip_chains[q->clip_chain] : NULL;
    float css_per_pixel = 2.0f / (sx + sy);
    for (int iy = y0; iy < y1; iy++) {
        unsigned char *row = fb + (size_t)iy * (size_t)fw * 4;
        for (int ix = x0; ix < x1; ix++) {
            double sxp = (ix + 0.5) / sx, syp = (iy + 0.5) / sy;
            double qx = sxp, qy = syp;
            if (transformed && apply(&inverse, sxp, syp, &qx, &qy) <= 0.0) continue;
            float rx = (float)(qx - q->x), ry = (float)(qy - q->y);
            if (rx < -1.0f || ry < -1.0f || rx > q->w + 1.0f || ry > q->h + 1.0f) continue;
            float u = q->u0 + (q->u1 - q->u0) * rx / q->w;
            float v = q->v0 + (q->v1 - q->v0) * ry / q->h;
            float lx = rx - padx, ly = ry - pady;
            float c[4];
            shade(app, q, lx, ly, sw, sh, u, v, du, dv, aa, c);
            float a = c[3];
            if (a <= 0.0f) continue;
            if (q->mask[5] > 0.0f) {
                float luma = c[0] * 0.2126f + c[1] * 0.7152f + c[2] * 0.0722f;
                for (int k = 0; k < 3; k++) c[k] = mixf(c[k], luma, q->mask[5]);
            }
            a *= mask_coverage(q, lx, ly, sw, sh);
            if (chain) a *= clip_coverage(chain, (float)sxp, (float)syp, css_per_pixel);
            a = clampf(a, 0.0f, 1.0f);
            if (a <= 0.0f) continue;
            unsigned char *p = row + (size_t)ix * 4;
            for (int k = 0; k < 3; k++) {
                float s = clampf(c[k], 0.0f, 1.0f) * 255.0f;
                p[k] = (unsigned char)(s * a + (float)p[k] * (1.0f - a) + 0.5f);
            }
            p[3] = (unsigned char)(255.0f * a + (float)p[3] * (1.0f - a) + 0.5f);
        }
    }
}

void kui_raster_quads(KuiAppRec *app, unsigned char *pixels, int width, int height, const KuiQuad *quads,
                      int count) {
    if (app == NULL || pixels == NULL || width <= 0 || height <= 0 || app->width <= 0 || app->height <= 0) return;
    float sx = (float)width / (float)app->width, sy = (float)height / (float)app->height;
    for (int i = 0; i < count; i++) {
        const KuiQuad *q = &quads[i];
        if (q->kind < 0 || q->kind > 12) continue;
        SDL_Rect scissor = kui_gpu_scissor(q->clip, (float)app->width, (float)app->height, width, height);
        if (scissor.w <= 0 || scissor.h <= 0) continue;
        raster_quad(app, pixels, width, height, sx, sy, scissor, q);
    }
}
