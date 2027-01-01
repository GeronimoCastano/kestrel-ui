#include "../internal.h"

#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "shaders/quad_spirv.h"
#if defined(SDL_PLATFORM_MACOS)
#include <malloc/malloc.h>
#endif

#define KUI_INSTANCE_FLOATS 52
#define KUI_INSTANCE_BYTES (KUI_INSTANCE_FLOATS * sizeof(float))
#define KUI_INITIAL_QUADS 1024
/* The instance buffer doubles from KUI_INITIAL_QUADS up to this many quads. */
#define KUI_MAX_INSTANCES (1 << 20)
static bool resize_instance_buffer(KuiAppRec *app, int needed);

static const char *kVertexMSL =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct Instance {\n"
    "  float4 rect [[attribute(0)]];\n"
    "  float4 color [[attribute(1)]];\n"
    "  float4 radii [[attribute(2)]];\n"
    "  float4 border [[attribute(3)]];\n"
    "  float4 uv [[attribute(4)]];\n"
    "  float4 params [[attribute(5)]];\n"
    "  float4 color2 [[attribute(6)]];\n"
    "  float4 points0 [[attribute(7)]];\n"
    "  float4 points1 [[attribute(8)]];\n"
    "  float4 xform [[attribute(9)]];\n"
    "  float4 mask0 [[attribute(10)]];\n"
    "  float4 mask1 [[attribute(11)]];\n"
    "  float4 xform2 [[attribute(12)]];\n"
    "};\n"
    "struct VOut {\n"
    "  float4 position [[position]];\n"
    "  float2 local [[user(locn0)]];\n"
    "  float2 size [[user(locn1)]];\n"
    "  float4 color [[user(locn2)]];\n"
    "  float4 color2 [[user(locn3)]];\n"
    "  float4 radii [[user(locn4)]];\n"
    "  float4 border [[user(locn5)]];\n"
    "  float4 uv [[user(locn6)]];\n"
    "  float4 params [[user(locn7)]];\n"
    "  float4 points0 [[user(locn8)]];\n"
    "  float4 points1 [[user(locn9)]];\n"
    "  float4 xform [[user(locn10)]];\n"
    "  float2 screen_pos [[user(locn11), center_no_perspective]];\n"
    "  float4 mask0 [[user(locn12)]];\n"
    "  float4 mask1 [[user(locn13)]];\n"
    "};\n"
    "vertex VOut vmain(uint vid [[vertex_id]], Instance inst [[stage_in]],\n"
    "                  constant float4 &view [[buffer(0)]]) {\n"
    "  float2 corners[6] = { float2(0,0), float2(1,0), float2(0,1),\n"
    "                        float2(1,0), float2(1,1), float2(0,1) };\n"
    "  float2 c = corners[vid];\n"
    "  float2 pad = (inst.params.x < 4.5) ? inst.points1.xy : float2(0.0);\n"
    "  float2 pos = inst.rect.xy + c * inst.rect.zw;\n"
    "  float W = 1.0;\n"
    "  if (inst.xform.x != 0.0 || inst.xform.y != 0.0 || inst.xform.z != 0.0 || inst.xform.w != 0.0) {\n"
    "    float4 m = inst.xform, t = inst.xform2;\n"
    "    W = t.z * pos.x + t.w * pos.y + 1.0;\n"
    "    pos = float2(m.x * pos.x + m.z * pos.y + t.x, m.y * pos.x + m.w * pos.y + t.y) / W;\n"
    "  }\n"
    "  VOut out;\n"
    "  out.position = float4(((pos.x - view.z) / view.x * 2.0 - 1.0) * W, (1.0 - (pos.y - view.w) / view.y * 2.0) * W, 0.0, W);\n"
    "  out.local = c * inst.rect.zw - pad;\n"
    "  out.size = inst.rect.zw - 2.0 * pad;\n"
    "  out.color = inst.color;\n"
    "  out.color2 = inst.color2;\n"
    "  out.radii = inst.radii;\n"
    "  out.border = inst.border;\n"
    "  out.uv = float4(mix(inst.uv.xy, inst.uv.zw, c), inst.uv.z, inst.uv.w);\n"
    "  out.params = inst.params;\n"
    "  out.points0 = inst.points0;\n"
    "  out.points1 = inst.points1;\n"
    "  out.xform = inst.xform;\n"
    "  out.mask0 = inst.mask0;\n"
    "  out.mask1 = inst.mask1;\n"
    "  out.screen_pos = pos;\n"
    "  return out;\n"
    "}\n";

static const char *kFragmentMSL =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct VOut {\n"
    "  float4 position [[position]];\n"
    "  float2 local [[user(locn0)]];\n"
    "  float2 size [[user(locn1)]];\n"
    "  float4 color [[user(locn2)]];\n"
    "  float4 color2 [[user(locn3)]];\n"
    "  float4 radii [[user(locn4)]];\n"
    "  float4 border [[user(locn5)]];\n"
    "  float4 uv [[user(locn6)]];\n"
    "  float4 params [[user(locn7)]];\n"
    "  float4 points0 [[user(locn8)]];\n"
    "  float4 points1 [[user(locn9)]];\n"
    "  float4 xform [[user(locn10)]];\n"
    "  float2 screen_pos [[user(locn11), center_no_perspective]];\n"
    "  float4 mask0 [[user(locn12)]];\n"
    "  float4 mask1 [[user(locn13)]];\n"
    "};\n"
    "float sdRoundBox(float2 p, float2 b, float4 r) {\n"
    "  // A single CSS corner may extend across the midpoint. Test its own arc quadrant.\n"
    "  if (max(max(r.x, r.y), max(r.z, r.w)) > min(b.x, b.y)) {\n"
    "    float2 tl = p + b, br = b - p;\n"
    "    if (max(tl.x, tl.y) < r.x) return length(tl - r.x) - r.x;\n"
    "    if (max(br.x, tl.y) < r.y) return length(float2(br.x, tl.y) - r.y) - r.y;\n"
    "    if (max(tl.x, br.y) < r.z) return length(float2(tl.x, br.y) - r.z) - r.z;\n"
    "    if (max(br.x, br.y) < r.w) return length(br - r.w) - r.w;\n"
    "    return max(abs(p.x) - b.x, abs(p.y) - b.y);\n"
    "  }\n"
    "  float rx = (p.x < 0.0) ? ((p.y < 0.0) ? r.x : r.z) : ((p.y < 0.0) ? r.y : r.w);\n"
    "  float2 q = abs(p) - b + rx;\n"
    "  return min(max(q.x, q.y), 0.0) + length(max(q, float2(0.0))) - rx;\n"
    "}\n"
    "float gaussianCDF(float x) {\n"
    "  float t = 1.0 / (1.0 + 0.2316419 * abs(x));\n"
    "  float tail = 0.39894228 * exp(-0.5 * x * x) * t *\n"
    "    (0.319381530 + t * (-0.356563782 + t * (1.781477937 + t * (-1.821255978 + t * 1.330274429))));\n"
    "  return x < 0.0 ? tail : 1.0 - tail;\n"
    "}\n"
    "float sdRoundBoxEllipse(float2 p, float2 b, float2 r);\n"
    "// e: one elliptical radius pair for all four corners (border-radius: 50%), or zero.\n"
    "float shadowCoverage(float2 p, float2 b, float4 radii, float blur, float2 e) {\n"
    "  bool oval = e.x > 0.0 && e.y > 0.0;\n"
    "  if (blur <= 0.0) {\n"
    "    float sd = oval ? sdRoundBoxEllipse(p, b, e) : sdRoundBox(p, b, radii);\n"
    "    return clamp(0.5 - sd / max(fwidth(sd), 0.001), 0.0, 1.0);\n"
    "  }\n"
    "  float sigma = max(blur * 0.5, 0.01);\n"
    "  float lo = max(-b.y, p.y - 3.0 * sigma), hi = min(b.y, p.y + 3.0 * sigma);\n"
    "  if (hi <= lo) return 0.0;\n"
    "  const float q[8] = {-0.960289856, -0.796666477, -0.525532410, -0.183434642, 0.183434642, 0.525532410, 0.796666477, 0.960289856};\n"
    "  const float w[8] = {0.101228536, 0.222381034, 0.313706646, 0.362683783, 0.362683783, 0.313706646, 0.222381034, 0.101228536};\n"
    "  float sum = 0.0;\n"
    "  for (int i = 0; i < 8; i++) {\n"
    "    float y = (lo + hi) * 0.5 + (hi - lo) * 0.5 * q[i];\n"
    "    float top = y + b.y, bottom = b.y - y;\n"
    "    float rl = top < radii.x ? radii.x : radii.z, rr = top < radii.y ? radii.y : radii.w;\n"
    "    float dl = max(rl - (top < radii.x ? top : bottom), 0.0);\n"
    "    float dr = max(rr - (top < radii.y ? top : bottom), 0.0);\n"
    "    float left = -b.x + rl - sqrt(max(rl * rl - dl * dl, 0.0));\n"
    "    float right = b.x - rr + sqrt(max(rr * rr - dr * dr, 0.0));\n"
    "    if (oval) {\n"
    "      float d = max(e.y - min(top, bottom), 0.0);\n"
    "      float span = e.x * sqrt(max(1.0 - d * d / (e.y * e.y), 0.0));\n"
    "      left = -b.x + e.x - span;\n"
    "      right = b.x - e.x + span;\n"
    "    }\n"
    "    float horizontal = gaussianCDF((p.x - left) / sigma) - gaussianCDF((p.x - right) / sigma);\n"
    "    float dy = (p.y - y) / sigma;\n"
    "    sum += w[i] * horizontal * exp(-0.5 * dy * dy) * 0.39894228 / sigma;\n"
    "  }\n"
    "  return clamp(sum * (hi - lo) * 0.5, 0.0, 1.0);\n"
    "}\n"
    "float periodicT(float v, float p) {\n"
    "  return (v - p * floor(v / p)) / p;\n"
    "}\n"
    "float maskCoverage(VOut in) {\n"
    "  float2 dir = float2(in.mask0.x, in.mask0.y);\n"
    "  if (dir.x == 0.0 && dir.y == 0.0) return 1.0;\n"
    "  float t = dot(in.local / max(in.size, float2(1.0)) - 0.5, dir) + 0.5;\n"
    "  float p0 = in.mask0.z;\n"
    "  float p1 = in.mask0.w;\n"
    "  float p2 = in.mask1.x;\n"
    "  if (t <= p0 || t >= p2) return 0.0;\n"
    "  if (t < p1) return (t - p0) / max(p1 - p0, 0.0001);\n"
    "  return (p2 - t) / max(p2 - p1, 0.0001);\n"
    "}\n"
    "float4 gradientColor(VOut in, float t) {\n"
    "  float4 a = float4(in.color.rgb * in.color.a, in.color.a);\n"
    "  float4 b = float4(in.color2.rgb * in.color2.a, in.color2.a);\n"
    "  float pc = in.uv.z;\n"
    "  float pd = in.uv.w;\n"
    "  if (pc <= 0.0 || pc >= 1.0) return mix(a, b, t);\n"
    "  float4 c = float4(in.points0.rgb * in.points0.a, in.points0.a);\n"
    "  float4 d = float4(in.border.rgb * in.border.a, in.border.a);\n"
    "  // pd == pc is a hard stop: c and d differ, so only pd < pc drops the d segment.\n"
    "  if (pd < pc || pd >= 1.0) {\n"
    "    if (t < pc) return mix(a, c, t / pc);\n"
    "    return mix(c, b, (t - pc) / max(1.0 - pc, 0.0001));\n"
    "  }\n"
    "  if (t < pc) return mix(a, c, t / pc);\n"
    "  if (t < pd) return mix(c, d, (t - pc) / max(pd - pc, 0.0001));\n"
    "  return mix(d, b, (t - pd) / max(1.0 - pd, 0.0001));\n"
    "}\n"
    "// Rounded overflow clips of the batch's ancestors, innermost last. Each\n"
    "// record holds a padding box (x0, y0, x1, y1) and corner radii in its own\n"
    "// node space, and that node's transform. count.y is CSS px per device px.\n"
    "struct ClipChain {\n"
    "  float4 count;\n"
    "  float4 rect[8];\n"
    "  float4 radii[8];\n"
    "  float4 xform[8];\n"
    "  float4 xform2[8];\n"
    "};\n"
    "float clipCoverage(float2 p, constant ClipChain &clips) {\n"
    "  float cov = 1.0;\n"
    "  int n = int(clips.count.x + 0.5);\n"
    "  for (int i = 0; i < 8; i++) {\n"
    "    if (i >= n) break;\n"
    "    float4 t = clips.xform[i];\n"
    "    float2 rel = p - clips.xform2[i].xy;\n"
    "    float2 q = float2(t.x * rel.x + t.z * rel.y, t.y * rel.x + t.w * rel.y);\n"
    "    q /= max(0.000001, 1.0 - dot(q, clips.xform2[i].zw));\n"
    "    float s = 1.0 / sqrt(max(abs(t.x * t.w - t.y * t.z), 0.000001));\n"
    "    float4 r = clips.rect[i];\n"
    "    float2 hs = (r.zw - r.xy) * 0.5;\n"
    "    float d = sdRoundBox(q - r.xy - hs, hs, clips.radii[i]);\n"
    "    cov *= clamp(0.5 - d * s / clips.count.y, 0.0, 1.0);\n"
    "  }\n"
    "  return cov;\n"
    "}\n"
    "float sdRoundBoxEllipse(float2 p, float2 b, float2 r) {\n"
    "  float2 rr = max(r, float2(0.0001));\n"
    "  float2 q = abs(p) - b + rr;\n"
    "  float m = min(rr.x, rr.y);\n"
    "  if (q.x > 0.0 && q.y > 0.0) {\n"
    "    // The implicit ellipse over its gradient (f / |grad f|): true distance near the arc on both\n"
    "    // axes. Scaling by the minor radius alone shrank distances along the major axis, which\n"
    "    // thinned blurred and inset shadows at the ends of an ellipse.\n"
    "    float l = length(q / rr);\n"
    "    float g = length(q / (rr * rr));\n"
    "    return g > 1e-6 ? (l - 1.0) * l / g : -m;\n"
    "  }\n"
    "  if (q.x > 0.0) return q.x - rr.x;\n"
    "  if (q.y > 0.0) return q.y - rr.y;\n"
    "  return max(q.x, q.y) - m;\n"
    "}\n"
    "// Gapped spacing for one space axis: count tiles across size, with the\n"
    "// leftover distributed equally between them. Returns (u, coverage).\n"
    "float2 spaceAxis(float count, float tile, float local, float size) {\n"
    "  float n = max(1.0, floor(count + 0.5));\n"
    "  float gap = n > 1.0 ? max((size - n * tile) / (n - 1.0), 0.0) : 0.0;\n"
    "  float stride = tile + gap;\n"
    "  float index = floor(local / max(stride, 0.0001));\n"
    "  float within = local - index * stride;\n"
    "  float aa = max(fwidth(local), 0.001);\n"
    "  float cover = clamp((tile - within) / aa + 0.5, 0.0, 1.0) *\n"
    "                clamp(within / aa + 0.5, 0.0, 1.0);\n"
    "  return float2(within / max(tile, 0.0001), cover);\n"
    "}\n"
    "// A glyph's coverage at uv, zero outside its own atlas cell so taps never read a neighbour.\n"
    "float glyphTap(float2 uv, float4 cell, texture2d<float> atlas, sampler samp) {\n"
    "  if (uv.x < cell.x || uv.y < cell.y || uv.x > cell.z || uv.y > cell.w) return 0.0;\n"
    "  return atlas.sample(samp, uv).a;\n"
    "}\n"
    "\n"
    "float mixBlendSoft(float cb, float cs) {\n"
    "  float d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : sqrt(max(cb, 0.0));\n"
    "  return cs <= 0.5 ? cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb)\n"
    "                   : cb + (2.0 * cs - 1.0) * (d - cb);\n"
    "}\n"
    "float mixBlendChannel(float cb, float cs, int m) {\n"
    "  if (m == 1) return cb * cs;\n"
    "  if (m == 2) return cb + cs - cb * cs;\n"
    "  if (m == 3) return cb <= 0.5 ? 2.0 * cb * cs : 1.0 - 2.0 * (1.0 - cb) * (1.0 - cs);\n"
    "  if (m == 4) return min(cb, cs);\n"
    "  if (m == 5) return max(cb, cs);\n"
    "  if (m == 6) return cb <= 0.0 ? 0.0 : (cs >= 1.0 ? 1.0 : min(1.0, cb / max(1.0 - cs, 0.00001)));\n"
    "  if (m == 7) return cb >= 1.0 ? 1.0 : (cs <= 0.0 ? 0.0 : 1.0 - min(1.0, (1.0 - cb) / max(cs, 0.00001)));\n"
    "  if (m == 8) return cs <= 0.5 ? 2.0 * cb * cs : 1.0 - 2.0 * (1.0 - cb) * (1.0 - cs);\n"
    "  if (m == 9) return mixBlendSoft(cb, cs);\n"
    "  if (m == 10) return abs(cb - cs);\n"
    "  if (m == 11) return cb + cs - 2.0 * cb * cs;\n"
    "  return cs;\n"
    "}\n"
    "float mixBlendLum(float3 c) { return dot(c, float3(0.3, 0.59, 0.11)); }\n"
    "float3 mixBlendClip(float3 c) {\n"
    "  float l = mixBlendLum(c);\n"
    "  float n = min(c.x, min(c.y, c.z));\n"
    "  float x = max(c.x, max(c.y, c.z));\n"
    "  if (n < 0.0) c = l + (c - l) * l / max(l - n, 0.00001);\n"
    "  if (x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 0.00001);\n"
    "  return c;\n"
    "}\n"
    "float3 mixBlendSetLum(float3 c, float l) { return mixBlendClip(c + (l - mixBlendLum(c))); }\n"
    "float mixBlendSat(float3 c) { return max(c.x, max(c.y, c.z)) - min(c.x, min(c.y, c.z)); }\n"
    "float3 mixBlendSetSat(float3 c, float sat) {\n"
    "  float mn = min(c.x, min(c.y, c.z));\n"
    "  float mx = max(c.x, max(c.y, c.z));\n"
    "  float mid = c.x + c.y + c.z - mn - mx;\n"
    "  bool range = sat > 0.0 && mx > mn;\n"
    "  float hi = range ? sat : 0.0;\n"
    "  float md = range ? (mid - mn) * sat / (mx - mn) : 0.0;\n"
    "  float3 o = float3(0.0);\n"
    "  if (c.x <= c.y && c.x <= c.z) {\n"
    "    o.x = 0.0; o.y = c.y >= c.z ? hi : md; o.z = c.y >= c.z ? md : hi;\n"
    "  } else if (c.y <= c.x && c.y <= c.z) {\n"
    "    o.y = 0.0; o.x = c.x >= c.z ? hi : md; o.z = c.x >= c.z ? md : hi;\n"
    "  } else {\n"
    "    o.z = 0.0; o.x = c.x >= c.y ? hi : md; o.y = c.x >= c.y ? md : hi;\n"
    "  }\n"
    "  return o;\n"
    "}\n"
    "float3 mixBlend(float3 cb, float3 cs, float mode) {\n"
    "  int m = int(mode + 0.5);\n"
    "  if (m == 12) return mixBlendSetLum(mixBlendSetSat(cs, mixBlendSat(cb)), mixBlendLum(cb));\n"
    "  if (m == 13) return mixBlendSetLum(mixBlendSetSat(cb, mixBlendSat(cs)), mixBlendLum(cb));\n"
    "  if (m == 14) return mixBlendSetLum(cs, mixBlendLum(cb));\n"
    "  if (m == 15) return mixBlendSetLum(cb, mixBlendLum(cs));\n"
    "  return float3(mixBlendChannel(cb.x, cs.x, m), mixBlendChannel(cb.y, cs.y, m),\n"
    "                mixBlendChannel(cb.z, cs.z, m));\n"
    "}\n"
    "float4 quadColor(VOut in, texture2d<float> atlas, sampler samp, texture2d<float> backdrop, sampler backdropSamp) {\n"

    "  int kind = int(in.params.x + 0.5);\n"
    "  float2 half_size = in.size * 0.5;\n"
    "  bool gradient_ellipse = (kind == 1 || kind == 2) && in.points1.z > 0.0;\n"
    "  bool elliptical = kind == 11 || gradient_ellipse || ((kind == 5 || kind == 9) && in.points0.x > 0.0);\n"
    "  float2 ellipse_radii = gradient_ellipse ? in.points1.zw : in.points0.xy;\n"
    "  float d = elliptical\n"
    "      ? sdRoundBoxEllipse(in.local - half_size, half_size, ellipse_radii)\n"
    "      : sdRoundBox(in.local - half_size, half_size, in.radii);\n"
    "  float inside = clamp(0.5 - d / max(fwidth(d), 0.001), 0.0, 1.0);\n"
    "  bool msaa = kind == 0 && in.points1.z > 0.5;\n"
    "  if (msaa) {\n"
    "    // Path geometry (dashes and dots) is covered by four samples at the\n"
    "    // standard 4x MSAA positions, offsets from the pixel centre in device px.\n"
    "    float2 gx = dfdx(in.local), gy = dfdy(in.local);\n"
    "    inside = 0.0;\n"
    "    for (int s = 0; s < 4; s++) {\n"
    "      float2 o = s == 0 ? float2(-0.125, -0.375) : s == 1 ? float2(0.375, -0.125)\n"
    "               : s == 2 ? float2(-0.375, 0.125) : float2(0.125, 0.375);\n"
    "      float2 p = in.local + gx * o.x + gy * o.y;\n"
    "      float ds = elliptical\n"
    "          ? sdRoundBoxEllipse(p - half_size, half_size, ellipse_radii)\n"
    "          : sdRoundBox(p - half_size, half_size, in.radii);\n"
    "      inside += ds <= 0.0 ? 0.25 : 0.0;\n"
    "    }\n"
    "  } else if (inside < 0.999) {\n"
    "    inside *= 0.99;\n"
    "  }\n"
    "  float4 color = in.color;\n"
    "  if (kind == 1) {\n"
    "    float t = dot(in.local / max(in.size, float2(1.0)) - 0.5, in.params.zw) + 0.5;\n"
    "    t = in.points1.z <= 0.0 && in.points1.w > 0.0 ? periodicT(t, in.points1.w) : clamp(t, 0.0, 1.0);\n"
    "    color = gradientColor(in, t);\n"
    "    color.rgb = color.a > 0.0 ? color.rgb / color.a : float3(0.0);\n"
    "  } else if (kind == 2) {\n"
    "    float2 center = in.params.zw * in.size;\n"
    "    float corner_max = max(max(length(center), length(in.size - center)),\n"
    "                          max(length(float2(center.x, in.size.y - center.y)),\n"
    "                              length(float2(in.size.x - center.x, center.y))));\n"
    "    int radial_size = int(in.params.y) % 10;\n"
    "    bool ellipse = in.params.y >= 9.5;\n"
    "    float2 near_dist = min(center, in.size - center);\n"
    "    float2 far_dist = max(center, in.size - center);\n"
    "    bool near = radial_size == 1 || radial_size == 2;\n"
    "    bool corner = radial_size == 0 || radial_size == 2;\n"
    "    float t;\n"
    "    if (ellipse) {\n"
    "      float2 radii = near ? near_dist : far_dist;\n"
    "      float2 normalized = abs(in.local - center) / max(radii, float2(0.001));\n"
    "      float ellipse_t = length(normalized) / (corner ? 1.41421356 : 1.0);\n"
    "      t = in.points1.z <= 0.0 && in.points1.w > 0.0 ? periodicT(ellipse_t, in.points1.w) : clamp(ellipse_t, 0.0, 1.0);\n"
    "    } else {\n"
    "      float radius = corner_max;\n"
    "      if (near) {\n"
    "        float near_corner = min(min(length(center), length(in.size - center)),\n"
    "                                min(length(float2(center.x, in.size.y - center.y)),\n"
    "                                    length(float2(in.size.x - center.x, center.y))));\n"
    "        radius = radial_size == 1 ? min(min(near_dist.x, near_dist.y), min(far_dist.x, far_dist.y)) : near_corner;\n"
    "        if (radial_size == 1) radius = min(min(center.x, in.size.x - center.x), min(center.y, in.size.y - center.y));\n"
    "      } else if (radial_size == 3) {\n"
    "        radius = max(max(center.x, in.size.x - center.x), max(center.y, in.size.y - center.y));\n"
    "      }\n"
    "      float dist = length(in.local - center);\n"
    "      t = in.points1.z <= 0.0 && in.points1.w > 0.0 ? periodicT(dist, in.points1.w) : clamp(dist / max(radius, 1.0), 0.0, 1.0);\n"
    "    }\n"
    "    color = gradientColor(in, t);\n"
    "    color.rgb = color.a > 0.0 ? color.rgb / color.a : float3(0.0);\n"
    "  } else if (kind == 3) {\n"
    "    float blur = in.params.y;\n"
    "    float2 core = max(half_size - max(blur * 1.5, 1.0), float2(0.0));\n"
    "    bool oval = in.points1.z > 0.0 && in.points1.w > 0.0;\n"
    "    float s = shadowCoverage(in.local - half_size, core, in.radii, blur, oval ? in.points1.zw : float2(0.0));\n"
    "    if (in.border.y == 0.0) return float4(color.rgb, color.a * s);\n"
    "    float2 original = max(core - in.border.x, float2(0.0));\n"
    "    float2 box = in.local - half_size + in.params.zw;\n"
    "    float outside = oval ? sdRoundBoxEllipse(box, original, max(in.points1.zw - in.border.x, float2(0.0)))\n"
    "                         : sdRoundBox(box, original, in.points0);\n"
    "    return float4(color.rgb, color.a * s * clamp(outside + 0.5, 0.0, 1.0));\n"
    "  } else if (kind == 4) {\n"
    "    bool oval = in.points1.z > 0.0 && in.points1.w > 0.0;\n"
    "    d = oval ? sdRoundBoxEllipse(in.local - half_size, half_size, in.points1.zw)\n"
    "             : sdRoundBox(in.local - half_size, half_size, float4(max(in.radii.x + 0.1, 0.0), max(in.radii.y + 0.1, 0.0), max(in.radii.z + 0.1, 0.0), max(in.radii.w + 0.1, 0.0)));\n"
    "    // Ring coverage: the outer rounded box minus the inner one, each edge\n"
    "    // box-filtered over the pixel at its centre. The inner box insets each\n"
    "    // side by its own width, and its radii shrink by the wider neighbour.\n"
    "    float aa = max(length(float2(dfdx(d), dfdy(d))), 0.001);\n"
    "    float4 w = max(in.border, float4(0.0));\n"
    "    float2 inner_min = w.xy;\n"
    "    float2 inner_max = in.size - w.zw;\n"
    "    float2 inner_half = (inner_max - inner_min) * 0.5;\n"
    "    float hole = 0.0;\n"
    "    if (inner_half.x > 0.0 && inner_half.y > 0.0) {\n"
    "      float2 p = in.local - inner_min - inner_half;\n"
    "      float2 inner_r;\n"
    "      if (p.x <= 0.0) {\n"
    "        inner_r = p.y <= 0.0 ? float2(in.radii.x - w.x, in.radii.x - w.y)\n"
    "                             : float2(in.radii.z - w.x, in.radii.z - w.w);\n"
    "      } else {\n"
    "        inner_r = p.y <= 0.0 ? float2(in.radii.y - w.z, in.radii.y - w.y)\n"
    "                             : float2(in.radii.w - w.z, in.radii.w - w.w);\n"
    "      }\n"
    "      if (oval) inner_r = in.points1.zw - float2(p.x <= 0.0 ? w.x : w.z, p.y <= 0.0 ? w.y : w.w);\n"
    "      float di = sdRoundBoxEllipse(p, inner_half, max(inner_r, float2(0.0)));\n"
    "      hole = clamp(0.5 - di / aa, 0.0, 1.0);\n"
    "    }\n"
    "    float outer = clamp(0.5 - d / aa, 0.0, 1.0);\n"
    "    float keep = 1.0;\n"
    "    int side = int(in.params.y);\n"
    "    if (side >= 0 && side < 4 && in.points0.x > 0.0 && in.points0.y > 0.0 && in.points0.z > 0.0 && in.points0.w > 0.0) {\n"
    "      float4 aw = in.points0;\n"
    "      float dl = in.local.x / max(aw.x, 0.0001);\n"
    "      float dr = (in.size.x - in.local.x) / max(aw.z, 0.0001);\n"
    "      float dt = in.local.y / max(aw.y, 0.0001);\n"
    "      float db = (in.size.y - in.local.y) / max(aw.w, 0.0001);\n"
    "      float d0 = dt - dl, d1 = db - dl;\n"
    "      float aa0 = max(fwidth(d0), 0.001), aa1 = max(fwidth(d1), 0.001);\n"
    "      if (side == 0) keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);\n"
    "      else if (side == 1) {\n"
    "        d0 = dl - dt; d1 = dr - dt; aa0 = max(fwidth(d0), 0.001); aa1 = max(fwidth(d1), 0.001);\n"
    "        keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);\n"
    "      } else if (side == 2) {\n"
    "        d0 = dt - dr; d1 = db - dr; aa0 = max(fwidth(d0), 0.001); aa1 = max(fwidth(d1), 0.001);\n"
    "        keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);\n"
    "      } else {\n"
    "        d0 = dl - db; d1 = dr - db; aa0 = max(fwidth(d0), 0.001); aa1 = max(fwidth(d1), 0.001);\n"
    "        keep = clamp(d0 / aa0 + 0.5, 0.0, 1.0) * clamp(d1 / aa1 + 0.5, 0.0, 1.0);\n"
    "      }\n"
    "    }\n"
    "    return float4(color.rgb, color.a * max(outer - hole, 0.0) * keep);\n"
    "  } else if (kind == 5) {\n"
    "    // params.y carries the background tile mode. 0-3 are the legacy\n"
    "    // no-repeat/repeat/repeat-x/repeat-y codes; above 3, points1.z/w\n"
    "    // hold the per-axis style (0 repeat, 1 no-repeat, 2 space, 3 round)\n"
    "    // and params.z/w hold the source tile size for space gaps.\n"
    "    float mode = in.params.y;\n"
    "    if (mode > 3.5) {\n"
    "      int xmode = int(in.points1.z + 0.5);\n"
    "      int ymode = int(in.points1.w + 0.5);\n"
    "      float2 uv;\n"
    "      float cover = 1.0;\n"
    "      if (xmode == 2) {\n"
    "        float2 axis = spaceAxis(in.uv.z, in.params.z, in.local.x, in.size.x);\n"
    "        uv.x = axis.x; cover *= axis.y;\n"
    "      } else if (xmode == 1) {\n"
    "        uv.x = clamp(in.uv.x, 0.0, 1.0);\n"
    "      } else {\n"
    "        uv.x = fract(in.uv.x);\n"
    "      }\n"
    "      if (ymode == 2) {\n"
    "        float2 axis = spaceAxis(in.uv.w, in.params.w, in.local.y, in.size.y);\n"
    "        uv.y = axis.x; cover *= axis.y;\n"
    "      } else if (ymode == 1) {\n"
    "        uv.y = clamp(in.uv.y, 0.0, 1.0);\n"
    "      } else {\n"
    "        uv.y = fract(in.uv.y);\n"
    "      }\n"
    "      float4 tex = atlas.sample(samp, uv);\n"
    "      float3 rgb = tex.rgb * color.rgb;\n"
    "      if (in.points0.z > 0.5) rgb = rgb * in.border.w + in.border.rgb * (1.0 - in.border.w);\n"
    "      return float4(rgb, tex.a * color.a * inside * cover);\n"
    "    }\n"
    "    float2 uv = in.uv.xy;\n"
    "    int repeat = int(in.params.y + 0.5);\n"
    "    if (repeat == 1) {\n"
    "      uv = fract(uv);\n"
    "    } else if (repeat == 2) {\n"
    "      uv.x = fract(uv.x);\n"
    "    } else if (repeat == 3) {\n"
    "      uv.y = fract(uv.y);\n"
    "    }\n"
    "    float4 tex = atlas.sample(samp, uv);\n"
    "    if (in.points0.w > 0.5 && tex.a > 0.0) tex.rgb /= tex.a;\n"
    "    float3 rgb = tex.rgb * color.rgb;\n"
    "    if (in.points0.z > 0.5) rgb = rgb * in.border.w + in.border.rgb * (1.0 - in.border.w);\n"
    "    return float4(rgb, tex.a * color.a * inside);\n"
    "  } else if (kind == 6) {\n"
    "    float a = atlas.sample(samp, in.uv.xy).a;\n"
    "    float3 ink = in.points0.z > 0.5 ? atlas.sample(samp, in.uv.xy).rgb : color.rgb;\n"
    "    if (in.points0.w > 1.5) {\n"
    "      float phase = in.points0.w > 2.5 ? in.local.x / max(0.001, in.size.x) : in.local.y / max(0.001, in.size.y);\n"
    "      ink = mix(ink, in.color2.rgb, phase);\n"
    "      color.a = mix(color.a, in.color2.a, phase);\n"
    "    } else if (in.points0.w > 0.5) ink = mix(ink, in.color2.rgb, in.local.x / max(0.001, in.size.x));\n"
    "    if (in.points1.x > 0.0 && in.points1.y > 0.0) {\n"
    "      // -webkit-text-stroke: the band within half the width of the outline, as dilation minus\n"
    "      // erosion over eight taps. The quad is grown by that half width; cell bounds the glyph.\n"
    "      float4 cell = float4(in.points1.zw, in.mask1.zw);\n"
    "      float2 uv = in.uv.xy, dx = float2(in.points1.x, 0.0), dy = float2(0.0, in.points1.y);\n"
    "      float2 d1 = in.points1.xy * 0.7071, d2 = float2(d1.x, -d1.y);\n"
    "      float c = glyphTap(uv, cell, atlas, samp);\n"
    "      float l = glyphTap(uv - dx, cell, atlas, samp), r = glyphTap(uv + dx, cell, atlas, samp);\n"
    "      float t = glyphTap(uv - dy, cell, atlas, samp), b = glyphTap(uv + dy, cell, atlas, samp);\n"
    "      float e = glyphTap(uv - d1, cell, atlas, samp), f = glyphTap(uv + d1, cell, atlas, samp);\n"
    "      float g = glyphTap(uv - d2, cell, atlas, samp), h = glyphTap(uv + d2, cell, atlas, samp);\n"
    "      float hi = max(max(max(c, l), max(r, t)), max(max(b, e), max(f, max(g, h))));\n"
    "      float lo = min(min(min(c, l), min(r, t)), min(min(b, e), min(f, min(g, h))));\n"
    "      a = hi - lo;\n"
    "    }\n"
    "    return float4(ink, color.a * a);\n"
    "  } else if (kind == 7 && in.params.z > 0.5) {\n"
    "    // A slab of a shape: a sloping top and bottom, each with its own ramp, and the share of the\n"
    "    // pixel column that it covers (shape.c).\n"
    "    float top = clamp(0.5 + (in.local.y - in.points0.x - in.points0.y * in.local.x) / in.points1.x, 0.0, 1.0);\n"
    "    float bottom = clamp(0.5 + (in.points0.z + in.points0.w * in.local.x - in.local.y) / in.points1.y, 0.0, 1.0);\n"
    "    return float4(color.rgb, color.a * max(top + bottom - 1.0, 0.0) * in.points1.z);\n"
    "  } else if (kind == 7) {\n"
    "    float2 a = in.points0.xy;\n"
    "    float2 b = in.points0.zw;\n"
    "    float radius = in.params.y;\n"
    "    float2 pa = in.local - a;\n"
    "    float2 ba = b - a;\n"
    "    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.000001), 0.0, 1.0);\n"
    "    float dist = length(pa - ba * h) - radius;\n"
    "    float cov = clamp(0.5 - dist / max(fwidth(dist), 0.001), 0.0, 1.0);\n"
    "    return float4(color.rgb, color.a * cov);\n"
    "  } else if (kind == 8) {\n"
    "    float2 p0 = in.points0.xy;\n"
    "    float2 p1 = in.points0.zw;\n"
    "    float2 p2 = in.points1.xy;\n"
    "    float2 v0 = p1 - p0;\n"
    "    float2 v1 = p2 - p0;\n"
    "    float2 v2 = in.local - p0;\n"
    "    float denom = v0.x * v1.y - v1.x * v0.y;\n"
    "    float a = (v2.x * v1.y - v1.x * v2.y) / denom;\n"
    "    float b = (v0.x * v2.y - v2.x * v0.y) / denom;\n"
    "    float c = 1.0 - a - b;\n"
    "    float m = min(a, min(b, c));\n"
    "    float cov = smoothstep(-fwidth(m), fwidth(m), m);\n"
    "    return float4(color.rgb, color.a * cov);\n"
    "  } else if (kind == 10) {\n"
    "    float2 center = in.params.zw * in.size;\n"
    "    float angle = atan2(in.local.x - center.x, center.y - in.local.y);\n"
    "    float start = in.params.y;\n"
    "    float t = fract((angle - start) / 6.283185307179586 + 1.0);\n"
    "    t = in.points1.z <= 0.0 && in.points1.w > 0.0 ? periodicT(t, in.points1.w) : t;\n"
    "    color = gradientColor(in, t);\n"
    "    color.rgb = color.a > 0.0 ? color.rgb / color.a : float3(0.0);\n"
    "  } else if (kind == 9) {\n"
    "    // A negative spread widens the hole past the box, and its corners grow with it.\n"
    "    float spread = in.border.x;\n"
    "    float4 hole = in.radii + step(float4(0.0001), in.radii) * max(-spread, 0.0);\n"
    "    float2 offset = float2(in.params.z, in.params.w);\n"
    "    float2 inner_half = max(half_size - spread, float2(0.0));\n"
    "    float d2 = elliptical ? sdRoundBoxEllipse(in.local - half_size - offset, inner_half, max(in.points0.xy - spread, float2(0.0))) : sdRoundBox(in.local - half_size - offset, inner_half, hole);\n"
    "    float sharp_shade = clamp(0.5 + d2 / max(fwidth(d2), 0.001), 0.0, 1.0);\n"
    "    // Chromium widens an inset shadow faster than linearly with its blur: sigma is about\n"
    "    // blur/2 up to 40, 0.72*blur at 90 and 1.27*blur at 180. The squared term below fits\n"
    "    // the measured curve (tools/uiverse/inset-shadow-probe.html) at every anchor.\n"
    "    float inset_sigma = in.params.y * 0.5 * (1.0 + (in.params.y * in.params.y) / 22500.0);\n"
    "    float blur_shade = gaussianCDF(d2 / max(inset_sigma, 0.01));\n"
    "    float shade = in.params.y <= 0.0 ? sharp_shade : blur_shade;\n"
    "    return float4(color.rgb, color.a * shade * inside);\n"
    "  } else if (kind == 12) {\n"
    "    float2 p = in.local - half_size;\n"
    "    float r = length(p);\n"
    "    float ring_d = max(in.points0.x - r, r - in.points0.y);\n"
    "    float ring = clamp(0.5 - ring_d / max(fwidth(ring_d), 0.001), 0.0, 1.0);\n"
    "    float2 d0 = float2(cos(in.points0.z), sin(in.points0.z));\n"
    "    float2 d1 = float2(cos(in.points0.w), sin(in.points0.w));\n"
    "    float side0 = d0.x * p.y - d0.y * p.x;\n"
    "    float side1 = p.x * d1.y - p.y * d1.x;\n"
    "    float cover0 = clamp(0.5 + side0 / max(fwidth(side0), 0.001), 0.0, 1.0);\n"
    "    float cover1 = clamp(0.5 + side1 / max(fwidth(side1), 0.001), 0.0, 1.0);\n"
    "    return float4(color.rgb, color.a * ring * cover0 * cover1);\n"
    "  } else if (kind == 13) {\n"
    "    // Backdrop blur pass: a Gaussian along params.zw, one device pixel per tap, sampled at\n"
    "    // screen positions and clamped to the node box held in points1.\n"
    "    float2 inv = in.points0.yz;\n"
    "    float2 lo = in.points1.xy;\n"
    "    float2 hi = in.points1.zw;\n"
    "    float2 p = in.screen_pos;\n"
    "    float2 delta = in.params.zw;\n"
    "    float sigma = in.params.y;\n"
    "    float4 acc = atlas.sample(samp, clamp(p, lo, hi) * inv);\n"
    "    float total = 1.0;\n"
    "    if (sigma > 0.01) {\n"
    "      float reach = min(ceil(3.0 * sigma), 64.0);\n"
    "      for (int i = 1; i <= 64; i++) {\n"
    "        float t = float(i);\n"
    "        if (t > reach) break;\n"
    "        float w = exp(-0.5 * t * t / (sigma * sigma));\n"
    "        acc += w * (atlas.sample(samp, clamp(p + delta * t, lo, hi) * inv) +\n"
    "                    atlas.sample(samp, clamp(p - delta * t, lo, hi) * inv));\n"
    "        total += 2.0 * w;\n"
    "      }\n"
    "    }\n"
    "    return float4((acc / total).rgb, 1.0);\n"
    "  } else if (kind == 15) {\n"
    "    // Backdrop box downsample: the mean of the scene over one texel of a downsampled blur target.\n"
    "    // params.y is the box side in full-resolution texels and params.zw the CSS step between them.\n"
    "    // The taps clamp to the node box, as the blur passes do.\n"
    "    float2 inv = in.points0.yz;\n"
    "    float2 lo = in.points1.xy;\n"
    "    float2 hi = in.points1.zw;\n"
    "    float2 stride = in.params.zw;\n"
    "    int n = int(in.params.y + 0.5);\n"
    "    float2 origin = in.screen_pos - stride * (0.5 * float(n) - 0.5);\n"
    "    float3 acc = float3(0.0);\n"
    "    for (int j = 0; j < n; j++) {\n"
    "      for (int i = 0; i < n; i++) {\n"
    "        float2 q = origin + stride * float2(float(i), float(j));\n"
    "        acc += atlas.sample(samp, clamp(q, lo, hi) * inv).rgb;\n"
    "      }\n"
    "    }\n"
    "    return float4(acc / float(n * n), 1.0);\n"
    "  } else if (kind == 14) {\n"
    "    // Backdrop composite: the blurred frame through the colour matrix, inside the rounded box of\n"
    "    // the node. points1.xy holds the pad that the marker adds around that box. The matrix is\n"
    "    // row-major: color2.xyz, then color2.w with border.xy, then border.zw with params.z. Its\n"
    "    // offset is points0.x, points0.w and points1.z.\n"
    "    float2 pad = in.points1.xy;\n"
    "    float2 box_half = (in.size - 2.0 * pad) * 0.5;\n"
    "    float box_d = sdRoundBox(in.local - pad - box_half, box_half, in.radii);\n"
    "    float cover = clamp(0.5 - box_d / max(fwidth(box_d), 0.001), 0.0, 1.0);\n"
    "    float3 c = atlas.sample(samp, in.screen_pos * in.points0.yz).rgb;\n"
    "    float3 t = float3(\n"
    "        dot(c, in.color2.xyz) + in.points0.x,\n"
    "        dot(c, float3(in.color2.w, in.border.xy)) + in.points0.w,\n"
    "        dot(c, float3(in.border.zw, in.params.z)) + in.points1.z);\n"
    "    return float4(clamp(t, 0.0, 1.0), color.a * cover);\n"
    "  } else if (kind == 18) {\n"
    "    // Layer blur: a premultiplied Gaussian along params.zw, one tap per step, read at the uv offset in\n"
    "    // points1.xy. The output is straight, so the blend into a cleared layer leaves it premultiplied.\n"
    "    float2 base = in.uv.xy + in.points1.xy;\n"
    "    float4 acc = atlas.sample(samp, base);\n"
    "    float total = 1.0;\n"
    "    float sigma = in.params.y;\n"
    "    if (sigma > 0.01) {\n"
    "      float reach = min(ceil(3.0 * sigma), 64.0);\n"
    "      for (int i = 1; i <= 64; i++) {\n"
    "        float t = float(i);\n"
    "        if (t > reach) break;\n"
    "        float w = exp(-0.5 * t * t / (sigma * sigma));\n"
    "        acc += w * (atlas.sample(samp, base + in.params.zw * t) + atlas.sample(samp, base - in.params.zw * t));\n"
    "        total += 2.0 * w;\n"
    "      }\n"
    "    }\n"
    "    acc /= total;\n"
    "    return float4(acc.a > 0.0 ? acc.rgb / acc.a : float3(0.0), acc.a);\n"
    "  } else if (kind == 19) {\n"
    "    // Layer composite: the premultiplied layer as straight colour, for the blend over its parent.\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    return float4(s.a > 0.0 ? s.rgb * (1.0 + in.points1.x) / s.a : float3(0.0), s.a * color.a);\n"
    "  } else if (kind == 20) {\n"
    "    // Shadow: the Gaussian of the layer alpha along params.zw, tinted with the shadow colour.\n"
    "    float sigma = in.params.y;\n"
    "    float a = atlas.sample(samp, in.uv.xy).a;\n"
    "    float total = 1.0;\n"
    "    if (sigma > 0.01) {\n"
    "      float reach = min(ceil(3.0 * sigma), 64.0);\n"
    "      for (int i = 1; i <= 64; i++) {\n"
    "        float t = float(i);\n"
    "        if (t > reach) break;\n"
    "        float w = exp(-0.5 * t * t / (sigma * sigma));\n"
    "        a += w * (atlas.sample(samp, in.uv.xy + in.params.zw * t).a + atlas.sample(samp, in.uv.xy - in.params.zw * t).a);\n"
    "        total += 2.0 * w;\n"
    "      }\n"
    "    }\n"
    "    return float4(color.rgb, color.a * a / total);\n"
    "  } else if (kind == 21) {\n"
    "    // Layer downsample: the mean of a factor x factor block of the premultiplied layer. params.y is the\n"
    "    // factor, points0.xy the target texels and points0.zw the source texels.\n"
    "    int n = int(in.params.y + 0.5);\n"
    "    float2 cell = floor(in.uv.xy * in.points0.xy) * float(n);\n"
    "    float4 acc = float4(0.0);\n"
    "    for (int j = 0; j < 32; j++) {\n"
    "      if (j >= n) break;\n"
    "      for (int i = 0; i < 32; i++) {\n"
    "        if (i >= n) break;\n"
    "        float2 q = cell + float2(float(i), float(j)) + 0.5;\n"
    "        acc += atlas.sample(samp, q / in.points0.zw);\n"
    "      }\n"
    "    }\n"
    "    acc /= float(n * n);\n"
    "    return float4(acc.a > 0.0 ? acc.rgb / acc.a : float3(0.0), acc.a);\n"
    "  } else if (kind == 23) {\n"
    "    // Mixed layer composite: blend the isolated layer with the parent snapshot behind it.\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    float3 cs = s.a > 0.0 ? s.rgb / s.a : float3(0.0);\n"
    "    cs = clamp(cs * (1.0 + in.points1.x), 0.0, 1.0);\n"
    "    float2 uv = clamp((in.screen_pos - in.params.zw) * in.points1.zw, 0.0, 1.0);\n"
    "    float4 b = backdrop.sample(backdropSamp, uv);\n"
    "    float ab = clamp(b.a, 0.0, 1.0);\n"
    "    float3 cb = ab > 0.0 ? b.rgb / ab : float3(0.0);\n"
    "    float3 outC = (1.0 - ab) * cs + ab * mixBlend(cb, cs, in.points1.y);\n"
    "    return float4(outC, s.a * color.a);\n"
    "  }\n"
    "  return float4(color.rgb, color.a * inside);\n"
    "}\n"
    "// Display P3 and sRGB share a transfer curve. Convert before source-over\n"
    "// and once back to sRGB at presentation. Filter textures stay in scene space.\n"
    "float linearChannel(float c) {\n"
    "  return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);\n"
    "}\n"
    "float encodedChannel(float c) {\n"
    "  return c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1.0 / 2.4) - 0.055;\n"
    "}\n"
    "float3 displaySpace(float3 rgb, bool toP3) {\n"
    "  float3 v = float3(linearChannel(rgb.r), linearChannel(rgb.g), linearChannel(rgb.b));\n"
    "  float3 c = toP3 ? float3(dot(v, float3(0.822462, 0.177538, 0.0)),\n"
    "                            dot(v, float3(0.033194, 0.966806, 0.0)),\n"
    "                            dot(v, float3(0.017083, 0.072397, 0.910520)))\n"
    "                  : float3(dot(v, float3(1.224940, -0.224940, 0.0)),\n"
    "                            dot(v, float3(-0.042057, 1.042057, 0.0)),\n"
    "                            dot(v, float3(-0.019638, -0.078636, 1.098274)));\n"
    "  return clamp(float3(encodedChannel(c.r), encodedChannel(c.g), encodedChannel(c.b)), 0.0, 1.0);\n"
    "}\n"
    "struct SvgParams {\n"
    "  float4 matrix[5];\n"
    "  float4 a;\n"
    "  float4 b;\n"
    "  float4 c;\n"
    "  float4 d;\n"
    "  float4 color;\n"
    "};\n"
    "float svgNoise(float2 nv, float chan, texture2d<float> atlas, sampler samp) {\n"
    "  float2 fl = floor(nv);\n"
    "  float2 fr = nv - fl;\n"
    "  float2 sm = fr * fr * (3.0 - 2.0 * fr);\n"
    "  int ix0 = int(fl.x + 1024.0) & 255;\n"
    "  int ix1 = int(fl.x + 1025.0) & 255;\n"
    "  int iy0 = int(fl.y);\n"
    "  int iy1 = iy0 + 1;\n"
    "  float s0 = atlas.sample(samp, float2((float(ix0) + 0.5) * 0.00390625, 0.9)).r;\n"
    "  float s1 = atlas.sample(samp, float2((float(ix1) + 0.5) * 0.00390625, 0.9)).r;\n"
    "  int sel0 = int(floor(s0 * 255.0 + 0.5));\n"
    "  int sel1 = int(floor(s1 * 255.0 + 0.5));\n"
    "  int b00 = (sel0 + iy0) & 255;\n"
    "  int b10 = (sel1 + iy0) & 255;\n"
    "  int b01 = (sel0 + iy1) & 255;\n"
    "  int b11 = (sel1 + iy1) & 255;\n"
    "  float row = chan * 0.2;\n"
    "  float4 l00 = atlas.sample(samp, float2((float(b00) + 0.5) * 0.00390625, row));\n"
    "  float4 l10 = atlas.sample(samp, float2((float(b10) + 0.5) * 0.00390625, row));\n"
    "  float4 l01 = atlas.sample(samp, float2((float(b01) + 0.5) * 0.00390625, row));\n"
    "  float4 l11 = atlas.sample(samp, float2((float(b11) + 0.5) * 0.00390625, row));\n"
    "  float2 g00 = (l00.ga + l00.rb * 0.00390625) * 2.0 - 1.0;\n"
    "  float2 g10 = (l10.ga + l10.rb * 0.00390625) * 2.0 - 1.0;\n"
    "  float2 g01 = (l01.ga + l01.rb * 0.00390625) * 2.0 - 1.0;\n"
    "  float2 g11 = (l11.ga + l11.rb * 0.00390625) * 2.0 - 1.0;\n"
    "  float u0 = dot(g00, fr);\n"
    "  float v0 = dot(g10, fr - float2(1.0, 0.0));\n"
    "  float a = mix(u0, v0, sm.x);\n"
    "  float v1 = dot(g11, fr - float2(1.0, 1.0));\n"
    "  float u1 = dot(g01, fr - float2(0.0, 1.0));\n"
    "  float b = mix(u1, v1, sm.x);\n"
    "  return mix(a, b, sm.y);\n"
    "}\n"
    "float4 svgPrimitive(VOut in, texture2d<float> atlas, sampler samp, texture2d<float> backdrop,\n"
    "                    sampler backdropSamp, constant SvgParams &svg) {\n"
    "  int kind = int(in.params.x + 0.5);\n"
    "  if (kind == 24) {\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    float a = s.a;\n"
    "    float3 enc = a > 0.0 ? s.rgb / a : float3(0.0);\n"
    "    return float4(linearChannel(enc.r), linearChannel(enc.g), linearChannel(enc.b), a);\n"
    "  }\n"
    "  if (kind == 25) {\n"
    "    float a = atlas.sample(samp, in.uv.xy).a;\n"
    "    return float4(0.0, 0.0, 0.0, a);\n"
    "  }\n"
    "  if (kind == 32) {\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    return float4(s.a > 0.0 ? s.rgb / s.a : float3(0.0), s.a);\n"
    "  }\n"
    "  if (kind == 26) {\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    float a = s.a;\n"
    "    float3 c = a > 0.0 ? s.rgb / a : float3(0.0);\n"
    "    float4 m0 = svg.matrix[0], m1 = svg.matrix[1], m2 = svg.matrix[2];\n"
    "    float4 m3 = svg.matrix[3], m4 = svg.matrix[4];\n"
    "    float r = m0.x * c.r + m0.y * c.g + m0.z * c.b + m0.w * a + m1.x;\n"
    "    float g = m1.y * c.r + m1.z * c.g + m1.w * c.b + m2.x * a + m2.y;\n"
    "    float b = m2.z * c.r + m2.w * c.g + m3.x * c.b + m3.y * a + m3.z;\n"
    "    float oa = m3.w * c.r + m4.x * c.g + m4.y * c.b + m4.z * a + m4.w;\n"
    "    r = clamp(r, 0.0, 1.0); g = clamp(g, 0.0, 1.0); b = clamp(b, 0.0, 1.0);\n"
    "    oa = clamp(oa, 0.0, 1.0);\n"
    "    return float4(r, g, b, oa);\n"
    "  }\n"
    "  if (kind == 27) {\n"
    "    float2 nv = (floor((in.screen_pos - svg.c.xy) * svg.b.x) + float2(1.0, 1.0)) * svg.a.xy * svg.b.y;\n"
    "    int octaves = int(svg.a.z + 0.5);\n"
    "    float4 col = float4(0.0);\n"
    "    float ratio = 1.0;\n"
    "    for (int o = 0; o < 16; o++) {\n"
    "      if (o >= octaves) break;\n"
    "      float4 n = float4(svgNoise(nv, 0.5, atlas, samp), svgNoise(nv, 1.5, atlas, samp),\n"
    "                        svgNoise(nv, 2.5, atlas, samp), svgNoise(nv, 3.5, atlas, samp));\n"
    "      if (int(svg.a.w + 0.5) != 0) n = abs(n);\n"
    "      col += n * ratio;\n"
    "      nv *= 2.0;\n"
    "      ratio *= 0.5;\n"
    "    }\n"
    "    if (int(svg.a.w + 0.5) == 0) col = col * 0.5 + 0.5;\n"
    "    col = clamp(col, 0.0, 1.0);\n"
    "    return float4(col.rgb, col.a);\n"
    "  }\n"
    "  if (kind == 28) {\n"
    "    float4 t = backdrop.sample(backdropSamp, in.uv.xy);\n"
    "    float3 tc = t.a > 0.0 ? t.rgb / t.a : float3(0.0);\n"
    "    int xc = int(svg.b.x + 0.5), yc = int(svg.b.y + 0.5);\n"
    "    float xv = xc == 0 ? tc.r : xc == 1 ? tc.g : xc == 2 ? tc.b : t.a;\n"
    "    float yv = yc == 0 ? tc.r : yc == 1 ? tc.g : yc == 2 ? tc.b : t.a;\n"
    "    float2 uv = in.uv.xy + float2((xv - 0.5) * svg.a.x, (yv - 0.5) * svg.a.y);\n"
    "    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return float4(0.0);\n"
    "    float4 s = atlas.sample(samp, uv);\n"
    "    return float4(s.a > 0.0 ? s.rgb / s.a : float3(0.0), s.a);\n"
    "  }\n"
    "  if (kind == 29) {\n"
    "    float2 px = 1.0 / max(svg.b.xy, float2(1.0));\n"
    "    float2 uv = in.uv.xy;\n"
    "    float m0 = 0.0, m1 = 0.0, m2 = 0.0, m3 = 0.0, m4 = 0.0;\n"
    "    float m5 = 0.0, m6 = 0.0, m7 = 0.0, m8 = 0.0;\n"
    "    for (int dy = -1; dy <= 1; dy++) {\n"
    "      for (int dx = -1; dx <= 1; dx++) {\n"
    "        float2 q = uv + float2(float(dx), float(dy)) * px;\n"
    "        float a = 0.0;\n"
    "        if (q.x >= 0.0 && q.y >= 0.0 && q.x <= 1.0 && q.y <= 1.0)\n"
    "          a = atlas.sample(samp, q).a;\n"
    "        int at = (dy + 1) * 3 + (dx + 1);\n"
    "        if (at == 0) m0 = a; else if (at == 1) m1 = a; else if (at == 2) m2 = a;\n"
    "        else if (at == 3) m3 = a; else if (at == 4) m4 = a; else if (at == 5) m5 = a;\n"
    "        else if (at == 6) m6 = a; else if (at == 7) m7 = a; else m8 = a;\n"
    "      }\n"
    "    }\n"
    "    float sx = (-m0 + m2 - 2.0 * m3 + 2.0 * m5 - m6 + m8) * 0.25;\n"
    "    float sy = (-m0 - 2.0 * m1 - m2 + m6 + 2.0 * m7 + m8) * 0.25;\n"
    "    float3 n = normalize(float3(-sx * svg.a.x, -sy * svg.a.x, 1.0));\n"
    "    float3 l = normalize(svg.c.xyz);\n"
    "    float3 h = normalize(l + float3(0.0, 0.0, 1.0));\n"
    "    float d = max(dot(n, h), 0.0);\n"
    "    float scale = clamp(svg.a.y * pow(d, svg.a.z), 0.0, 1.0);\n"
    "    float3 outC = clamp(svg.color.rgb * scale, 0.0, 1.0);\n"
    "    float oa = max(outC.r, max(outC.g, outC.b));\n"
    "    return float4(oa > 0.0 ? outC / oa : float3(0.0), oa);\n"
    "  }\n"
    "  if (kind == 30) {\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    float4 b = backdrop.sample(backdropSamp, in.uv.xy);\n"
    "    float as = clamp(s.a, 0.0, 1.0), ab = clamp(b.a, 0.0, 1.0);\n"
    "    float3 cs = as > 0.0 ? s.rgb / as : float3(0.0);\n"
    "    float3 cb = ab > 0.0 ? b.rgb / ab : float3(0.0);\n"
    "    float3 mixed = mixBlend(cb, cs, svg.a.x);\n"
    "    float3 outP = (1.0 - ab) * s.rgb + (1.0 - as) * b.rgb + as * ab * mixed;\n"
    "    float oa = as + ab - as * ab;\n"
    "    return float4(oa > 0.0 ? outP / oa : float3(0.0), oa);\n"
    "  }\n"
    "  if (kind == 31) {\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    float4 b = backdrop.sample(backdropSamp, in.uv.xy);\n"
    "    float4 r = svg.a.x * s * b + svg.a.y * s + svg.a.z * b + svg.a.w;\n"
    "    r = clamp(r, 0.0, 1.0);\n"
    "    r.rgb = min(r.rgb, float3(r.a));\n"
    "    return float4(r.a > 0.0 ? r.rgb / r.a : float3(0.0), r.a);\n"
    "  }\n"
    "  if (kind == 33) {\n"
    "    float4 s = atlas.sample(samp, in.uv.xy);\n"
    "    float a = s.a;\n"
    "    float3 lin = a > 0.0 ? s.rgb / a : float3(0.0);\n"
    "    return float4(encodedChannel(lin.r), encodedChannel(lin.g), encodedChannel(lin.b), a * in.color.a);\n"
    "  }\n"
    "  return float4(0.0);\n"
    "}\n"
    "fragment float4 fmain(VOut in [[stage_in]],\n"
    "                      texture2d<float> atlas [[texture(0)]],\n"
    "                      sampler samp [[sampler(0)]],\n"
    "                      texture2d<float> backdrop [[texture(1)]],\n"
    "                      sampler backdropSamp [[sampler(1)]],\n"
    "                      constant ClipChain &clips [[buffer(0)]],\n"
    "                      constant SvgParams &svg [[buffer(1)]]) {\n"
    "  if (in.params.x >= 24.0) {\n"
    "    float4 sc = svgPrimitive(in, atlas, samp, backdrop, backdropSamp, svg);\n"
    "    return float4(sc.rgb, sc.a * clipCoverage(in.screen_pos, clips) * maskCoverage(in));\n"
    "  }\n"
    "  if (in.params.x == 22.0) return float4(displaySpace(atlas.sample(samp, in.uv.xy).rgb, false), 1.0);\n"
    "  float4 color = quadColor(in, atlas, samp, backdrop, backdropSamp);\n"
    "  // filter: grayscale(g) toward Rec. 709 luma, carried in mask1.y.\n"
    "  if (in.mask1.y > 0.0) color.rgb = mix(color.rgb, float3(dot(color.rgb, float3(0.2126, 0.7152, 0.0722))), in.mask1.y);\n"
    "  if (clips.count.z > 0.5 && in.params.x < 13.0) color.rgb = displaySpace(color.rgb, true);\n"
    "  return float4(color.rgb, color.a * clipCoverage(in.screen_pos, clips) * maskCoverage(in));\n"
    "}\n";

/* The fast fragment program. A frame is mostly plain and rounded boxes, borders, linear gradients,
 * images and text; the full program's other branches (shadows, filters, SVG primitives, blend modes)
 * cost every pixel their registers even when unused, which held a 57-node phone screen at 6.9 ms of
 * GPU time. This program is built from the full one's helpers plus the branches below, and
 * kui_quad_is_lite() routes only quads it draws identically. */
static const char *kFragmentLiteMSL =
    "float4 quadColorLite(VOut in, texture2d<float> atlas, sampler samp) {\n"
    "  int kind = int(in.params.x + 0.5);\n"
    "  float2 half_size = in.size * 0.5;\n"
    "  float d = sdRoundBox(in.local - half_size, half_size, in.radii);\n"
    "  float inside = clamp(0.5 - d / max(fwidth(d), 0.001), 0.0, 1.0);\n"
    "  if (inside < 0.999) inside *= 0.99;\n"
    "  float4 color = in.color;\n"
    "  if (kind == 1) {\n"
    "    float t = dot(in.local / max(in.size, float2(1.0)) - 0.5, in.params.zw) + 0.5;\n"
    "    t = in.points1.z <= 0.0 && in.points1.w > 0.0 ? periodicT(t, in.points1.w) : clamp(t, 0.0, 1.0);\n"
    "    color = gradientColor(in, t);\n"
    "    color.rgb = color.a > 0.0 ? color.rgb / color.a : float3(0.0);\n"
    "  } else if (kind == 4) {\n"
    "    bool oval = in.points1.z > 0.0 && in.points1.w > 0.0;\n"
    "    d = oval ? sdRoundBoxEllipse(in.local - half_size, half_size, in.points1.zw)\n"
    "             : sdRoundBox(in.local - half_size, half_size, float4(max(in.radii.x + 0.1, 0.0), max(in.radii.y + 0.1, 0.0), max(in.radii.z + 0.1, 0.0), max(in.radii.w + 0.1, 0.0)));\n"
    "    float aa = max(length(float2(dfdx(d), dfdy(d))), 0.001);\n"
    "    float4 w = max(in.border, float4(0.0));\n"
    "    float2 inner_min = w.xy;\n"
    "    float2 inner_max = in.size - w.zw;\n"
    "    float2 inner_half = (inner_max - inner_min) * 0.5;\n"
    "    float hole = 0.0;\n"
    "    if (inner_half.x > 0.0 && inner_half.y > 0.0) {\n"
    "      float2 p = in.local - inner_min - inner_half;\n"
    "      float2 inner_r;\n"
    "      if (p.x <= 0.0) {\n"
    "        inner_r = p.y <= 0.0 ? float2(in.radii.x - w.x, in.radii.x - w.y)\n"
    "                             : float2(in.radii.z - w.x, in.radii.z - w.w);\n"
    "      } else {\n"
    "        inner_r = p.y <= 0.0 ? float2(in.radii.y - w.z, in.radii.y - w.y)\n"
    "                             : float2(in.radii.w - w.z, in.radii.w - w.w);\n"
    "      }\n"
    "      if (oval) inner_r = in.points1.zw - float2(p.x <= 0.0 ? w.x : w.z, p.y <= 0.0 ? w.y : w.w);\n"
    "      float di = sdRoundBoxEllipse(p, inner_half, max(inner_r, float2(0.0)));\n"
    "      hole = clamp(0.5 - di / aa, 0.0, 1.0);\n"
    "    }\n"
    "    float outer = clamp(0.5 - d / aa, 0.0, 1.0);\n"
    "    return float4(color.rgb, color.a * max(outer - hole, 0.0));\n"
    "  } else if (kind == 5) {\n"
    "    float2 uv = in.uv.xy;\n"
    "    int repeat = int(in.params.y + 0.5);\n"
    "    if (repeat == 1) {\n"
    "      uv = fract(uv);\n"
    "    } else if (repeat == 2) {\n"
    "      uv.x = fract(uv.x);\n"
    "    } else if (repeat == 3) {\n"
    "      uv.y = fract(uv.y);\n"
    "    }\n"
    "    float4 tex = atlas.sample(samp, uv);\n"
    "    if (in.points0.w > 0.5 && tex.a > 0.0) tex.rgb /= tex.a;\n"
    "    float3 rgb = tex.rgb * color.rgb;\n"
    "    if (in.points0.z > 0.5) rgb = rgb * in.border.w + in.border.rgb * (1.0 - in.border.w);\n"
    "    return float4(rgb, tex.a * color.a * inside);\n"
    "  } else if (kind == 6) {\n"
    "    float a = atlas.sample(samp, in.uv.xy).a;\n"
    "    float3 ink = in.points0.z > 0.5 ? atlas.sample(samp, in.uv.xy).rgb : color.rgb;\n"
    "    if (in.points0.w > 1.5) {\n"
    "      float phase = in.points0.w > 2.5 ? in.local.x / max(0.001, in.size.x) : in.local.y / max(0.001, in.size.y);\n"
    "      ink = mix(ink, in.color2.rgb, phase);\n"
    "      color.a = mix(color.a, in.color2.a, phase);\n"
    "    } else if (in.points0.w > 0.5) ink = mix(ink, in.color2.rgb, in.local.x / max(0.001, in.size.x));\n"
    "    return float4(ink, color.a * a);\n"
    "  }\n"
    "  return float4(color.rgb, color.a * inside);\n"
    "}\n"
    "fragment float4 fmain_lite(VOut in [[stage_in]],\n"
    "                      texture2d<float> atlas [[texture(0)]],\n"
    "                      sampler samp [[sampler(0)]],\n"
    "                      texture2d<float> backdrop [[texture(1)]],\n"
    "                      sampler backdropSamp [[sampler(1)]],\n"
    "                      constant ClipChain &clips [[buffer(0)]],\n"
    "                      constant SvgParams &svg [[buffer(1)]]) {\n"
    "  float4 color = quadColorLite(in, atlas, samp);\n"
    "  if (in.mask1.y > 0.0) color.rgb = mix(color.rgb, float3(dot(color.rgb, float3(0.2126, 0.7152, 0.0722))), in.mask1.y);\n"
    "  return float4(color.rgb, color.a * clipCoverage(in.screen_pos, clips) * maskCoverage(in));\n"
    "}\n";

/* The lite source: the full program's helpers up to its colour function, its SvgParams record
 * (the entry signatures match), then the branches above. NULL when the markers are missing. */
static char *lite_fragment_source(void) {
    const char *cut = strstr(kFragmentMSL, "float4 quadColor(VOut in");
    const char *svg = strstr(kFragmentMSL, "struct SvgParams {");
    const char *svg_end = svg != NULL ? strstr(svg, "};\n") : NULL;
    if (cut == NULL || svg == NULL || svg_end == NULL) return NULL;
    size_t head = (size_t)(cut - kFragmentMSL), record = (size_t)(svg_end + 3 - svg);
    char *source = malloc(head + record + strlen(kFragmentLiteMSL) + 1);
    if (source == NULL) return NULL;
    memcpy(source, kFragmentMSL, head);
    memcpy(source + head, svg, record);
    strcpy(source + head + record, kFragmentLiteMSL);
    return source;
}

bool kui_quad_is_lite(const KuiQuad *quad) {
    switch (quad->kind) {
    case 0: return quad->points[6] <= 0.5f;                       /* not the 4-sample path geometry */
    case 1: return quad->points[6] <= 0.0f;                       /* not an elliptical gradient */
    case 4: { /* not a single side of a mitred multi-colour border */
        int side = (int)quad->softness;
        return !(side >= 0 && side < 4 && quad->points[0] > 0.0f && quad->points[1] > 0.0f &&
                 quad->points[2] > 0.0f && quad->points[3] > 0.0f);
    }
    case 5: return quad->points[0] <= 0.0f && quad->softness <= 3.5f; /* round box, legacy tiling */
    case 6: return quad->points[4] <= 0.0f || quad->points[5] <= 0.0f; /* no text stroke */
    default: return false;
    }
}

static SDL_GPUShader *make_shader(SDL_GPUDevice *device, const char *code, SDL_GPUShaderStage stage,
                                  const char *entry) {
    const Uint8 *bytes = (const Uint8 *)code;
    size_t length = strlen(code);
    SDL_GPUShaderFormat format = SDL_GPU_SHADERFORMAT_MSL;
    if ((SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_MSL) == 0) {
        if ((SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_SPIRV) == 0) {
            SDL_SetError("kui: GPU backend needs Metal or SPIR-V shader support");
            return NULL;
        }
        bool vertex = stage == SDL_GPU_SHADERSTAGE_VERTEX;
        bytes = (const Uint8 *)(vertex ? kVertexSPIRV : kFragmentSPIRV);
        length = vertex ? sizeof(kVertexSPIRV) : sizeof(kFragmentSPIRV);
        entry = "main";
        format = SDL_GPU_SHADERFORMAT_SPIRV;
    }
    return SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
                                         .code = bytes,
                                         .code_size = length,
                                         .entrypoint = entry,
                                         .format = format,
                                         .stage = stage,
                                         .num_samplers = stage == SDL_GPU_SHADERSTAGE_FRAGMENT ? 2 : 0,
                                         .num_uniform_buffers = stage == SDL_GPU_SHADERSTAGE_FRAGMENT ? 2 : 1,
                                     });
}

