#version 450
layout(location=0) in vec2 f_local;
layout(location=1) in vec2 f_size;
layout(location=2) in vec4 f_color;
layout(location=3) in vec4 f_color2;
layout(location=4) in vec4 f_radii;
layout(location=5) in vec4 f_border;
layout(location=6) in vec4 f_uv;
layout(location=7) in vec4 f_params;
layout(location=8) in vec4 f_points0;
layout(location=9) in vec4 f_points1;
layout(location=10) in vec4 f_xform;
layout(location=11) noperspective in vec2 f_screen_pos;
layout(location=12) in vec4 f_mask0;
layout(location=13) in vec4 f_mask1;
layout(set=2, binding=0) uniform sampler2D atlas;
layout(set=2, binding=1) uniform sampler2D backdrop;
layout(location=0) out vec4 outputColor;
struct Varyings {
    vec2 local;
    vec2 size;
    vec4 color;
    vec4 color2;
    vec4 radii;
    vec4 border;
    vec4 uv;
    vec4 params;
    vec4 points0;
    vec4 points1;
    vec4 xform;
    vec2 screen_pos;
    vec4 mask0;
    vec4 mask1;
};
float sdRoundBox(vec2 p, vec2 b, vec4 r) {
  // A single CSS corner may extend across the midpoint. Test its own arc quadrant.
  if (max(max(r.x, r.y), max(r.z, r.w)) > min(b.x, b.y)) {
    vec2 tl = p + b, br = b - p;
    if (max(tl.x, tl.y) < r.x) return length(tl - r.x) - r.x;
    if (max(br.x, tl.y) < r.y) return length(vec2(br.x, tl.y) - r.y) - r.y;
    if (max(tl.x, br.y) < r.z) return length(vec2(tl.x, br.y) - r.z) - r.z;
    if (max(br.x, br.y) < r.w) return length(br - r.w) - r.w;
    return max(abs(p.x) - b.x, abs(p.y) - b.y);
  }
  float rx = (p.x < 0.0) ? ((p.y < 0.0) ? r.x : r.z) : ((p.y < 0.0) ? r.y : r.w);
  vec2 q = abs(p) - b + rx;
  return min(max(q.x, q.y), 0.0) + length(max(q, vec2(0.0))) - rx;
}
float gaussianCDF(float x) {
  float t = 1.0 / (1.0 + 0.2316419 * abs(x));
  float tail = 0.39894228 * exp(-0.5 * x * x) * t *
    (0.319381530 + t * (-0.356563782 + t * (1.781477937 + t * (-1.821255978 + t * 1.330274429))));
  return x < 0.0 ? tail : 1.0 - tail;
}
float sdRoundBoxEllipse(vec2 p, vec2 b, vec2 r);
// e: one elliptical radius pair for all four corners (border-radius: 50%), or zero.
float shadowCoverage(vec2 p, vec2 b, vec4 radii, float blur, vec2 e) {
  bool oval = e.x > 0.0 && e.y > 0.0;
  if (blur <= 0.0) {
    float sd = oval ? sdRoundBoxEllipse(p, b, e) : sdRoundBox(p, b, radii);
    return clamp(0.5 - sd / max(fwidth(sd), 0.001), 0.0, 1.0);
  }
  float sigma = max(blur * 0.5, 0.01);
  float lo = max(-b.y, p.y - 3.0 * sigma), hi = min(b.y, p.y + 3.0 * sigma);
  if (hi <= lo) return 0.0;
  const float q[8] = float[8](-0.960289856, -0.796666477, -0.525532410, -0.183434642, 0.183434642, 0.525532410, 0.796666477, 0.960289856);
  const float w[8] = float[8](0.101228536, 0.222381034, 0.313706646, 0.362683783, 0.362683783, 0.313706646, 0.222381034, 0.101228536);
  float sum = 0.0;
  for (int i = 0; i < 8; i++) {
    float y = (lo + hi) * 0.5 + (hi - lo) * 0.5 * q[i];
    float top = y + b.y, bottom = b.y - y;
    float rl = top < radii.x ? radii.x : radii.z, rr = top < radii.y ? radii.y : radii.w;
    float dl = max(rl - (top < radii.x ? top : bottom), 0.0);
    float dr = max(rr - (top < radii.y ? top : bottom), 0.0);
    float left = -b.x + rl - sqrt(max(rl * rl - dl * dl, 0.0));
    float right = b.x - rr + sqrt(max(rr * rr - dr * dr, 0.0));
    if (oval) {
      float d = max(e.y - min(top, bottom), 0.0);
      float span = e.x * sqrt(max(1.0 - d * d / (e.y * e.y), 0.0));
      left = -b.x + e.x - span;
      right = b.x - e.x + span;
    }
    float horizontal = gaussianCDF((p.x - left) / sigma) - gaussianCDF((p.x - right) / sigma);
    float dy = (p.y - y) / sigma;
    sum += w[i] * horizontal * exp(-0.5 * dy * dy) * 0.39894228 / sigma;
  }
  return clamp(sum * (hi - lo) * 0.5, 0.0, 1.0);
}
float periodicT(float v, float p) {
  return (v - p * floor(v / p)) / p;
}
float maskCoverage(Varyings v) {
  vec2 dir = vec2(v.mask0.x, v.mask0.y);
  if (dir.x == 0.0 && dir.y == 0.0) return 1.0;
  float t = dot(v.local / max(v.size, vec2(1.0)) - 0.5, dir) + 0.5;
  float p0 = v.mask0.z;
  float p1 = v.mask0.w;
  float p2 = v.mask1.x;
  if (t <= p0 || t >= p2) return 0.0;
  if (t < p1) return (t - p0) / max(p1 - p0, 0.0001);
  return (p2 - t) / max(p2 - p1, 0.0001);
}
vec4 gradientColor(Varyings v, float t) {
  vec4 a = vec4(v.color.rgb * v.color.a, v.color.a);
  vec4 b = vec4(v.color2.rgb * v.color2.a, v.color2.a);
  float pc = v.uv.z;
  float pd = v.uv.w;
  if (pc <= 0.0 || pc >= 1.0) return mix(a, b, t);
  vec4 c = vec4(v.points0.rgb * v.points0.a, v.points0.a);
  vec4 d = vec4(v.border.rgb * v.border.a, v.border.a);
  // pd == pc is a hard stop: c and d differ, so only pd < pc drops the d segment.
  if (pd < pc || pd >= 1.0) {
    if (t < pc) return mix(a, c, t / pc);
    return mix(c, b, (t - pc) / max(1.0 - pc, 0.0001));
  }
  if (t < pc) return mix(a, c, t / pc);
  if (t < pd) return mix(c, d, (t - pc) / max(pd - pc, 0.0001));
  return mix(d, b, (t - pd) / max(1.0 - pd, 0.0001));
}
// Rounded overflow clips of the batch's ancestors, innermost last. Each
// record holds a padding box (x0, y0, x1, y1) and corner radii in its own
// node space, and that node's transform. count.y is CSS px per device px.
layout(std140, set=3, binding=0) uniform ClipChain {
  vec4 count;
  vec4 rect[8];
  vec4 radii[8];
  vec4 xform[8];
  vec4 xform2[8];
} clips;
float clipCoverage(vec2 p) {
  float cov = 1.0;
  int n = int(clips.count.x + 0.5);
  for (int i = 0; i < 8; i++) {
    if (i >= n) break;
    vec4 t = clips.xform[i];
    vec2 rel = p - clips.xform2[i].xy;
    vec2 q = vec2(t.x * rel.x + t.z * rel.y, t.y * rel.x + t.w * rel.y);
    q /= max(0.000001, 1.0 - dot(q, clips.xform2[i].zw));
    float s = 1.0 / sqrt(max(abs(t.x * t.w - t.y * t.z), 0.000001));
    vec4 r = clips.rect[i];
    vec2 hs = (r.zw - r.xy) * 0.5;
    float d = sdRoundBox(q - r.xy - hs, hs, clips.radii[i]);
    cov *= clamp(0.5 - d * s / clips.count.y, 0.0, 1.0);
  }
  return cov;
}
float sdRoundBoxEllipse(vec2 p, vec2 b, vec2 r) {
  vec2 rr = max(r, vec2(0.0001));
  vec2 q = abs(p) - b + rr;
  float m = min(rr.x, rr.y);
  if (q.x > 0.0 && q.y > 0.0) {
    // The implicit ellipse over its gradient (f / |grad f|): true distance near the arc on both
    // axes. Scaling by the minor radius alone shrank distances along the major axis, which
    // thinned blurred and inset shadows at the ends of an ellipse.
    float l = length(q / rr);
    float g = length(q / (rr * rr));
    return g > 1e-6 ? (l - 1.0) * l / g : -m;
  }
  if (q.x > 0.0) return q.x - rr.x;
  if (q.y > 0.0) return q.y - rr.y;
  return max(q.x, q.y) - m;
}
// Gapped spacing for one space axis: count tiles across size, with the
// leftover distributed equally between them. Returns (u, coverage).
vec2 spaceAxis(float count, float tile, float local, float size) {
  float n = max(1.0, floor(count + 0.5));
  float gap = n > 1.0 ? max((size - n * tile) / (n - 1.0), 0.0) : 0.0;
  float stride = tile + gap;
  float index = floor(local / max(stride, 0.0001));
  float within = local - index * stride;
  float aa = max(fwidth(local), 0.001);
  float cover = clamp((tile - within) / aa + 0.5, 0.0, 1.0) *
                clamp(within / aa + 0.5, 0.0, 1.0);
  return vec2(within / max(tile, 0.0001), cover);
}
// A glyph's coverage at uv, zero outside its own atlas cell so taps never read a neighbour.
float glyphTap(vec2 uv, vec4 cell) {
  if (uv.x < cell.x || uv.y < cell.y || uv.x > cell.z || uv.y > cell.w) return 0.0;
  return texture(atlas, uv).a;
}

