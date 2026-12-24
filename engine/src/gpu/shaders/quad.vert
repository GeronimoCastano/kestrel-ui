#version 450
layout(location=0) in vec4 a_rect;
layout(location=1) in vec4 a_color;
layout(location=2) in vec4 a_radii;
layout(location=3) in vec4 a_border;
layout(location=4) in vec4 a_uv;
layout(location=5) in vec4 a_params;
layout(location=6) in vec4 a_color2;
layout(location=7) in vec4 a_points0;
layout(location=8) in vec4 a_points1;
layout(location=9) in vec4 a_xform;
layout(location=10) in vec4 a_mask0;
layout(location=11) in vec4 a_mask1;
layout(location=12) in vec4 a_xform2;
layout(location=0) out vec2 f_local;
layout(location=1) out vec2 f_size;
layout(location=2) out vec4 f_color;
layout(location=3) out vec4 f_color2;
layout(location=4) out vec4 f_radii;
layout(location=5) out vec4 f_border;
layout(location=6) out vec4 f_uv;
layout(location=7) out vec4 f_params;
layout(location=8) out vec4 f_points0;
layout(location=9) out vec4 f_points1;
layout(location=10) out vec4 f_xform;
layout(location=11) noperspective out vec2 f_screen_pos;
layout(location=12) out vec4 f_mask0;
layout(location=13) out vec4 f_mask1;
layout(set=1, binding=0) uniform View { vec4 view; } u;
void main() {

  const vec2 corners[6] = vec2[]( vec2(0,0), vec2(1,0), vec2(0,1),
                        vec2(1,0), vec2(1,1), vec2(0,1) );
  vec2 c = corners[gl_VertexIndex];
  vec2 pad = (a_params.x < 4.5) ? a_points1.xy : vec2(0.0);
  vec2 pos = a_rect.xy + c * a_rect.zw;
  float W = 1.0;
  if (a_xform.x != 0.0 || a_xform.y != 0.0 || a_xform.z != 0.0 || a_xform.w != 0.0) {
    vec4 m = a_xform, t = a_xform2;
    W = t.z * pos.x + t.w * pos.y + 1.0;
    pos = vec2(m.x * pos.x + m.z * pos.y + t.x, m.y * pos.x + m.w * pos.y + t.y) / W;
  }

  gl_Position = vec4(((pos.x - u.view.z) / u.view.x * 2.0 - 1.0) * W, (1.0 - (pos.y - u.view.w) / u.view.y * 2.0) * W, 0.0, W);
  f_local = c * a_rect.zw - pad;
  f_size = a_rect.zw - 2.0 * pad;
  f_color = a_color;
  f_color2 = a_color2;
  f_radii = a_radii;
  f_border = a_border;
  f_uv = vec4(mix(a_uv.xy, a_uv.zw, c), a_uv.z, a_uv.w);
  f_params = a_params;
  f_points0 = a_points0;
  f_points1 = a_points1;
  f_xform = a_xform;
  f_mask0 = a_mask0;
  f_mask1 = a_mask1;
  f_screen_pos = pos;

}