static bool create_pipeline(KuiAppRec *app) {
    SDL_GPUShader *vertex = make_shader(app->gpu, kVertexMSL, SDL_GPU_SHADERSTAGE_VERTEX, "vmain");
    /* Measuring aids; either one turns the fast program off. KUI_GPU_PROBE=flat shades every quad
     * with its plain colour, which shows what the fragment program costs; KUI_GPU_PROBE=full draws
     * every quad with the full program. */
    const char *probe = getenv("KUI_GPU_PROBE");
    char *flat = NULL;
    if (probe != NULL && strcmp(probe, "flat") == 0) {
        const char *marker = "constant SvgParams &svg [[buffer(1)]]) {\n";
        const char *at = strstr(kFragmentMSL, "fragment float4 fmain(");
        at = at != NULL ? strstr(at, marker) : NULL;
        if (at != NULL) {
            size_t head = (size_t)(at - kFragmentMSL) + strlen(marker);
            const char *early = "  return in.color;\n";
            flat = malloc(strlen(kFragmentMSL) + strlen(early) + 1);
            if (flat != NULL) {
                memcpy(flat, kFragmentMSL, head);
                strcpy(flat + head, early);
                strcat(flat, kFragmentMSL + head);
            }
        }
    }
    SDL_GPUShader *fragment = make_shader(app->gpu, flat != NULL ? flat : kFragmentMSL, SDL_GPU_SHADERSTAGE_FRAGMENT, "fmain");
    free(flat);
    if (vertex == NULL || fragment == NULL) {
        if (vertex != NULL) {
            SDL_ReleaseGPUShader(app->gpu, vertex);
        }
        if (fragment != NULL) {
            SDL_ReleaseGPUShader(app->gpu, fragment);
        }
        return false;
    }
    SDL_GPUVertexAttribute attributes[13];
    for (int i = 0; i < 13; i++) {
        attributes[i] = (SDL_GPUVertexAttribute){
            .buffer_slot = 0,
            .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
            .location = (Uint32)i,
            .offset = (Uint32)(i * 16),
        };
    }
    SDL_GPUVertexBufferDescription buffer = {
        .slot = 0,
        .input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE,
        .instance_step_rate = 0,
        .pitch = KUI_INSTANCE_BYTES,
    };
    SDL_GPUColorTargetDescription target = {.format = app->gpu_format};
    target.blend_state = (SDL_GPUColorTargetBlendState){
        .src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
        .dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
        .color_blend_op = SDL_GPU_BLENDOP_ADD,
        .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
        .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
        .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
        .enable_blend = true,
    };
    app->pipeline = SDL_CreateGPUGraphicsPipeline(app->gpu, &(SDL_GPUGraphicsPipelineCreateInfo){
        .target_info = {.num_color_targets = 1, .color_target_descriptions = &target},
        .vertex_input_state = {
            .num_vertex_buffers = 1,
            .vertex_buffer_descriptions = &buffer,
            .num_vertex_attributes = 13,
            .vertex_attributes = attributes,
        },
        .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .rasterizer_state = {.fill_mode = SDL_GPU_FILLMODE_FILL, .cull_mode = SDL_GPU_CULLMODE_NONE},
        .vertex_shader = vertex,
        .fragment_shader = fragment,
    });
    /* The fast program exists only as Metal source; other backends draw every quad with the full one. */
    app->pipeline_lite = NULL;
    char *lite_source = (SDL_GetGPUShaderFormats(app->gpu) & SDL_GPU_SHADERFORMAT_MSL) != 0 &&
                                probe == NULL
                            ? lite_fragment_source() : NULL;
    SDL_GPUShader *lite = lite_source != NULL
                              ? make_shader(app->gpu, lite_source, SDL_GPU_SHADERSTAGE_FRAGMENT, "fmain_lite") : NULL;
    free(lite_source);
    if (lite != NULL) {
        SDL_GPUGraphicsPipelineCreateInfo info = {
            .target_info = {.num_color_targets = 1, .color_target_descriptions = &target},
            .vertex_input_state = {
                .num_vertex_buffers = 1,
                .vertex_buffer_descriptions = &buffer,
                .num_vertex_attributes = 13,
                .vertex_attributes = attributes,
            },
            .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
            .rasterizer_state = {.fill_mode = SDL_GPU_FILLMODE_FILL, .cull_mode = SDL_GPU_CULLMODE_NONE},
            .vertex_shader = vertex,
            .fragment_shader = lite,
        };
        app->pipeline_lite = SDL_CreateGPUGraphicsPipeline(app->gpu, &info);
        SDL_ReleaseGPUShader(app->gpu, lite);
    }
    SDL_ReleaseGPUShader(app->gpu, vertex);
    SDL_ReleaseGPUShader(app->gpu, fragment);
    return app->pipeline != NULL;
}