float mixBlendSoft(float cb, float cs) {
  float d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : sqrt(max(cb, 0.0));
  return cs <= 0.5 ? cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb)
                   : cb + (2.0 * cs - 1.0) * (d - cb);
}
float mixBlendChannel(float cb, float cs, int m) {
  if (m == 1) return cb * cs;
  if (m == 2) return cb + cs - cb * cs;
  if (m == 3) return cb <= 0.5 ? 2.0 * cb * cs : 1.0 - 2.0 * (1.0 - cb) * (1.0 - cs);
  if (m == 4) return min(cb, cs);
  if (m == 5) return max(cb, cs);
  if (m == 6) return cb <= 0.0 ? 0.0 : (cs >= 1.0 ? 1.0 : min(1.0, cb / max(1.0 - cs, 0.00001)));
  if (m == 7) return cb >= 1.0 ? 1.0 : (cs <= 0.0 ? 0.0 : 1.0 - min(1.0, (1.0 - cb) / max(cs, 0.00001)));
  if (m == 8) return cs <= 0.5 ? 2.0 * cb * cs : 1.0 - 2.0 * (1.0 - cb) * (1.0 - cs);
  if (m == 9) return mixBlendSoft(cb, cs);
  if (m == 10) return abs(cb - cs);
  if (m == 11) return cb + cs - 2.0 * cb * cs;
  return cs;
}
float mixBlendLum(vec3 c) { return dot(c, vec3(0.3, 0.59, 0.11)); }
vec3 mixBlendClip(vec3 c) {
  float l = mixBlendLum(c);
  float n = min(c.x, min(c.y, c.z));
  float x = max(c.x, max(c.y, c.z));
  if (n < 0.0) c = l + (c - l) * l / max(l - n, 0.00001);
  if (x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 0.00001);
  return c;
}
vec3 mixBlendSetLum(vec3 c, float l) { return mixBlendClip(c + (l - mixBlendLum(c))); }
float mixBlendSat(vec3 c) { return max(c.x, max(c.y, c.z)) - min(c.x, min(c.y, c.z)); }
vec3 mixBlendSetSat(vec3 c, float sat) {
  float mn = min(c.x, min(c.y, c.z));
  float mx = max(c.x, max(c.y, c.z));
  float mid = c.x + c.y + c.z - mn - mx;
  bool range = sat > 0.0 && mx > mn;
  float hi = range ? sat : 0.0;
  float md = range ? (mid - mn) * sat / (mx - mn) : 0.0;
  vec3 o = vec3(0.0);
  if (c.x <= c.y && c.x <= c.z) {
    o.x = 0.0; o.y = c.y >= c.z ? hi : md; o.z = c.y >= c.z ? md : hi;
  } else if (c.y <= c.x && c.y <= c.z) {
    o.y = 0.0; o.x = c.x >= c.z ? hi : md; o.z = c.x >= c.z ? md : hi;
  } else {
    o.z = 0.0; o.x = c.x >= c.y ? hi : md; o.y = c.x >= c.y ? md : hi;
  }
  return o;
}
vec3 mixBlend(vec3 cb, vec3 cs, float mode) {
  int m = int(mode + 0.5);
  if (m == 12) return mixBlendSetLum(mixBlendSetSat(cs, mixBlendSat(cb)), mixBlendLum(cb));
  if (m == 13) return mixBlendSetLum(mixBlendSetSat(cb, mixBlendSat(cs)), mixBlendLum(cb));
  if (m == 14) return mixBlendSetLum(cs, mixBlendLum(cb));
  if (m == 15) return mixBlendSetLum(cb, mixBlendLum(cs));
  return vec3(mixBlendChannel(cb.x, cs.x, m), mixBlendChannel(cb.y, cs.y, m),
                mixBlendChannel(cb.z, cs.z, m));
}
vec4 quadColor(Varyings v) {
  int kind = int(v.params.x + 0.5);
  vec2 half_size = v.size * 0.5;
  bool gradient_ellipse = (kind == 1 || kind == 2) && v.points1.z > 0.0;
  bool elliptical = kind == 11 || gradient_ellipse || ((kind == 5 || kind == 9) && v.points0.x > 0.0);
  vec2 ellipse_radii = gradient_ellipse ? v.points1.zw : v.points0.xy;
  float d = elliptical
      ? sdRoundBoxEllipse(v.local - half_size, half_size, ellipse_radii)
      : sdRoundBox(v.local - half_size, half_size, v.radii);
  float inside = clamp(0.5 - d / max(fwidth(d), 0.001), 0.0, 1.0);
  bool msaa = kind == 0 && v.points1.z > 0.5;
  if (msaa) {
    // Path geometry (dashes and dots) is covered by four samples at the
    // standard 4x MSAA positions, offsets from the pixel centre in device px.
    vec2 gx = dFdx(v.local), gy = dFdy(v.local);
    inside = 0.0;
    for (int s = 0; s < 4; s++) {
      vec2 o = s == 0 ? vec2(-0.125, -0.375) : s == 1 ? vec2(0.375, -0.125)
               : s == 2 ? vec2(-0.375, 0.125) : vec2(0.125, 0.375);
      vec2 p = v.local + gx * o.x + gy * o.y;
      float ds = elliptical
          ? sdRoundBoxEllipse(p - half_size, half_size, ellipse_radii)
          : sdRoundBox(p - half_size, half_size, v.radii);
      inside += ds <= 0.0 ? 0.25 : 0.0;
    }
  } else if (inside < 0.999) {
    inside *= 0.99;
  }
  vec4 color = v.color;
  if (kind == 1) {
    float t = dot(v.local / max(v.size, vec2(1.0)) - 0.5, v.params.zw) + 0.5;
    t = v.points1.z <= 0.0 && v.points1.w > 0.0 ? periodicT(t, v.points1.w) : clamp(t, 0.0, 1.0);
    color = gradientColor(v, t);
    color.rgb = color.a > 0.0 ? color.rgb / color.a : vec3(0.0);
  } else if (kind == 2) {
    vec2 center = v.params.zw * v.size;
    float corner_max = max(max(length(center), length(v.size - center)),
                          max(length(vec2(center.x, v.size.y - center.y)),
                              length(vec2(v.size.x - center.x, center.y))));
    int radial_size = int(v.params.y) % 10;
    bool ellipse = v.params.y >= 9.5;
    vec2 near_dist = min(center, v.size - center);
    vec2 far_dist = max(center, v.size - center);
    bool near = radial_size == 1 || radial_size == 2;
    bool corner = radial_size == 0 || radial_size == 2;
    float t;
    if (ellipse) {
      vec2 radii = near ? near_dist : far_dist;
      vec2 normalized = abs(v.local - center) / max(radii, vec2(0.001));
      float ellipse_t = length(normalized) / (corner ? 1.41421356 : 1.0);
      t = v.points1.z <= 0.0 && v.points1.w > 0.0 ? periodicT(ellipse_t, v.points1.w) : clamp(ellipse_t, 0.0, 1.0);
    } else {
      float radius = corner_max;
      if (near) {
        float near_corner = min(min(length(center), length(v.size - center)),
                                min(length(vec2(center.x, v.size.y - center.y)),
                                    length(vec2(v.size.x - center.x, center.y))));
        radius = radial_size == 1 ? min(min(near_dist.x, near_dist.y), min(far_dist.x, far_dist.y)) : near_corner;
        if (radial_size == 1) radius = min(min(center.x, v.size.x - center.x), min(center.y, v.size.y - center.y));
      } else if (radial_size == 3) {
        radius = max(max(center.x, v.size.x - center.x), max(center.y, v.size.y - center.y));
      }
      float dist = length(v.local - center);
      t = v.points1.z <= 0.0 && v.points1.w > 0.0 ? periodicT(dist, v.points1.w) : clamp(dist / max(radius, 1.0), 0.0, 1.0);
    }
    color = gradientColor(v, t);
    color.rgb = color.a > 0.0 ? color.rgb / color.a : vec3(0.0);
  } else if (kind == 3) {
    float blur = v.params.y;
    vec2 core = max(half_size - max(blur * 1.5, 1.0), vec2(0.0));
    bool oval = v.points1.z > 0.0 && v.points1.w > 0.0;
    float s = shadowCoverage(v.local - half_size, core, v.radii, blur, oval ? v.points1.zw : vec2(0.0));
    if (v.border.y == 0.0) return vec4(color.rgb, color.a * s);
    vec2 original = max(core - v.border.x, vec2(0.0));
    vec2 box = v.local - half_size + v.params.zw;
    float outside = oval ? sdRoundBoxEllipse(box, original, max(v.points1.zw - v.border.x, vec2(0.0)))
                         : sdRoundBox(box, original, v.points0);
    return vec4(color.rgb, color.a * s * clamp(outside + 0.5, 0.0, 1.0));
  } else if (kind == 4) {
    bool oval = v.points1.z > 0.0 && v.points1.w > 0.0;
    d = oval ? sdRoundBoxEllipse(v.local - half_size, half_size, v.points1.zw)
             : sdRoundBox(v.local - half_size, half_size, vec4(max(v.radii.x + 0.1, 0.0), max(v.radii.y + 0.1, 0.0), max(v.radii.z + 0.1, 0.0), max(v.radii.w + 0.1, 0.0)));
    // Ring coverage: the outer rounded box minus the inner one, each edge
    // box-filtered over the pixel at its centre. The inner box insets each
    // side by its own width, and its radii shrink by the wider neighbour.
    float aa = max(length(vec2(dFdx(d), dFdy(d))), 0.001);
    vec4 w = max(v.border, vec4(0.0));
    vec2 inner_min = w.xy;
    vec2 inner_max = v.size - w.zw;
    vec2 inner_half = (inner_max - inner_min) * 0.5;
    float hole = 0.0;
    if (inner_half.x > 0.0 && inner_half.y > 0.0) {
      vec2 p = v.local - inner_min - inner_half;
      vec2 inner_r;
      if (p.x <= 0.0) {
        inner_r = p.y <= 0.0 ? vec2(v.radii.x - w.x, v.radii.x - w.y)
                             : vec2(v.radii.z - w.x, v.radii.z - w.w);
      } else {
        inner_r = p.y <= 0.0 ? vec2(v.radii.y - w.z, v.radii.y - w.y)
                             : vec2(v.radii.w - w.z, v.radii.w - w.w);
      }
      if (oval) inner_r = v.points1.zw - vec2(p.x <= 0.0 ? w.x : w.z, p.y <= 0.0 ? w.y : w.w);
      float di = sdRoundBoxEllipse(p, inner_half, max(inner_r, vec2(0.0)));
      hole = clamp(0.5 - di / aa, 0.0, 1.0);
    }
    float outer = clamp(0.5 - d / aa, 0.0, 1.0);
    float keep = 1.0;
    int side = int(v.params.y);
    if (side >= 0 && side < 4 && v.points0.x > 0.0 && v.points0.y > 0.0 && v.points0.z > 0.0 && v.points0.w > 0.0) {
      vec4 aw = v.points0;
      float dl = v.local.x / max(aw.x, 0.0001);
      float dr = (v.size.x - v.local.x) / max(aw.z, 0.0001);
      float dt = v.local.y / max(aw.y, 0.0001);
      float db = (v.size.y - v.local.y) / max(aw.w, 0.0001);
      float d0 = dt - dl, d1 = db - dl;
      float aa0 = max(fwidth(d0), 0.001), aa1 = max(fwidth(d1), 0.001);
      if (side == 0) keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);
      else if (side == 1) {
        d0 = dl - dt; d1 = dr - dt; aa0 = max(fwidth(d0), 0.001); aa1 = max(fwidth(d1), 0.001);
        keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);
      } else if (side == 2) {
        d0 = dt - dr; d1 = db - dr; aa0 = max(fwidth(d0), 0.001); aa1 = max(fwidth(d1), 0.001);
        keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);
      } else {
        d0 = dl - db; d1 = dr - db; aa0 = max(fwidth(d0), 0.001); aa1 = max(fwidth(d1), 0.001);
        keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);
      }
    }
    return vec4(color.rgb, color.a * max(outer - hole, 0.0) * keep);
  } else if (kind == 5) {
    // params.y carries the background tile mode. 0-3 are the legacy
    // no-repeat/repeat/repeat-x/repeat-y codes; above 3, points1.z/w
    // hold the per-axis style (0 repeat, 1 no-repeat, 2 space, 3 round)
    // and params.z/w hold the source tile size for space gaps.
    float mode = v.params.y;
    if (mode > 3.5) {
      int xmode = int(v.points1.z + 0.5);
      int ymode = int(v.points1.w + 0.5);
      vec2 uv;
      float cover = 1.0;
      if (xmode == 2) {
        vec2 axis = spaceAxis(v.uv.z, v.params.z, v.local.x, v.size.x);
        uv.x = axis.x; cover *= axis.y;
      } else if (xmode == 1) {
        uv.x = clamp(v.uv.x, 0.0, 1.0);
      } else {
        uv.x = fract(v.uv.x);
      }
      if (ymode == 2) {
        vec2 axis = spaceAxis(v.uv.w, v.params.w, v.local.y, v.size.y);
        uv.y = axis.x; cover *= axis.y;
      } else if (ymode == 1) {
        uv.y = clamp(v.uv.y, 0.0, 1.0);
      } else {
        uv.y = fract(v.uv.y);
      }
      vec4 tex = texture(atlas, uv);
      vec3 rgb = tex.rgb * color.rgb;
      if (v.points0.z > 0.5) rgb = rgb * v.border.w + v.border.rgb * (1.0 - v.border.w);
      return vec4(rgb, tex.a * color.a * inside * cover);
    }
    vec2 uv = v.uv.xy;
    int repeat = int(v.params.y + 0.5);
    if (repeat == 1) {
      uv = fract(uv);
    } else if (repeat == 2) {
      uv.x = fract(uv.x);
    } else if (repeat == 3) {
      uv.y = fract(uv.y);
    }
    vec4 tex = texture(atlas, uv);
    if (v.points0.w > 0.5 && tex.a > 0.0) tex.rgb /= tex.a;
    vec3 rgb = tex.rgb * color.rgb;
    if (v.points0.z > 0.5) rgb = rgb * v.border.w + v.border.rgb * (1.0 - v.border.w);
    return vec4(rgb, tex.a * color.a * inside);
  } else if (kind == 6) {
    float a = texture(atlas, v.uv.xy).a;
    vec3 ink = v.points0.z > 0.5 ? texture(atlas, v.uv.xy).rgb : color.rgb;
    if (v.points0.w > 1.5) {
      float phase = v.points0.w > 2.5 ? v.local.x / max(0.001, v.size.x) : v.local.y / max(0.001, v.size.y);
      ink = mix(ink, v.color2.rgb, phase);
      color.a = mix(color.a, v.color2.a, phase);
    } else if (v.points0.w > 0.5) ink = mix(ink, v.color2.rgb, v.local.x / max(0.001, v.size.x));
    if (v.points1.x > 0.0 && v.points1.y > 0.0) {
      // -webkit-text-stroke: the band within half the width of the outline, as dilation minus
      // erosion over eight taps. The quad is grown by that half width; cell bounds the glyph.
      vec4 cell = vec4(v.points1.zw, v.mask1.zw);
      vec2 uv = v.uv.xy, dx = vec2(v.points1.x, 0.0), dy = vec2(0.0, v.points1.y);
      vec2 d1 = v.points1.xy * 0.7071, d2 = vec2(d1.x, -d1.y);
      float c = glyphTap(uv, cell);
      float l = glyphTap(uv - dx, cell), r = glyphTap(uv + dx, cell);
      float t = glyphTap(uv - dy, cell), b = glyphTap(uv + dy, cell);
      float e = glyphTap(uv - d1, cell), f = glyphTap(uv + d1, cell);
      float g = glyphTap(uv - d2, cell), h = glyphTap(uv + d2, cell);
      float hi = max(max(max(c, l), max(r, t)), max(max(b, e), max(f, max(g, h))));
      float lo = min(min(min(c, l), min(r, t)), min(min(b, e), min(f, min(g, h))));
      a = hi - lo;
    }
    return vec4(ink, color.a * a);
  } else if (kind == 7 && v.params.z > 0.5) {
    // A slab of a shape: a sloping top and bottom, each with its own ramp, and the share of the
    // pixel column that it covers (shape.c).
    float top = clamp(0.5 + (v.local.y - v.points0.x - v.points0.y * v.local.x) / v.points1.x, 0.0, 1.0);
    float bottom = clamp(0.5 + (v.points0.z + v.points0.w * v.local.x - v.local.y) / v.points1.y, 0.0, 1.0);
    return vec4(color.rgb, color.a * max(top + bottom - 1.0, 0.0) * v.points1.z);
  } else if (kind == 7) {
    vec2 a = v.points0.xy;
    vec2 b = v.points0.zw;
    float radius = v.params.y;
    vec2 pa = v.local - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.000001), 0.0, 1.0);
    float dist = length(pa - ba * h) - radius;
    float cov = clamp(0.5 - dist / max(fwidth(dist), 0.001), 0.0, 1.0);
    return vec4(color.rgb, color.a * cov);
  } else if (kind == 8) {
    vec2 p0 = v.points0.xy;
    vec2 p1 = v.points0.zw;
    vec2 p2 = v.points1.xy;
    vec2 v0 = p1 - p0;
    vec2 v1 = p2 - p0;
    vec2 v2 = v.local - p0;
    float denom = v0.x * v1.y - v1.x * v0.y;
    float a = (v2.x * v1.y - v1.x * v2.y) / denom;
    float b = (v0.x * v2.y - v2.x * v0.y) / denom;
    float c = 1.0 - a - b;
    float m = min(a, min(b, c));
    float cov = smoothstep(-fwidth(m), fwidth(m), m);
    return vec4(color.rgb, color.a * cov);
  } else if (kind == 10) {
    vec2 center = v.params.zw * v.size;
    float angle = atan(v.local.x - center.x, center.y - v.local.y);
    float start = v.params.y;
    float t = fract((angle - start) / 6.283185307179586 + 1.0);
    t = v.points1.z <= 0.0 && v.points1.w > 0.0 ? periodicT(t, v.points1.w) : t;
    color = gradientColor(v, t);
    color.rgb = color.a > 0.0 ? color.rgb / color.a : vec3(0.0);
  } else if (kind == 9) {
    // A negative spread widens the hole past the box, and its corners grow with it.
    float spread = v.border.x;
    vec4 hole = v.radii + step(vec4(0.0001), v.radii) * max(-spread, 0.0);
    vec2 offset = vec2(v.params.z, v.params.w);
    vec2 inner_half = max(half_size - spread, vec2(0.0));
    float d2 = elliptical ? sdRoundBoxEllipse(v.local - half_size - offset, inner_half, max(v.points0.xy - spread, vec2(0.0))) : sdRoundBox(v.local - half_size - offset, inner_half, hole);
    float sharp_shade = clamp(0.5 + d2 / max(fwidth(d2), 0.001), 0.0, 1.0);
    // Chromium widens an inset shadow faster than linearly with its blur: sigma is about
    // blur/2 up to 40, 0.72*blur at 90 and 1.27*blur at 180. The squared term below fits
    // the measured curve (tools/uiverse/inset-shadow-probe.html) at every anchor.
    float inset_sigma = v.params.y * 0.5 * (1.0 + (v.params.y * v.params.y) / 22500.0);
    float blur_shade = gaussianCDF(d2 / max(inset_sigma, 0.01));
    float shade = v.params.y <= 0.0 ? sharp_shade : blur_shade;
    return vec4(color.rgb, color.a * shade * inside);
  } else if (kind == 12) {
    vec2 p = v.local - half_size;
    float r = length(p);
    float ring_d = max(v.points0.x - r, r - v.points0.y);
    float ring = clamp(0.5 - ring_d / max(fwidth(ring_d), 0.001), 0.0, 1.0);
    vec2 d0 = vec2(cos(v.points0.z), sin(v.points0.z));
    vec2 d1 = vec2(cos(v.points0.w), sin(v.points0.w));
    float side0 = d0.x * p.y - d0.y * p.x;
    float side1 = p.x * d1.y - p.y * d1.x;
    float cover0 = clamp(0.5 + side0 / max(fwidth(side0), 0.001), 0.0, 1.0);
    float cover1 = clamp(0.5 + side1 / max(fwidth(side1), 0.001), 0.0, 1.0);
    return vec4(color.rgb, color.a * ring * cover0 * cover1);
  } else if (kind == 13) {
    // Backdrop blur pass: a Gaussian along params.zw, one device pixel per tap, sampled at
    // screen positions and clamped to the node box held in points1.
    vec2 inv = v.points0.yz;
    vec2 lo = v.points1.xy;
    vec2 hi = v.points1.zw;
    vec2 p = v.screen_pos;
    vec2 delta = v.params.zw;
    float sigma = v.params.y;
    vec4 acc = texture(atlas, clamp(p, lo, hi) * inv);
    float total = 1.0;
    if (sigma > 0.01) {
      float reach = min(ceil(3.0 * sigma), 64.0);
      for (int i = 1; i <= 64; i++) {
        float t = float(i);
        if (t > reach) break;
        float w = exp(-0.5 * t * t / (sigma * sigma));
        acc += w * (texture(atlas, clamp(p + delta * t, lo, hi) * inv) +
                    texture(atlas, clamp(p - delta * t, lo, hi) * inv));
        total += 2.0 * w;
      }
    }
    return vec4((acc / total).rgb, 1.0);
  } else if (kind == 15) {
    // Backdrop box downsample: the mean of the scene over one texel of a downsampled blur target.
    // params.y is the box side in full-resolution texels and params.zw the CSS step between them.
    // The taps clamp to the node box, as the blur passes do.
    vec2 inv = v.points0.yz;
    vec2 lo = v.points1.xy;
    vec2 hi = v.points1.zw;
    vec2 stride = v.params.zw;
    int n = int(v.params.y + 0.5);
    vec2 origin = v.screen_pos - stride * (0.5 * float(n) - 0.5);
    vec3 acc = vec3(0.0);
    for (int j = 0; j < n; j++) {
      for (int i = 0; i < n; i++) {
        vec2 q = origin + stride * vec2(float(i), float(j));
        acc += texture(atlas, clamp(q, lo, hi) * inv).rgb;
      }
    }
    return vec4(acc / float(n * n), 1.0);
  } else if (kind == 14) {
    // Backdrop composite: the blurred frame through the colour matrix, inside the rounded box of
    // the node. points1.xy holds the pad that the marker adds around that box. The matrix is
    // row-major: color2.xyz, then color2.w with border.xy, then border.zw with params.z. Its
    // offset is points0.x, points0.w and points1.z.
    vec2 pad = v.points1.xy;
    vec2 box_half = (v.size - 2.0 * pad) * 0.5;
    float box_d = sdRoundBox(v.local - pad - box_half, box_half, v.radii);
    float cover = clamp(0.5 - box_d / max(fwidth(box_d), 0.001), 0.0, 1.0);
    vec3 c = texture(atlas, v.screen_pos * v.points0.yz).rgb;
    vec3 t = vec3(
        dot(c, v.color2.xyz) + v.points0.x,
        dot(c, vec3(v.color2.w, v.border.xy)) + v.points0.w,
        dot(c, vec3(v.border.zw, v.params.z)) + v.points1.z);
    return vec4(clamp(t, 0.0, 1.0), color.a * cover);
  } else if (kind == 18) {
    // Layer blur: a premultiplied Gaussian along params.zw, one tap per step, read at the uv offset in
    // points1.xy. The output is straight, so the blend into a cleared layer leaves it premultiplied.
    vec2 base = v.uv.xy + v.points1.xy;
    vec4 acc = texture(atlas, base);
    float total = 1.0;
    float sigma = v.params.y;
    if (sigma > 0.01) {
      float reach = min(ceil(3.0 * sigma), 64.0);
      for (int i = 1; i <= 64; i++) {
        float t = float(i);
        if (t > reach) break;
        float w = exp(-0.5 * t * t / (sigma * sigma));
        acc += w * (texture(atlas, base + v.params.zw * t) + texture(atlas, base - v.params.zw * t));
        total += 2.0 * w;
      }
    }
    acc /= total;
    return vec4(acc.a > 0.0 ? acc.rgb / acc.a : vec3(0.0), acc.a);
  } else if (kind == 19) {
    // Layer composite: the premultiplied layer as straight colour, for the blend over its parent.
    vec4 s = texture(atlas, v.uv.xy);
    return vec4(s.a > 0.0 ? s.rgb * (1.0 + v.points1.x) / s.a : vec3(0.0), s.a * color.a);
  } else if (kind == 20) {
    // Shadow: the Gaussian of the layer alpha along params.zw, tinted with the shadow colour.
    float sigma = v.params.y;
    float a = texture(atlas, v.uv.xy).a;
    float total = 1.0;
    if (sigma > 0.01) {
      float reach = min(ceil(3.0 * sigma), 64.0);
      for (int i = 1; i <= 64; i++) {
        float t = float(i);
        if (t > reach) break;
        float w = exp(-0.5 * t * t / (sigma * sigma));
        a += w * (texture(atlas, v.uv.xy + v.params.zw * t).a + texture(atlas, v.uv.xy - v.params.zw * t).a);
        total += 2.0 * w;
      }
    }
    return vec4(color.rgb, color.a * a / total);
  } else if (kind == 21) {
    // Layer downsample: the mean of a factor x factor block of the premultiplied layer. params.y is the
    // factor, points0.xy the target texels and points0.zw the source texels.
    int n = int(v.params.y + 0.5);
    vec2 cell = floor(v.uv.xy * v.points0.xy) * float(n);
    vec4 acc = vec4(0.0);
    for (int j = 0; j < 32; j++) {
      if (j >= n) break;
      for (int i = 0; i < 32; i++) {
        if (i >= n) break;
        vec2 q = cell + vec2(float(i), float(j)) + 0.5;
        acc += texture(atlas, q / v.points0.zw);
      }
    }
    acc /= float(n * n);
    return vec4(acc.a > 0.0 ? acc.rgb / acc.a : vec3(0.0), acc.a);
  } else if (kind == 23) {
    // Mixed layer composite: blend the isolated layer with the parent snapshot behind it.
    vec4 s = texture(atlas, v.uv.xy);
    vec3 cs = s.a > 0.0 ? s.rgb / s.a : vec3(0.0);
    cs = clamp(cs * (1.0 + v.points1.x), 0.0, 1.0);
    vec2 uv = clamp((v.screen_pos - v.params.zw) * v.points1.zw, 0.0, 1.0);
    vec4 b = texture(backdrop, uv);
    float ab = clamp(b.a, 0.0, 1.0);
    vec3 cb = ab > 0.0 ? b.rgb / ab : vec3(0.0);
    vec3 outC = (1.0 - ab) * cs + ab * mixBlend(cb, cs, v.points1.y);
    return vec4(outC, s.a * color.a);
  }
  return vec4(color.rgb, color.a * inside);
}
// Display P3 and sRGB share a transfer curve. Convert before source-over
// and once back to sRGB at presentation. Filter textures stay in scene space.
float linearChannel(float c) {
  return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
float encodedChannel(float c) {
  return c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}
vec3 displaySpace(vec3 rgb, bool toP3) {
  vec3 v = vec3(linearChannel(rgb.r), linearChannel(rgb.g), linearChannel(rgb.b));
  vec3 c = toP3 ? vec3(dot(v, vec3(0.822462, 0.177538, 0.0)),
                            dot(v, vec3(0.033194, 0.966806, 0.0)),
                            dot(v, vec3(0.017083, 0.072397, 0.910520)))
                  : vec3(dot(v, vec3(1.224940, -0.224940, 0.0)),
                            dot(v, vec3(-0.042057, 1.042057, 0.0)),
                            dot(v, vec3(-0.019638, -0.078636, 1.098274)));
  return clamp(vec3(encodedChannel(c.r), encodedChannel(c.g), encodedChannel(c.b)), 0.0, 1.0);
}
layout(std140, set=3, binding=1) uniform SvgParams {
  vec4 matrix[5];
  vec4 a;
  vec4 b;
  vec4 c;
  vec4 d;
  vec4 color;
} svg;
float svgNoise(vec2 nv, float chan) {
  vec2 fl = floor(nv);
  vec2 fr = nv - fl;
  vec2 sm = fr * fr * (3.0 - 2.0 * fr);
  int ix0 = int(fl.x + 1024.0) & 255;
  int ix1 = int(fl.x + 1025.0) & 255;
  int iy0 = int(fl.y);
  int iy1 = iy0 + 1;
  float s0 = texture(atlas, vec2((float(ix0) + 0.5) * 0.00390625, 0.9)).r;
  float s1 = texture(atlas, vec2((float(ix1) + 0.5) * 0.00390625, 0.9)).r;
  int sel0 = int(floor(s0 * 255.0 + 0.5));
  int sel1 = int(floor(s1 * 255.0 + 0.5));
  int b00 = (sel0 + iy0) & 255;
  int b10 = (sel1 + iy0) & 255;
  int b01 = (sel0 + iy1) & 255;
  int b11 = (sel1 + iy1) & 255;
  float row = chan * 0.2;
  vec4 l00 = texture(atlas, vec2((float(b00) + 0.5) * 0.00390625, row));
  vec4 l10 = texture(atlas, vec2((float(b10) + 0.5) * 0.00390625, row));
  vec4 l01 = texture(atlas, vec2((float(b01) + 0.5) * 0.00390625, row));
  vec4 l11 = texture(atlas, vec2((float(b11) + 0.5) * 0.00390625, row));
  vec2 g00 = (l00.ga + l00.rb * 0.00390625) * 2.0 - 1.0;
  vec2 g10 = (l10.ga + l10.rb * 0.00390625) * 2.0 - 1.0;
  vec2 g01 = (l01.ga + l01.rb * 0.00390625) * 2.0 - 1.0;
  vec2 g11 = (l11.ga + l11.rb * 0.00390625) * 2.0 - 1.0;
  float u0 = dot(g00, fr);
  float v0 = dot(g10, fr - vec2(1.0, 0.0));
  float a = mix(u0, v0, sm.x);
  float v1 = dot(g11, fr - vec2(1.0, 1.0));
  float u1 = dot(g01, fr - vec2(0.0, 1.0));
  float b = mix(u1, v1, sm.x);
  return mix(a, b, sm.y);
}
vec4 svgPrimitive(Varyings v) {
  int kind = int(v.params.x + 0.5);
  if (kind == 24) {
    vec4 s = texture(atlas, v.uv.xy);
    float a = s.a;
    vec3 enc = a > 0.0 ? s.rgb / a : vec3(0.0);
    return vec4(linearChannel(enc.r), linearChannel(enc.g), linearChannel(enc.b), a);
  }
  if (kind == 25) {
    float a = texture(atlas, v.uv.xy).a;
    return vec4(0.0, 0.0, 0.0, a);
  }
  if (kind == 32) {
    vec4 s = texture(atlas, v.uv.xy);
    return vec4(s.a > 0.0 ? s.rgb / s.a : vec3(0.0), s.a);
  }
  if (kind == 26) {
    vec4 s = texture(atlas, v.uv.xy);
    float a = s.a;
    vec3 c = a > 0.0 ? s.rgb / a : vec3(0.0);
    vec4 m0 = svg.matrix[0], m1 = svg.matrix[1], m2 = svg.matrix[2];
    vec4 m3 = svg.matrix[3], m4 = svg.matrix[4];
    float r = m0.x * c.r + m0.y * c.g + m0.z * c.b + m0.w * a + m1.x;
    float g = m1.y * c.r + m1.z * c.g + m1.w * c.b + m2.x * a + m2.y;
    float b = m2.z * c.r + m2.w * c.g + m3.x * c.b + m3.y * a + m3.z;
    float oa = m3.w * c.r + m4.x * c.g + m4.y * c.b + m4.z * a + m4.w;
    r = clamp(r, 0.0, 1.0); g = clamp(g, 0.0, 1.0); b = clamp(b, 0.0, 1.0);
    oa = clamp(oa, 0.0, 1.0);
    return vec4(r, g, b, oa);
  }
  if (kind == 27) {
    vec2 nv = (floor((v.screen_pos - svg.c.xy) * svg.b.x) + vec2(1.0, 1.0)) * svg.a.xy * svg.b.y;
    int octaves = int(svg.a.z + 0.5);
    vec4 col = vec4(0.0);
    float ratio = 1.0;
    for (int o = 0; o < 16; o++) {
      if (o >= octaves) break;
      vec4 n = vec4(svgNoise(nv, 0.5), svgNoise(nv, 1.5),
                        svgNoise(nv, 2.5), svgNoise(nv, 3.5));
      if (int(svg.a.w + 0.5) != 0) n = abs(n);
      col += n * ratio;
      nv *= 2.0;
      ratio *= 0.5;
    }
    if (int(svg.a.w + 0.5) == 0) col = col * 0.5 + 0.5;
    col = clamp(col, 0.0, 1.0);
    return vec4(col.rgb, col.a);
  }
  if (kind == 28) {
    vec4 t = texture(backdrop, v.uv.xy);
    vec3 tc = t.a > 0.0 ? t.rgb / t.a : vec3(0.0);
    int xc = int(svg.b.x + 0.5), yc = int(svg.b.y + 0.5);
    float xv = xc == 0 ? tc.r : xc == 1 ? tc.g : xc == 2 ? tc.b : t.a;
    float yv = yc == 0 ? tc.r : yc == 1 ? tc.g : yc == 2 ? tc.b : t.a;
    vec2 uv = v.uv.xy + vec2((xv - 0.5) * svg.a.x, (yv - 0.5) * svg.a.y);
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return vec4(0.0);
    vec4 s = texture(atlas, uv);
    return vec4(s.a > 0.0 ? s.rgb / s.a : vec3(0.0), s.a);
  }
  if (kind == 29) {
    vec2 px = 1.0 / max(svg.b.xy, vec2(1.0));
    vec2 uv = v.uv.xy;
    float m0 = 0.0, m1 = 0.0, m2 = 0.0, m3 = 0.0, m4 = 0.0;
    float m5 = 0.0, m6 = 0.0, m7 = 0.0, m8 = 0.0;
    for (int dy = -1; dy <= 1; dy++) {
      for (int dx = -1; dx <= 1; dx++) {
        vec2 q = uv + vec2(float(dx), float(dy)) * px;
        float a = 0.0;
        if (q.x >= 0.0 && q.y >= 0.0 && q.x <= 1.0 && q.y <= 1.0)
          a = texture(atlas, q).a;
        int at = (dy + 1) * 3 + (dx + 1);
        if (at == 0) m0 = a; else if (at == 1) m1 = a; else if (at == 2) m2 = a;
        else if (at == 3) m3 = a; else if (at == 4) m4 = a; else if (at == 5) m5 = a;
        else if (at == 6) m6 = a; else if (at == 7) m7 = a; else m8 = a;
      }
    }
    float sx = (-m0 + m2 - 2.0 * m3 + 2.0 * m5 - m6 + m8) * 0.25;
    float sy = (-m0 - 2.0 * m1 - m2 + m6 + 2.0 * m7 + m8) * 0.25;
    vec3 n = normalize(vec3(-sx * svg.a.x, -sy * svg.a.x, 1.0));
    vec3 l = normalize(svg.c.xyz);
    vec3 h = normalize(l + vec3(0.0, 0.0, 1.0));
    float d = max(dot(n, h), 0.0);
    float scale = clamp(svg.a.y * pow(d, svg.a.z), 0.0, 1.0);
    vec3 outC = clamp(svg.color.rgb * scale, 0.0, 1.0);
    float oa = max(outC.r, max(outC.g, outC.b));
    return vec4(oa > 0.0 ? outC / oa : vec3(0.0), oa);
  }
  if (kind == 30) {
    vec4 s = texture(atlas, v.uv.xy);
    vec4 b = texture(backdrop, v.uv.xy);
    float as = clamp(s.a, 0.0, 1.0), ab = clamp(b.a, 0.0, 1.0);
    vec3 cs = as > 0.0 ? s.rgb / as : vec3(0.0);
    vec3 cb = ab > 0.0 ? b.rgb / ab : vec3(0.0);
    vec3 mixed = mixBlend(cb, cs, svg.a.x);
    vec3 outP = (1.0 - ab) * s.rgb + (1.0 - as) * b.rgb + as * ab * mixed;
    float oa = as + ab - as * ab;
    return vec4(oa > 0.0 ? outP / oa : vec3(0.0), oa);
  }
  if (kind == 31) {
    vec4 s = texture(atlas, v.uv.xy);
    vec4 b = texture(backdrop, v.uv.xy);
    vec4 r = svg.a.x * s * b + svg.a.y * s + svg.a.z * b + svg.a.w;
    r = clamp(r, 0.0, 1.0);
    r.rgb = min(r.rgb, vec3(r.a));
    return vec4(r.a > 0.0 ? r.rgb / r.a : vec3(0.0), r.a);
  }
  if (kind == 33) {
    vec4 s = texture(atlas, v.uv.xy);
    float a = s.a;
    vec3 lin = a > 0.0 ? s.rgb / a : vec3(0.0);
    return vec4(encodedChannel(lin.r), encodedChannel(lin.g), encodedChannel(lin.b), a * v.color.a);
  }
  return vec4(0.0);
}
vec4 shade(Varyings v) {

  if (v.params.x >= 24.0) {
    vec4 sc = svgPrimitive(v);
    return vec4(sc.rgb, sc.a * clipCoverage(v.screen_pos) * maskCoverage(v));
  }
  if (v.params.x == 22.0) return vec4(displaySpace(texture(atlas, v.uv.xy).rgb, false), 1.0);
  vec4 color = quadColor(v);
  // filter: grayscale(g) toward Rec. 709 luma, carried in mask1.y.
  if (v.mask1.y > 0.0) color.rgb = mix(color.rgb, vec3(dot(color.rgb, vec3(0.2126, 0.7152, 0.0722))), v.mask1.y);
  if (clips.count.z > 0.5 && v.params.x < 13.0) color.rgb = displaySpace(color.rgb, true);
  return vec4(color.rgb, color.a * clipCoverage(v.screen_pos) * maskCoverage(v));
}
void main() {
    Varyings v = Varyings(f_local, f_size, f_color, f_color2, f_radii, f_border, f_uv, f_params, f_points0, f_points1, f_xform, f_screen_pos, f_mask0, f_mask1);
    outputColor = shade(v);
}