SDL_Rect kui_gpu_scissor(const float clip[4], float width, float height, int pixel_width, int pixel_height) {
    SDL_Rect empty = {0};
    if (!(width > 0.0f) || !(height > 0.0f) || pixel_width <= 0 || pixel_height <= 0) return empty;
    for (int i = 0; i < 4; i++) if (!isfinite(clip[i])) return empty;
    if (clip[2] <= clip[0] || clip[3] <= clip[1]) return empty;
    double sx = (double)pixel_width / width, sy = (double)pixel_height / height;
    int left = (int)fmax(0.0, fmin(pixel_width, floor(clip[0] * sx)));
    int top = (int)fmax(0.0, fmin(pixel_height, floor(clip[1] * sy)));
    int right = (int)fmax(left, fmin(pixel_width, ceil(clip[2] * sx)));
    int bottom = (int)fmax(top, fmin(pixel_height, ceil(clip[3] * sy)));
    return (SDL_Rect){left, top, right - left, bottom - top};
}

#if defined(SDL_PLATFORM_MACOS)
/* Back-to-back frames (the window appearing, an animation, a scroll) can leave the layer with a spare
 * drawable, and the pictures and pages built on the way leave freed pages in the allocator. The first
 * frame after a pause gives both back; a lone frame now and then never needs it. */
static void trim_after_burst(KuiAppRec *app) {
    Uint64 now = SDL_GetTicksNS();
    Uint64 gap = now - app->presented_ns;
    app->presented_ns = now;
    if (gap < 50000000u) {
        app->burst_presents++;
        return;
    }
    if (app->burst_presents > 1) {
        kui_platform_trim_drawables(app);
        app->relief_due = true;
    }
    app->burst_presents = 0;
    /* Handing pages back walks every zone, so at most every few seconds. */
    if (app->relief_due && (app->relieved_ns == 0 || now - app->relieved_ns > 5000000000u)) {
        app->relief_due = false;
        app->relieved_ns = now;
        /* Pictures scrolled past are worth keeping while the view moves, not once it has settled. */
        kui_image_trim(app, 0);
        malloc_zone_pressure_relief(NULL, 0);
    }
}
#endif

/* Whether this frame goes to a texture that can be read back, not to the window. */
static bool draws_aside(const KuiAppRec *app) { return app->headless || app->picturing; }

/* A hidden run draws into a texture of its own, which follows the app's size as a window's does. */
static bool ensure_headless_target(KuiAppRec *app) {
    int width = (int)(app->width * app->render_scale), height = (int)(app->height * app->render_scale);
    if (app->gpu_target != NULL && app->gpu_target_width == width && app->gpu_target_height == height) return true;
    SDL_GPUTexture *target = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = app->gpu_format,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    });
    if (target == NULL) return false;
    if (app->gpu_target != NULL) SDL_ReleaseGPUTexture(app->gpu, app->gpu_target);
    app->gpu_target = target;
    app->gpu_target_width = width;
    app->gpu_target_height = height;
    return true;
}

/* A program may end without destroying its window: it calls exit, or a test returns. A software
 * driver compiles and draws on its own threads, and must stop before exit unloads what they use. */
static void finish_at_exit(void) {
    for (KuiApp handle = 1; handle <= KUI_MAX_APPS; handle++) {
        KuiAppRec *app = kui_internal_app(handle);
        if (app != NULL && app->gpu != NULL) SDL_WaitForGPUIdle(app->gpu);
    }
}

bool kui_gpu_init(KuiAppRec *app) {
#if defined(SDL_PLATFORM_IOS) && TARGET_OS_SIMULATOR
    kui_uikit_allow_simulator_gpu();
#endif
    SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV;
    app->gpu = SDL_CreateGPUDevice(formats, false, NULL);
    if (app->gpu == NULL) {
        fprintf(stderr, "kui: no GPU device: %s\n", SDL_GetError());
        return false;
    }
    /* Registered after the driver loaded, so it runs before the driver's own cleanup. */
    static bool watching_exit;
    if (!watching_exit) watching_exit = atexit(finish_at_exit) == 0;
    if (app->window != NULL) {
        if (!SDL_ClaimWindowForGPUDevice(app->gpu, app->window)) {
            fprintf(stderr, "kui: cannot claim window: %s\n", SDL_GetError());
            return false;
        }
        app->gpu_window_claimed = true;
#if defined(SDL_PLATFORM_MACOS)
        kui_platform_limit_drawables(app);
        kui_platform_place_presses();
#endif
        app->gpu_format = SDL_GetGPUSwapchainTextureFormat(app->gpu, app->window);
    } else if (app->headless) {
        /* Windowless headless renders only to app->gpu_target; choose a colour-renderable format
         * matching the swapchain class readback already understands, without touching WindowServer. */
        app->gpu_format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    } else {
        return false;
    }
    /* Three frames in flight: the CPU never blocks on the frame the GPU is still drawing, so a
     * scroll's draw time stays even instead of landing in a burst every few frames. */
    SDL_SetGPUAllowedFramesInFlight(app->gpu, 3);
    app->present_mode = KUI_PRESENT_VSYNC;
    /* The platform tracks display changes. Only an explicit override pins target_hz. */

    if (!create_pipeline(app)) {
        fprintf(stderr, "kui: pipeline failed: %s\n", SDL_GetError());
        return false;
    }
    app->sampler = SDL_CreateGPUSampler(app->gpu, &(SDL_GPUSamplerCreateInfo){
        .min_filter = SDL_GPU_FILTER_LINEAR,
        .mag_filter = SDL_GPU_FILTER_LINEAR,
        .mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,
        .max_lod = 1000.0f,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
    });
    if (app->sampler == NULL) {
        return false;
    }
    app->instance_capacity = 0;
    if (!resize_instance_buffer(app, (int)KUI_INITIAL_QUADS)) {
        return false;
    }
    if (app->headless && !ensure_headless_target(app)) return false;
    if (!app->headless) SDL_Log("kui: GPU backend %s", SDL_GetGPUDeviceDriver(app->gpu));
    return true;
}

void kui_gpu_shutdown(KuiAppRec *app) {
    if (app == NULL || app->gpu == NULL) {
        return;
    }
    if (app->atlas_texture != NULL) {
        SDL_ReleaseGPUTexture(app->gpu, app->atlas_texture);
        app->atlas_texture = NULL;
    }
    if (app->gpu_target != NULL) {
        SDL_ReleaseGPUTexture(app->gpu, app->gpu_target);
        app->gpu_target = NULL;
    }
    kui_slide_forget(app);
    if (app->backdrop_scene) SDL_ReleaseGPUTexture(app->gpu, app->backdrop_scene);
    app->backdrop_scene = NULL;
    for (int depth = 0; depth < KUI_FILTER_DEPTH; depth++) {
        for (int slot = 0; slot < KUI_FILTER_SLOTS; slot++) {
            if (app->filter_textures[depth][slot] != NULL) {
                SDL_ReleaseGPUTexture(app->gpu, app->filter_textures[depth][slot]);
                app->filter_textures[depth][slot] = NULL;
            }
            app->filter_sizes[depth][slot][0] = 0;
            app->filter_sizes[depth][slot][1] = 0;
        }
    }
    for (int i = 0; i < app->svg_noise_count && i < 8; i++) {
        if (app->svg_noise_textures[i] != NULL) {
            SDL_ReleaseGPUTexture(app->gpu, app->svg_noise_textures[i]);
            app->svg_noise_textures[i] = NULL;
        }
        if (app->svg_noise_transfers[i] != NULL) {
            SDL_ReleaseGPUTransferBuffer(app->gpu, app->svg_noise_transfers[i]);
            app->svg_noise_transfers[i] = NULL;
        }
        app->svg_noise_hashes[i] = 0;
    }
    app->svg_noise_count = 0;
    free(app->filter_spans);
    app->filter_spans = NULL;
    app->filter_span_capacity = 0;
    free(app->filter_span_of);
    app->filter_span_of = NULL;
    app->filter_span_of_capacity = 0;
    free(app->filter_stack);
    app->filter_stack = NULL;
    app->filter_stack_capacity = 0;
    app->backdrop_width = 0;
    app->backdrop_height = 0;
    for (int i = 0; i <= KUI_BACKDROP_LEVELS; i++) {
        for (int slot = 0; slot < 2; slot++) {
            if (app->backdrop_levels[i][slot] != NULL) {
                SDL_ReleaseGPUTexture(app->gpu, app->backdrop_levels[i][slot]);
                app->backdrop_levels[i][slot] = NULL;
            }
        }
        app->backdrop_level_width[i] = 0;
        app->backdrop_level_height[i] = 0;
    }
    if (app->vbo != NULL) {
        SDL_ReleaseGPUBuffer(app->gpu, app->vbo);
        app->vbo = NULL;
    }
    if (app->upload != NULL) {
        SDL_ReleaseGPUTransferBuffer(app->gpu, app->upload);
        app->upload = NULL;
    }
    if (app->sampler != NULL) {
        SDL_ReleaseGPUSampler(app->gpu, app->sampler);
        app->sampler = NULL;
    }
    if (app->pipeline_lite != NULL) {
        SDL_ReleaseGPUGraphicsPipeline(app->gpu, app->pipeline_lite);
        app->pipeline_lite = NULL;
    }
    if (app->pipeline != NULL) {
        SDL_ReleaseGPUGraphicsPipeline(app->gpu, app->pipeline);
        app->pipeline = NULL;
    }
    if (app->gpu_window_claimed) SDL_ReleaseWindowFromGPUDevice(app->gpu, app->window);
    app->gpu_window_claimed = false;
    SDL_DestroyGPUDevice(app->gpu);
    app->gpu = NULL;
}

bool kui_gpu_begin(KuiAppRec *app, SDL_GPUCommandBuffer **out_command) {
    if (app == NULL || app->gpu == NULL) {
        return false;
    }
    SDL_GPUCommandBuffer *command = SDL_AcquireGPUCommandBuffer(app->gpu);
    if (command == NULL) {
        return false;
    }
    if (!kui_text_flush(app, command)) {
        SDL_SubmitGPUCommandBuffer(command);
        return false;
    }
    *out_command = command;
    return true;
}

static void pack_quad(float *out, const KuiQuad *quad) {
    /* Under perspective the shader gets the quad measured from one of its own points, where the
     * divisor is 1. The page's origin may lie behind the viewer. */
    KuiTransform t = {quad->xform[0], quad->xform[1], quad->xform[2], quad->xform[3], quad->xform2[0],
                      quad->xform2[1], quad->xform2[2], quad->xform2[3], quad->xform_w};
    double from[2];
    bool shown = kui_transform_recenter(&t, (double[4]){quad->x, quad->y, quad->w, quad->h}, from);
    out[0] = (float)(quad->x - from[0]);
    out[1] = (float)(quad->y - from[1]);
    out[2] = shown ? quad->w : 0.0f;
    out[3] = shown ? quad->h : 0.0f;
    for (int i = 0; i < 4; i++) {
        out[4 + i] = quad->color[i];
        out[8 + i] = quad->radii[i];
        out[12 + i] = quad->border[i];
    }
    out[16] = quad->u0;
    out[17] = quad->v0;
    out[18] = quad->u1;
    out[19] = quad->v1;
    out[20] = (float)quad->kind;
    out[21] = quad->softness;
    out[22] = quad->gradient[0];
    out[23] = quad->gradient[1];
    for (int i = 0; i < 4; i++) {
        out[24 + i] = quad->color2[i];
    }
    for (int i = 0; i < 8; i++) {
        out[28 + i] = quad->points[i];
    }
    float linear[4] = {(float)t.a, (float)t.b, (float)t.c, (float)t.d};
    float rest[4] = {(float)t.tx, (float)t.ty, (float)t.px, (float)t.py};
    memcpy(out + 36, linear, sizeof(linear));
    for (int i = 0; i < 8; i++) out[40 + i] = quad->mask[i];
    memcpy(out + 48, rest, sizeof(rest));
}

/* Backdrop filters. A marker quad (KUI_QUAD_BACKDROP_FILTER) sits between its node's shadow and
 * fill. A frame that holds markers renders into a sampled scene texture. At each marker the scene is
 * blurred into temporary targets and the marker composites the blurred box under the node's own fill,
 * through its colour matrix. A small blur runs horizontally, then vertically, at full resolution. A
 * large one first box-averages the scene into a smaller target, blurs there, and the composite
 * upsamples it (see the blur geometry below). The blur passes read their instances from the tail of
 * the vertex buffer, after the frame's quads. */
static int count_backdrop_markers(const KuiQuad *quads, int count) {
    int markers = 0;
    for (int i = 0; i < count; i++) {
        if (quads[i].kind == KUI_QUAD_BACKDROP_FILTER) {
            markers++;
        }
    }
    return markers;
}

/* Blending and P3 conversion need a sampled scene, but no blur scratch.
 * Allocate each blur pair only at the resolution its passes actually use. */
/* A texture of the window's format that a pass can draw into and a later one can read. */
static SDL_GPUTexture *create_scene(KuiAppRec *app, int width, int height) {
    return SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = app->gpu_format,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    });
}

static bool ensure_scene(KuiAppRec *app, int width, int height) {
    app->scene_frame = app->frame;
    if (app->backdrop_scene && app->backdrop_width == width && app->backdrop_height == height) return true;
    if (app->backdrop_scene) SDL_ReleaseGPUTexture(app->gpu, app->backdrop_scene);
    app->backdrop_scene = create_scene(app, width, height);
    app->backdrop_width = width;
    app->backdrop_height = height;
    return app->backdrop_scene != NULL;
}

/* Transient render targets never hold content across frames. Keep them through short gaps in an
 * animation. Frames that are not drawn use none, so what the visible frame used stays longer: a
 * change soon after finds it ready, and a window that has settled gives it back.
 * SDL defers destruction past in-flight commands. */
#define KUI_SETTLED_FRAMES 120
static bool surface_idle(const KuiAppRec *app, unsigned long long used) {
    return app->frame - used >= (used == app->drawn_frame ? KUI_SETTLED_FRAMES : 3u);
}

static void retire_surfaces(KuiAppRec *app) {
    if (app->backdrop_scene && surface_idle(app, app->scene_frame)) {
        SDL_ReleaseGPUTexture(app->gpu, app->backdrop_scene);
        app->backdrop_scene = NULL;
    }
    for (int i = 0; i <= KUI_BACKDROP_LEVELS; i++) {
        if (!surface_idle(app, app->blur_frame[i])) continue;
        for (int j = 0; j < 2; j++) {
            SDL_GPUTexture **slot = &app->backdrop_levels[i][j];
            if (*slot) SDL_ReleaseGPUTexture(app->gpu, *slot);
            *slot = NULL;
        }
    }
    for (int d = 0; d < KUI_FILTER_DEPTH; d++) {
        for (int j = 0; j < KUI_FILTER_SLOTS; j++) {
            SDL_GPUTexture **slot = &app->filter_textures[d][j];
            if (*slot && surface_idle(app, app->filter_frame[d][j])) {
                SDL_ReleaseGPUTexture(app->gpu, *slot);
                *slot = NULL;
            }
        }
    }
}

/* Blur geometry. A backdrop blur whose sigma is at most KUI_BACKDROP_TAP_SIGMA device pixels runs its
 * Gaussian at full resolution; its taps stay within the shader's reach of 64 per side. A larger sigma
 * first box-averages the scene into a target 2^k times smaller, blurs there with a sigma of at most
 * KUI_BACKDROP_LEVEL_SIGMA target texels, and lets the composite upsample the result. Each marker
 * reserves KUI_BACKDROP_PASSES instances after the frame's quads: the box downsample, the horizontal
 * pass and the vertical pass. */
#define KUI_BACKDROP_TAP_SIGMA 20.0
#define KUI_BACKDROP_LEVEL_SIGMA 16.0
#define KUI_BACKDROP_PASSES 3

/* The k in 2^k that a blur of this sigma (in device pixels) runs at. Zero runs at full resolution. */
static int backdrop_level_for(double sigma) {
    if (sigma <= KUI_BACKDROP_TAP_SIGMA) {
        return 0;
    }
    int k = 1;
    while (k < KUI_BACKDROP_LEVELS && sigma / (double)(1 << k) > KUI_BACKDROP_LEVEL_SIGMA) {
        k++;
    }
    return k;
}

/* The sigma of each downsampled pass, in target texels. The box average already spreads the scene by
 * (f * f - 1) / 12 square device pixels for a factor f, so the passes carry only the rest. */
static double backdrop_level_sigma(double sigma, int factor) {
    double rest = sigma * sigma - ((double)factor * factor - 1.0) / 12.0;
    return sqrt(fmax(rest, 0.0)) / (double)factor;
}

static bool filter_content_bounds(const KuiQuad *quads, int first, int end, float out[4]);

/* The rectangle on the screen that a marker, or a box inside it, covers: x0, y0, x1, y1 in CSS px. The
 * composite samples in screen coordinates, and a turned or scaled marker leaves its own rectangle. */
static void backdrop_bounds(const KuiAppRec *app, const KuiQuad *marker, float bounds[4]) {
    if (!filter_content_bounds(marker, 0, 1, bounds)) {
        bounds[0] = bounds[1] = 0;
        bounds[2] = app->width;
        bounds[3] = app->height;
    }
}

/* The rectangle that a blur's passes cover: the marker's, and one target texel more on each side, or two
 * for a downsampled blur. The bilinear taps at the box edge then read texels that a pass drew. The
 * marker's own pad does not do that for a box that is scaled down, whose pad is less than a texel. */
static void backdrop_pass_bounds(const KuiAppRec *app, const KuiQuad *marker, int level, int target_width,
                                 int target_height, float bounds[4]) {
    float texels = level > 0 ? 2.0f : 1.0f;
    float margin_x = texels * (float)app->width / (float)target_width;
    float margin_y = texels * (float)app->height / (float)target_height;
    backdrop_bounds(app, marker, bounds);
    bounds[0] = (float)fmax(0.0, bounds[0] - margin_x);
    bounds[1] = (float)fmax(0.0, bounds[1] - margin_y);
    bounds[2] = (float)fmin((double)app->width, bounds[2] + margin_x);
    bounds[3] = (float)fmin((double)app->height, bounds[3] + margin_y);
}

/* The instances for one marker's blur. Each pass clamps its taps to the node's own box, so the blur
 * reads only the node's backdrop and its edge pixels repeat the box edge. Pass 0 is the box
 * downsample, which only a downsampled blur draws; passes 1 and 2 are the horizontal and vertical
 * blur. The taps step one target texel, so each blur sigma is in that texel's units. */
static void backdrop_pass_quads(const KuiAppRec *app, const KuiQuad *marker, float css_per_pixel,
                                int pixel_width, int pixel_height, KuiQuad out[KUI_BACKDROP_PASSES]) {
    double sigma = marker->softness / css_per_pixel;
    int k = backdrop_level_for(sigma);
    int factor = k > 0 ? 1 << k : 1;
    int target_width = k > 0 ? (pixel_width + factor - 1) / factor : pixel_width;
    int target_height = k > 0 ? (pixel_height + factor - 1) / factor : pixel_height;
    float bounds[4];
    backdrop_pass_bounds(app, marker, k, target_width, target_height, bounds);
    float texel_x = k > 0 ? (float)app->width / (float)target_width : css_per_pixel;
    float texel_y = k > 0 ? (float)app->height / (float)target_height : css_per_pixel;
    double blur = k > 0 ? backdrop_level_sigma(sigma, factor) : sigma;
    /* The node's box as the screen shows it, without the pad around it. */
    KuiQuad box = *marker;
    float taps[4], pad = marker->points[4];
    box.x += pad;
    box.y += pad;
    box.w -= 2.0f * pad;
    box.h -= 2.0f * pad;
    backdrop_bounds(app, &box, taps);
    for (int pass = 0; pass < KUI_BACKDROP_PASSES; pass++) {
        KuiQuad *quad = &out[pass];
        memset(quad, 0, sizeof(*quad));
        quad->x = bounds[0];
        quad->y = bounds[1];
        quad->w = bounds[2] - bounds[0];
        quad->h = bounds[3] - bounds[1];
        quad->color[0] = 1.0f;
        quad->color[1] = 1.0f;
        quad->color[2] = 1.0f;
        quad->color[3] = 1.0f;
        quad->points[1] = 1.0f / (float)app->width;
        quad->points[2] = 1.0f / (float)app->height;
        quad->points[4] = taps[0];
        quad->points[5] = taps[1];
        quad->points[6] = taps[2];
        quad->points[7] = taps[3];
        if (pass == 0) {
            quad->kind = KUI_QUAD_BACKDROP_DOWNSAMPLE;
            quad->softness = (float)factor;
            quad->gradient[0] = texel_x / (float)factor;
            quad->gradient[1] = texel_y / (float)factor;
        } else {
            quad->kind = KUI_QUAD_BACKDROP_BLUR;
            quad->softness = (float)blur;
            quad->gradient[0] = pass == 1 ? texel_x : 0.0f;
            quad->gradient[1] = pass == 1 ? 0.0f : texel_y;
        }
    }
}

/* The two targets of one downsampling factor, sized for this frame. They are created on first use and
 * replaced when the frame size changes. Returns false when the GPU cannot create them. */
static bool ensure_backdrop_level(KuiAppRec *app, int level, int width, int height) {
    int i = level;
    app->blur_frame[i] = app->frame;
    if (app->backdrop_levels[i][0] && app->backdrop_levels[i][1] && app->backdrop_level_width[i] == width &&
        app->backdrop_level_height[i] == height) {
        return true;
    }
    for (int slot = 0; slot < 2; slot++) {
        if (app->backdrop_levels[i][slot] != NULL) {
            SDL_ReleaseGPUTexture(app->gpu, app->backdrop_levels[i][slot]);
            app->backdrop_levels[i][slot] = NULL;
        }
    }
    app->backdrop_level_width[i] = 0;
    app->backdrop_level_height[i] = 0;
    for (int slot = 0; slot < 2; slot++) {
        app->backdrop_levels[i][slot] = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
            .type = SDL_GPU_TEXTURETYPE_2D,
            .format = app->gpu_format,
            .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
            .width = (Uint32)width,
            .height = (Uint32)height,
            .layer_count_or_depth = 1,
            .num_levels = 1,
            .sample_count = SDL_GPU_SAMPLECOUNT_1,
        });
        if (app->backdrop_levels[i][slot] == NULL) {
            return false;
        }
    }
    app->backdrop_level_width[i] = width;
    app->backdrop_level_height[i] = height;
    return true;
}

/* A view maps the rectangle [origin, origin + extent] of the quads' CSS coordinates onto a target of
 * pixel_width by pixel_height pixels. The frame view has origin zero and the app's size. A filter layer
 * has the view of its own bounds, so its texture holds only that rectangle. */
typedef struct KuiView {
    float origin_x;
    float origin_y;
    float extent_x;
    float extent_y;
    int pixel_width;
    int pixel_height;
} KuiView;

static void bind_quad_pipeline(KuiAppRec *app, SDL_GPUCommandBuffer *command, SDL_GPURenderPass *pass,
                               const KuiView *view) {
    SDL_BindGPUGraphicsPipeline(pass, app->pipeline);
    SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){.buffer = app->vbo, .offset = 0}, 1);
    float uniform[4] = {view->extent_x, view->extent_y, view->origin_x, view->origin_y};
    SDL_PushGPUVertexUniformData(command, 0, uniform, sizeof(uniform));
}

static SDL_GPURenderPass *begin_quad_pass(SDL_GPUCommandBuffer *command, SDL_GPUTexture *texture,
                                          SDL_FColor clear, SDL_GPULoadOp load) {
    SDL_GPUColorTargetInfo color = {0};
    color.texture = texture;
    color.clear_color = clear;
    color.load_op = load;
    color.store_op = SDL_GPU_STOREOP_STORE;
    return SDL_BeginGPURenderPass(command, &color, 1, NULL);
}

/* The scissor of a clip rectangle, in the target pixels of a view. */
static SDL_Rect view_scissor(const KuiView *view, const float clip[4]) {
    float local[4] = {clip[0] - view->origin_x, clip[1] - view->origin_y, clip[2] - view->origin_x,
                      clip[3] - view->origin_y};
    return kui_gpu_scissor(local, view->extent_x, view->extent_y, view->pixel_width, view->pixel_height);
}

static void bind_quad_textures(KuiAppRec *app, SDL_GPURenderPass *pass, SDL_GPUTexture *first,
                               SDL_GPUTexture *second) {
    SDL_GPUTextureSamplerBinding bindings[2] = {
        {.texture = first, .sampler = app->sampler},
        {.texture = second, .sampler = app->sampler},
    };
    SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
}

/* Draws quads [start, end) as batches that share a texture and a clip. A non-NULL override_texture
 * replaces the texture of every quad in the range. */
static void draw_quad_run(KuiAppRec *app, SDL_GPUCommandBuffer *command, SDL_GPURenderPass *pass,
                          const KuiQuad *quads, int start, int end, SDL_GPUTexture *override_texture,
                          const KuiView *view, float css_per_pixel, int *pushed_chain) {
    /* Callers bind the full program; the fast one covers plain quads outside P3 compositing. */
    bool use_lite = app->pipeline_lite != NULL && !app->display_p3_blend;
    bool lite_bound = false;
    while (start < end) {
        SDL_GPUTexture *texture = override_texture;
        if (texture == NULL) {
            texture = quads[start].texture != NULL ? quads[start].texture : app->atlas_texture;
        }
        bool lite = use_lite && kui_quad_is_lite(&quads[start]);
        int run_end = start + 1;
        while (run_end < end) {
            SDL_GPUTexture *next = quads[run_end].texture != NULL ? quads[run_end].texture : app->atlas_texture;
            if (next != texture || quads[run_end].clip_chain != quads[start].clip_chain ||
                memcmp(quads[start].clip, quads[run_end].clip, sizeof(quads[start].clip)) != 0 ||
                (use_lite && kui_quad_is_lite(&quads[run_end]) != lite)) {
                break;
            }
            run_end++;
        }
        if (lite != lite_bound) {
            /* Switching programs rebinds the vertex buffer, the view and the clip chain with it. */
            SDL_BindGPUGraphicsPipeline(pass, lite ? app->pipeline_lite : app->pipeline);
            SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){.buffer = app->vbo, .offset = 0}, 1);
            float uniform[4] = {view->extent_x, view->extent_y, view->origin_x, view->origin_y};
            SDL_PushGPUVertexUniformData(command, 0, uniform, sizeof(uniform));
            *pushed_chain = -1;
            lite_bound = lite;
        }
        bind_quad_textures(app, pass, texture, texture);
        SDL_Rect scissor = view_scissor(view, quads[start].clip);
        if (scissor.w > 0 && scissor.h > 0) {
            int chain = quads[start].clip_chain;
            if (chain < 0 || chain >= app->clip_chain_count) {
                chain = 0;
            }
            if (chain != *pushed_chain) {
                KuiClipChain data = {0};
                if (chain < app->clip_chain_count) {
                    data = app->clip_chains[chain];
                }
                data.count[1] = css_per_pixel;
                data.count[2] = app->display_p3_blend;
                SDL_PushGPUFragmentUniformData(command, 0, &data, sizeof(data));
                *pushed_chain = chain;
            }
            SDL_SetGPUScissor(pass, &scissor);
            SDL_DrawGPUPrimitives(pass, 6, (Uint32)(run_end - start), 0, (Uint32)start);
            app->draw_calls++;
            app->submitted_instances += run_end - start;
        }
        start = run_end;
    }
    if (lite_bound) {
        /* Leave the full program bound, as the caller expects for the draws that follow. */
        SDL_BindGPUGraphicsPipeline(pass, app->pipeline);
        SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){.buffer = app->vbo, .offset = 0}, 1);
        float uniform[4] = {view->extent_x, view->extent_y, view->origin_x, view->origin_y};
        SDL_PushGPUVertexUniformData(command, 0, uniform, sizeof(uniform));
        *pushed_chain = -1;
    }
}

/* One blur pass: samples source over the marker rectangle and writes destination. The instance
 * at `instance` holds the direction and the clamp box. */
static void draw_backdrop_pass(KuiAppRec *app, SDL_GPUCommandBuffer *command, SDL_GPUTexture *source,
                               SDL_GPUTexture *destination, const float rect[4], int instance,
                               const KuiView *view, float css_per_pixel) {
    SDL_FColor clear = {0.0f, 0.0f, 0.0f, 0.0f};
    SDL_GPURenderPass *pass = begin_quad_pass(command, destination, clear, SDL_GPU_LOADOP_DONT_CARE);
    bind_quad_pipeline(app, command, pass, view);
    bind_quad_textures(app, pass, source, source);
    KuiClipChain none = {0};
    none.count[1] = css_per_pixel;
    SDL_PushGPUFragmentUniformData(command, 0, &none, sizeof(none));
    SDL_Rect scissor = view_scissor(view, rect);
    if (scissor.w > 0 && scissor.h > 0) {
        SDL_SetGPUScissor(pass, &scissor);
        SDL_DrawGPUPrimitives(pass, 6, 1, 0, (Uint32)instance);
        app->draw_calls++;
        app->submitted_instances++;
    }
    SDL_EndGPURenderPass(pass);
}

/* Blurs the scene behind one marker and returns the texture that holds the blurred box. Returns NULL
 * when a downsampled target cannot be created; the marker is then left out of the frame. */
static SDL_GPUTexture *draw_backdrop_blur(KuiAppRec *app, SDL_GPUCommandBuffer *command, SDL_GPUTexture *scene,
                                          const KuiQuad *marker, int instance, const KuiView *frame,
                                          float css_per_pixel) {
    int k = backdrop_level_for(marker->softness / css_per_pixel);
    int target_width = frame->pixel_width;
    int target_height = frame->pixel_height;
    if (k > 0) {
        int factor = 1 << k;
        target_width = (frame->pixel_width + factor - 1) / factor;
        target_height = (frame->pixel_height + factor - 1) / factor;
    }
    if (!ensure_backdrop_level(app, k, target_width, target_height)) return NULL;
    SDL_GPUTexture *first = app->backdrop_levels[k][0];
    SDL_GPUTexture *second = app->backdrop_levels[k][1];
    float bounds[4];
    backdrop_pass_bounds(app, marker, k, target_width, target_height, bounds);
    KuiView target = *frame;
    target.pixel_width = target_width;
    target.pixel_height = target_height;
    if (k == 0) {
        draw_backdrop_pass(app, command, scene, first, bounds, instance + 1, &target, css_per_pixel);
        draw_backdrop_pass(app, command, first, second, bounds, instance + 2, &target, css_per_pixel);
        return second;
    }
    draw_backdrop_pass(app, command, scene, first, bounds, instance, &target, css_per_pixel);
    draw_backdrop_pass(app, command, first, second, bounds, instance + 1, &target, css_per_pixel);
    draw_backdrop_pass(app, command, second, first, bounds, instance + 2, &target, css_per_pixel);
    return first;
}

/* Filter layers. A filtered node draws its subtree into a layer texture, blurs the layer and composites
 * it over whatever the parent has drawn. A span's layer covers its content grown by three sigmas and the
 * shadow offset, clamped to the frame with half a frame of margin. A blur sigma too large for the shader's
 * taps runs at a factor 2^k smaller: a box downsample, the blur there and a bilinear composite. The
 * span's passes sit after the frame's quads, six per span, in the order of prepare_filter_span. */
#define KUI_FILTER_SLOT_CONTENT 0
#define KUI_FILTER_SLOT_A 1
#define KUI_FILTER_SLOT_B 2
/* A span's content layer may cover at most this many times the frame's pixels. */
#define KUI_FILTER_PIXEL_LIMIT 4

typedef struct KuiFilterSpan {
    int begin;           /* the begin marker's index in the quad list */
    int end;             /* the end marker's index, or -1 when the list ends first */
    int depth;           /* the number of spans this one is nested in */
    int level;           /* k: the blur and shadow run at factor 2^k */
    int pw;              /* the content layer's width and height in pixels */
    int ph;
    int lw;              /* the downsampled layers in pixels; equal to pw and ph at level 0 */
    int lh;
    float x0;            /* the layer's rectangle in CSS px */
    float y0;
    float w;
    float h;
    bool blurred;        /* the content takes a Gaussian blur */
    bool shadowed;       /* the drop-shadow draws */
    bool blended;        /* the content blends with its parent through mix-blend-mode */
    int blend_mode;
    int parent;          /* enclosing span at the next outer depth, or -1 for the frame */
    int target_pw, target_ph; /* the parent target the blended layer composites over */
    float target_x, target_y, target_w, target_h;
    bool valid;          /* the span draws as a layer */
    float clip[4];       /* the begin marker's clip, for the composites */
    int clip_chain;
    /* SVG filter span: graph, pass dispatch metadata, and per-pass uniform values. */
    const KuiSvgFilter *svg;
    int svg_pass_count;
    int svg_output_pass;
    int svg_pass_dst[KUI_FILTER_PASSES];
    int svg_pass_src_a[KUI_FILTER_PASSES];
    int svg_pass_src_b[KUI_FILTER_PASSES];
    int svg_pass_noise_node[KUI_FILTER_PASSES];
    bool svg_pass_load[KUI_FILTER_PASSES];
    KuiSvgParams svg_params[KUI_FILTER_PASSES];
    KuiQuad passes[KUI_FILTER_PASSES];
} KuiFilterSpan;

static bool is_filter_marker(int kind) {
    return kind == KUI_QUAD_FILTER_BEGIN || kind == KUI_QUAD_FILTER_END;
}

static bool is_marker_kind(int kind) {
    return kind == KUI_QUAD_BACKDROP_FILTER || is_filter_marker(kind);
}

static int count_filter_begins(const KuiQuad *quads, int count) {
    int begins = 0;
    for (int i = 0; i < count; i++) {
        if (quads[i].kind == KUI_QUAD_FILTER_BEGIN) {
            begins++;
        }
    }
    return begins;
}

/* The rectangle that the quads in [first, end) cover, in CSS px. A transformed quad contributes
 * the corners of its transformed rectangle. Returns false when no quad covers an area. */
static bool filter_content_bounds(const KuiQuad *quads, int first, int end, float out[4]) {
    float x0 = INFINITY;
    float y0 = INFINITY;
    float x1 = -INFINITY;
    float y1 = -INFINITY;
    for (int i = first; i < end; i++) {
        const KuiQuad *quad = &quads[i];
        if (is_filter_marker(quad->kind) || !(quad->w > 0.0f) || !(quad->h > 0.0f)) {
            continue;
        }
        bool moved = quad->xform[0] != 0.0f || quad->xform[1] != 0.0f || quad->xform[2] != 0.0f ||
                     quad->xform[3] != 0.0f;
        float corner_x[4] = {quad->x, quad->x + quad->w, quad->x, quad->x + quad->w};
        float corner_y[4] = {quad->y, quad->y, quad->y + quad->h, quad->y + quad->h};
        for (int c = 0; c < 4; c++) {
            float px = corner_x[c];
            float py = corner_y[c];
            if (moved) {
                float w = quad->xform2[2] * px + quad->xform2[3] * py + 1.0f + quad->xform_w;
                if (w <= 1e-6f) {
                    /* The quad passes the viewer here, so it has no edge on this side. */
                    x0 = y0 = -1e5f;
                    x1 = y1 = 1e5f;
                    continue;
                }
                float tx = (quad->xform[0] * px + quad->xform[2] * py + quad->xform2[0]) / w;
                float ty = (quad->xform[1] * px + quad->xform[3] * py + quad->xform2[1]) / w;
                px = tx;
                py = ty;
            }
            if (!isfinite(px) || !isfinite(py)) {
                return false;
            }
            x0 = fminf(x0, px);
            y0 = fminf(y0, py);
            x1 = fmaxf(x1, px);
            y1 = fmaxf(y1, py);
        }
    }
    if (!(x1 > x0) || !(y1 > y0)) {
        return false;
    }
    out[0] = x0;
    out[1] = y0;
    out[2] = x1;
    out[3] = y1;
    return true;
}

/* Grows a scratch array to hold `needed` items. Returns false when memory runs out. */
static bool ensure_capacity(void **data, int *capacity, int needed, size_t size) {
    if (needed <= *capacity) {
        return true;
    }
    int next = *capacity > 0 ? *capacity : 64;
    while (next < needed) {
        next *= 2;
    }
    void *grown = realloc(*data, (size_t)next * size);
    if (grown == NULL) {
        return false;
    }
    *data = grown;
    *capacity = next;
    return true;
}


/* Adds one SVG graph pass to a span. Returns its pass index or -1 when the fixed pass table is full. */
static int svg_push_pass(KuiFilterSpan *span, int kind, int dst, int src_a, int src_b, bool load,
                         int noise_node) {
    if (span->svg_pass_count >= KUI_FILTER_PASSES) return -1;
    int index = span->svg_pass_count++;
    KuiQuad *q = &span->passes[index];
    memset(q, 0, sizeof(*q));
    q->x = span->x0;
    q->y = span->y0;
    q->w = span->w;
    q->h = span->h;
    q->u1 = 1.0f;
    q->v1 = 1.0f;
    for (int c = 0; c < 4; c++) q->color[c] = 1.0f;
    q->kind = kind;
    span->svg_pass_dst[index] = dst;
    span->svg_pass_src_a[index] = src_a;
    span->svg_pass_src_b[index] = src_b;
    span->svg_pass_load[index] = load;
    span->svg_pass_noise_node[index] = noise_node;
    memset(&span->svg_params[index], 0, sizeof(KuiSvgParams));
    return index;
}

/* Lays out an SVG filter span: the region is the filter region around the node's border box,
 * clipped to the frame. The graph's source, primitive, and final output passes fill the
 * span's fixed pass table; all graph textures have the region's pixel dimensions. */
static bool prepare_svg_filter_span(KuiAppRec *app, KuiFilterSpan *span, const KuiQuad *begin,
                                    int pixel_width, int pixel_height) {
    const KuiSvgFilter *filter = kui_svg_filter_get(app, begin->svg_filter);
    if (filter == NULL || span->end < 0 || span->depth >= KUI_FILTER_DEPTH) return false;
    double box_x = begin->x, box_y = begin->y, box_w = begin->w, box_h = begin->h;
    if (!(box_w > 0.0) || !(box_h > 0.0)) return false;
    double rx0 = box_x + filter->region[0] * box_w;
    double ry0 = box_y + filter->region[1] * box_h;
    double rx1 = rx0 + filter->region[2] * box_w;
    double ry1 = ry0 + filter->region[3] * box_h;
    /* Filter output beyond the viewport is never visible; keep graph textures bounded. */
    if (rx0 < 0.0) rx0 = 0.0;
    if (ry0 < 0.0) ry0 = 0.0;
    if (rx1 > (double)app->width) rx1 = (double)app->width;
    if (ry1 > (double)app->height) ry1 = (double)app->height;
    if (!(rx1 > rx0) || !(ry1 > ry0)) return false;
    double scale_x = (double)pixel_width / (double)app->width;
    double scale_y = (double)pixel_height / (double)app->height;
    int pw = (int)ceil((rx1 - rx0) * scale_x);
    int ph = (int)ceil((ry1 - ry0) * scale_y);
    if (pw < 1 || ph < 1 ||
        (double)pw * (double)ph > KUI_FILTER_PIXEL_LIMIT * (double)pixel_width * (double)pixel_height) {
        return false;
    }
    span->x0 = (float)rx0;
    span->y0 = (float)ry0;
    span->w = (float)(rx1 - rx0);
    span->h = (float)(ry1 - ry0);
    span->pw = pw;
    span->ph = ph;
    span->lw = pw;
    span->lh = ph;
    span->level = 0;
    span->blurred = false;
    span->shadowed = false;
    span->blended = false;
    span->blend_mode = 0;
    span->svg = filter;
    span->svg_pass_count = 0;
    span->svg_output_pass = -1;
    span->clip_chain = begin->clip_chain;
    memcpy(span->clip, begin->clip, sizeof(span->clip));
    int next_slot = 1;
    int lin_src = next_slot++;
    if (lin_src >= KUI_FILTER_SLOTS) return false;
    if (svg_push_pass(span, KUI_QUAD_SVG_SOURCE_LINEAR, lin_src, 0, 0, false, -1) < 0) return false;
    int alpha_src = next_slot++;
    if (alpha_src >= KUI_FILTER_SLOTS) return false;
    if (svg_push_pass(span, KUI_QUAD_SVG_SOURCE_ALPHA, alpha_src, 0, 0, false, -1) < 0) return false;
    int result_slot[KUI_SVG_FILTER_MAX_NODES];
    for (int i = 0; i < KUI_SVG_FILTER_MAX_NODES; i++) result_slot[i] = -1;
    for (int i = 0; i < filter->count; i++) {
        const KuiSvgFilterNode *node = &filter->nodes[i];
        int in_a = node->in_a == -1 ? lin_src : node->in_a == -2 ? alpha_src
                 : (node->in_a >= 0 && node->in_a < i) ? result_slot[node->in_a] : lin_src;
        int in_b = node->in_b == -1 ? lin_src : node->in_b == -2 ? alpha_src
                 : (node->in_b >= 0 && node->in_b < i) ? result_slot[node->in_b] : lin_src;
        if (in_a < 0) in_a = lin_src;
        if (in_b < 0) in_b = lin_src;
        int dst = -1;
        if (node->type == KUI_SVG_BLUR) {
            double sx = node->sigma_x > 0.0 ? node->sigma_x * scale_x : 0.0;
            double sy = node->sigma_y > 0.0 ? node->sigma_y * scale_y : 0.0;
            if (sx <= 0.0 && sy <= 0.0) {
                result_slot[i] = in_a;
                continue;
            }
            int current = in_a;
            if (sx > 0.0) {
                int hdst = next_slot++;
                if (hdst >= KUI_FILTER_SLOTS) return false;
                int p = svg_push_pass(span, KUI_QUAD_LAYER_BLUR, hdst, current, current, false, -1);
                if (p < 0) return false;
                KuiQuad *q = &span->passes[p];
                /* Kind 18 reads the uv step in params.zw (quad gradient) and sigma in softness. */
                q->softness = (float)sx;
                q->gradient[0] = (float)(1.0 / (double)pw);
                q->gradient[1] = 0.0f;
                current = hdst;
            }
            if (sy > 0.0) {
                int vdst = next_slot++;
                if (vdst >= KUI_FILTER_SLOTS) return false;
                int p = svg_push_pass(span, KUI_QUAD_LAYER_BLUR, vdst, current, current, false, -1);
                if (p < 0) return false;
                KuiQuad *q = &span->passes[p];
                q->softness = (float)sy;
                q->gradient[0] = 0.0f;
                q->gradient[1] = (float)(1.0 / (double)ph);
                current = vdst;
            }
            result_slot[i] = current;
            dst = current;
        } else if (node->type == KUI_SVG_COLOR_MATRIX) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            int p = svg_push_pass(span, KUI_QUAD_SVG_MATRIX, dst, in_a, in_a, false, -1);
            if (p < 0) return false;
            for (int m = 0; m < 20; m++) span->svg_params[p].matrix[m] = (float)node->matrix[m];
        } else if (node->type == KUI_SVG_TURBULENCE) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            int p = svg_push_pass(span, KUI_QUAD_SVG_TURBULENCE, dst, dst, dst, false, i);
            if (p < 0) return false;
            KuiSvgParams *u = &span->svg_params[p];
            /* feTurbulence is anchored to the filtered element's local origin, not the page. */
            u->a[0] = (float)node->frequency_x;
            u->a[1] = (float)node->frequency_y;
            double octaves = node->octaves;
            int steps = octaves <= 0.0 ? 0 : (int)ceil(octaves);
            if (steps > 16) steps = 16;
            u->a[2] = (float)steps;
            u->a[3] = (float)node->noise_type;
            double device_scale = (double)pw / (span->w > 0.0f ? span->w : 1.0f);
            u->b[0] = (float)device_scale;
            u->b[1] = (float)(1.0 / device_scale);
            u->c[0] = begin->x;
            u->c[1] = begin->y;
        } else if (node->type == KUI_SVG_DISPLACEMENT) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            int p = svg_push_pass(span, KUI_QUAD_SVG_DISPLACE, dst, in_a, in_b, false, -1);
            if (p < 0) return false;
            KuiSvgParams *u = &span->svg_params[p];
            u->a[0] = (float)(node->scale_x / (span->w > 0.0f ? span->w : 1.0f));
            u->a[1] = (float)(node->scale_y / (span->h > 0.0f ? span->h : 1.0f));
            u->b[0] = (float)node->x_channel;
            u->b[1] = (float)node->y_channel;
        } else if (node->type == KUI_SVG_SPECULAR) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            int p = svg_push_pass(span, KUI_QUAD_SVG_SPECULAR, dst, in_a, in_a, false, -1);
            if (p < 0) return false;
            KuiSvgParams *u = &span->svg_params[p];
            u->a[0] = (float)node->surface_scale;
            u->a[1] = (float)node->specular_constant;
            u->a[2] = (float)node->specular_exponent;
            u->b[0] = (float)pw;
            u->b[1] = (float)ph;
            double az = node->azimuth * 3.14159265358979323846 / 180.0;
            double el = node->elevation * 3.14159265358979323846 / 180.0;
            u->c[0] = (float)(cos(az) * cos(el));
            u->c[1] = (float)(sin(az) * cos(el));
            u->c[2] = (float)sin(el);
            u->color[0] = (float)node->light[0];
            u->color[1] = (float)node->light[1];
            u->color[2] = (float)node->light[2];
        } else if (node->type == KUI_SVG_BLEND) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            int p = svg_push_pass(span, KUI_QUAD_SVG_BLEND, dst, in_a, in_b, false, -1);
            if (p < 0) return false;
            span->svg_params[p].a[0] = (float)node->blend_mode;
        } else if (node->type == KUI_SVG_COMPOSITE) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            int p = svg_push_pass(span, KUI_QUAD_SVG_COMPOSITE, dst, in_a, in_b, false, -1);
            if (p < 0) return false;
            for (int k = 0; k < 4; k++) span->svg_params[p].a[k] = (float)node->k[k];
        } else if (node->type == KUI_SVG_MERGE) {
            dst = next_slot++;
            if (dst >= KUI_FILTER_SLOTS) return false;
            for (int m = 0; m < node->merge_count; m++) {
                int ref = node->merge_in[m];
                int src = ref == -1 ? lin_src : ref == -2 ? alpha_src
                        : (ref >= 0 && ref < i) ? result_slot[ref] : lin_src;
                if (src < 0) src = lin_src;
                if (svg_push_pass(span, KUI_QUAD_SVG_COPY, dst, src, src, m > 0, -1) < 0) return false;
            }
        } else {
            return false;
        }
        result_slot[i] = dst;
    }
    int output_slot = result_slot[filter->output_node];
    if (output_slot < 0) output_slot = lin_src;
    if (span->svg_pass_count >= KUI_FILTER_PASSES) return false;
    int out = svg_push_pass(span, KUI_QUAD_SVG_OUTPUT, output_slot, output_slot, output_slot, false, -1);
    if (out < 0) return false;
    span->passes[out].color[3] = begin->color[3];
    span->svg_output_pass = out;
    for (int p = span->svg_pass_count; p < KUI_FILTER_PASSES; p++) memset(&span->passes[p], 0, sizeof(KuiQuad));
    span->target_pw = span->pw;
    span->target_ph = span->ph;
    span->valid = true;
    return true;
}

/* Lays out one span's layer and writes its six passes. The passes are, in order: the box downsample
 * (level above 0), the content blur's horizontal and vertical passes, the shadow's horizontal pass with
 * the offset, the shadow's vertical pass tinted with the shadow colour, and the composite. A span is
 * invalid when it has no blur and no shadow, no content, or too many pixels; its quads then draw inline. */
static void prepare_filter_span(KuiAppRec *app, const KuiQuad *quads, KuiFilterSpan *span, int pixel_width,
                                int pixel_height, const KuiView *target_view) {
    span->valid = false;
    span->svg = NULL;
    span->svg_pass_count = 0;
    if (span->end < 0 || span->depth >= KUI_FILTER_DEPTH || pixel_width <= 0 || pixel_height <= 0 ||
        !(app->width > 0.0) || !(app->height > 0.0)) {
        return;
    }
    const KuiQuad *begin = &quads[span->begin];
    if (begin->svg_filter > 0) {
        prepare_svg_filter_span(app, span, begin, pixel_width, pixel_height);
        return;
    }
    double blur = begin->softness > 0.0f && isfinite(begin->softness) ? begin->softness : 0.0;
    double dx = isfinite(begin->points[0]) ? begin->points[0] : 0.0;
    double dy = isfinite(begin->points[1]) ? begin->points[1] : 0.0;
    /* CSS filter drop-shadow takes a standard deviation directly. */
    double shadow_sigma = begin->points[2] > 0.0f && isfinite(begin->points[2]) ? begin->points[2] : 0.0;
    bool shadowed = begin->color[3] > 0.0f;
    int blend = begin->points[5] > 0.5f ? (int)(begin->points[5] + 0.5f) : 0;
    if (blur <= 0.0 && !shadowed && begin->points[3] <= 0 && blend == 0) {
        return;
    }
    float content[4];
    if (!filter_content_bounds(quads, span->begin + 1, span->end, content)) {
        return;
    }
    double scale_x = (double)pixel_width / app->width;
    double scale_y = (double)pixel_height / app->height;
    /* Rasterise a hard shadow on the device grid. Fractional layer bounds
     * resample the stationary source as well as the animated shadow. */
    if (shadowed && shadow_sigma == 0 && blur == 0) {
        dx = round(dx * scale_x) / scale_x;
        dy = round(dy * scale_y) / scale_y;
    }
    double margin_x = 3.0 * (blur + shadow_sigma) + fabs(dx) + 2.0;
    double margin_y = 3.0 * (blur + shadow_sigma) + fabs(dy) + 2.0;
    double frame_w = app->width;
    double frame_h = app->height;
    double x0 = fmax((double)content[0] - margin_x, -0.5 * frame_w);
    double y0 = fmax((double)content[1] - margin_y, -0.5 * frame_h);
    double x1 = fmin((double)content[2] + margin_x, 1.5 * frame_w);
    double y1 = fmin((double)content[3] + margin_y, 1.5 * frame_h);
    if (!(x1 > x0) || !(y1 > y0)) {
        return;
    }
    int pw = (int)ceil((x1 - x0) * scale_x);
    int ph = (int)ceil((y1 - y0) * scale_y);
    if (pw < 1 || ph < 1 ||
        (double)pw * (double)ph > KUI_FILTER_PIXEL_LIMIT * (double)pixel_width * (double)pixel_height) {
        return;
    }
    /* The blur runs with one sigma in device pixels. */
    double sigma1 = blur * scale_x;
    double sigma2 = shadow_sigma * scale_x;
    int level = backdrop_level_for(fmax(blur > 0.0 ? sigma1 : 0.0, shadowed ? sigma2 : 0.0));
    int factor = 1 << level;
    int lw = (pw + factor - 1) / factor;
    int lh = (ph + factor - 1) / factor;
    bool blurred = blur > 0.0;
    /* After a box downsample the average has its own spread, so the blur keeps only the rest of its
     * variance. A shadow from blurred content is already downsampled; one from sharp content is not. */
    double sigma1_texel = !blurred ? 0.0 : (level == 0 ? sigma1 : backdrop_level_sigma(sigma1, factor));
    double sigma2_texel = !shadowed ? 0.0
                          : level == 0 ? sigma2
                          : blurred ? sigma2 / (double)factor
                                    : backdrop_level_sigma(sigma2, factor);
    double width = x1 - x0;
    double height = y1 - y0;
    span->x0 = (float)x0;
    span->y0 = (float)y0;
    span->w = (float)width;
    span->h = (float)height;
    span->pw = pw;
    span->ph = ph;
    span->lw = lw;
    span->lh = lh;
    span->level = level;
    span->blurred = blurred;
    span->shadowed = shadowed;
    span->blended = blend != 0;
    span->blend_mode = blend;
    span->target_pw = target_view ? target_view->pixel_width : pixel_width;
    span->target_ph = target_view ? target_view->pixel_height : pixel_height;
    span->target_x = target_view ? target_view->origin_x : 0.0f;
    span->target_y = target_view ? target_view->origin_y : 0.0f;
    span->target_w = target_view ? target_view->extent_x : (float)app->width;
    span->target_h = target_view ? target_view->extent_y : (float)app->height;
    span->clip_chain = begin->clip_chain;
    memcpy(span->clip, begin->clip, sizeof(span->clip));
    for (int p = 0; p < KUI_FILTER_PASSES; p++) {
        KuiQuad *pass = &span->passes[p];
        memset(pass, 0, sizeof(*pass));
        pass->x = span->x0;
        pass->y = span->y0;
        pass->w = span->w;
        pass->h = span->h;
        pass->u1 = 1.0f;
        pass->v1 = 1.0f;
        for (int c = 0; c < 4; c++) {
            pass->color[c] = 1.0f;
        }
    }
    KuiQuad *down = &span->passes[0];
    down->kind = KUI_QUAD_LAYER_DOWNSAMPLE;
    down->softness = (float)factor;
    down->points[0] = (float)lw;
    down->points[1] = (float)lh;
    down->points[2] = (float)pw;
    down->points[3] = (float)ph;
    KuiQuad *horizontal = &span->passes[1];
    horizontal->kind = KUI_QUAD_LAYER_BLUR;
    horizontal->softness = (float)sigma1_texel;
    horizontal->gradient[0] = 1.0f / (float)lw;
    KuiQuad *vertical = &span->passes[2];
    vertical->kind = KUI_QUAD_LAYER_BLUR;
    vertical->softness = (float)sigma1_texel;
    vertical->gradient[1] = 1.0f / (float)lh;
    KuiQuad *shadow_h = &span->passes[3];
    shadow_h->kind = KUI_QUAD_LAYER_BLUR;
    shadow_h->softness = (float)sigma2_texel;
    shadow_h->gradient[0] = 1.0f / (float)lw;
    /* The shadow samples the layer one offset behind, so the copy lands offset forward. */
    shadow_h->points[4] = (float)(-dx / width);
    shadow_h->points[5] = (float)(-dy / height);
    KuiQuad *shadow_v = &span->passes[4];
    shadow_v->kind = KUI_QUAD_LAYER_SHADOW;
    shadow_v->softness = (float)sigma2_texel;
    shadow_v->gradient[1] = 1.0f / (float)lh;
    memcpy(shadow_v->color, begin->color, sizeof(shadow_v->color));
    span->passes[5].kind = KUI_QUAD_LAYER_COMPOSITE;
    span->passes[5].points[4] = begin->points[4];
    if (begin->points[3] > 0) span->passes[5].color[3] = begin->points[3];
    if (span->blended) {
        KuiQuad *comp = &span->passes[5];
        comp->kind = KUI_QUAD_LAYER_BLEND;
        comp->points[5] = (float)span->blend_mode;
        comp->points[6] = (float)(1.0 / (span->target_w > 0.0f ? span->target_w : 1.0f));
        comp->points[7] = (float)(1.0 / (span->target_h > 0.0f ? span->target_h : 1.0f));
        comp->gradient[0] = span->target_x;
        comp->gradient[1] = span->target_y;
    }
    span->valid = true;
}

/* A filter applies before the clips of the filtered node's ancestors: a blurred glow inside an
 * overflow: hidden card is blurred whole, then cut at the card's edge, so its colour runs right up to
 * that edge. The span's composite applies the clip the span opened under, so content that carries
 * only that clip draws into the layer unclipped. A clip of the filtered node's own still applies. */
static void release_span_clip(KuiQuad *quads, const KuiFilterSpan *span) {
    if (!span->valid) return;
    float whole[4] = {span->x0, span->y0, span->x0 + span->w, span->y0 + span->h};
    for (int i = span->begin + 1; i < span->end; i++) {
        KuiQuad *quad = &quads[i];
        if (is_filter_marker(quad->kind) || quad->kind == KUI_QUAD_BACKDROP_FILTER) continue;
        if (quad->clip_chain != span->clip_chain || memcmp(quad->clip, span->clip, sizeof(quad->clip)) != 0) continue;
        memcpy(quad->clip, whole, sizeof(whole));
        quad->clip_chain = 0;
    }
}

/* Lays out every span whose begin marker is in the packed quads. A begin marker's span index goes in
 * span_of at its own index. Returns the number of spans, which is zero when the scratch arrays cannot
 * grow; the device then draws the markers as nothing. */
static int prepare_filter_spans(KuiAppRec *app, KuiQuad *quads, int packed, int pixel_width,
                                int pixel_height) {
    int begins = count_filter_begins(quads, packed);
    if (begins == 0) {
        return 0;
    }
    if (!ensure_capacity((void **)&app->filter_span_of, &app->filter_span_of_capacity, packed, sizeof(int)) ||
        !ensure_capacity((void **)&app->filter_stack, &app->filter_stack_capacity, packed, sizeof(int)) ||
        !ensure_capacity((void **)&app->filter_spans, &app->filter_span_capacity, begins,
                         sizeof(KuiFilterSpan))) {
        return 0;
    }
    int *span_of = app->filter_span_of;
    int *stack = app->filter_stack;
    KuiFilterSpan *spans = app->filter_spans;
    int count = 0;
    int top = 0;
    for (int i = 0; i < packed; i++) {
        span_of[i] = -1;
        if (quads[i].kind == KUI_QUAD_FILTER_BEGIN) {
            KuiFilterSpan *span = &spans[count];
            memset(span, 0, sizeof(*span));
            span->begin = i;
            span->end = -1;
            span->depth = top;
            span->parent = top > 0 ? stack[top - 1] : -1;
            span_of[i] = count;
            stack[top++] = count;
            count++;
        } else if (quads[i].kind == KUI_QUAD_FILTER_END && top > 0) {
            spans[stack[--top]].end = i;
        }
    }
    for (int s = 0; s < count; s++) {
        KuiView target = {0.0f, 0.0f, (float)app->width, (float)app->height, pixel_width, pixel_height};
        if (spans[s].parent >= 0) {
            const KuiFilterSpan *outer = &spans[spans[s].parent];
            target = (KuiView){outer->x0, outer->y0, outer->w, outer->h, outer->pw, outer->ph};
        }
        prepare_filter_span(app, quads, &spans[s], pixel_width, pixel_height, &target);
        release_span_clip(quads, &spans[s]);
    }
    return count;
}

/* The instance buffer starts at KUI_INITIAL_QUADS and doubles when a frame needs more room.
 * SDL frees the replaced buffers once the GPU has finished with them, so the previous frame may
 * still be in flight when they are released here. */
static bool resize_instance_buffer(KuiAppRec *app, int needed) {
    if (needed > KUI_MAX_INSTANCES) {
        return false;
    }
    int capacity = (int)KUI_INITIAL_QUADS;
    while (capacity < needed) {
        capacity *= 2;
    }
    Uint32 bytes = (Uint32)capacity * KUI_INSTANCE_BYTES;
    SDL_GPUBuffer *vbo = SDL_CreateGPUBuffer(app->gpu, &(SDL_GPUBufferCreateInfo){
        .usage = SDL_GPU_BUFFERUSAGE_VERTEX,
        .size = bytes,
    });
    SDL_GPUTransferBuffer *upload = SDL_CreateGPUTransferBuffer(app->gpu, &(SDL_GPUTransferBufferCreateInfo){
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = bytes,
    });
    if (vbo == NULL || upload == NULL) {
        if (vbo != NULL) {
            SDL_ReleaseGPUBuffer(app->gpu, vbo);
        }
        if (upload != NULL) {
            SDL_ReleaseGPUTransferBuffer(app->gpu, upload);
        }
        return false;
    }
    if (app->vbo != NULL) {
        SDL_ReleaseGPUBuffer(app->gpu, app->vbo);
    }
    if (app->upload != NULL) {
        SDL_ReleaseGPUTransferBuffer(app->gpu, app->upload);
    }
    app->vbo = vbo;
    app->upload = upload;
    app->vbo_capacity = bytes;
    app->instance_capacity = capacity;
    return true;
}

/* The layer target of one slot at one nesting depth, sized for this span. Each depth owns three slots:
 * the content layer and two downsampled layers. A target is replaced when its size changes. Returns
 * false when the GPU cannot create it. */
static bool ensure_filter_texture(KuiAppRec *app, int depth, int slot, int width, int height) {
    app->filter_frame[depth][slot] = app->frame;
    if (app->filter_textures[depth][slot] != NULL && app->filter_sizes[depth][slot][0] == width &&
        app->filter_sizes[depth][slot][1] == height) {
        return true;
    }
    if (app->filter_textures[depth][slot] != NULL) {
        SDL_ReleaseGPUTexture(app->gpu, app->filter_textures[depth][slot]);
        app->filter_textures[depth][slot] = NULL;
    }
    app->filter_sizes[depth][slot][0] = 0;
    app->filter_sizes[depth][slot][1] = 0;
    app->filter_textures[depth][slot] = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = app->gpu_format,
        .usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)width,
        .height = (Uint32)height,
        .layer_count_or_depth = 1,
        .num_levels = 1,
        .sample_count = SDL_GPU_SAMPLECOUNT_1,
    });
    if (app->filter_textures[depth][slot] == NULL) {
        return false;
    }
    app->filter_sizes[depth][slot][0] = width;
    app->filter_sizes[depth][slot][1] = height;
    return true;
}

/* An opacity-only layer can use the idle blur target. That keeps a
 * neighbouring drop shadow's content and shadow textures resident. */
static int content_slot(const KuiFilterSpan *span) {
    if (span->svg != NULL) return KUI_FILTER_SLOT_CONTENT;
    return span->blurred || span->shadowed ? KUI_FILTER_SLOT_CONTENT : KUI_FILTER_SLOT_A;
}

static bool filter_layers_ready(KuiAppRec *app, const KuiFilterSpan *span) {
    if (span->svg != NULL) {
        if (!ensure_filter_texture(app, span->depth, KUI_FILTER_SLOT_CONTENT, span->pw, span->ph)) return false;
        for (int p = 0; p < span->svg_pass_count; p++) {
            int slot = span->svg_pass_dst[p];
            if (slot != KUI_FILTER_SLOT_CONTENT &&
                !ensure_filter_texture(app, span->depth, slot, span->pw, span->ph)) return false;
        }
        return true;
    }
    if (span->blended) {
        return ensure_filter_texture(app, span->depth, content_slot(span), span->pw, span->ph) &&
               ensure_filter_texture(app, span->depth, KUI_FILTER_SLOT_B, span->target_pw, span->target_ph);
    }
    bool need_a = span->blurred || span->level > 0;
    bool need_b = span->shadowed || span->level > 0;
    return ensure_filter_texture(app, span->depth, content_slot(span), span->pw, span->ph) &&
           (!need_a || ensure_filter_texture(app, span->depth, KUI_FILTER_SLOT_A, span->lw, span->lh)) &&
           (!need_b || ensure_filter_texture(app, span->depth, KUI_FILTER_SLOT_B, span->lw, span->lh));
}

/* What one frame draws with: the quads, the frame's targets and the bookkeeping of its tail passes. */
typedef struct KuiDraw {
    KuiAppRec *app;
    SDL_GPUCommandBuffer *command;
    const KuiQuad *quads;
    int packed;
    int backdrop_markers;   /* the packed backdrop markers, which the filter passes follow */
    int backdrop_rank;      /* the backdrop markers drawn so far, in list order */
    const KuiFilterSpan *spans;
    const int *span_of;     /* NULL when the spans could not be laid out */
    SDL_GPUTexture *scene;
    bool layered;
    const KuiView *frame;
    float css_per_pixel;
} KuiDraw;

static void draw_quads(KuiDraw *d, int begin, int end, SDL_GPUTexture *target, const KuiView *view,
                       SDL_GPULoadOp load, SDL_FColor clear);

/* One pass of a layer pipeline: reads source, writes destination over the whole span layer, which is
 * `view` with the destination's pixel size. The destination is cleared first. */
static void draw_layer_pass(KuiDraw *d, SDL_GPUTexture *source, SDL_GPUTexture *destination, int instance,
                            int width, int height, const KuiView *layer) {
    KuiAppRec *app = d->app;
    KuiView view = *layer;
    view.pixel_width = width;
    view.pixel_height = height;
    SDL_FColor empty = {0.0f, 0.0f, 0.0f, 0.0f};
    SDL_GPURenderPass *pass = begin_quad_pass(d->command, destination, empty, SDL_GPU_LOADOP_CLEAR);
    bind_quad_pipeline(app, d->command, pass, &view);
    bind_quad_textures(app, pass, source, source);
    KuiClipChain none = {0};
    none.count[1] = d->css_per_pixel;
    SDL_PushGPUFragmentUniformData(d->command, 0, &none, sizeof(none));
    SDL_Rect whole = {0, 0, width, height};
    SDL_SetGPUScissor(pass, &whole);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, (Uint32)instance);
    app->draw_calls++;
    app->submitted_instances++;
    SDL_EndGPURenderPass(pass);
}

/* One composite inside an open pass over the parent: draws the source over the span's rectangle,
 * clipped as the begin marker was. */
static void draw_layer_composite(KuiDraw *d, SDL_GPURenderPass *pass, SDL_GPUTexture *source, int instance,
                                 const float clip[4], int chain, const KuiView *view) {
    KuiAppRec *app = d->app;
    SDL_Rect scissor = view_scissor(view, clip);
    if (scissor.w <= 0 || scissor.h <= 0) {
        return;
    }
    bind_quad_textures(app, pass, source, source);
    if (chain < 0 || chain >= app->clip_chain_count) {
        chain = 0;
    }
    KuiClipChain data = {0};
    if (chain < app->clip_chain_count) {
        data = app->clip_chains[chain];
    }
    data.count[1] = d->css_per_pixel;
    SDL_PushGPUFragmentUniformData(d->command, 0, &data, sizeof(data));
    SDL_SetGPUScissor(pass, &scissor);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, (Uint32)instance);
    app->draw_calls++;
    app->submitted_instances++;
}

/* Composites a blended layer over the snapshot of the parent target behind it. */
static void draw_blend_composite(KuiDraw *d, SDL_GPURenderPass *pass, SDL_GPUTexture *source,
                                 SDL_GPUTexture *backdrop, int instance, const float clip[4], int chain,
                                 const KuiView *view) {
    KuiAppRec *app = d->app;
    SDL_Rect scissor = view_scissor(view, clip);
    if (scissor.w <= 0 || scissor.h <= 0) {
        return;
    }
    bind_quad_textures(app, pass, source, backdrop);
    if (chain < 0 || chain >= app->clip_chain_count) {
        chain = 0;
    }
    KuiClipChain data = {0};
    if (chain < app->clip_chain_count) {
        data = app->clip_chains[chain];
    }
    data.count[1] = d->css_per_pixel;
    SDL_PushGPUFragmentUniformData(d->command, 0, &data, sizeof(data));
    SDL_SetGPUScissor(pass, &scissor);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, (Uint32)instance);
    app->draw_calls++;
    app->submitted_instances++;
}

static SDL_GPUTexture *svg_noise_lookup(KuiAppRec *app, uint64_t hash) {
    for (int i = 0; i < app->svg_noise_count && i < 8; i++)
        if (app->svg_noise_hashes[i] == hash) return app->svg_noise_textures[i];
    return NULL;
}

/* Uploads the gradient lookup tables used by any turbulence filter in this frame. Runs before
 * the frame's render passes, on the frame's command buffer, so no extra submission is needed. */
static void prepare_svg_noise_textures(KuiAppRec *app, SDL_GPUCommandBuffer *command, const KuiQuad *quads,
                                       int count) {
    for (int i = 0; i < app->svg_noise_count && i < 8; i++) {
        if (app->svg_noise_transfers[i] != NULL) {
            SDL_ReleaseGPUTransferBuffer(app->gpu, app->svg_noise_transfers[i]);
            app->svg_noise_transfers[i] = NULL;
        }
    }
    for (int q = 0; q < count; q++) {
        if (quads[q].kind != KUI_QUAD_FILTER_BEGIN || quads[q].svg_filter <= 0) continue;
        const KuiSvgFilter *filter = kui_svg_filter_get(app, quads[q].svg_filter);
        if (filter == NULL) continue;
        for (int n = 0; n < filter->count; n++) {
            const KuiSvgFilterNode *node = &filter->nodes[n];
            if (node->type != KUI_SVG_TURBULENCE || node->noise == NULL) continue;
            if (svg_noise_lookup(app, node->noise_hash) != NULL) continue;
            if (app->svg_noise_count >= 8) continue;
            SDL_GPUTexture *texture = SDL_CreateGPUTexture(app->gpu, &(SDL_GPUTextureCreateInfo){
                .type = SDL_GPU_TEXTURETYPE_2D,
                .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
                .width = 256, .height = 5, .layer_count_or_depth = 1, .num_levels = 1,
                .sample_count = SDL_GPU_SAMPLECOUNT_1,
            });
            if (texture == NULL) continue;
            SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(app->gpu,
                &(SDL_GPUTransferBufferCreateInfo){.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                                     .size = 256u * 5u * 4u});
            if (transfer == NULL) { SDL_ReleaseGPUTexture(app->gpu, texture); continue; }
            unsigned char *mapped = SDL_MapGPUTransferBuffer(app->gpu, transfer, false);
            if (mapped == NULL) {
                SDL_ReleaseGPUTransferBuffer(app->gpu, transfer);
                SDL_ReleaseGPUTexture(app->gpu, texture);
                continue;
            }
            memcpy(mapped, node->noise, 256u * 5u * 4u);
            SDL_UnmapGPUTransferBuffer(app->gpu, transfer);
            SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
            SDL_UploadToGPUTexture(copy,
                &(SDL_GPUTextureTransferInfo){.transfer_buffer = transfer, .pixels_per_row = 256,
                                              .rows_per_layer = 5},
                &(SDL_GPUTextureRegion){.texture = texture, .w = 256, .h = 5, .d = 1}, false);
            SDL_EndGPUCopyPass(copy);
            int slot = app->svg_noise_count++;
            app->svg_noise_textures[slot] = texture;
            app->svg_noise_transfers[slot] = transfer;
            app->svg_noise_hashes[slot] = node->noise_hash;
        }
    }
}

/* Draws one SVG graph pass into its destination slot. Pass metadata lives in the span so the
 * shared vertex program only carries geometry; per-pass values travel in uniform slot 1. */
static void draw_svg_pass(KuiDraw *d, const KuiFilterSpan *span, int p, int instance) {
    KuiAppRec *app = d->app;
    int kind = span->passes[p].kind;
    int dst = span->svg_pass_dst[p];
    SDL_GPUTexture *destination = app->filter_textures[span->depth][dst];
    SDL_GPUTexture *first, *second;
    if (kind == KUI_QUAD_SVG_TURBULENCE) {
        int node_index = span->svg_pass_noise_node[p];
        const KuiSvgFilterNode *node = span->svg != NULL && node_index >= 0 &&
                                           node_index < span->svg->count
                                       ? &span->svg->nodes[node_index] : NULL;
        SDL_GPUTexture *noise = node != NULL ? svg_noise_lookup(app, node->noise_hash) : NULL;
        if (noise == NULL) return;
        first = second = noise;
    } else {
        int a = span->svg_pass_src_a[p];
        int b = span->svg_pass_src_b[p];
        first = app->filter_textures[span->depth][a];
        second = app->filter_textures[span->depth][b];
    }
    if (destination == NULL || first == NULL || second == NULL) return;
    SDL_FColor empty = {0.0f, 0.0f, 0.0f, 0.0f};
    SDL_GPULoadOp load = span->svg_pass_load[p] ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    SDL_GPURenderPass *pass = begin_quad_pass(d->command, destination, empty, load);
    KuiView view = {span->x0, span->y0, span->w, span->h, span->pw, span->ph};
    bind_quad_pipeline(app, d->command, pass, &view);
    bind_quad_textures(app, pass, first, second);
    KuiClipChain none = {0};
    none.count[1] = d->css_per_pixel;
    SDL_PushGPUFragmentUniformData(d->command, 0, &none, sizeof(none));
    SDL_PushGPUFragmentUniformData(d->command, 1, &span->svg_params[p], sizeof(KuiSvgParams));
    SDL_Rect whole = {0, 0, span->pw, span->ph};
    SDL_SetGPUScissor(pass, &whole);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, (Uint32)instance);
    app->draw_calls++;
    app->submitted_instances++;
    SDL_EndGPURenderPass(pass);
}

/* Renders an SVG filter span: subtree into the content layer, the graph into intermediate
 * regions, then one encoded source-over composite over the parent target. */
static void draw_svg_filter_span(KuiDraw *d, int s, SDL_GPUTexture *parent, const KuiView *parent_view) {
    KuiAppRec *app = d->app;
    const KuiFilterSpan *span = &d->spans[s];
    SDL_GPUTexture *content = app->filter_textures[span->depth][KUI_FILTER_SLOT_CONTENT];
    if (content == NULL) return;
    KuiView layer = {span->x0, span->y0, span->w, span->h, span->pw, span->ph};
    SDL_FColor empty = {0.0f, 0.0f, 0.0f, 0.0f};
    draw_quads(d, span->begin + 1, span->end, content, &layer, SDL_GPU_LOADOP_CLEAR, empty);
    int base = d->packed + KUI_BACKDROP_PASSES * d->backdrop_markers + KUI_FILTER_PASSES * s;
    for (int p = 0; p < span->svg_pass_count; p++) {
        if (p == span->svg_output_pass) continue;
        draw_svg_pass(d, span, p, base + p);
    }
    int out = span->svg_output_pass;
    if (out < 0 || out >= span->svg_pass_count) return;
    int out_slot = span->svg_pass_dst[out];
    SDL_GPUTexture *source = app->filter_textures[span->depth][out_slot];
    if (source == NULL) return;
    SDL_Rect scissor = view_scissor(parent_view, span->clip);
    if (scissor.w <= 0 || scissor.h <= 0) return;
    SDL_GPURenderPass *pass = begin_quad_pass(d->command, parent, empty, SDL_GPU_LOADOP_LOAD);
    bind_quad_pipeline(app, d->command, pass, parent_view);
    bind_quad_textures(app, pass, source, source);
    KuiClipChain data = {0};
    int chain = span->clip_chain;
    if (chain >= 0 && chain < app->clip_chain_count) data = app->clip_chains[chain];
    data.count[1] = d->css_per_pixel;
    SDL_PushGPUFragmentUniformData(d->command, 0, &data, sizeof(data));
    KuiSvgParams zero;
    memset(&zero, 0, sizeof(zero));
    SDL_PushGPUFragmentUniformData(d->command, 1, &zero, sizeof(zero));
    SDL_SetGPUScissor(pass, &scissor);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, (Uint32)(base + out));
    app->draw_calls++;
    app->submitted_instances++;
    SDL_EndGPURenderPass(pass);
}

/* Draws one valid span: its content into the depth's content layer, the blur and the shadow through the
 * downsampled layers, then both composites over the parent target. The parent's pass must be closed. */
static void draw_filter_span(KuiDraw *d, int s, SDL_GPUTexture *parent, const KuiView *parent_view) {
    KuiAppRec *app = d->app;
    const KuiFilterSpan *span = &d->spans[s];
    if (span->svg != NULL) {
        draw_svg_filter_span(d, s, parent, parent_view);
        return;
    }
    SDL_GPUTexture *content = app->filter_textures[span->depth][content_slot(span)];
    SDL_GPUTexture *a = app->filter_textures[span->depth][KUI_FILTER_SLOT_A];
    SDL_GPUTexture *b = app->filter_textures[span->depth][KUI_FILTER_SLOT_B];
    KuiView layer = {span->x0, span->y0, span->w, span->h, span->pw, span->ph};
    int base = d->packed + KUI_BACKDROP_PASSES * d->backdrop_markers + KUI_FILTER_PASSES * s;
    SDL_FColor empty = {0.0f, 0.0f, 0.0f, 0.0f};
    draw_quads(d, span->begin + 1, span->end, content, &layer, SDL_GPU_LOADOP_CLEAR, empty);
    SDL_GPUTexture *colour = content;
    if (span->blended) {
        SDL_GPUTexture *snapshot = app->filter_textures[span->depth][KUI_FILTER_SLOT_B];
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(d->command);
        SDL_GPUTextureLocation from = {.texture = parent};
        SDL_GPUTextureLocation to = {.texture = snapshot};
        SDL_CopyGPUTextureToTexture(copy, &from, &to, (Uint32)parent_view->pixel_width,
                                    (Uint32)parent_view->pixel_height, 1, false);
        SDL_EndGPUCopyPass(copy);
        SDL_GPURenderPass *blend_pass = begin_quad_pass(d->command, parent, empty, SDL_GPU_LOADOP_LOAD);
        bind_quad_pipeline(app, d->command, blend_pass, parent_view);
        draw_blend_composite(d, blend_pass, colour, snapshot, base + 5, span->clip, span->clip_chain,
                             parent_view);
        SDL_EndGPURenderPass(blend_pass);
        return;
    }
    if (span->blurred) {
        if (span->level == 0) {
            draw_layer_pass(d, content, a, base + 1, span->lw, span->lh, &layer);
            draw_layer_pass(d, a, content, base + 2, span->lw, span->lh, &layer);
        } else {
            draw_layer_pass(d, content, a, base + 0, span->lw, span->lh, &layer);
            draw_layer_pass(d, a, b, base + 1, span->lw, span->lh, &layer);
            draw_layer_pass(d, b, a, base + 2, span->lw, span->lh, &layer);
            colour = a;
        }
    }
    if (span->shadowed) {
        SDL_GPUTexture *source = colour;
        if (span->level > 0 && colour == content) {
            draw_layer_pass(d, content, a, base + 0, span->lw, span->lh, &layer);
            source = a;
        }
        draw_layer_pass(d, source, b, base + 3, span->lw, span->lh, &layer);
    }
    SDL_GPURenderPass *pass = begin_quad_pass(d->command, parent, empty, SDL_GPU_LOADOP_LOAD);
    bind_quad_pipeline(d->app, d->command, pass, parent_view);
    if (span->shadowed) {
        draw_layer_composite(d, pass, b, base + 4, span->clip, span->clip_chain, parent_view);
    }
    draw_layer_composite(d, pass, colour, base + 5, span->clip, span->clip_chain, parent_view);
    SDL_EndGPURenderPass(pass);
}

/* Draws quads [begin, end) into target through view. Backdrop markers blur the frame scene and composite
 * it here; a valid filter span draws as a layer, and the pass restarts after it. */
static void draw_quads(KuiDraw *d, int begin, int end, SDL_GPUTexture *target, const KuiView *view,
                       SDL_GPULoadOp load, SDL_FColor clear) {
    KuiAppRec *app = d->app;
    SDL_GPURenderPass *pass = begin_quad_pass(d->command, target, clear, load);
    bind_quad_pipeline(app, d->command, pass, view);
    int pushed_chain = -1;
    int cursor = begin;
    while (cursor < end) {
        const KuiQuad *quad = &d->quads[cursor];
        if (quad->kind == KUI_QUAD_BACKDROP_FILTER) {
            int marker = d->backdrop_rank++;
            if (d->layered) {
                SDL_EndGPURenderPass(pass);
                SDL_GPUTexture *blurred = draw_backdrop_blur(app, d->command, d->scene, quad,
                                                             d->packed + KUI_BACKDROP_PASSES * marker, d->frame,
                                                             d->css_per_pixel);
                pass = begin_quad_pass(d->command, target, clear, SDL_GPU_LOADOP_LOAD);
                bind_quad_pipeline(app, d->command, pass, view);
                pushed_chain = -1;
                if (blurred != NULL) {
                    draw_quad_run(app, d->command, pass, d->quads, cursor, cursor + 1, blurred, view,
                                  d->css_per_pixel, &pushed_chain);
                }
            }
            cursor++;
            continue;
        }
        if (quad->kind == KUI_QUAD_FILTER_BEGIN) {
            int s = d->span_of != NULL ? d->span_of[cursor] : -1;
            if (s >= 0 && d->spans[s].valid && filter_layers_ready(app, &d->spans[s])) {
                SDL_EndGPURenderPass(pass);
                draw_filter_span(d, s, target, view);
                pass = begin_quad_pass(d->command, target, clear, SDL_GPU_LOADOP_LOAD);
                bind_quad_pipeline(app, d->command, pass, view);
                pushed_chain = -1;
                cursor = d->spans[s].end + 1;
                continue;
            }
            cursor++;
            continue;
        }
        if (quad->kind == KUI_QUAD_FILTER_END) {
            cursor++;
            continue;
        }
        int run_end = cursor + 1;
        while (run_end < end && !is_marker_kind(d->quads[run_end].kind)) {
            run_end++;
        }
        draw_quad_run(app, d->command, pass, d->quads, cursor, run_end, NULL, view, d->css_per_pixel,
                      &pushed_chain);
        cursor = run_end;
    }
    SDL_EndGPURenderPass(pass);
}

/* KUI_QUAD_CENSUS=1 prints, once every 120 frames, how many quads of each kind a frame drew and
 * how many device pixels they covered, split by fragment program: a measuring aid for GPU time. */
static void quad_census(KuiAppRec *app, const KuiQuad *quads, int count, float css_per_pixel) {
    static int enabled = -1;
    static unsigned frames;
    if (enabled < 0) enabled = getenv("KUI_QUAD_CENSUS") != NULL;
    if (!enabled || (frames++ % 120) != 0) return;
    double scale = css_per_pixel > 0.0f ? 1.0 / ((double)css_per_pixel * css_per_pixel) : 1.0;
    int n[2][64] = {{0}};
    double px[2][64] = {{0}};
    for (int i = 0; i < count; i++) {
        int k = quads[i].kind < 0 || quads[i].kind >= 64 ? 63 : quads[i].kind;
        int lite = app->pipeline_lite != NULL && kui_quad_is_lite(&quads[i]);
        n[lite][k]++;
        px[lite][k] += (double)quads[i].w * quads[i].h * scale;
    }
    printf("{\"census\":%d,\"screen_px\":%.0f", count, (double)app->width * app->height * scale);
    for (int lite = 0; lite < 2; lite++)
        for (int k = 0; k < 64; k++)
            if (n[lite][k] > 0) printf(",\"%s%d\":[%d,%.0f]", lite ? "lite" : "full", k, n[lite][k], px[lite][k]);
    printf("}\n");
    fflush(stdout);
}

/* A buffer that stays mostly empty shrinks to twice its use, headroom for animated content. Frames that are not
 * drawn count too: a still view after a heavy one may never draw again. */
static void shrink_instance_buffer(KuiAppRec *app) {
    if (app->needed_instances > app->instance_capacity / 4 || app->instance_capacity <= (int)KUI_INITIAL_QUADS) {
        app->sparse_instance_frames = 0;
    } else if (++app->sparse_instance_frames >= 8) {
        resize_instance_buffer(app, app->needed_instances * 2);
        app->sparse_instance_frames = 0;
    }
}

/* Gives back what earlier frames needed and this one did not. */
static void settle(KuiAppRec *app) {
    retire_surfaces(app);
#if defined(SDL_PLATFORM_MACOS)
    if (!app->headless) trim_after_burst(app);
#endif
}

/* ---- A page that a swipe back moves aside ---- */

/* The frame around a sheet with pages, the page below, its shade, the shadow at the edge of the upper page, and that
 * page. */
#define KUI_SLIDE_QUADS 5

static bool ensure_live(KuiAppRec *app, int width, int height) {
    KuiSlide *slide = &app->slide;
    if (slide->live != NULL && slide->live_width == width && slide->live_height == height) return true;
    kui_gpu_release_picture(app, &slide->live);
    slide->live = create_scene(app, width, height);
    slide->live_width = width;
    slide->live_height = height;
    return slide->live != NULL;
}

static void slide_quads(const KuiAppRec *app, KuiQuad out[KUI_SLIDE_QUADS]) {
    const KuiSlide *slide = &app->slide;
    float width = (float)app->width, height = (float)app->height, top = (float)slide->top;
    KuiSlidePlace place = kui_slide_place(app);
    KuiQuad page = {.kind = 5, .w = width, .h = height, .u1 = 1.0f, .v1 = 1.0f, .clip = {0.0f, 0.0f, width, top},
                    .color = {1.0f, 1.0f, 1.0f, 1.0f}, .clip_chain = -1};
    page.points[3] = 1.0f;
    out[0] = page;
    out[0].texture = top > 0.0f ? slide->live : NULL;
    page.clip[1] = top;
    page.clip[3] = height - top;
    out++;
    out[0] = out[3] = page;
    out[0].texture = place.leaves ? slide->live : slide->depth > 0 ? slide->below[slide->depth - 1].gpu : NULL;
    out[0].x = (float)place.lower;
    out[3].texture = place.leaves ? slide->leaving.gpu : slide->live;
    out[3].x = (float)place.upper;
    out[1] = (KuiQuad){.w = width, .h = height, .clip = {0.0f, top, width, height - top},
                       .color = {0.0f, 0.0f, 0.0f, KUI_SLIDE_SHADE * (float)place.left}, .clip_chain = -1};
    /* A soft shadow of the whole page, which shows beside it. */
    float blur = KUI_SLIDE_BLUR, room = blur * 1.5f;
    out[2] = (KuiQuad){.kind = 3, .x = out[3].x - room, .y = -height * 0.5f - room, .w = width + 2.0f * room,
                       .h = height * 2.0f + 2.0f * room, .clip = {0.0f, top, width, height - top}, .softness = blur,
                       .color = {0.0f, 0.0f, 0.0f, KUI_SLIDE_SHADOW * (float)place.left}, .clip_chain = -1};
}

void kui_gpu_draw(KuiAppRec *app, SDL_GPUCommandBuffer *command, KuiQuad *quads, int count) {
    if (app == NULL || app->gpu == NULL || command == NULL) {
        return;
    }
    if (draws_aside(app) && !ensure_headless_target(app)) {
        SDL_SubmitGPUCommandBuffer(command);
        return;
    }
    app->draw_calls = 0;
    app->submitted_instances = 0;
    prepare_svg_noise_textures(app, command, quads, count);
    /* Each backdrop marker reserves KUI_BACKDROP_PASSES instances and each filter span KUI_FILTER_PASSES,
     * after the frame's quads. Grow the buffer for this frame before packing, so every quad and pass fits. */
    const char *space = getenv("KUI_COMPOSITING_SPACE");
    bool p3 = space && strcmp(space, "display-p3") == 0;
    int all_markers = count_backdrop_markers(quads, count);
    int reserved = KUI_BACKDROP_PASSES * all_markers + KUI_FILTER_PASSES * count_filter_begins(quads, count);
    bool slides = app->slide.phase != KUI_SLIDE_NONE && !app->picturing;
    int extra = (int)p3 + (slides ? KUI_SLIDE_QUADS : 0);
    int needed = count + extra + reserved;
    /* On allocation failure the old buffer pair remains valid, including the previous frame in flight. */
    app->needed_instances = needed;
    shrink_instance_buffer(app);
    if (needed > app->instance_capacity) resize_instance_buffer(app, needed);
    if (needed > app->instance_capacity) {
        p3 = slides = false;
        extra = 0;
    }
    int capacity = app->instance_capacity - extra;
    int reachable = count < capacity ? count : capacity;
    if (reachable < count)
        reserved = KUI_BACKDROP_PASSES * count_backdrop_markers(quads, reachable) +
                   KUI_FILTER_PASSES * count_filter_begins(quads, reachable);
    int packed = count > capacity - reserved ? capacity - reserved : count;
    if (packed < 0) {
        packed = 0;
    }
    int pixel_width = (int)(app->width * app->render_scale);
    int pixel_height = (int)(app->height * app->render_scale);
    if (!draws_aside(app)) {
        SDL_GetWindowSizeInPixels(app->window, &pixel_width, &pixel_height);
    }
    float css_per_pixel = pixel_width > 0 ? (float)app->width / (float)pixel_width : 1.0f;
    quad_census(app, quads, packed, css_per_pixel);
    int markers = packed == count ? all_markers : count_backdrop_markers(quads, packed);
    int spans = prepare_filter_spans(app, quads, packed, pixel_width, pixel_height);
    bool blend_layers = false;
    for (int s = 0; s < spans; s++) if (app->filter_spans[s].blended) blend_layers = true;
    int tail = packed + KUI_BACKDROP_PASSES * markers + KUI_FILTER_PASSES * spans;
    app->display_p3_blend = p3 && pixel_width > 0 && pixel_height > 0 &&
                            ensure_scene(app, pixel_width, pixel_height);
    int present = tail;
    if (app->display_p3_blend) tail++;
    slides = slides && pixel_width > 0 && pixel_height > 0 && ensure_live(app, pixel_width, pixel_height);
    int slide_first = tail;
    KuiQuad sliding[KUI_SLIDE_QUADS];
    if (slides) {
        slide_quads(app, sliding);
        tail += KUI_SLIDE_QUADS;
    }
    if (tail > 0) {
        /* Cycle both buffers: the previous frame's copy and draws may still be reading them, and
         * writing in place would either race that frame or make the GPU wait for it. */
        float *data = (float *)SDL_MapGPUTransferBuffer(app->gpu, app->upload, true);
        if (data == NULL) {
            SDL_SubmitGPUCommandBuffer(command);
            return;
        }
        for (int i = 0; i < packed; i++) {
            pack_quad(data + i * KUI_INSTANCE_FLOATS, &quads[i]);
        }
        if (app->display_p3_blend) {
            KuiQuad output = {.kind = 22, .w = (float)app->width, .h = (float)app->height, .u1 = 1, .v1 = 1};
            pack_quad(data + present * KUI_INSTANCE_FLOATS, &output);
        }
        for (int i = 0; slides && i < KUI_SLIDE_QUADS; i++) {
            pack_quad(data + (slide_first + i) * KUI_INSTANCE_FLOATS, &sliding[i]);
        }
        int packed_markers = 0;
        for (int i = 0; i < packed; i++) {
            if (quads[i].kind != KUI_QUAD_BACKDROP_FILTER) {
                continue;
            }
            KuiQuad passes[KUI_BACKDROP_PASSES];
            backdrop_pass_quads(app, &quads[i], css_per_pixel, pixel_width, pixel_height, passes);
            for (int pass = 0; pass < KUI_BACKDROP_PASSES; pass++) {
                pack_quad(data + (packed + KUI_BACKDROP_PASSES * packed_markers + pass) * KUI_INSTANCE_FLOATS,
                          &passes[pass]);
            }
            packed_markers++;
        }
        for (int s = 0; s < spans; s++) {
            for (int pass = 0; pass < KUI_FILTER_PASSES; pass++) {
                pack_quad(data + (packed + KUI_BACKDROP_PASSES * markers + KUI_FILTER_PASSES * s + pass) *
                                     KUI_INSTANCE_FLOATS,
                          &app->filter_spans[s].passes[pass]);
            }
        }
        SDL_UnmapGPUTransferBuffer(app->gpu, app->upload);
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
        SDL_UploadToGPUBuffer(copy,
                              &(SDL_GPUTransferBufferLocation){.transfer_buffer = app->upload, .offset = 0},
                              &(SDL_GPUBufferRegion){.buffer = app->vbo,
                                                     .offset = 0,
                                                     .size = (Uint32)(tail * KUI_INSTANCE_BYTES)},
                              true);
        SDL_EndGPUCopyPass(copy);
    }

    SDL_GPUTexture *target = app->gpu_target;
    if (!draws_aside(app)) {
        if (app->window_hidden) {
            SDL_SubmitGPUCommandBuffer(command);
            return;
        }
        Uint64 acquire_start = SDL_GetTicksNS();
        SDL_WaitForGPUSwapchain(app->gpu, app->window);
        Uint64 fence_end = SDL_GetTicksNS();
#if defined(SDL_PLATFORM_IOS)
        bool ready = kui_uikit_drawable_ready();
#else
        bool ready = true;
#endif
        bool acquired = ready && SDL_WaitAndAcquireGPUSwapchainTexture(command, app->window, &target, NULL, NULL);
        app->fence_ms = (double)(fence_end - acquire_start) / 1e6;
        app->acquire_ms = (double)(SDL_GetTicksNS() - acquire_start) / 1e6;
        if (!acquired || target == NULL) {
            SDL_SubmitGPUCommandBuffer(command);
            kui_frame_missed(app);
            return;
        }
        kui_frame_reached(app);
#if defined(SDL_PLATFORM_IOS)
        kui_uikit_frame_presented(app);
#endif
    }
    if (target == NULL) {
        SDL_SubmitGPUCommandBuffer(command);
        return;
    }
    SDL_FColor clear = {0.0588f, 0.0706f, 0.1019f, 1.0f};
    const char *clear_hex = getenv("KUI_CLEAR_COLOR");
    if (clear_hex != NULL && strlen(clear_hex) >= 6) {
        unsigned int rgb = (unsigned int)strtoul(clear_hex, NULL, 16);
        clear = (SDL_FColor){(float)((rgb >> 16) & 0xFF) / 255.0f, (float)((rgb >> 8) & 0xFF) / 255.0f,
                             (float)(rgb & 0xFF) / 255.0f, 1.0f};
    }
    SDL_GPUTexture *window = target;
    if (slides) target = app->slide.live;
    /* A frame with backdrop filters draws into the sampled scene texture and copies it to the target. */
    bool layered = (markers > 0 || blend_layers) && pixel_width > 0 && pixel_height > 0 &&
                   ensure_scene(app, pixel_width, pixel_height);
    if (!layered && blend_layers) {
        for (int s = 0; s < spans; s++) if (app->filter_spans[s].blended) app->filter_spans[s].valid = false;
    }
    SDL_GPUTexture *scene = (layered || app->display_p3_blend) ? app->backdrop_scene : target;
    KuiView frame = {0.0f, 0.0f, (float)app->width, (float)app->height, pixel_width, pixel_height};
    KuiDraw draw = {
        .app = app,
        .command = command,
        .quads = quads,
        .packed = packed,
        .backdrop_markers = markers,
        .backdrop_rank = 0,
        .spans = app->filter_spans,
        .span_of = spans > 0 ? app->filter_span_of : NULL,
        .scene = scene,
        .layered = layered,
        .frame = &frame,
        .css_per_pixel = css_per_pixel,
    };
    draw_quads(&draw, 0, packed, scene, &frame, SDL_GPU_LOADOP_CLEAR, clear);
    if (app->display_p3_blend) {
        draw_layer_pass(&draw, scene, target, present, pixel_width, pixel_height, &frame);
    } else if (layered) {
        SDL_GPUBlitInfo blit = {0};
        blit.source = (SDL_GPUBlitRegion){.texture = scene, .w = (Uint32)pixel_width, .h = (Uint32)pixel_height};
        blit.destination = (SDL_GPUBlitRegion){.texture = target, .w = (Uint32)pixel_width, .h = (Uint32)pixel_height};
        blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
        blit.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(command, &blit);
    }
    if (slides) {
        SDL_GPURenderPass *pass = begin_quad_pass(command, window, clear, SDL_GPU_LOADOP_CLEAR);
        bind_quad_pipeline(app, command, pass, &frame);
        for (int i = 0; i < KUI_SLIDE_QUADS; i++) {
            if ((i <= 1 || i == 4) && sliding[i].texture == NULL) continue;
            draw_layer_composite(&draw, pass, sliding[i].texture != NULL ? sliding[i].texture : app->atlas_texture,
                                 slide_first + i, sliding[i].clip, -1, &frame);
        }
        SDL_EndGPURenderPass(pass);
    }
    app->drawn_frame = app->frame;
    if (SDL_SubmitGPUCommandBuffer(command) && packed == count && !app->picturing && !slides)
        app->shown_frame = app->drawing_frame;
#if defined(SDL_PLATFORM_IOS)
    if (!app->uncovered && !draws_aside(app)) {
        /* The frame has to be in the layer before the launch colour goes. */
        app->uncovered = true;
        SDL_WaitForGPUIdle(app->gpu);
        kui_uikit_uncover();
    }
#endif
    settle(app);
}

void kui_gpu_keep_frame(KuiAppRec *app) {
    app->acquire_ms = app->fence_ms = 0.0;
    if (app->gpu == NULL) return;
    shrink_instance_buffer(app);
    settle(app);
}

/* The pixels of a window cannot be read back, so a picture of it draws its last frame once more into a
 * texture. It takes the quads that the window shows and leaves the window as it is. */
bool kui_gpu_picture(KuiAppRec *app, SDL_Surface **out_surface) {
    *out_surface = NULL;
    SDL_GPUCommandBuffer *command = NULL;
    if (app->gpu == NULL || !kui_gpu_begin(app, &command)) return false;
    app->picturing = true;
    kui_gpu_draw(app, command, app->quads, app->quad_count);
    app->picturing = false;
    bool read = kui_gpu_readback(app, out_surface);
    SDL_ReleaseGPUTexture(app->gpu, app->gpu_target);
    app->gpu_target = NULL;
    return read;
}

/* The last frame once more, in a texture that a later frame can draw. NULL when there is none. */
SDL_GPUTexture *kui_gpu_take_picture(KuiAppRec *app) {
    int width = (int)(app->width * app->render_scale), height = (int)(app->height * app->render_scale);
    SDL_GPUCommandBuffer *command = NULL;
    if (app->gpu == NULL || app->frame == 0 || width <= 0 || height <= 0) return NULL;
    SDL_GPUTexture *picture = create_scene(app, width, height);
    if (picture == NULL || !kui_gpu_begin(app, &command)) {
        kui_gpu_release_picture(app, &picture);
        return NULL;
    }
    SDL_GPUTexture *target = app->gpu_target;
    int target_width = app->gpu_target_width, target_height = app->gpu_target_height;
    app->gpu_target = picture;
    app->gpu_target_width = width;
    app->gpu_target_height = height;
    app->picturing = true;
    kui_gpu_draw(app, command, app->quads, app->quad_count);
    app->picturing = false;
    app->gpu_target = target;
    app->gpu_target_width = target_width;
    app->gpu_target_height = target_height;
    return picture;
}

void kui_gpu_release_picture(KuiAppRec *app, SDL_GPUTexture **picture) {
    if (*picture != NULL && app->gpu != NULL) SDL_ReleaseGPUTexture(app->gpu, *picture);
    *picture = NULL;
}

bool kui_gpu_readback(KuiAppRec *app, SDL_Surface **out_surface) {
    *out_surface = NULL;
    if (app == NULL || app->gpu == NULL || app->gpu_target == NULL) {
        return false;
    }
    Uint32 physical_width = (Uint32)(app->width * app->render_scale);
    Uint32 physical_height = (Uint32)(app->height * app->render_scale);
    Uint32 size = physical_width * physical_height * 4;
    SDL_GPUTransferBuffer *download = SDL_CreateGPUTransferBuffer(app->gpu, &(SDL_GPUTransferBufferCreateInfo){
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
        .size = size,
    });
    if (download == NULL) {
        return false;
    }
    SDL_GPUCommandBuffer *command = SDL_AcquireGPUCommandBuffer(app->gpu);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(command);
    SDL_DownloadFromGPUTexture(copy,
                               &(SDL_GPUTextureRegion){.texture = app->gpu_target,
                                                       .w = physical_width,
                                                       .h = physical_height,
                                                       .d = 1},
                               &(SDL_GPUTextureTransferInfo){.transfer_buffer = download,
                                                             .pixels_per_row = physical_width,
                                                             .rows_per_layer = physical_height});
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(command);
    if (fence == NULL || !SDL_WaitForGPUFences(app->gpu, true, &fence, 1)) {
        SDL_ReleaseGPUTransferBuffer(app->gpu, download);
        return false;
    }
    SDL_ReleaseGPUFence(app->gpu, fence);
    void *pixels = SDL_MapGPUTransferBuffer(app->gpu, download, false);
    if (pixels == NULL) {
        SDL_ReleaseGPUTransferBuffer(app->gpu, download);
        return false;
    }
    SDL_PixelFormat format = SDL_PIXELFORMAT_RGBA32;
    if (app->gpu_format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM) {
        format = SDL_PIXELFORMAT_BGRA32;
    }
    SDL_Surface *raw = SDL_CreateSurfaceFrom((int)physical_width, (int)physical_height, format,
                                             pixels, (int)physical_width * 4);
    if (raw != NULL) {
        *out_surface = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(raw);
    }
    SDL_UnmapGPUTransferBuffer(app->gpu, download);
    SDL_ReleaseGPUTransferBuffer(app->gpu, download);
    return *out_surface != NULL;
}
