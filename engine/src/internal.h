#ifndef KUI_INTERNAL_H
#define KUI_INTERNAL_H

#include "kui/kui.h"
#include <string.h>

#include <SDL3/SDL.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#define KUI_MAX_NODES 8192 /* native_key_slots holds 16-bit indices, so at most 16384 */
/* A text from this many bytes on keeps the lines of each paragraph and draws only what shows. */
#define KUI_LONG_TEXT 1024
#define KUI_KEY_CAP 64
#define KUI_ROLE_CAP 32
/* Font face slots. 5 mono, 6 sans, 7 serif, 8 platform UI, 9 serif italic, 10 sans italic,
 * 15 monospace (Menlo on macOS, as Chromium resolves ui-monospace), 16 its bold (Menlo Bold, the
 * second face of Menlo.ttc). KUI_SYSTEM_FACE(n) gives the slots of the system fonts that cover a codepoint no loaded
 * face maps. Slots KUI_FONT_SLOT_FIRST up to the end of the custom range hold the custom faces of
 * @font-face rules. The slot after them, KUI_FACE_SYSTEM_ROUNDED, holds the platform rounded UI
 * face, so no custom slot can reach it. */
#define KUI_FACE_MONO_BOLD 16
#define KUI_FACE_SYSTEM_ROUNDED (KUI_FONT_SLOT_FIRST + KUI_FONT_SLOT_COUNT)
/* The platform colour emoji font, loaded on first use. It has its own slot so the generic
 * fallback slots can fill with script fonts without hiding the emoji. */
#define KUI_FACE_COLOR_EMOJI (KUI_FACE_SYSTEM_ROUNDED + 1)
#define KUI_FACE_SANS_BOLD (KUI_FACE_COLOR_EMOJI + 1)
/* The bundled display face, Lexend Deca, which font family 7 draws. */
#define KUI_FACE_DISPLAY (KUI_FACE_SANS_BOLD + 1)
/* A list of languages in their own scripts needs more system fonts than slots 11 to 14, so the rest go here. */
#define KUI_FACE_MORE_SYSTEM (KUI_FACE_DISPLAY + 1)
#define KUI_SYSTEM_FACE_COUNT 16
#define KUI_SYSTEM_FACE(n) ((n) < 4 ? 11 + (n) : KUI_FACE_MORE_SYSTEM + (n) - 4)
/* The bundled font for mathematics, which font family 8 draws. */
#define KUI_FACE_MATH (KUI_FACE_MORE_SYSTEM + KUI_SYSTEM_FACE_COUNT - 4)
#define KUI_FONT_FAMILY_MATH 8
/* The serif face of the platform, New York on Apple platforms, which font family 9 draws. */
#define KUI_FACE_SYSTEM_SERIF (KUI_FACE_MATH + 1)
#define KUI_FACE_COUNT (KUI_FACE_SYSTEM_SERIF + 1)
#define KUI_LABEL_CAP 160
#define KUI_VALUE_CAP 48
#define KUI_EVENT_TEXT_CAP 256
#define KUI_TEXT_CACHE_CAP 512

/* Floats beside a text node. Each side has the width of the float's margin box and the bottom of
 * that box, measured from the top of the text node. Zero means no float on that side. */
typedef struct KuiWrap {
    float left;
    float left_bottom;
    float right;
    float right_bottom;
} KuiWrap;

/* A background paint the app registered: a text description of CSS gradient layers that the
 * engine rasterizes into a texture and tiles over the node. */
typedef struct KuiPaint {
    uint64_t hash;
    char *spec;
    int tile_width;   /* CSS px, from the spec's tile line */
    int tile_height;
    bool repeat;
    bool parsed;
    double offset_x;   /* CSS px: CSS background-position, the point the tiling starts from */
    double offset_y;
} KuiPaint;

/* A scope a node named before the scope's node was built this frame. kind: 0 hover, 1 focus, 2 active. */
typedef struct KuiPendingScope {
    int node;
    int kind;
    char key[KUI_KEY_CAP];
} KuiPendingScope;

/* A box shadow layer past the third. KuiStyle keeps layers one to three as separate fields; the
 * rest live in the app's per-frame shadow arena. */
typedef struct KuiShadowLayer {
    uint32_t color;
    double x;
    double y;
    double blur;
    double spread;
    bool inset;
    /* KUI_SHADOW_WHEN_*: a layer that `:hover` or `:focus` adds paints only in that state. */
    int when;
    /* How far a state layer is in, 0 to 1, as the node's shadow transition eases it from `none`. */
    float gate;
} KuiShadowLayer;

typedef struct KuiStyle {
    double width;
    double height;
    double min_width;
    double min_height;
    double max_width;
    double max_height;
    double hover_width_percent, mixed_width_percent;
    bool has_hover_width_percent;
    double width_percent;
    bool has_width_percent;
    double height_percent;
    bool has_height_percent;
    double min_width_percent;
    bool has_min_width_percent;
    double min_height_percent;
    bool has_min_height_percent;
    double max_width_percent;
    bool has_max_width_percent;
    double max_height_percent;
    bool has_max_height_percent;
    double padding[4];
    bool explicit_left, explicit_right;
    double margin[4];
    double gap;
    double row_gap;
    double column_gap;
    double flex_grow;
    double flex_shrink;
    double flex_basis;
    double aspect_ratio;
    double left;
    double top;
    double translate_x;
    double translate_y;
    double visual_scale;
    double rotate;
    /* CSS matrix() and perspective, in the transform-origin frame: a, b, c, d, e, f, then the
     * perspective row px, py. All zero when the node has none. */
    double matrix[8];
    double transform_origin_x;
    double transform_origin_y;
    double transform_origin_x_px;
    double transform_origin_y_px;
    double right;
    double bottom;
    int flex_wrap;
    int position;
    int align_self;
    int justify_self;
    int align_items;
    int align_content;
    int box_sizing;
    int italic;
    float transition_bezier[4];
    float fill_bezier[4];
    bool has_fill_bezier;
    int transition_steps;
    int transition_steps_jump;
    uint32_t text_shadow_color;
    float text_shadow_x;
    float text_shadow_y;
    float text_shadow_blur;
    uint32_t text_shadow2_color;
    float text_shadow2_x;
    float text_shadow2_y;
    float text_shadow2_blur;
    int flex_direction;
    float radius_percent_x;
    float radius_percent_y;
    int gradient_radial_ellipse;
    int gradient_radial_size;
    int justify_content;
    int text_align;
    int white_space;
    int text_overflow;
    int line_limit;
    int cursor;
    int active_cursor;
    int drag_cursor;
    int z_index;
    int overflow_wrap;
    int word_break;
    /* A quiet scrollbar on a vertical scroll container (KUI_SCROLLBAR_*) and the colour of its thumb. */
    int scrollbar;
    uint32_t scrollbar_color;
    int text_decoration;
    uint32_t decoration_color;
    double decoration_thickness;
    double decoration_offset;
    int decoration_style;
    int border_style;
    int border_side_style[4];
    double outline_width;
    uint32_t outline_color;
    double outline_offset;
    int outline_style;
    double border[4];
    double radius[4];
    double opacity;
    int font_family;
    double hover_opacity;
    double active_opacity;
    double hover_radius;
    double active_radius;
    bool has_hover_opacity;
    bool has_active_opacity;
    bool has_hover_radius;
    bool has_active_radius;
    double hover_width;
    double active_width;
    double hover_height;
    double active_height;
    double hover_padding;
    double active_padding;
    double hover_margin;
    double active_margin;
    bool has_hover_width;
    bool has_active_width;
    bool has_hover_height;
    bool has_active_height;
    bool has_hover_padding;
    bool has_active_padding;
    bool has_hover_margin;
    bool has_active_margin;
    double hover_translate_x;
    double active_translate_x;
    double hover_translate_y;
    double active_translate_y;
    bool has_hover_translate_x;
    bool has_active_translate_x;
    bool has_hover_translate_y;
    bool has_active_translate_y;
    double hover_rotate;
    double active_rotate;
    double hover_visual_scale;
    double active_visual_scale;
    double hover_flex_basis;
    double active_flex_basis;
    bool has_hover_rotate;
    bool has_active_rotate;
    bool has_hover_visual_scale;
    double start_opacity;
    double start_visual_scale;
    double start_dx;
    double start_dy;
    bool has_start_opacity;
    bool has_start_visual_scale;
    bool has_active_visual_scale;
    bool has_hover_flex_basis;
    bool has_active_flex_basis;
    double hover_padding_side[4];
    double active_padding_side[4];
    double hover_margin_side[4];
    double active_margin_side[4];
    bool has_hover_padding_side[4];
    /* `input:focus ~ label { padding }`: the padding while the focus scope holds focus. */
    double focus_padding_side[4];
    bool has_focus_padding_side[4], has_focus_width, has_focus_border_width;
    float focus_width, focus_border_width;
    /* `input:focus ~ label { transform: translateY(-50%) }`: a translate in per cent of the node's height. */
    double focus_translate_y_percent;
    bool has_focus_translate_y_percent;
    bool has_active_padding_side[4];
    bool has_hover_margin_side[4];
    bool has_active_margin_side[4];
    double hover_min_width;
    double active_min_width;
    double hover_min_height;
    double active_min_height;
    double hover_max_width;
    double active_max_width;
    double hover_max_height;
    double active_max_height;
    bool has_hover_min_width;
    bool has_active_min_width;
    bool has_hover_min_height;
    bool has_active_min_height;
    bool has_hover_max_width;
    bool has_active_max_width;
    bool has_hover_max_height;
    bool has_active_max_height;
    uint32_t hover_shadow_color;
    uint32_t active_shadow_color;
    double hover_shadow_x;
    double active_shadow_x;
    double hover_shadow_y;
    double active_shadow_y;
    double hover_shadow_blur;
    double active_shadow_blur;
    double hover_shadow_spread;
    double active_shadow_spread;
    int hover_scope_plus_one;  /* 0: hover follows the node itself; else the scope node index + 1 */
    int hover_except_plus_one; /* hover is off while the pointer is in this node (index + 1), 0: unset */
    int focus_scope_plus_one;  /* 0: focus follows the node itself; else the scope node index + 1 */
    bool has_focus_rotate;
    double focus_rotate;
    double focus_ms;
    int focus_easing;
    double image_brightness, svg_dash_phase;
    double rotate_y, hover_rotate_y, skew_x, hover_skew_x;
    bool has_hover_rotate_y, has_hover_skew_x, backface_hidden, backface_culled, focus_or_filled, shadow_outside;
    /* CSS `perspective` on this box, in px; 0 is none. A descendant's rotateY is viewed from this
     * distance through the box's centre, so the near edge grows and the far edge shrinks. */
    double perspective;
    /* This frame's rotateY when an ancestor's perspective projects it (layout builds the projection),
     * so the orthographic cos squeeze is not applied to the scale. */
    double rotate_y_now;
    bool rotate_y_projected;
    /* CSS 3D: rotateX in radians, translateZ in px, and `transform-style: preserve-3d`. */
    double rotate_x, translate_z;
    bool vertical_lr;
    float hover_rotate_x, text_paint_x, text_stroke_width;
    bool has_hover_rotate_x, has_active_rotate_x, has_hover_translate_z, has_active_translate_z;
    bool has_3d_transform, translate_z_first, rotate_x_first;
    float active_rotate_x, hover_translate_z, active_translate_z;
    double base_rotate_x, base_translate_z, base_skew_x;
    bool preserve_3d;
    /* Inline SVG stroke dashes: four lengths then the offset, and how many lengths; 0 is none. */
    double svg_dash[5];
    int svg_dash_count;
    bool svg_offset_set, svg_stroke_set;
    /* The transform components an animation sets this frame (active, or filling): its value wins
     * over a :hover, :active or :focus value, as animations sit above author rules in the cascade. */
    unsigned char animation_applies;
    /* The author's translate x, y, rotation and scale under those animations: the transitions keep
     * their own clock beneath the animation, as CSS runs both, and take over where it ends. */
    double anim_rest[4];
    /* CSS filter: grayscale(), 0 to 1, and this frame's value composed with the ancestors'. */
    double grayscale, grayscale_now;
    bool transition_on_hover;
    bool transition_on_press;
    uint32_t outline_color_base;   /* the author's outline colour */
    bool file_picker, animation_replaces_transform;
    uint32_t focus_visible_outline_color;
    uint32_t active_outline_color; /* 0: none */
    bool transition_filter;
    int accent_paint; /* 1: fill, 2: border, in the system accent (accent-color: auto) */
    double transition_ms_declared; /* the duration a hover-only transition restores while hovered */
    uint32_t focus_text_color;
    int hover_decoration, text_transform;
    float linear_stops[48];
    int linear_count;
    double scale_x;              /* 1 by default; negative mirrors, as a rotateY past 90 deg does */
    double scale_y;
    double hover_scale_x, hover_scale_y;
    double active_scale_x, active_scale_y;
    bool has_hover_scale_x, has_hover_scale_y;
    bool has_active_scale_x, has_active_scale_y;
    int active_scope_plus_one; /* 0: press follows the node itself; else the scope node index + 1 */
    bool has_hover_shadow;
    bool has_active_shadow;
    double shadow_y;
    double shadow_x;
    double shadow_blur;
    double shadow_spread;
    bool shadow_inset;
    uint32_t shadow2_color;
    double shadow2_x;
    double shadow2_y;
    double shadow2_blur;
    double shadow2_spread;
    bool shadow2_inset;
    uint32_t shadow3_color;
    double shadow3_x;
    double shadow3_y;
    double shadow3_blur;
    double shadow3_spread;
    bool shadow3_inset;
    /* Layers past the third: shadow_count records from shadow_first in the app's shadow arena. */
    int shadow_first;
    int shadow_count;
    int shadow_page; /* the first layer the KUI_PROP_SHADOW_LAYER_BASE ids address */
    bool shadow_gates_stepped; /* the transition pass set each state layer's gate this frame */
    double font_size;
    int font_weight;
    double line_height;
    double letter_spacing;
    bool tabular_nums;
    int font_features; /* from kui_font_features, or 0 */
    double word_spacing;
    double text_indent;
    double text_end_reserve;
    uint32_t fill;
    uint32_t hover_fill;
    uint32_t hover_border_color;
    uint32_t hover_text_color;
    bool has_hover_border_color;
    bool has_hover_text_color;
    bool transition_fill;
    bool transition_opacity;
    bool transition_radius;
    bool transition_layout;
    bool transition_shadow;
    bool transition_transform;
    bool transition_basis;
    bool no_pointer_events;
    bool pointer_events_auto; /* explicit `auto` under an ancestor's `none` */
    bool hover_pointer_events;
    /* `visibility: hidden`, and the hover rule that makes it visible again. */
    bool visibility_hidden;
    bool hover_visible;
    /* An SVG part's CSS `transform` replaces the element's transform attribute. */
    bool svg_css_transform;
    /* `.scope:hover .node { z-index: n }`: the stacking order while the hover scope is hovered. */
    bool has_hover_z_index;
    int hover_z_index;
    bool hover_elsewhere;
    double hover_elsewhere_scale;   /* 0 when unset */
    double hover_filter_blur;
    bool has_hover_filter_blur, has_hover_brightness, has_active_brightness, local_translate_x, scaled_translation;
    float hover_brightness, active_brightness, brightness_delta;
    double hover_elsewhere_blur;    /* 0 when unset */
    double filter_blur_base;        /* the author's blur, restored when elsewhere is off */
    double filter_shadow_base_x, filter_shadow_base_y; /* the author's drop-shadow offset */
    double hover_filter_shadow_x, hover_filter_shadow_y;
    bool has_hover_filter_shadow;
    double paint_shift_x, paint_shift_y; /* background-position added to the paint's own */
    bool has_filter_blur_base;
    double focus_translate_x, focus_translate_y;
    bool has_focus_translate_x, has_focus_translate_y;
    double focus_scale;
    float focus_opacity;
    bool has_focus_opacity, has_focus_scale;
    unsigned int hover_self_fill;
    unsigned int hover_self_border;
    uint32_t active_fill;
    uint32_t active_border_color;
    uint32_t active_text_color;
    bool has_active_border_color;
    bool has_active_text_color;
    uint32_t hover_border_side_color[4];  /* left, top, right, bottom */
    uint32_t active_border_side_color[4];
    bool has_hover_border_side[4];
    bool has_active_border_side[4];
    uint32_t text_color;
    uint32_t border_color;
    uint32_t border_side_color[4];
    uint32_t shadow_color;
    uint32_t gradient_a;
    uint32_t gradient_b;
    uint32_t gradient_c;
    uint32_t gradient_d;
    uint32_t focus_fill;
    uint32_t focus_border_color;
    uint32_t placeholder_color;
    uint32_t focus_placeholder_color;
    bool has_focus_placeholder_color;
    int input_type;
    int input_capitalization;
    int input_autocorrect;
    int input_android_type;
    double gutter_width;                 /* multiline inputs: line-number gutter width, 0 for none */
    uint32_t gutter_fill;
    uint32_t gutter_text;
    double focus_radius;
    uint32_t focus_visible_fill;         /* :focus-visible fill, shown when the focus is visible */
    uint32_t focus_visible_border_color;
    double focus_visible_radius;         /* negative means unset */
    double gradient_c_pos;
    double gradient_d_pos;
    double gradient_center_x;
    double gradient_center_y;
    int gradient_mode;
    int mix_blend_mode;
    double gradient_angle;
    double gradient_period; /* repeating gradients: CSS px, or degrees for conic; 0 is off */
    int mask_mode;          /* 1 applies the alpha ramp below to the box's own paint */
    double mask_angle;      /* CSS degrees, as gradient_angle */
    double mask_start;      /* ramp fractions along the mask line: alpha 0 at start, */
    double mask_peak;       /* 1 at peak, 0 at end */
    double mask_end;
    double transition_ms;
    double transition_delay_ms;
    double hover_transition_delay_ms;
    double fill_transition_ms;
    bool has_fill_transition_ms;
    double hover_letter_spacing;
    bool has_hover_letter_spacing;
    bool has_hover_transition_delay;
    int transition_easing;
    int image_fit;
    double image_position_x;
    double image_position_y;
    /* CSS background tiling: 0 no-repeat, 1 repeat, 2 repeat-x, 3 repeat-y,
     * 4 space, 5 round, 6-15 mixed per-axis space/round pairs. The tile is
     * rasterized at tile size and the fragment shader wraps or spaces UVs. */
    int image_repeat;
    double image_tile_width;
    double image_tile_height;
    double image_offset_x;
    double image_offset_y;
    /* Percent insets are of the containing block; percent translates are of the box.
     * NAN left_percent or top_percent is unset. */
    double left_percent;
    double top_percent;
    double translate_x_percent;
    double translate_y_percent;
    /* display: block, so the vertical margins of its children collapse. */
    bool block_flow;
    /* The block's font size and line-height: the minimum line box of its text, a CSS strut.
     * Zero when there is none. */
    double strut_size;
    double strut_line_height;
    /* Paint-only offsets are excluded from the Yoga input hash. */
    double scroll_x;
    double scroll_y;
    /* Moves the held vertical offset once and leaves the wheel in charge of it. */
    double scroll_to_y;
    bool scroll_to_set;
    double scroll_ms;
    float scroll_curve[4];
    /* How long the children take to their new places. */
    double settle_ms;
    int scroll_home;
    int mirror; /* KUI_MIRROR_* */
    /* clip-path: inset() edges in CSS pixels. has_clip_inset distinguishes an
     * explicit inset(0) from a node that never set the property. */
    double clip_inset[4];
    bool has_clip_inset;
    /* clip-path: circle() centre and radius in CSS pixels. */
    double clip_circle[3];
    bool has_clip_circle;
    /* True when `clip` is a clip-path circle mapped to the scalar radius. */
    bool clip_path_clip;
    char cursor_image[256];
    double cursor_hotspot_x;
    double cursor_hotspot_y;
    KuiWrap wrap;
    /* backdrop-filter: blur radius in CSS px (0 for none). The saturate factor applies only when
     * has_backdrop_saturate is set. */
    double backdrop_blur;
    double backdrop_saturate;
    bool has_backdrop_saturate;
    /* backdrop-filter colour matrix, row-major 3x3 then the offset (KUI_PROP_BACKDROP_MATRIX_BASE). */
    double backdrop_matrix[12];
    bool has_backdrop_matrix;
    /* filter: blur() and drop-shadow(). A zero blur or a zero shadow alpha has no effect. */
    double filter_blur;
    double filter_shadow_x;
    double filter_shadow_y;
    double filter_shadow_blur;
    uint32_t filter_shadow_color;
    double filter_shadow2_x;
    double filter_shadow2_y;
    double filter_shadow2_blur;
    uint32_t filter_shadow2_color;
} KuiStyle;

typedef struct KuiSvgEntry { char path[512]; void *image; } KuiSvgEntry;
/* An inline SVG document the app draws, parsed once and kept for its lifetime. */
typedef struct KuiTintedMarkupRec {
    uint64_t key;
    char *markup;
} KuiTintedMarkupRec;

typedef struct KuiSvgDocument {
    uint64_t hash;
    char *markup;
    void *image;   /* NSVGimage* once parsed */
    double width;
    double height;
    uint64_t last_frame; /* last frame that touched this inline document */
} KuiSvgDocument;
typedef struct KuiAppRec KuiAppRec;

/* A rotation and uniform scale, followed by a translation. */
/* A two-dimensional projective transform of a node's plane:
 *   x' = (a*x + c*y + tx) / w,   y' = (b*x + d*y + ty) / w,   w = px*x + py*y + 1 + pw.
 * Affine transforms (translate, rotate, scale, skew, matrix()) have px = py = pw = 0. Perspective
 * transforms (perspective() with rotateX/rotateY) set the row, and w is positive in front of the
 * viewer. Dividing the record through to drop pw would lose that sign once the page's origin falls
 * behind the viewer. A zeroed record is the identity, the state before layout and for a node that
 * never received a matrix. */
typedef struct KuiTransform {
    double a, b, c, d, tx, ty, px, py, pw;
} KuiTransform;

static inline bool kui_transform_is_identity(KuiTransform t) {
    bool linear = (t.a == 1.0 && t.d == 1.0 && t.b == 0.0 && t.c == 0.0) ||
                  (t.a == 0.0 && t.b == 0.0 && t.c == 0.0 && t.d == 0.0);
    return linear && t.tx == 0.0 && t.ty == 0.0 && t.px == 0.0 && t.py == 0.0 && t.pw == 0.0;
}

typedef struct KuiNodeRec {
    bool used;
    int generation;
    int kind;
    int parent;
    int first_child;
    int next_sibling;
    int last_child;
    int sibling_ordinal; /* the place among the siblings of its own kind; a link counts among links */
    int kind_counts[KUI_PATH + 1]; /* children of each kind so far; 0 holds the unknown kinds */
    uint64_t identity_hash;
    int msg;
    int class_id;
    char key[KUI_KEY_CAP];
    const char *long_key; /* the whole key when `key` had to shorten it, in the frame's text memory */
    const char *text; /* in the frame's text memory, never NULL for a node in use */
    char tooltip[128];
    char role[KUI_ROLE_CAP];
    const char *label; /* there too */
    char value_text[KUI_VALUE_CAP];
    char hint[KUI_LABEL_CAP];
    float render_clip[4];
    int render_clip_chain;
    char image_path[512];
    /* A content hash for an inline SVG document; zero draws image_path instead. */
    uint64_t image_document;
    /* A content hash for a background paint; zero leaves the fill colour and gradient. */
    uint64_t paint;
    /* 1-based SVG filter id attached to this node, or zero. */
    int svg_filter;
    void *owner;
    void *layout;
    double vector_points[8];
    int vector_kind;
    int path_first;
    int path_last;
    int path_count;
    /* Path data from kui_node_shape: a run of app->shape_data, and the stroke width. */
    int shape_first;
    int shape_count;
    double shape_stroke;
    /* The font family of a list of glyphs from kui_node_glyphs, which shape_data holds in place of path data, or 0. */
    int shape_family;
    /* How far the base line of a formula is below its top. */
    double shape_up;
    /* x/y are viewport coordinates. Adding these restores layout coordinates. */
    double ancestor_scroll_x;
    double ancestor_scroll_y;
    /* The vertical shift that apply_sticky pinned this box by. The scroll range takes it
     * back, since a pinned box does not change where the content ends. */
    double sticky_dy;
    /* mirror.c: how this box takes part in a right-to-left window, and how far that moved it. */
    int mirror_zone;
    double mirror_dx;
    bool mirror_swapped; /* the sides of the style are swapped, while the frame is drawn */
    KuiStyle style;
    /* How far a text field scrolled its text, once the frame has decided it. */
    double text_scroll_x;
    double text_scroll_y;
    bool text_scroll_held;
    double x;
    double y;
    double w;
    double h;
    bool transform_collapsed;
    KuiTransform transform;
    double content_w;
    double content_h;
    bool disabled;
    bool hidden;
    bool focused;
    bool selected;
    bool clip;
    int selection_start;
    int selection_end;
    int caret_index;
    bool caret_visible;
    bool secure;
    bool multiline;
    bool placeholder;
    bool no_focus_ring;
    bool drags_window;
    bool allow_discrete;
    bool selectable; /* CSS user-select: text, for this node and the text inside it */
    bool inert; /* drawn while it animates out of view, but takes no input */
    char preedit[256];
    int preedit_caret;
    /* Inline spans of the text: the frame's span arena holds span_count of them from span_first. */
    int span_first;
    int span_count;
    /* A link inside a text is a node of its own, so the Tab key, assistive technology and tests reach it.
     * It holds the bytes link_start to link_end of its parent. The text draws it and takes its clicks, so
     * it is not among the children of the text: first_link (0 for none) and next_sibling chain the links. */
    int first_link;
    int link_start;
    int link_end;
} KuiNodeRec;

/* The place of the next child of this kind, which the caller adds. */
static inline int kui_next_ordinal(KuiNodeRec *parent, int kind) {
    return parent->kind_counts[kind > 0 && kind <= KUI_PATH ? kind : 0]++;
}

typedef struct KuiParagraph KuiParagraph;
typedef struct KuiScratchBlock KuiScratchBlock;
typedef struct KuiTextStore KuiTextStore;
typedef struct {
    KuiScratchBlock *block;
    size_t used;
} KuiScratchMark;

/* A long paragraph of a text being drawn that holds no right-to-left character. */
typedef struct {
    const char *text;
    int from, to;
} KuiPlainParagraph;

typedef struct KuiMeasureCache {
    bool used;
    double size;
    int font_weight;
    double letter_spacing;
    int features;
    double word_spacing;
    double text_indent;
    double text_end_reserve;
    char *text; /* owned by the entry, and reused when the next text fits */
    size_t text_capacity;
    double max_width;
    double line_height;
    double strut_size;
    double strut_line_height;
    double width;
    double height;
    int white_space;
    int overflow_wrap;
    int word_break;
    int font_face;
    int cursor;
    double scale;
} KuiMeasureCache;

/* The easing of one keyframe segment for timed keyframes (kui_node_keyframes_timed). */
typedef struct KuiSegmentEase {
    int easing;
    int steps;
    int jump;
    float bezier[4];
} KuiSegmentEase;

typedef struct KuiAnim {
    bool active;
    int node;
    int prop;
    double from;
    double to;
    double start;
    double duration;
    int repeat;
    int easing;
    /* The stop arrays share one block, sized to the longest track the slot has held and kept when
     * the slot is reused. */
    double *stops;
    int stop_count;
    uint32_t *color_stops;
    bool color_anim;
    /* CSS timing. Only timed animations read these; the classic fields above serve the other entry points. */
    bool timed;
    double base;          /* the property before the animation, handed back when a run without forwards fill ends */
    double delay;         /* ms before the first iteration; negative starts part-way through */
    double iterations;    /* iteration count; negative means infinite */
    int direction;        /* KUI_DIRECTION_* flags */
    int fill;             /* KUI_FILL_* flags */
    bool paused;          /* held at the start of the first iteration */
    double *offsets;          /* stop positions along one iteration, from 0 to 1 */
    KuiSegmentEase *segments; /* stop_count - 1 */
    void *stop_block;
    int stop_capacity;
    /* A completed forwards fill survives rebuilds without requesting frames. */
    uint64_t held_identity;
} KuiAnim;

#define KUI_MAX_DOM_BINDINGS 512

typedef struct KuiDom KuiDom;

typedef struct KuiDomTextBinding {
    char key[128];
    KuiDomNode *node;
} KuiDomTextBinding;

typedef struct KuiDomStyleBinding {
    char key[128];
    KuiDomNode *node;
    KuiDom *dom;
    char css_property[32];
    int property;
    double duration_ms;
    int easing;
    bool initialized;
    double last_number;
} KuiDomStyleBinding;
#define KUI_FOCUS_SCOPE_LIMIT 16

typedef struct KuiFocusScope {
    uint64_t root_identity;
    uint64_t restore_identity;
} KuiFocusScope;

/* The eased motion of one axis after a mouse wheel notch (input/glide.c). */
typedef struct KuiGlide {
    bool active;
    bool pending; /* set but not drawn yet; the first frame starts its clock */
    double from, to;
    double start, ms;
    double y1; /* the curve's first control point, which carries over the speed it took up */
    bool curved; /* the app chose the curve of this one */
    float curve[4];
} KuiGlide;

/* The motion of one axis after a finger let go of it, and how far it shows past its edge (input/finger.c). */
enum { KUI_FLING_NONE, KUI_FLING_GLIDE, KUI_FLING_SPRING };
typedef struct KuiFling {
    int phase;
    bool pending; /* set but not drawn yet; the first frame starts its clock */
    double from, speed, start;
    double pull; /* how far a finger pulled past the edge */
    double over; /* how much of that shows; negative before the start */
} KuiFling;

/* What the finger on the glass does. It waits until it has moved enough to say. */
enum { KUI_FINGER_AWAY, KUI_FINGER_WAITS, KUI_FINGER_LEAVES /* the drag to the app */, KUI_FINGER_SCROLLS, KUI_FINGER_BACK, KUI_FINGER_PULLS };
typedef enum KuiFingerMove { KUI_FINGER_APPS, KUI_FINGER_TAKEN, KUI_FINGER_MOVES, KUI_FINGER_SILENT } KuiFingerMove;
typedef struct KuiFinger {
    int state;
    bool holds_x, holds_y; /* the app keeps drags along these axes */
    bool across, moving;
    uint64_t view;
    double x, y, down;
    double speed, carried;
    int samples;
    double when[16], to_x[16], to_y[16];
    /* The glide of a list that the app moves itself. */
    bool coasting, coast_pending;
    double start, covered;
    unsigned long long frame;
} KuiFinger;

/* The page that follows a swipe back (input/back.c). */
#define KUI_SLIDE_PAGES 5
/* A frame of the app as a texture: `soft` without a GPU, as in the simulator of iOS. */
typedef struct KuiPicture {
    SDL_GPUTexture *gpu;
    SDL_Texture *soft;
} KuiPicture;
enum { KUI_SLIDE_NONE, KUI_SLIDE_FOLLOWS, KUI_SLIDE_RETURNS, KUI_SLIDE_LEAVES };
typedef struct KuiSlide {
    uint64_t names[KUI_SLIDE_PAGES];
    KuiPicture below[KUI_SLIDE_PAGES]; /* what each page covered; empty without a picture */
    int depth;
    int phase;
    bool pending;  /* the first frame starts the clock */
    bool answered; /* the app has said which page it shows after going back */
    double way, from, start; /* points that the page is aside */
    double speed;  /* of the finger that let go, in points a millisecond */
    double top;    /* where the sheet with the pages begins; what is above it stays */
    int level;     /* how many sheets are open */
    KuiPicture leaving;
    SDL_GPUTexture *live; /* the frame of the app during a slide on the GPU */
    int live_width, live_height;
    int width, height; /* the size of the window that the pictures have */
} KuiSlide;

/* Offsets of containers that are gone are kept up to this many, so a page shown again returns to
 * where it was. Containers on screen always have an entry: the store grows for them. */
#define KUI_SCROLL_STORE_KEEP 64

/* The offset the engine holds for one scroll container. */
typedef struct KuiScrollEntry {
    bool used;
    uint64_t identity;
    uint64_t name; /* hash of the kind and the key, 0 without a key */
    uint64_t home; /* the name of the KUI_PROP_SCROLL_HOME around it, or 0 */
    double x;
    double y;
    /* The offset the app set on the last frame. A different value from the app replaces x and y. */
    double app_x;
    double app_y;
    unsigned long long seen; /* the last frame that laid the container out */
    KuiGlide glide_x;
    KuiGlide glide_y;
    KuiFling fling_x;
    KuiFling fling_y;
    /* A text field scrolls its own text: how far it can, and the caret and text length it last showed. */
    double range_x;
    double range_y;
    int field_caret;
    size_t field_length;
} KuiScrollEntry;

/* What a text field shows of its text, in points from where the text starts. */
typedef struct KuiFieldView {
    double range_x, range_y;
    double view_w, view_h;
    double caret_x, caret_y, caret_h;
} KuiFieldView;

typedef struct KuiScriptEvent {
    int kind;
    double x;
    double y;
    int key;
    int mods;
    int scancode;
    bool repeat;
    double dx;   /* scroll events: the wheel deltas, as a wheel event reports them */
    double dy;
    double px;   /* scroll events: optional pixel deltas, phase and momentum phase */
    double py;
    int phase;
    int momentum;
    int pointer; /* scripted pointer identity: 0 is the mouse, positive values are independent fingers */
    int finger;  /* a finger on the glass by its number, which taps, scrolls and pinches as a real one */
    bool precise;
    char text[KUI_EVENT_TEXT_CAP];
} KuiScriptEvent;

/* What a wheel or trackpad scroll did, in the terms NSScrollView and browsers scroll by.
 * px/py are pixels the content moves (positive: right and down, toward the start). Phases:
 * 0 none, 1 began, 2 changed, 3 ended, 4 may begin (fingers rest on the trackpad). */
typedef struct KuiWheel {
    double px;
    double py;
    bool precise;
    /* The platform gave px and py itself. Otherwise they are estimated from the wheel's ticks. */
    bool pixels;
    bool finger; /* a finger on the glass, which holds on to the list where it began */
    int phase;
    int momentum;
    /* Where the pointer was, in window points, when the platform knows it better than SDL:
     * a scroll can reach a window in the background while SDL still holds an old position. */
    bool has_point;
    double x;
    double y;
} KuiWheel;

#define KUI_USER_WHEEL_PHASE 0x4B57

typedef struct KuiGlyph {
    double raster_scale;
    double key_density; /* what glyph_find compares; a font's own pictures have another raster_scale */
    int subpixel_x;
    unsigned char light_level;
    bool used;
    bool colored;
    int size;
    int font_weight;
    int italic;
    /* A text-shadow mask: the glyph blurred by blur_q / 4 CSS px, 0 for the plain glyph. */
    int blur_q;
    int face_index;
    unsigned int glyph_id;
    uint32_t codepoint;
    float u0;
    float v0;
    float u1;
    float v1;
    int width;
    int height;
    int bearing_x;
    int bearing_y;
    float advance;
    int atlas_x;
    int atlas_y;
} KuiGlyph;

/* Each node has one box transition slot per animated property. app.c uses slots 2 and 3 for the width
 * and height, 4 and 5 for the translate, 6 to 9 for the padding, 10 to 13 for the margin, 14 to 17 for
 * the min and max sizes, 22 for the rotation, 23 for the scale, 24 for the flex basis, 26 to 29 for the
 * insets, 30 to 33 for the percentage size and insets, and 34 and 35 for the percentage translate;
 * render.c uses 18 to 21 for the shadow offsets, blur and spread, and 25 to mark the frame a node first
 * draws, when its opacity starts from its starting style. A new property takes the next free
 * number and raises this count to match. */
#define KUI_BOX_TRANSITION_SLOTS 44

typedef struct KuiBoxTransition {
    float duration_factor;
    float speed; /* of a spring as it set off, in units a millisecond */
    double value;
    double base;
    double from;
    double target;
    double start;
    bool active;
    bool initialized;
} KuiBoxTransition;

/* One colour easing toward its target, as a CSS transition on `color` or `border-color`. */
typedef struct KuiColorEase {
    bool active;
    bool initialized;
    uint32_t value, from, target;
    double start;
} KuiColorEase;

/* What the engine keeps for each node index between frames: the layout cache, the geometry it was
 * painted with, and its transition state. The table grows with the node count (kui_node_state),
 * so a window pays for the nodes it builds rather than for KUI_MAX_NODES. */
typedef struct KuiNodeState {
    /* The node each layout transition state belongs to; see layout_identity_of in app.c. */
    uint64_t layout_identity;
    float previous_left;
    bool has_previous_left;
    /* The node each paint transition (fill, radius, opacity, shadow) belongs to. A node that
     * takes over another's index starts fresh. */
    uint64_t paint_identity;
    /* Yoga's node, the layout last computed and the hashes that decide whether to recompute. */
    void *yoga_node;
    unsigned long long node_hash;
    /* This frame's layout hash, computed once in layout_hash and reused by build_node. */
    unsigned long long layout_scratch;
    /* Where a link lies in its text, and a hash of what decided it. */
    unsigned long long link_hash;
    double link_rect[4];
    float cached_layout[4];
    /* The geometry the node was painted with on the last frame. The pointer is tested against what
     * is on screen, as a browser does: this frame's tree is laid out at its resting values before
     * its hover and transition values are stepped, so its own geometry is not yet the painted one. */
    uint64_t hit_identity;
    KuiTransform hit_transform;
    double hit_rect[4];
    /* Where the last frame drew this node's text, and the part of a pixel its cached glyphs stand at. */
    uint64_t text_identity;
    unsigned long long text_frame;
    double text_x, text_y;
    unsigned text_phase;
    int hit_z;
    bool hit_collapsed; /* painted at scale(0), so it covers nothing */
    /* The background fill's transition. */
    uint32_t transition_color;
    uint32_t transition_from;
    uint32_t transition_target;
    double transition_start;
    bool transition_active;
    /* Text ink follows its own transition, as CSS `color` does. */
    KuiColorEase text_tr;
    KuiColorEase border_tr;
    bool shadow_color_active;
    bool shadow_color_initialized;
    uint32_t shadow_color_value;
    uint32_t shadow_color_from;
    uint32_t shadow_color_target;
    double shadow_color_start;
    double opacity_value;
    double opacity_from;
    double opacity_target;
    double opacity_anim_ms; /* when a keyframe animation last wrote the opacity; -1 never */
    double svg_dash_anim_ms; /* when a keyframe animation last wrote an SVG dash value; -1 never */
    double opacity_start;
    bool opacity_active;
    bool opacity_initialized;
    bool radius_active;
    bool radius_initialized;
    double radius_value[4];
    double radius_from[4];
    double radius_target[4];
    double radius_start;
    bool shown_before; /* the node at this index was drawn last frame */
    bool exiting;      /* the node at this index is animating out after being hidden */
    /* The node was painted since it took this index, so its @starting-style opacity has run. */
    bool entered;
    /* How much its box's transforms enlarged an SVG last frame; a change means they are moving. */
    float image_stretch;
    /* The image raster size the node asked for last frame; a change means it is resizing. */
    int image_target_w, image_target_h;
    /* KUI_BOX_TRANSITION_SLOTS box transitions, allocated the first time the node steps one: a
     * node without a transition, or a shadow that changes on hover, holds none. NULL reads as
     * every slot zero. */
    KuiBoxTransition *box_transition;
} KuiNodeState;


#define KUI_SVG_FILTER_MAX_NODES 16
#define KUI_SVG_MERGE_MAX 8
/* SVG filter primitives parsed from the filter element attached to a node. */
#define KUI_SVG_BLUR 0
#define KUI_SVG_COLOR_MATRIX 1
#define KUI_SVG_TURBULENCE 2
#define KUI_SVG_DISPLACEMENT 3
#define KUI_SVG_SPECULAR 4
#define KUI_SVG_BLEND 5
#define KUI_SVG_COMPOSITE 6
#define KUI_SVG_MERGE 7

typedef struct KuiSvgFilterNode {
    int type;
    int in_a, in_b;           /* -1 SourceGraphic, -2 SourceAlpha, or an earlier node */
    double sigma_x, sigma_y, sigma_x_unit, sigma_y_unit; /* blur radii and whether each was percentages */
    double matrix[20];       /* row-major 4x5 colour matrix in the filter colour space */
    double frequency_x, frequency_y;
    double octaves, seed;
    int noise_type;          /* 0 fractalNoise, 1 turbulence */
    double scale_x, scale_y;
    int x_channel, y_channel; /* 0 R, 1 G, 2 B, 3 A */
    double surface_scale, specular_constant, specular_exponent;
    double light[3];         /* linear light colour */
    double azimuth, elevation;
    int blend_mode;          /* 0 normal, 1 multiply ... 15 luminosity (shader blend ids) */
    double k[4];
    int merge_count;
    int merge_in[KUI_SVG_MERGE_MAX];
    uint8_t *noise;          /* 256x5 RGBA8 permutation and gradient table for turbulence */
    uint64_t noise_hash;
} KuiSvgFilterNode;

typedef struct KuiSvgFilter {
    uint64_t hash;
    char *markup;
    double region[4];        /* x, y, width, height as fractions of the node's border box */
    int count;
    KuiSvgFilterNode nodes[KUI_SVG_FILTER_MAX_NODES];
    int output_node;
} KuiSvgFilter;

/* Uniform parameters for one SVG filter pass (SDL fragment uniform slot 1). */
typedef struct KuiSvgParams {
    float matrix[20];
    float a[4];
    float b[4];
    float c[4];
    float d[4];
    float color[4];
} KuiSvgParams;

typedef struct KuiQuad {
    SDL_GPUTexture *texture;
    float clip[4];
    float x;
    float y;
    float w;
    float h;
    float u0;
    float v0;
    float u1;
    float v1;
    float color[4];
    float color2[4];
    float radii[4];
    float border[4];
    int kind;
    float softness;
    float gradient[2];
    float points[8];
    float xform[4];  /* a, b, c, d of the node's transform; all zero when it has none */
    float xform2[4]; /* tx, ty, px, py */
    float xform_w;   /* pw */
    float mask[8]; /* dir.xy, start, peak | end; zero dir means no mask */
    int clip_chain;
    int svg_filter;  /* filter-begin markers: 1-based registered filter id */
} KuiQuad;

/* Backdrop filters. A marker quad (KUI_QUAD_BACKDROP_FILTER) sits between a node's shadow and its
 * fill and composites the blurred frame behind the node. KUI_QUAD_BACKDROP_BLUR is the blur pass
 * that the GPU path draws itself; it never appears in the quad list. */
#define KUI_QUAD_BACKDROP_BLUR 13
#define KUI_QUAD_BACKDROP_FILTER 14
/* Box average of the scene into a downsampled blur target. Like KUI_QUAD_BACKDROP_BLUR, never in the list. */
#define KUI_QUAD_BACKDROP_DOWNSAMPLE 15
/* Downsampled backdrop blurs run at factors 2, 4, 8, 16 and 32. Each factor owns two targets. */
#define KUI_BACKDROP_LEVELS 5

/* A filtered subtree is bracketed by KUI_QUAD_FILTER_BEGIN, which holds the blur and the drop-shadow, and
 * KUI_QUAD_FILTER_END. Neither marker is drawn. The layer kinds run the device's passes over a span's
 * layer; they never appear in the quad list. */
#define KUI_QUAD_FILTER_BEGIN 16
#define KUI_QUAD_FILTER_END 17
#define KUI_QUAD_LAYER_BLUR 18
#define KUI_QUAD_LAYER_COMPOSITE 19
#define KUI_QUAD_LAYER_SHADOW 20
#define KUI_QUAD_LAYER_DOWNSAMPLE 21
#define KUI_QUAD_LAYER_BLEND 23
/* SVG filter graph passes. */
#define KUI_QUAD_SVG_SOURCE_LINEAR 24
#define KUI_QUAD_SVG_SOURCE_ALPHA 25
#define KUI_QUAD_SVG_MATRIX 26
#define KUI_QUAD_SVG_TURBULENCE 27
#define KUI_QUAD_SVG_DISPLACE 28
#define KUI_QUAD_SVG_SPECULAR 29
#define KUI_QUAD_SVG_BLEND 30
#define KUI_QUAD_SVG_COMPOSITE 31
#define KUI_QUAD_SVG_COPY 32
#define KUI_QUAD_SVG_OUTPUT 33
/* A path for a PDF, which takes its curves: points[0] and points[1] are the place and size of its data in shape_data,
 * color fills, color2 draws a line of width softness. Only a sheet has these. */
#define KUI_QUAD_SHAPE 40
/* Filter spans nest at most this deep; each depth owns three layer targets. */
#define KUI_FILTER_DEPTH 3
/* Instances a span reserves after the frame's quads: downsample, two content blurs, the shadow's blur,
 * the shadow and the composite. */
#define KUI_FILTER_PASSES 20
/* Per-depth filter texture slots: 0 content, 1..15 graph results and temporaries. */
#define KUI_FILTER_SLOTS 16

/* Rounded overflow clips around a quad, innermost last, laid out as the
 * fragment shader's ClipChain uniform. Index 0 of app->clip_chains is the
 * empty chain. */
#define KUI_MAX_CLIP_DEPTH 8
typedef struct KuiClipChain {
    float count[4];
    float rect[KUI_MAX_CLIP_DEPTH][4];
    float radii[KUI_MAX_CLIP_DEPTH][4];
    /* Under perspective the box and its transform are measured from a point of the box, so w is 1 there. */
    float xform[KUI_MAX_CLIP_DEPTH][4];  /* inverse of the linear part: a', b', c', d' */
    float xform2[KUI_MAX_CLIP_DEPTH][4]; /* the forward transform's tx, ty, px, py */
} KuiClipChain;

/* An image on the software path, which has no GPU device: the image cache holds one where it
 * would hold a texture, and quads carry it in their texture field. Straight RGBA8. Only image.c
 * creates and frees these, and only raster.c reads them. */
typedef struct KuiSoftImage {
    int width;
    int height;
    unsigned char *rgba;
} KuiSoftImage;

/* A picture that changes every frame: image.c writes it, and the lookup tables and media/ use it. */
typedef struct KuiLiveTexture {
    int width, height;
    bool bgra;
    SDL_GPUTexture *texture;
    SDL_GPUTransferBuffer *transfer;
} KuiLiveTexture;

typedef struct KuiTextEntry {
    bool used;
    char *text;
    int size;
    int width;
    int height;
    SDL_Texture *texture;
} KuiTextEntry;

#define KUI_MAX_PATH_LINES 4096
typedef struct KuiPathLine {
    float points[5];
    int next;
} KuiPathLine;

/* Shapes of a frame: for each subpath its point count, whether it closes, then its cubic points. */
#define KUI_MAX_SHAPE_DATA (1 << 21)

#define KUI_TEXT_SPAN_BOX_CAP (KUI_TEXT_SPAN_CAP * 4)
#define KUI_TEXT_SPAN_ARENA_CAP 8192
typedef struct KuiTextSpanBox {
    int span;
    double x0, x1, top, bottom;       /* the padded box */
    double text_x0, text_x1;          /* the glyphs a decoration covers */
    bool underline, strike;
    double under_top, under_bottom;   /* the underline rule */
    double strike_top, strike_bottom; /* the strikethrough rule */
    uint32_t color;                   /* the run color the decorations take */
} KuiTextSpanBox;
/* Shaped text kept between frames, one entry per text node shown: room for a long list's rows. */
#define KUI_TEXT_EMIT_SLOTS 1024
/* Drawn text stays cached for this many frames after its last one, once the table is that large. */
#define KUI_TEXT_EMIT_FRAMES 30
#define KUI_MEASURE_CACHE_SLOTS 256

typedef struct KuiTextEmitCache {
    bool used;
    unsigned long long frame; /* the last one that drew it */
    char key[96];
    unsigned long long hash;
    int line_height;
    int font_weight;
    int white_space;
    int text_align;
    double width;
    uint32_t color;
    /* Where the node was when the quads were shaped. A later frame translates the cached quads
     * by this delta, so scrolling text keeps its cache. */
    double origin_x;
    double origin_y;
    KuiQuad *quads;
    int count;
} KuiTextEmitCache;

struct KuiFilterSpan;

/* A message on screen that a screen reader has heard: a node with the role `status` or `alert`. */
#define KUI_SPOKEN 32
typedef struct KuiSpoken {
    uint64_t identity;
    unsigned long long hash, frame;
} KuiSpoken;

typedef struct KuiAppRec {
    SDL_Window *window;
    SDL_Cursor *pointer_cursor;
    SDL_Cursor *text_cursor;
    SDL_GPUDevice *gpu;
    SDL_GPUGraphicsPipeline *pipeline;
    SDL_GPUGraphicsPipeline *pipeline_lite; /* fast program for plain quads; NULL off Metal */
    double acquire_ms;   /* last frame: time spent waiting for a swapchain texture */
    double fence_ms;     /* the part of it spent on the frames-in-flight fence */
    Uint64 presented_ns; /* when the last frame was handed to the window */
    Uint64 relieved_ns;  /* when freed memory was last handed back to the system */
    bool relief_due;     /* freed memory has built up since then */
    int burst_presents;  /* frames presented back to back since the last pause */
    int atlas_uploads;   /* glyph atlas uploads since the last frame log line */
    uint64_t shown_frame;   /* signature of the frame on screen; 0 when it must be drawn again */
    uint64_t drawing_frame; /* signature of the frame being drawn */
    Uint64 missed_due_ns;   /* when to draw a frame again that did not reach the screen; 0 for none */
    int missed_frames;      /* how many in a row did not */
    unsigned long long drawn_frame; /* the number of the last frame that was drawn */
    uint32_t texture_epoch; /* counts changes to the pixels of any image or of the glyph atlas */
    bool frame_kept;        /* the last frame matched the one on screen and was not drawn */
    SDL_GPUBuffer *vbo;
    SDL_GPUTransferBuffer *upload;
    Uint32 vbo_capacity;
    SDL_GPUTexture *gpu_target;
    /* kui_gpu_picture is drawing into gpu_target although the app has a window. */
    bool picturing;
    int gpu_target_width;
    int gpu_target_height;
    SDL_GPUTextureFormat gpu_format;
    SDL_GPUTexture *atlas_texture;
    /* Filter layers: per nesting depth, a content layer and two downsampled layers. */
    SDL_GPUTexture *filter_textures[KUI_FILTER_DEPTH][KUI_FILTER_SLOTS];
    int filter_sizes[KUI_FILTER_DEPTH][KUI_FILTER_SLOTS][2];
    /* Lookup textures for feTurbulence gradient/permutation tables, cached by table hash. */
    SDL_GPUTexture *svg_noise_textures[8];
    SDL_GPUTransferBuffer *svg_noise_transfers[8];
    uint64_t svg_noise_hashes[8];
    int svg_noise_count;
    struct KuiFilterSpan *filter_spans;
    int filter_span_capacity;
    int *filter_span_of;
    int filter_span_of_capacity;
    int *filter_stack;
    int filter_stack_capacity;
    SDL_GPUTexture *backdrop_scene;
    unsigned long long scene_frame;
    unsigned long long blur_frame[KUI_BACKDROP_LEVELS + 1];
    unsigned long long filter_frame[KUI_FILTER_DEPTH][KUI_FILTER_SLOTS];
    int backdrop_width;
    int backdrop_height;
    SDL_GPUTexture *backdrop_levels[KUI_BACKDROP_LEVELS + 1][2];
    int backdrop_level_width[KUI_BACKDROP_LEVELS + 1];
    int backdrop_level_height[KUI_BACKDROP_LEVELS + 1];
    SDL_Renderer *renderer;
    SDL_Surface *soft_target;
    /* The software renderer's frame: quads rasterized on the CPU (raster.c), then drawn as one
     * streaming texture. */
    SDL_Texture *soft_frame;
    unsigned char *soft_pixels;
    size_t soft_pixels_size;
    bool software;
    SDL_GPUSampler *sampler;
    int atlas_width;
    int atlas_height;
    int atlas_shelf_x;
    int atlas_shelf_y;
    int atlas_shelf_height;
    bool atlas_grow;
    bool atlas_colored;     /* the GPU atlas holds colour, not just coverage */
    bool atlas_wants_color; /* a colour glyph is waiting for that */
    uint64_t atlas_reset_frame; /* when a full atlas last started over instead of growing */
    struct KuiAtlasGlyph *atlas_staged; /* glyphs drawn since the last upload */
    int atlas_staged_count, atlas_staged_capacity;
    unsigned char *atlas_staging;       /* their pixels, one after another */
    size_t atlas_staged_bytes, atlas_staging_size;
    KuiGlyph *glyphs;
    int glyph_count;
    int glyph_capacity;
    KuiQuad *quads;
    int quad_count;
    int quad_capacity;
    int sparse_quad_frames;
    KuiClipChain *clip_chains;
    int clip_chain_count;
    int clip_chain_capacity;
    int active_clip_chain;
    int instance_capacity;
    int sparse_instance_frames;
    int needed_instances; /* instances the last drawn frame packed, with its reserved passes */
    int submitted_instances;
    int present_mode;
    int refresh_rate;
    double last_present_ms;
    int target_hz;
    Uint64 frame_present_counter;
    Uint64 frame_start_counter;
    bool ready_written;
    /* Hot reload (KESTREL_HOT_WINDOW): the file the window restores its place from and writes it to
     * when it closes, the place read from it, and whether the first frame was reported. */
    char hot_window_path[1024];
    bool hot_place;
    int hot_x;
    int hot_y;
    bool hot_first_frame_reported;
    bool hold_done;
    bool reduced_motion;
    bool reduced_motion_set; /* the app or KUI_REDUCED_MOTION chose it, so the system setting does not */
    bool plain_glyphs;       /* no font smoothing: CSS -webkit-font-smoothing: antialiased */
    bool round_line_height;
    char native_error[192];
    char languages[256]; /* the person's languages, read when first asked for */
    bool languages_known, languages_given;
    char region[24];
    bool region_known, region_given, awake, bar_hidden;
    int default_family; /* the family of a text that names none */
    int theme_given; /* 1 light or 2 dark, set by a test in place of the system; 0 asks the system */
    /* A window that another one opened. `owner` polls for both, and `event_window` says which of its windows the
     * event that it got belongs to. The fonts that an app loads reach all its windows. */
    KuiApp owner, event_window;
    char *window_key;
    struct { char *path; int weight; bool italic; } loaded_fonts[KUI_FONT_SLOT_COUNT];
    int native_glass_selection;
    bool dom_style_sync;
    /* Apple adapters retain a per-app tab coordinator; released before window teardown. */
    void *native_tabbar;
    /* Retained Apple table of native buttons; released by kui_native_platform_buttons_clear. */
    void *native_buttons;
    void *native_question;
    /* Retained platform table of native scroll regions; released by kui_native_platform_scroll_clear. */
    void *native_scrolls;
    /* Retained UIKit table of native date pickers; released by kui_native_platform_date_pickers_clear. */
    void *native_date_pickers;
    /* Retained UIKit table of native switches; released by kui_native_platform_switches_clear. */
    void *native_switches;
    void *reader; /* accessibility_kit.c: this window's link to a screen reader */
    void *ios_accessibility; /* Retained UIKit overlay, released by accessibility_shutdown. */
    char push_says[512]; /* what a headless push service answers: a service, a space and a token, "refused" or "error:why" */
    void (*push_pretend)(KuiAppRec *app); /* set by push/push.c, so that only an app with kui.push links it */
    char camera_sees[512]; /* what a headless camera looks at: a picture, "refused" or "error:why" */
    int biometry_state, biometry_question;
    char biometry_error[160];
    int draw_calls;
    unsigned long long render_allocs;
    bool display_p3_blend;
    bool headless;
    /* The text caret blinks from the last time it moved or its text changed. */
    int caret_blink_node;
    int caret_blink_index;
    size_t caret_blink_length;
    uint64_t caret_blink_reset_ns;
    bool caret_blink_drawn;
    bool caret_blink_drawn_on;
    bool light_theme;
    bool light_adapt;
    bool running;
    bool owns_sdl;
    /* The text of the last file loaded with kui_text_file_load. */
    char *text_file;
    int text_file_length;
    bool custom_text_input;
    /* A right-to-left window; the styles are swapped for drawing; and the way the coordinates of this event run. */
    bool mirrored, mirror_drawing, mirror_event_kept, mirror_held;
    double mirror_event_dx;
    bool text_input_custom_active;
    double custom_caret[4];
    bool text_input_multiline;
    bool text_input_lent; /* a page of the web has the keyboard that this app still has open */
    bool text_input_begun;       /* by the engine, so that a stop from outside shows: Android's Back button */
    uint64_t text_input_field;   /* the field it is for */
    uint64_t text_input_closed;  /* the field whose keyboard the person closed, until they press it or type */
    /* The text input properties last handed to the platform, so a focus change that alters them
     * restarts the input session (new keyboard, new autofill behaviour). */
    int text_input_type;
    int text_input_kind;
    int text_input_capitalization;
    int text_input_autocorrect;
    bool gpu_window_claimed;
    int width;
    int height;
    int titlebar_visible;
    int titlebar_style;
    int child_pid;
    char **child_words; /* the helper's program and arguments, until it starts; ends with NULL */
    int child_word_count;
    void *child_job; /* Windows: the job object that holds the helper */
    bool chrome_buttons_placed;
    double chrome_button_x;
    double chrome_button_y;
    double chrome_button_gap;
    uint32_t bar_color;
    uint32_t page_color; /* what the root fills, for the bars of an app that chose no color */
    uint32_t bar_text_color;
    char app_icon_path[512];
    double scale;
    double render_scale;
    double text_line_height;
    double text_strut_size;
    double text_strut_line_height;
    bool text_vertical;
    double text_letter_spacing;
    int text_features; /* what kui_text_features gives for a node */
    /* Set while a blurred text shadow emits: its glyphs come from blurred masks. Quarter CSS px. */
    int text_blur_q;
    uint32_t accent_rgba; /* the system accent, read once; 0 until then */
    double text_raster_boost; /* >1 while emitting text inside a scaled-up box; see render.c */
    int text_italic;
    double text_word_spacing;
    double text_indent;
    double text_end_reserve;
    int text_overflow_wrap;
    int text_word_break;
    int text_font_weight;
    int text_face;
    /* Spans of the node whose text is being shaped, in that text's coordinates. node_text_layout
     * binds them and text_strut_enter clears them, so they never outlive their node. */
    const KuiTextSpan *text_spans;
    int text_span_count;
    KuiTextSpanBox text_span_boxes[KUI_TEXT_SPAN_BOX_CAP];
    int text_span_box_count;
    /* Every node's spans for this frame: kui_node_text_span appends, kui_frame_begin resets. */
    KuiTextSpan *text_span_arena; /* grown on demand up to KUI_TEXT_SPAN_ARENA_CAP */
    int text_span_arena_count;
    int text_span_arena_capacity;
    /* Every node's box shadow layers past the third for this frame, grown on demand; a node's
     * layers stay contiguous. kui_frame_begin resets the count. */
    KuiShadowLayer *shadow_arena;
    int shadow_arena_count;
    int shadow_arena_capacity;
    /* Scales the alpha of arena shadow layers while a fading group paints them preblended. */
    double shadow_layer_alpha;
    /* Hover, focus and active scopes that name a node later in the tree, as a CSS sibling
     * selector (`button:active ~ span`) does: resolved when the frame ends. */
    struct KuiPendingScope *pending_scopes;
    int pending_scope_count;
    int pending_scope_capacity;
    /* Arena index + 1 of the span under the pointer and of the span under the press, in the node that
     * holds it; 0 when none. Span colors read these for their hover and active colors. */
    int hover_text_span;
    int press_text_span;
    double time_ms;
    /* A loop that never calls kui_app_tick has its clock advanced as it waits for each frame, from the performance
     * counter read here last. Once the app calls kui_app_tick, the clock is its own; see kui_clock_advance in app.c. */
    Uint64 clock_counter;
    bool clock_explicit;
    /* Running animations, grown on demand and never capped: an app that animates nothing holds
     * none, and scans stop at anim_count, the highest slot in use. */
    KuiAnim *anims;
    int anim_count;
    int anim_capacity;
    KuiDom *dom;
    int16_t *native_key_slots;
    /* How many of this frame's nodes are in the table. */
    int native_key_count;
    /* `<label for>` links declared this frame and the last, grown on demand. */
    struct KuiLabelFor { int node; uint64_t identity; unsigned long long frame; char key[KUI_KEY_CAP]; } *label_fors;
    int label_for_count;
    int label_for_capacity;
    /* DOM bindings, grown on demand up to KUI_MAX_DOM_BINDINGS each. */
    KuiDomTextBinding *dom_bindings;
    int dom_binding_count;
    int dom_binding_capacity;
    KuiDomStyleBinding *dom_style_bindings;
    int dom_style_binding_count;
    int dom_style_binding_capacity;
    /* Text measurements by content and style, a ring of up to KUI_MEASURE_CACHE_SLOTS entries:
     * a chat screen measures hundreds of strings a frame, and a ring this size rarely thrashes.
     * The ring's storage grows as it fills, so a window with little text keeps a few entries. */
    KuiMeasureCache *measure_cache;
    /* Each entry's text and size hashed, so a lookup reads the entries that can match. */
    uint64_t *measure_hashes;
    int measure_capacity;
    int measure_next;
    /* Shaped text by hash, open addressing over text_emit_capacity slots (a power of two). The
     * table doubles, rehashing, once half full; from KUI_TEXT_EMIT_SLOTS on it drops stale text. */
    KuiTextEmitCache *text_emit_cache;
    KuiParagraph **paragraphs; /* a power of two buckets */
    int paragraph_buckets;
    int paragraph_count;
    size_t paragraph_bytes;
    unsigned long long paragraph_swept;
    KuiScratchBlock *scratch;
    size_t scratch_size; /* what the next bottom block holds */
    KuiTextStore *node_texts; /* the text of this frame's nodes */
    /* What shows of the long text being drawn, in its own coordinates: left, top, right, bottom. */
    double text_window[4];
    bool text_windowed;
    bool text_hidden; /* no line of the text is near the part that shows */
    bool text_cull;
    struct KuiPdf *pdf; /* the file that a sheet writes, else NULL (pdf.c) */
    bool pdf_borrowed; /* the file is the one of the sheet that opened this one */
    double sheet_top, sheet_bottom; /* the part of a sheet's scene that is being drawn */
    struct KuiOutlineSink *text_sink; /* collects glyph outlines in place of quads while set */
    bool text_drawing;
    KuiPlainParagraph text_plain;
    int text_emit_capacity;
    int text_emit_count;
    int text_emit_next;
    unsigned long long measure_hits;
    unsigned long long measure_misses;
    double layout_ms;
    Uint64 input_event_tick;
    bool input_pending;
    /* True from the first event of a poll batch until a poll finds nothing queued. A live frame
     * renders when the batch closes, so the events handled together share one frame. */
    bool input_batch_open;
    /* Offsets the engine holds for scroll containers, keyed by node identity. */
    KuiScrollEntry *scroll_store; /* grows with the containers on screen */
    int scroll_store_capacity;
    KuiScrollEntry scroll_spare;  /* stands in for an entry when memory runs out */
    bool text_moving;             /* a text moved by a part of a pixel, so the next frame draws it in place */
    bool scroll_gliding;          /* a wheel glide moved a container this frame */
    /* Until this time a native scroll view moved, so the loop keeps drawing at the display rate. */
    Uint64 native_scroll_active_ns;
    double input_latency_ms[1024];
    int input_latency_count;
    unsigned long long frame;
    bool in_frame;
    void *yoga_config;
    unsigned long long layout_hash;
    bool has_layout;
    bool layout_scratch_valid;
    KuiNodeRec *nodes;
    int node_capacity;
    bool was_sparse;
    int node_count;
    /* Per-node state kept between frames, by node index; see KuiNodeState and kui_node_state. */
    KuiNodeState *node_state;
    int node_state_capacity;
    /* 3D rendering contexts. Allocated only while some node uses rotateX, translateZ or preserve-3d,
     * so an app without 3D holds none: each node's full 4x4 matrix (row-major, CSS axes, +z toward
     * the viewer) and the depth of its centre, which orders preserve-3d siblings back to front. */
    struct KuiSpace3D { double m[16]; double depth; bool moved; } *space3d;
    /* Transitions of values few nodes use (SVG dashes, grayscale), one entry per node and property,
     * kept by identity so the motion survives rebuilds. Only the nodes that set them pay for it;
     * the per-node slot table would charge every node. */
    struct KuiSideTransition { uint64_t identity; int prop; unsigned long long seen, born; KuiBoxTransition slot; } *side_tr;
    int side_count, side_capacity;
    int side_next; /* where the next entry asked for probably is */
    /* The grayscale amount stamped on each quad collected while a node paints. */
    float quad_grayscale;
    int space3d_capacity;
    bool space3d_active;
    bool turned_y; /* some node of this frame has a rotateY, resolved after the first layout */
    int root;
    KuiPathLine *path_lines; /* grown on demand up to KUI_MAX_PATH_LINES */
    int path_count;
    int path_capacity;
    float *shape_data; /* grown on demand up to KUI_MAX_SHAPE_DATA */
    int shape_data_count;
    int shape_data_capacity;
    int hovered;
    bool hovered_link; /* the pointer is over a span of a text node that carries a message */
    int transition_extent; /* one past the highest node index that held transition state */
    int hit_extent;
    unsigned long long script_wait_frame;
    unsigned long long script_wait_wake_frame;
    double pointer_x;
    double pointer_y;
    bool pointer_present;
    /* A drag of a quiet scrollbar thumb: the container's identity (0 when none), the pointer's y at the start,
     * the offset and range it started from, and the thumb's travel in CSS pixels. */
    uint64_t scroll_drag;
    double scroll_drag_y;
    double scroll_drag_offset;
    double scroll_drag_range;
    double scroll_drag_travel;
    int pointer_delay_frames;

    int press_node;
    int focused;
    bool focus_keyboard;   /* focus last moved by the keyboard, so :focus-visible applies */
    bool focus_from_pointer;
    uint64_t focus_identity;
    bool native_text;  /* the app takes KUI_EVENT_TEXT_EDIT */
    bool text_drawn;   /* a frame is complete */
    uint64_t blur_identity;           /* what held focus when the window lost it, for its return */
    char frame_focus_key[KUI_KEY_CAP]; /* the focused node's key while a frame rebuilds the tree */
    uint64_t focus_name, press_name; /* kui_node_name of the focused and the pressed node */
    uint64_t tab_origin;
    uint64_t press_identity;
    /* Identity of the node under the press point, found with the hover test when the press starts,
     * so an active span stays on the text that was pressed even when that text takes no click. */
    uint64_t press_text_identity;
    KuiFocusScope focus_scopes[KUI_FOCUS_SCOPE_LIMIT];
    int focus_scope_count;
    bool safe_area_override;
    double keyboard; /* how far the one on the screen covers the window from below */
    int keyboard_field; /* the field that was last shown above it */
    double inset_top;
    double inset_right;
    double inset_bottom;
    double inset_left;
    KuiApp handle;
    KuiKeyHandler key_handler;
    double press_x;
    double press_y;

    bool route_events;
    int pending_default;
    int event_kind;
    int event_node;
    int event_press_focus;
    int event_msg;
    bool event_activated;
    double event_x;
    double event_y;
    double event_dx;
    double event_dy;
    /* When the platform saw the event, on SDL's tick clock (ns); 0 for scripted and posted events. */
    Uint64 event_ticks_ns;
    /* When the accessibility tree was last handed to the platform, and the focus it carried. */
    Uint64 ax_updated_ns;
    int ax_focused;
    int ax_node_count;
    KuiSpoken spoken[KUI_SPOKEN];
    unsigned long long spoken_frame;
    char said[256]; /* the last message for the screen reader, and how many there were; tests read both */
    int said_count;
    bool ax_stale; /* the last frames changed what assistive technology has not been told */
    KuiWheel event_wheel;
    bool touch_active;
    bool context_click;
    bool touch_long_sent;
    int tap_count; /* taps in a row at one spot, as a mouse counts its clicks */
    double tap_ms;
    double tap_x, tap_y;
    double touch_start_x;
    double touch_start_y;
    double touch_start_ms;
    double touch_grace_ms; /* until when a loop that was held up waits for the finger's news, or 0 */
    bool touch2_active;
    bool pinch_active;
    double touch2_x;
    double touch2_y;
    double pinch_start_distance;
    double event_scale;
    SDL_Mutex *post_lock;
    int post_msg[256];
    int post_kind[256];
    void *post_data[256];
    int post_step[256];
    uint64_t post_node[256]; /* the identity of the node that a press from assistive technology names */
    int post_head;
    int post_count;
    /* Fixed-size event-loop timers; independent of UI frames and render surfaces. */
    struct { int id; int msg; double due_ms; double interval_ms; bool active; } timers[32];
    int next_timer_id;
    bool agent;
    int event_timer;
    int event_missed;
    void *event_data;
    int event_step;
    struct { int key; int mods; int msg; } shortcuts[32];
    int shortcut_count;
    KuiFinger finger;
    KuiSlide slide;
    bool finger_edge_back; /* a swipe from the edge goes back, as on iOS */
    bool back_ready;       /* the app has a page to go back to */
    char pull_key[128];    /* the element that a finger can pull down, or "" */
    bool finger_bounces; /* content pulled past its edge follows and springs back, as on iOS */
    Uint64 finger_primary;
    Uint64 finger_secondary;
    double primary_x;
    double primary_y;
    int event_key;
    int event_scancode;
    bool event_repeat;
    int event_mods;
    uint32_t event_pointer_id;
    /* Opt-in raw finger stream: each touch is an ordinary pointer event with its own identity. */
    bool raw_fingers;
    int raw_count;
    Uint64 raw_ids[10];
    double raw_sx[10];
    double raw_sy[10];
    int raw_down[10];
    bool raw_moved[10];
    char *event_text; /* never NULL */
    int event_text_len;
    size_t event_text_size;
    bool close_guarded;
    double frame_due; /* when kui_app_frame_in wants a frame, or 0 */
    bool window_drags; /* a node with KUI_FLAG_DRAGS_WINDOW has appeared */
    bool keeps_running, window_hidden; /* closing the window hides it */
    bool uncovered; /* iOS: the first frame has taken the place of the launch colour */
    SDL_Rect normal_frame; /* the window's place while not maximized; its width is 0 until known */
    char *chosen_file;
    int event_preedit_caret;

    int text_result;
    float (*range_rects)[4];
    int range_rect_count;
    int range_rect_capacity;
    char *clipboard;
    int clipboard_len;
    double rect_x;
    double rect_y;
    double rect_w;
    double rect_h;

    FT_Library ft;
    FT_Face faces[KUI_FACE_COUNT];
    char font_path[1024];
    void *face_data[KUI_FACE_COUNT];
    void *hb_fonts[KUI_FACE_COUNT];
    int face_sizes[KUI_FACE_COUNT];
    int face_weights[KUI_FACE_COUNT];
    double face_tracking[KUI_FACE_COUNT]; /* what the shaper adds to each letter, in ems */
    void *face_variations[KUI_FACE_COUNT];
    /* The file each face loaded from, and its face index within that file, for the platform's
     * advances (text.c, apply_platform_advances). */
    char face_path[KUI_FACE_COUNT][512];
    int face_file_index[KUI_FACE_COUNT];
    float face_embolden[KUI_FACE_COUNT];
    /* The weight a face's file declares, and whether the face is italic. A static face is
     * emboldened by the part of the requested weight its file does not supply. An italic face
     * is not sheared again. */
    int face_declared_weight[KUI_FACE_COUNT];
    bool face_italic[KUI_FACE_COUNT];
    bool mono_probed, display_probed;
    bool math_probed;
    bool serif_probed;
    double text_scale_given; /* of kui_text_scale_set, 0 for the system's */
    int network_given; /* of kui_network_set */
    int face_count;
    char system_face_name[KUI_SYSTEM_FACE_COUNT][256];
    struct KuiFallbackEntry { uint32_t key; int face; } *system_fallback; /* the codepoint, and whether it is bold */
    size_t system_fallback_count, system_fallback_capacity;
    bool ft_ready;
    unsigned char *atlas_pixels; /* the whole atlas, for the software renderer; NULL on a GPU */
    struct KuiLookup *lookups;
    struct KuiImageEntry *images;
    bool image_budget_pending;
    struct KuiImageLoader *image_loader; /* NULL until the first large picture */
    Uint64 image_waited; /* nanoseconds that the first frame waited for large pictures */
    int image_count;
    int image_capacity;
    /* Parsed SVG documents, by path: an icon drawn at several sizes parses its file once. */
    KuiSvgEntry svg_cache[48];
    int svg_cache_count;
    int svg_cache_next; /* round-robin eviction once the cache is full */
    /* Inline SVG documents, by content hash. An app registers each document once. */
    KuiSvgDocument *svg_documents;
    /* Tinted markups, keyed by document hash and colour. */
    struct KuiTintedMarkupRec *tinted_markups;
    int tinted_count, tinted_capacity;
    unsigned tinted_next;
    int svg_document_count;
    unsigned long long svg_rasters; /* drawings rasterised since the app started */
    int svg_document_capacity;
    /* Background paints, by content hash. */
    KuiPaint *paints;
    int paint_count;
    int paint_capacity;
    /* Parsed SVG filters attached through kui_node_svg_filter, and their noise lookup textures. */
    KuiSvgFilter *svg_filters;
    int svg_filter_count, svg_filter_capacity;

    KuiScriptEvent *script;   /* KUI_SCRIPT events, grown as the file is read */
    int script_count;
    int script_capacity;
    /* Headless popup menus: answers a script queued with {"type":"menu","choose":label}, and the
     * items of the last menu shown, which the tree dump reports. */
    char menu_answers[16][512];
    int menu_answer_count;
    int menu_answer_next;
    char last_popup[1024];
    char last_shared[1024];
    int script_pos;
    /* KUI_LIVE: a hidden run that takes its input from standard input and streams its frames. It
     * behaves as a window does (real time, idle until input), so `headless` alone does not say
     * whether a run is a test. */
    struct KuiLive *live;
    int headless_frames;
    /* The selection in non-editable text (input/selection.c). */
    char text_sel_key[KUI_KEY_CAP];
    int text_sel_node;
    uint64_t text_sel_hash;
    int text_sel_anchor;
    int text_sel_caret;
    int text_sel_unit; /* 0 character, 1 word, 2 paragraph */
    int text_sel_unit_start;
    int text_sel_unit_end;
    bool text_sel_dragging;
    char *text_sel_copied;
    bool edit_handles; /* a finger made the selection, so its ends have handles */
    int edit_drag;     /* the handle that a finger moves: 1 at the start, 2 at the end */
    double edit_grab_x, edit_grab_y;
    bool edit_follows; /* the end that was grabbed is still to be told to the field */
    double edit_at_x, edit_at_y;
    int pointer_clicks;
    int event_clicks;
    bool headless_dump_pending;
    void *frame_pool; /* Apple: the autorelease pool drained at each frame start */
} KuiAppRec;

/* One step of the hashes below, a bijection of the hash and of the word. The rotation moves the top
 * bit into the middle before the next multiplication. Without it two values that change sign
 * together, whose words differ only in the top bit, cancel out and a frame looks unchanged. */
static inline uint64_t kui_hash_mix(uint64_t hash, uint64_t word) {
    return (((hash >> 29) | (hash << 35)) ^ word) * 0x9fb21c651e98df25ull;
}

/* Mixes any bytes into the hash. The last step holds the length of the tail, so two strings hashed
 * one after the other never read as another pair with the same joined text. */
static inline uint64_t kui_hash_bytes(uint64_t hash, const void *data, size_t size) {
    const unsigned char *at = data;
    for (; size >= 8; at += 8, size -= 8) {
        uint64_t word;
        memcpy(&word, at, 8);
        hash = kui_hash_mix(hash, word);
    }
    uint64_t tail = size + 1;
    if (size & 4) {
        uint32_t part;
        memcpy(&part, at, 4);
        tail = tail << 32 | part;
        at += 4;
    }
    if (size & 2) {
        uint16_t part;
        memcpy(&part, at, 2);
        tail = tail << 16 | part;
        at += 2;
    }
    if (size & 1) tail = tail << 8 | *at;
    return kui_hash_mix(hash, tail);
}

/* Mixes size bytes, a multiple of 8, into the hash. Inputs that differ in one place never share a
 * hash. Four lanes keep it near memory speed. */
static inline uint64_t kui_hash_words(uint64_t hash, const void *data, size_t size) {
    const unsigned char *at = data;
    uint64_t a = hash, b = hash ^ 0x9e3779b97f4a7c15ull, c = hash ^ 0xc2b2ae3d27d4eb4full, d = hash ^ 0x165667b19e3779f9ull;
    uint64_t word[4];
    for (; size >= 32; at += 32, size -= 32) {
        memcpy(word, at, 32);
        a = kui_hash_mix(a, word[0]);
        b = kui_hash_mix(b, word[1]);
        c = kui_hash_mix(c, word[2]);
        d = kui_hash_mix(d, word[3]);
    }
    for (; size >= 8; at += 8, size -= 8) {
        memcpy(word, at, 8);
        a = kui_hash_mix(a, word[0]);
    }
    hash = kui_hash_mix(kui_hash_mix(kui_hash_mix(a, b), c), d);
    return hash ^ (hash >> 32);
}

/* Layer k of a node's box shadow layers past the third. */
static inline KuiShadowLayer *kui_shadow_layer(const KuiAppRec *app, const KuiStyle *s, int k) {
    return &app->shadow_arena[s->shadow_first + k];
}

/* render.c: the theme's color mapping, for the colors the text layer paints itself. */
uint32_t kui_theme_color(uint32_t color);

/* text.c: the face slot a style's font_family index draws from. */
uint64_t layout_identity_of(const KuiAppRec *app, int index);

/* app.c: the state record of node index `index`, growing the table to hold it. Never NULL: if the
 * table cannot grow, a scratch record stands in. Growth moves the table, so a pointer it returns
 * is good until the next call with an index at or past node_state_capacity; kui_node grows the
 * table as the tree is built, so during layout and paint every live index is already covered. */
KuiNodeState *kui_node_state_grow(KuiAppRec *app, int index);
static inline KuiNodeState *kui_node_state(const KuiAppRec *app, int index) {
    if (index < app->node_state_capacity) return &app->node_state[index];
    return kui_node_state_grow((KuiAppRec *)app, index);
}
/* The node's box transition slots, allocated on first use; NULL when they cannot be. */
KuiBoxTransition *kui_node_box(KuiAppRec *app, int index);
/* Whether any of the node's box transitions is running. */
bool kui_node_box_active(const KuiAppRec *app, int index);
/* Drops the node's box transition state, as zeroing every slot did, and its entered mark. */
void kui_node_box_release(KuiAppRec *app, int index);
/* Bytes the window holds in its record and its grown per-node tables (not fonts, images or GPU
 * resources), for the memory tests. */
size_t kui_app_footprint(const KuiAppRec *app);
int kui_family_face(KuiAppRec *app, int family);
bool kui_hover_target(const KuiAppRec *app, int index);
/* Whether `visibility` hides the node this frame: hidden and not shown by its hover rule. */
bool kui_node_invisible(const KuiAppRec *app, int index);
bool kui_focus_target(KuiAppRec *app, int index);
bool kui_active_target(KuiAppRec *app, int index);
int kui_drag_cursor(KuiAppRec *app);
int kui_family_face_for(KuiAppRec *app, int family, int italic);

/* The system font the platform's text system picks for a codepoint the loaded faces lack
 * (CoreText on Apple, DirectWrite on Windows, fontconfig on Linux, the font matcher on Android). Writes its
 * file, its face index in that file and a name that tells it from other fonts, and returns true only when that
 * font maps the codepoint. For a codepoint in kui_emoji_codepoint it prefers a font with colours. */
/* Codepoints that are a colour picture unless the text asks for something else. */
bool kui_emoji_codepoint(uint32_t codepoint);
bool kui_platform_fallback_face(uint32_t codepoint, bool bold, char *path, size_t path_capacity,
                                int *face_index, char *postscript, size_t postscript_capacity);

/* The advances the platform's text system gives a font file's glyphs, in px, at a 26.6 size and
 * weight, for the face at face_index within the file. Only CoreText on Apple provides them;
 * elsewhere this returns false and the font's own advances stand. */
bool kui_platform_glyph_advances(const char *path, int face_index, int size64, int weight,
                                 const uint32_t *glyphs, int count, double *advances);

/* The box, in px relative to the pen on the baseline (y up), in which the platform's text system
 * draws a glyph's image at a 26.6 size. CoreText scales fixed-strike color glyphs (Apple Color
 * Emoji) on a curve: 1.25 em below 16 px, easing to 1 em at 24 px, sitting below the baseline.
 * Returns false where the platform does not provide it; the strike's own metrics then stand. */
/* Rasterizes a colour glyph with the platform text system at size64 (26.6 px) when
 * FreeType cannot decode it. On success *pixels is a malloc'd premultiplied BGRA
 * image the caller frees, with FreeType's bitmap_left/bitmap_top convention. */
uint64_t kui_caret_blink_wait_ns(KuiAppRec *app);
bool kui_caret_blink_due(KuiAppRec *app);
/* Rasterizes one glyph with the platform text system. The phase is the horizontal subpixel
 * offset in eighths of a device pixel, so a glyph lands where fractional pen positions put it. */
bool kui_platform_glyph_image(const char *path, int face_index, int size64, uint32_t glyph, int phase,
                              unsigned char **pixels, int *width, int *height, int *left, int *top);
/* text_color.c: a glyph that the font paints with coloured outlines, at `ppem` device pixels and moved `shift`
 * pixels to the right. `light` text gives a light ink where the font asks for the text's own colour. The answer
 * has the form of kui_platform_glyph_image. Returns false when the glyph has no colours. */
bool kui_color_glyph(void *font, uint32_t glyph, double ppem, double shift, bool light, unsigned char **pixels,
                     int *width, int *height, int *left, int *top);
/* A smaller copy of a colour picture from a font, each pixel the average of those it covers. */
bool kui_color_strike(const unsigned char *from, int pitch, int w, int h, double shrink, int from_left, int from_top,
                      unsigned char **pixels, int *width, int *height, int *left, int *top);
uint32_t kui_platform_accent_rgba(void);
uint32_t kui_accent_rgba(KuiAppRec *app);
bool kui_platform_glyph_box(const char *path, int face_index, int size64, uint32_t glyph,
                            double *x, double *y, double *width, double *height);

/* The file CoreText gives the platform's system UI font, the rounded design when rounded is set.
 * Writes its path and returns true when the platform names one. Elsewhere this returns false. */
enum { KUI_DESIGN_PLAIN, KUI_DESIGN_ROUNDED, KUI_DESIGN_SERIF };
bool kui_platform_system_font_path(int design, char *path, size_t path_capacity);

/* platform/sdl3.c */
bool kui_platform_open(KuiAppRec *app, const char *title, int width, int height, int flags);
void kui_platform_close(KuiAppRec *app);
/* Runs the system's file dialog and returns the path for SDL_free, or NULL. */
char *kui_platform_choose_file(KuiAppRec *app, const char *name, const char *extensions, bool save);
bool kui_platform_poll(KuiAppRec *app, double timeout_ms);
bool kui_shortcut_key(KuiAppRec *app, int key, int mods);
void kui_dispatch_key_handler(KuiAppRec *app, int key, int mods);
/* What assistive technology does to the node with this identity (0 for none): a press, or with a step of 1 or
 * -1 a move of its slider. msg serves where the node is gone. Any thread may post it. */
void kui_app_post_assistive(KuiApp handle, int msg, int step, uint64_t node);
void kui_text_line_breaks(const char *text, int length, char *breaks);
void kui_accessibility_update(KuiAppRec *app);
/* What assistive technology calls a node: its label, its text, or for a control without either the
 * first name inside it. A secure field never gives its contents. The string belongs to the tree. */
const char *kui_accessibility_name(const KuiAppRec *app, int index);
const char *kui_accessibility_value(const KuiAppRec *app, int index);
/* False for a node that it, or anything it sits in, hides from assistive technology. */
bool kui_accessibility_visible(const KuiAppRec *app, int index);
/* The tree changed but was not rebuilt this frame; a platform that builds it on demand rebuilds it
 * when a client next asks. */
/* A frame drew without an update. True when one is owed once the app comes to rest. */
bool kui_accessibility_mark_stale(KuiAppRec *app);
void kui_accessibility_shutdown(KuiAppRec *app);
/* Has the screen reader say a text now, or after what it is saying. AccessKit does so by itself for a live node. */
void kui_accessibility_say(KuiAppRec *app, const char *text, bool urgent);
#if defined(SDL_PLATFORM_WIN32) || defined(SDL_PLATFORM_LINUX)
#define KUI_ACCESSKIT 1
/* Joins a new window to the system's screen reader interface, before the window shows. */
void kui_accessibility_open(KuiAppRec *app);
/* Does what a screen reader asked for on its own thread. True when it moved the focus. */
bool kui_accessibility_due(KuiAppRec *app);
#endif
bool kui_platform_script(KuiAppRec *app);
void kui_platform_resolve(KuiAppRec *app, int action, bool prevent);
int kui_platform_modifiers(KuiAppRec *app);
bool kui_platform_map_event(KuiAppRec *app, const SDL_Event *event);
void kui_platform_sync_text_input(KuiAppRec *app);
/* Takes the place of a keyboard that slides in or out into the safe area. True while it moves. */
bool kui_platform_keyboard_moves(KuiAppRec *app);
void kui_platform_keyboard_step(KuiAppRec *app);
void kui_android_keyboard(SDL_Window *window, int type);
void kui_android_leave(void);
/* The platform text input type for an engine input kind; secure hides the characters. */
int kui_text_input_type(int kind, bool secure);
/* iOS: the keyboards that SDL has no kind for, on the field that SDL has just started. */
void kui_uikit_keyboard(SDL_Window *window, int kind);
/* The Android InputType for an engine input kind, or 0 for the platform default. */
int kui_text_input_android_type(int kind, bool secure);
/* True when the fast fragment program draws this quad exactly as the full one does. */
bool kui_quad_is_lite(const KuiQuad *quad);
void kui_platform_apply_chrome(KuiAppRec *app);
/* The color of the title bar or the system bars, and of the text on it. */
void kui_bar_colors(const KuiAppRec *app, uint32_t *bar, uint32_t *text);
/* Whether light text reads best on that bar. */
bool kui_bar_is_dark(const KuiAppRec *app);
#if defined(SDL_PLATFORM_IOS)
void kui_uikit_detach_chrome(KuiAppRec *app);
/* How far the keyboard on the screen reaches up from the bottom of the window, as it is drawn now, and whether it moves. */
double kui_uikit_keyboard_height(KuiAppRec *app);
bool kui_uikit_keyboard_moves(void);
bool kui_uikit_text_pulls(const KuiAppRec *app);
/* Keeps the system's text view in the field with the keyboard. `drawn` after a frame. False when SDL edits the field. */
bool kui_uikit_text_sync(KuiAppRec *app, bool drawn);
bool kui_uikit_text_take(KuiAppRec *app);
bool kui_uikit_text_menu(KuiAppRec *app);
bool kui_uikit_text_holds(const KuiAppRec *app, const KuiNodeRec *node);
bool kui_uikit_text_shows(const KuiAppRec *app, const KuiNodeRec *node);
/* Each presented frame asks iOS for the panel's full rate. Without the request a ProMotion
 * display shows Metal frames at 60 Hz however fast the app draws. */
void kui_uikit_frame_presented(KuiAppRec *app);
bool kui_uikit_drawable_ready(void);
/* Runs the main run loop for one turn, and waits for something to do for at most this long. */
void kui_uikit_pump(double wait_ms);
void kui_uikit_wake_loop(void);
/* When the frame that is being built reaches the screen, on CACurrentMediaTime's clock. Zero when unknown. */
double kui_uikit_frame_shown_time(void);
/* iOS simulator: lets SDL use its GPU. */
void kui_uikit_allow_simulator_gpu(void);
/* The first frame is in the window, so the launch colour over it fades away. */
void kui_uikit_uncover(void);
/* Waits for the next display-paced drawable; false when frames are not display-paced. */
bool kui_uikit_wait_vsync(KuiAppRec *app);
/* The time, on CACurrentMediaTime's clock, whose scroll offset the next frame shows; 0 if unknown. */
double kui_uikit_frame_sample_time(void);
#endif
void kui_platform_order_window_back(KuiAppRec *app);
void kui_native_platform_document_edited(KuiAppRec *app, bool edited); /* macOS */
void kui_platform_limit_drawables(KuiAppRec *app); /* macOS */
void kui_platform_place_presses(void); /* macOS */
void kui_platform_trim_drawables(KuiAppRec *app);  /* macOS */
#if defined(__ANDROID__)
/* Sends stdout and stderr to logcat (tag "kui"); Android otherwise discards them. */
void kui_android_forward_stdio(void);
#endif
void kui_platform_sync_cursor(KuiAppRec *app);
int kui_requested_cursor(KuiAppRec *app, const KuiNodeRec **custom);
#if defined(__APPLE__)
/* PNG bytes and pixel hotspot for AppKit's open/closed-hand cursor, so SDL can own the cursor. */
unsigned char *kui_platform_apple_cursor_image(int requested, size_t *length, int *hot_x, int *hot_y);
#endif
void kui_platform_tooltip(KuiAppRec *app, const char *text);
bool kui_platform_set_fullscreen(KuiAppRec *app, bool fullscreen);
bool kui_native_platform_available(KuiAppRec *app, int control);
int kui_native_platform_popup(KuiAppRec *app, const char *items, int x, int y);
int kui_native_platform_color(KuiAppRec *app, unsigned int initial);
/* An alert drawn by SDL with the system's look, for platforms without their own here. */
int kui_message_box(KuiAppRec *app, const char *title, const char *message, const char *buttons);
int kui_native_platform_alert(KuiAppRec *app, const char *title, const char *message,
                              const char *buttons);
int kui_native_platform_picker(KuiAppRec *app, const char *title, const char *items, int initial);
int kui_native_platform_toggle(KuiAppRec *app, const char *title, const char *message, int initial);
int kui_native_platform_list(KuiAppRec *app, const char *title, const char *items, int initial);
int kui_native_platform_tabs(KuiAppRec *app, const char *title, const char *items, int initial);
bool kui_native_platform_sheet(KuiAppRec *app, const char *title, const char *body);
bool kui_native_platform_glass(KuiAppRec *app, const char *title, const char *body);
bool kui_native_platform_glass_styled(KuiAppRec *app, const char *title, const char *body,
                                      int style, uint32_t tint, double corner_radius, bool interactive);
bool kui_native_platform_glass_cluster(KuiAppRec *app, const char *first, const char *second,
                                       int style, uint32_t tint, double corner_radius, double spacing);
bool kui_native_platform_window_material(KuiAppRec *app, int material);
/* The system's own controls run the way of the window. */
void kui_uikit_mirror(bool on);
bool kui_native_platform_tabbar_show(KuiAppRec *app, const char *items, int selected);
void kui_native_platform_tabbar_hide(KuiAppRec *app);
int kui_native_platform_tabbar_height(KuiAppRec *app);
bool kui_native_platform_button(KuiAppRec *app, const char *key, const char *symbol, const char *label,
                                int style, uint32_t tint, int msg);
#if defined(SDL_PLATFORM_MACOS) || defined(SDL_PLATFORM_IOS)
bool kui_native_platform_button_group(KuiAppRec *app, const char *key, const char *symbols,
                                      const char *labels, uint32_t tint, int first_msg, int step);
#endif
#if defined(SDL_PLATFORM_IOS)
void kui_app_post_press(KuiApp handle, int msg);
bool kui_uikit_menu(KuiAppRec *app, const char *key, const char *items);
bool kui_uikit_menu_open(KuiAppRec *app, const char *key);
bool kui_uikit_question(KuiAppRec *app, const char *key, const char *title, const char *about, bool field,
                        const char *value, const char *hint, const char *buttons);
const char *kui_uikit_question_text(KuiAppRec *app);
void kui_uikit_question_sync(KuiAppRec *app);
void kui_uikit_question_clear(KuiAppRec *app);
/* Where a node is on the screen now, with the slide of its page, and whether something covers it. */
bool kui_native_place(KuiAppRec *app, const char *key, double rect[4], bool *covered);
#endif
void kui_native_platform_sync_buttons(KuiAppRec *app);
/* Native scroll regions (scroll_macos.m, scroll_uikit.m, scroll_stub.c). prelayout runs before
 * layout and notes offsets the app set itself; sync runs after it and places the scroll views. */
bool kui_native_platform_scroll(KuiAppRec *app, const char *key, int flags);
bool kui_native_platform_scroll_offset(KuiAppRec *app, const char *key, double *y);
/* Whether the system scrolls this node with a finger. */
bool kui_native_platform_scroll_has(KuiAppRec *app, int index);
void kui_native_platform_scroll_prelayout(KuiAppRec *app);
void kui_platform_update_refresh_rate(KuiAppRec *app);
void kui_native_scroll_moved(KuiApp app);
void kui_native_platform_scroll_sync(KuiAppRec *app);
void kui_native_platform_scroll_clear(KuiAppRec *app);
void kui_native_platform_buttons_clear(KuiAppRec *app);
bool kui_native_platform_date_picker(KuiAppRec *app, const char *key, int mode, int date, int time, int msg);
int kui_native_platform_date_value(KuiAppRec *app, const char *key);
int kui_native_platform_time_value(KuiAppRec *app, const char *key);
void kui_native_platform_sync_date_pickers(KuiAppRec *app);
void kui_native_platform_date_pickers_clear(KuiAppRec *app);
bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, uint32_t tint, int msg);
void kui_native_platform_sync_switches(KuiAppRec *app);
void kui_native_platform_commit(KuiAppRec *app);
void kui_native_platform_present_with_transaction(KuiAppRec *app);
void kui_native_platform_switches_clear(KuiAppRec *app);
bool kui_native_platform_haptic(KuiAppRec *app, int style);
bool kui_platform_primary_mods(int mods);
int kui_resolve_primary_mods(int mods);
uint32_t kui_platform_selection_color(KuiAppRec *app);
/* Fills the details of the platform scroll event behind the SDL wheel event being handled
 * (sdl_x and sdl_y are its deltas, both zero for a phase-only wake). False when the platform
 * reports nothing beyond SDL's deltas. */
bool kui_platform_wheel_take(KuiAppRec *app, double sdl_x, double sdl_y, KuiWheel *out);
/* Whether the system asks apps for less motion. */
bool kui_platform_reduced_motion(void);
void kui_reduced_motion_refresh(KuiAppRec *app);
/* The space between a text field's edge and its text on the left or right (side 0 or 2). */
double kui_input_inset(const KuiNodeRec *node, int side);
double kui_lead_inset(const KuiAppRec *app);
double kui_trail_inset(const KuiAppRec *app);
void kui_mirror_place(KuiAppRec *app, int index);
void kui_mirror_link(const KuiAppRec *app, const KuiNodeRec *text, KuiNodeRec *link);
bool kui_mirror_reflects(const KuiNodeRec *node);
int kui_mirror_side(const KuiNodeRec *node, int side);
int kui_mirror_written_side(const KuiNodeRec *node, int side);
int kui_mirror_text_align(const KuiNodeRec *node);
double kui_mirror_layout_x(const KuiNodeRec *node);
void kui_mirror_draw(KuiAppRec *app, bool begin);
void kui_mirror_event(KuiAppRec *app);
double kui_mirror_to_app(const KuiAppRec *app, double x);
double kui_mirror_delta(const KuiAppRec *app, double dx);
double kui_mirror_to_window(const KuiAppRec *app, const KuiNodeRec *node, double x);
double kui_mirror_from_window(const KuiAppRec *app, const KuiNodeRec *node, double x, double width);
bool kui_mirror_arrows(const KuiAppRec *app);
void kui_platform_present(KuiAppRec *app);
void kui_platform_wake(KuiAppRec *app);

/* text.c */
bool kui_text_init(KuiAppRec *app);
bool kui_text_init_fonts(KuiAppRec *app);
bool kui_text_font_load(KuiAppRec *app, int slot, const char *path, int weight, bool italic);
void kui_text_shutdown(KuiAppRec *app);
void kui_text_measure(KuiAppRec *app, const char *text, double size, double *width, double *height);
/* The size of a line in a node's own font: the label of a button, or a field's hint. */
void kui_text_label_measure(KuiAppRec *app, const KuiNodeRec *node, const char *text, double *width, double *height);
int kui_text_emit(KuiAppRec *app, const char *text, double size, double x, double y, uint32_t color,
                  KuiQuad *out, int max_quads);
void kui_text_measure_width(KuiAppRec *app, const char *text, double size, double max_width,
                            double *width, double *height);
double kui_text_node_line_box(KuiAppRec *app, const KuiNodeRec *node);
bool kui_field_grows(const KuiNodeRec *node);
double kui_field_top(const KuiNodeRec *node, double line);
double kui_field_height(KuiAppRec *app, KuiNodeRec *node, double width);
/* One glyph with its pen at x on the base line y, from the atlas of the texts. */
void kui_text_glyph_draw(KuiAppRec *app, int family, unsigned int glyph_id, double size, double x, double y,
                         uint32_t color, const float clip[4]);
/* The same for a character, in the first font that has it. */
void kui_text_letter_draw(KuiAppRec *app, uint32_t codepoint, double size, double x, double y, uint32_t color,
                          const float clip[4]);
const char *kui_math_bundled_path(void);
/* The file in a slot of kui_font_load, or the bundled one for a slot below 0. */
void kui_math_font_path(int slot, const char *path);
/* A formula that kui/mathset.kes has set, for the font size 1. kui_math_draw says what the marks are. */
typedef struct { int count; double width, up, down; float *marks; } KuiFormula;
const KuiFormula *kui_math_known(const char *tex, int family, bool display);
void kui_math_draw(KuiAppRec *app, const KuiNodeRec *node, const float clip[4], uint32_t color, uint32_t wrong);
double kui_text_node_baseline(KuiAppRec *app, const KuiNodeRec *node);
/* Ascent, descent and x-height of the font, then left, top, right and bottom of the ink, from the base line. A curve
 * may reach a little further in here than its ink does. */
void kui_text_extent(KuiAppRec *app, const char *text, double size, int family, int weight, bool italic, double out[7]);
void kui_text_measure_node_width(KuiAppRec *app, const KuiNodeRec *node, double max_width,
                                 double *width, double *height);
int kui_text_emit_wrapped(KuiAppRec *app, const char *text, double size, double x, double y,
                          double max_width, uint32_t color, KuiQuad *out, int max_quads);
/* The outline of one line of text, for a drawing that paints letters as shapes. `points` is a list of
 * commands: the operation, the letter it belongs to counted from the left, then one point (move, line) or
 * three (curve), with y downwards from the baseline. The caller frees it. */
enum { KUI_OUTLINE_MOVE, KUI_OUTLINE_LINE, KUI_OUTLINE_CURVE };
typedef struct KuiTextOutline {
    float *points;
    int count, letters;
    float width, ascent, descent, x_height;
} KuiTextOutline;
KuiTextOutline kui_text_outline(KuiAppRec *app, const char *text, double size, const char *families, int weight,
                                bool italic, double letter_spacing);
/* The outline of one glyph of a loaded face, `per_point` units to each point of its size, and its advance as width. */
void kui_text_glyph_outline(KuiAppRec *app, int face_index, unsigned int glyph_id, int size64, double per_point,
                            KuiTextOutline *out);
bool kui_pdf_begin(KuiAppRec *app, const KuiAppRec *owner, const char *title);
void kui_pdf_free(KuiAppRec *app);
void kui_pdf_glyph(KuiAppRec *app, KuiQuad *quad, int face_index, unsigned int glyph_id, int size64, double pen_x,
                   double baseline, const char *text, int length);
double kui_text_measure_line(KuiAppRec *app, const char *text, double size, int family, int weight, bool italic);
bool kui_text_is_rtl(const char *text);
bool kui_text_flush(KuiAppRec *app, SDL_GPUCommandBuffer *command);
bool kui_text_frame_begin(KuiAppRec *app); /* true when the atlas changed and every glyph quad is stale */
double kui_text_caret_offset(KuiAppRec *app, const char *text, double size, int index);
int kui_text_index_at_offset(KuiAppRec *app, const char *text, double size, double x);
/* For tests: shape every candidate line by itself instead of cutting one shaped paragraph. */
extern bool kui_text_shape_each_line;
void kui_text_node_caret(KuiAppRec *app, const KuiNodeRec *node, int index,
                         double *x, double *y, double *height);
int kui_text_node_index(KuiAppRec *app, const KuiNodeRec *node, double x, double y);
int kui_text_node_ranges(KuiAppRec *app, const KuiNodeRec *node, int start, int end);
int kui_text_node_preedit_geometry(KuiAppRec *app, const KuiNodeRec *node,
                                   double *x, double *y, double *height);
/* Working memory for text: take, then release back to a mark. */
void *kui_scratch(KuiAppRec *app, size_t bytes);
KuiScratchMark kui_scratch_mark(const KuiAppRec *app);
void kui_scratch_release(KuiAppRec *app, KuiScratchMark mark);
void kui_scratch_free(KuiAppRec *app);
/* Makes a copy of `text` the current event's text. */
void kui_event_text_set(KuiAppRec *app, const char *text);
/* Lays out a field without its scroll offset. */
void kui_text_field_view(KuiAppRec *app, const KuiNodeRec *node, KuiFieldView *view);
/* Whether the text inside a DOM node reads `text`. */
bool kui_dom_text_equals(KuiDomNode *node, const char *text);
int kui_text_node_emit(KuiAppRec *app, const KuiNodeRec *node, uint32_t color,
                       KuiQuad *out, int capacity);

/* layout.c */
void kui_layout(KuiAppRec *app);
void kui_transform_point(KuiTransform transform, double *x, double *y);
bool kui_transform_inverse(KuiTransform transform, double *x, double *y);
double kui_transform_w(KuiTransform transform, double x, double y);
double kui_transform_scale_at(KuiTransform transform, double x, double y);
double kui_transform_stretch_at(KuiTransform transform, double x, double y);
bool kui_transform_recenter(KuiTransform *transform, const double rect[4], double origin[2]);
void kui_transform_rect(KuiTransform transform, double rect[4]);
/* The transform that applies `local` first and then `parent`. */
KuiTransform kui_transform_compose(KuiTransform parent, KuiTransform local);
void kui_layout_shutdown(KuiAppRec *app);

/* gpu/device.c */
bool kui_gpu_init(KuiAppRec *app);
SDL_Rect kui_gpu_scissor(const float clip[4], float width, float height, int pixel_width, int pixel_height);
void kui_gpu_shutdown(KuiAppRec *app);
/* The apps that one program can hold; handles run from 1 to this number. */
#define KUI_MAX_APPS 16
KuiAppRec *kui_internal_app(KuiApp handle);
/* The app's id and title, once kui_instance_claim named them. */
const char *kui_instance_id(void);
const char *kui_instance_title(void);
#if defined(_WIN32)
/* From now on a launch by a tap on a notification hands its link to this copy. */
void kui_instance_expect_taps(KuiApp app);
#endif
/* Queues KUI_EVENT_OPEN. Safe from any thread. */
void kui_app_post_open(KuiApp handle);
/* Queues KUI_EVENT_AGENT. Safe from any thread. */
void kui_app_post_agent(KuiApp handle);
/* Queues KUI_EVENT_ANSWER. Safe from any thread. */
void kui_app_post_answer(KuiApp handle);
/* Queues KUI_EVENT_COMMAND. Safe from any thread. */
void kui_app_post_command(KuiApp handle, int index);
/* desktop.c. The first hides the window of an app that goes on without one, or returns false. */
bool kui_window_close(KuiAppRec *app);
/* The window that polls for this one: its owner, or itself. The answers of a test wait there for all windows. */
KuiAppRec *kui_window_first(KuiAppRec *app);
/* The next window that belongs to `owner`, after `last`, or NULL. Start with NULL. */
KuiAppRec *kui_window_owned(const KuiAppRec *owner, const KuiAppRec *last);
bool kui_window_unseen(const KuiAppRec *app); /* hidden or minimized, so nothing paces its frames */
void kui_desktop_layout_changed(KuiAppRec *app);
/* system.c: an id for a question, and its answer from any thread. */
int kui_answer_open(void);
/* A message outside the window. No text is NULL, the key is not empty, and `at` is 0 for now. One that comes back
 * every `days` has its next time in `at`. */
typedef struct {
    const char *title, *body, *link, *key;
    double at;
    int days;
} KuiNotice;
/* The first time after `after` that is a whole number of `days` from `at` on the person's calendar, so the clock
 * shows the same time in summer and in winter. */
double kui_notice_next(double at, int days, double after);
/* Writes "DE 0 24", as kui_region_length describes. */
bool kui_system_region(char *text, size_t size);
bool kui_system_skip_backup(const char *path);
bool kui_system_notify(KuiAppRec *app, const KuiNotice *notice);
/* speech.c: how well a voice's tag fits the wanted one. 2 is the same, 1 the same language and 0 another. */
int kui_speech_match(const char *wanted, const char *voice);
bool kui_system_say(KuiAppRec *app, const char *text, const char *language, double rate);
void kui_system_hush(KuiAppRec *app);
bool kui_system_voice(KuiAppRec *app, const char *language);
bool kui_system_notify_cancel(KuiAppRec *app, const char *key);
/* Answers the question `id` with "yes", "no" or "open". */
bool kui_system_notify_allowed(KuiAppRec *app, int id, bool ask);
void kui_platform_status_bar(KuiAppRec *app, bool shown);
void kui_answer_push(KuiApp app, int id, int state, const char *text);
/* Answers with "latitude longitude metres". */
void kui_answer_place(KuiApp app, int id, double latitude, double longitude, double metres);
void kui_system_error(KuiAppRec *app, const char *why);
/* The system's side. Each returns false when it could not ask, and may say why. */
bool kui_system_share(KuiAppRec *app, const char *text, const char *files);
/* A whole PDF file, which the caller frees, and the size of its pages in 1/72 inch. */
typedef struct {
    const char *title;
    int pages;
    double width, height;
    const void *pdf;
    size_t size;
} KuiPrintJob;
bool kui_print_open(KuiAppRec *app, const KuiPrintJob *job);
bool kui_system_print(KuiAppRec *app, const KuiPrintJob *job);
bool kui_print(KuiAppRec *app, const KuiPrintJob *job);
bool kui_system_photos(KuiAppRec *app, int id, int limit);
bool kui_system_files(KuiAppRec *app, int id, const char *extensions, int limit);
bool kui_system_folder(KuiAppRec *app, int id);
bool kui_system_preview(KuiAppRec *app, const char *path);
bool kui_system_pdf_text(const char *from, const char *to);
int kui_system_pdf_page(const char *from, int page, const char *to, int longest);
double kui_system_text_scale(void);
/* KUI_NETWORK_... as it is now. The first call starts to listen, and a change posts an answer without a question. */
int kui_system_network(KuiApp app);
/* The answer to kui_save_file goes through kui_save_finish, which removes the file. */
bool kui_system_save(KuiAppRec *app, int id, const char *path);
void kui_save_finish(KuiApp app, int id, const char *path, int state, const char *text);
bool kui_system_locate(KuiAppRec *app, int id);
bool kui_system_unlock(KuiAppRec *app, int id, const char *reason);
/* clipboard.c: the pictures that SDL does not carry. `png` is NULL when the file was not a PNG. */
#if defined(_WIN32)
bool kui_system_copy_image(KuiAppRec *app, const unsigned char *pixels, int width, int height, const void *png, size_t size);
#else
bool kui_system_copy_image(KuiAppRec *app, const char *path);
bool kui_system_paste_image(KuiAppRec *app, const char *path);
bool kui_clipboard_save(const char *path, const void *data, size_t size);
#endif
/* A short name for an app's id, for a socket or a mutex. */
uint64_t kui_name_hash(const char *id);
/* Keeps the file of a watched app's messages small. */
void kui_crash_trim(void);
void kui_biometry_complete(KuiApp app, int state, const char *error);
/* Whether the answer belongs to kui_biometry_request, which takes it. */
bool kui_biometry_answered(KuiApp app, int id, int state, const char *text);
int kui_biometry_platform_kind(void);
bool kui_biometry_platform_available(void);
bool kui_biometry_platform_request(KuiApp app, const char *reason);
bool kui_native_menu_platform_add(KuiApp app, const char *menu, const char *item,
                                  int key, int mods, int msg);
void kui_native_menu_platform_clear(KuiApp app);
/* Gives the framework's own menu items the words of kui_app_words. */
void kui_native_menu_platform_words(void);
/* Writes the engine's word for an English one, with {app} filled in when `app` is given. */
void kui_say(char *out, size_t capacity, const char *english, const char *app);
#ifdef __ANDROID__
void kui_android_words(void);
#endif
/* macOS: takes SDL's dead Preferences item out of the application menu. */
void kui_native_menu_platform_prepare(void);
bool kui_gpu_begin(KuiAppRec *app, SDL_GPUCommandBuffer **out_command);
void kui_gpu_draw(KuiAppRec *app, SDL_GPUCommandBuffer *command, KuiQuad *quads, int count);
bool kui_gpu_readback(KuiAppRec *app, SDL_Surface **out_surface);
bool kui_gpu_picture(KuiAppRec *app, SDL_Surface **out_surface);
SDL_GPUTexture *kui_gpu_take_picture(KuiAppRec *app);
void kui_gpu_release_picture(KuiAppRec *app, SDL_GPUTexture **picture);
KuiPicture kui_picture_take(KuiAppRec *app);
void kui_picture_release(KuiAppRec *app, KuiPicture *picture);
static inline bool kui_picture_empty(const KuiPicture *picture) { return picture->gpu == NULL && picture->soft == NULL; }
/* How far the upper page stands to the right, and the one below it. Negative is to the left. */
typedef struct KuiSlidePlace {
    double upper, lower;
    double left; /* the share of the way that is left, from 1 to 0 */
    bool leaves; /* the upper page is a picture, and the lower one lives */
} KuiSlidePlace;
KuiSlidePlace kui_slide_place(const KuiAppRec *app);
/* How dark the page below is, and the shadow of the upper one, at the start. */
#define KUI_SLIDE_SHADE 0.1f
#define KUI_SLIDE_SHADOW 0.25f
#define KUI_SLIDE_BLUR 12.0f

/* render.c */
/* Mixes a block of memory into a hash. Each step is a bijection of its lane, so blocks that differ in
 * one word never share a result. Four independent lanes let the processor overlap the multiplies. */
static inline uint64_t kui_hash_block(uint64_t hash, const void *data, size_t size) {
    const uint64_t k = 0x9fb21c651e98df25ull;
    const unsigned char *at = data;
    uint64_t lane[4] = {hash, hash ^ 0x9e3779b97f4a7c15ull, hash ^ 0xc2b2ae3d27d4eb4full, hash ^ 0x165667b19e3779f9ull};
    size_t i = 0;
    for (; i + 32 <= size; i += 32) {
        uint64_t word[4];
        memcpy(word, at + i, 32);
        for (int l = 0; l < 4; l++) {
            uint64_t mixed = (lane[l] ^ word[l]) * k;
            lane[l] = mixed ^ (mixed >> 32);
        }
    }
    for (int l = 0; i < size; l++) {
        uint64_t word = 0;
        size_t left = size - i < 8 ? size - i : 8;
        memcpy(&word, at + i, left);
        uint64_t mixed = (lane[l] ^ word) * k;
        lane[l] = mixed ^ (mixed >> 32);
        i += left;
    }
    for (int l = 0; l < 4; l++) {
        hash = (hash ^ lane[l]) * k;
        hash ^= hash >> 32;
    }
    return hash;
}

void kui_render(KuiAppRec *app);
/* The housekeeping of a frame that was not drawn because the screen already shows it. */
void kui_gpu_keep_frame(KuiAppRec *app);
bool kui_software_target(KuiAppRec *app);
/* Draws quads into a straight-RGBA8 frame of width x height device pixels, as the GPU would. */
void kui_raster_quads(KuiAppRec *app, unsigned char *pixels, int width, int height, const KuiQuad *quads, int count);
int kui_render_collect(KuiAppRec *app);
void kui_apply_box_transitions(KuiAppRec *app);

/* image.c */
/* Whether the path asks for a symbol of the system, which stands at the size of its text. */
bool kui_image_is_symbol(const char *path);
bool kui_image_intrinsic_size(const char *path, double *width, double *height);
/* The key a node's image is cached under: its file path, or "inline-svg:<hash>". */
bool kui_node_image_key(const KuiNodeRec *node, char *out, size_t size);
/* The inline document with this hash, or NULL. */
KuiSvgDocument *kui_svg_document_find(KuiAppRec *app, uint64_t hash);
/* Registers a document, or returns the one already registered with the same content. */
KuiSvgDocument *kui_svg_document_register(KuiAppRec *app, uint64_t hash, const char *markup);
/* Background paints. Register parses the tile line; find returns NULL for an unknown hash.
 * kui_paint_pixels rasterizes one tile at the given pixel size. */
KuiPaint *kui_paint_register(KuiAppRec *app, uint64_t hash, const char *spec);
KuiPaint *kui_paint_find(KuiAppRec *app, uint64_t hash);
void kui_paint_vertical_glyphs(KuiPaint *paint, KuiQuad *glyphs, int count, double origin, double extent);
void kui_paint_glyphs(KuiPaint *paint, KuiQuad *glyphs, int count, double origin);
unsigned char *kui_paint_pixels(KuiPaint *paint, int width, int height);
void kui_paint_shutdown(KuiAppRec *app);
/* SVG filters. Register parses once per markup; get returns NULL for an unknown 1-based id. */
int kui_svg_filter_register(KuiAppRec *app, uint64_t hash, const char *markup);
KuiSvgFilter *kui_svg_filter_get(KuiAppRec *app, int id);
void kui_svg_filter_shutdown(KuiAppRec *app);
/* The pixels of a file, no longer side much below `side` where the file is larger. Any thread may call it. */
unsigned char *kui_image_decode(const char *asset, int side, int *width, int *height);
/* image_loader.c: decodes on a thread. False while the picture is on its way; the finished pixels, NULL for a
 * file that no decoder reads, belong to the caller. */
typedef struct KuiImageLoader KuiImageLoader;
bool kui_image_loader_ask(KuiAppRec *app, const char *path, const char *asset, int target_width, int target_height,
                          int side, unsigned char **pixels, int *width, int *height);
void kui_image_loader_drop(KuiAppRec *app, const char *path);
void kui_image_loader_stop(KuiAppRec *app);
/* exact: rasterise at the target size itself rather than on the coarse ladder a resizing image uses.
 * themed: SVG art and paints take the theme's colours. A photo ignores it.
 * loading: a large picture is on its way; the answer is the same one at another size, or NULL. */
SDL_GPUTexture *kui_image_get(KuiAppRec *app, const KuiNodeRec *owner, const char *path, int target_width,
                              int target_height, bool exact, bool themed, bool *loading, int *width, int *height);
void kui_image_intrinsic(KuiAppRec *app, const char *path, int *width, int *height);
void kui_image_invalidate(KuiAppRec *app, const char *path);
#define KUI_IMAGE_BUDGET ((size_t)8 * 1024 * 1024)
#define KUI_IMAGE_RECENT ((size_t)8 * 1024 * 1024)
void kui_image_trim(KuiAppRec *app, size_t budget);
/* The subpaths of SVG path data as floats the caller frees (see KUI_MAX_SHAPE_DATA). */
bool kui_shape_parse(const char *data, float **out, int *count);
KuiQuad *kui_next_quad(KuiAppRec *app, const float clip[4]);
/* Draws a node's shape in device space, so its quads carry no transform. */
void kui_shape_draw(KuiAppRec *app, const KuiNodeRec *node, const float clip[4], const float fill[4],
                    const float stroke[4]);
/* Whether an image path names a drawing: an SVG file or a symbol of the system. */
bool kui_image_vector(const char *path);
void kui_image_shutdown(KuiAppRec *app);

/* headless.c */
bool kui_live_open(KuiAppRec *app, int fd);
void kui_live_close(KuiAppRec *app);
bool kui_live_poll(KuiAppRec *app, double timeout_ms);
void kui_live_present(KuiAppRec *app);
void kui_live_wake(KuiAppRec *app);
bool kui_live_paced(const KuiAppRec *app);
int kui_write_snapshot(KuiAppRec *app, const char *path);
int kui_write_tree(KuiAppRec *app, const char *path);

/* app.c, used by the platform event pump. */
int kui_hit_test(KuiAppRec *app, double x, double y);
int kui_click_target(KuiAppRec *app, int index);
/* The system's permission to use the microphone. UNDECLARED fills `why`. */
#define KUI_MICROPHONE_ALLOWED 0
#define KUI_MICROPHONE_UNASKED 1
#define KUI_MICROPHONE_REFUSED 2
#define KUI_MICROPHONE_UNDECLARED 3
int kui_microphone_permission(char *why, size_t size);
void kui_microphone_ask(void);
void kui_record_answer(bool allowed);
/* Drops a recording that the app never finished, as the app goes away. */
void kui_record_abandon(KuiApp app);
bool kui_live_texture_soft(const KuiAppRec *app); /* the software renderer, which reads RGBA only */
void kui_live_texture_free(KuiAppRec *app, KuiLiveTexture *live);
/* The pixels to fill, or NULL. kui_live_texture_end shows them. */
unsigned char *kui_live_texture_begin(KuiAppRec *app, KuiLiveTexture *live, int width, int height, bool bgra);
bool kui_live_texture_end(KuiAppRec *app, KuiLiveTexture *live);
/* media/player.c */
void kui_player_abandon(KuiApp app);
void kui_player_forget_textures(KuiAppRec *app);
void kui_player_step(KuiAppRec *app);
bool kui_player_due(KuiAppRec *app);
double kui_player_wait_ms(KuiAppRec *app);
/* A phone app behind another one, which only a sound on the lock screen keeps awake. It draws nothing. */
void kui_player_watch_app(void);
bool kui_player_away(void);
bool kui_app_behind(void);
double kui_player_away_ms(double timeout_ms);
bool kui_player_image_size(const char *name, int *width, int *height);
SDL_GPUTexture *kui_player_image(KuiAppRec *app, const char *name, int target_width, int target_height,
                                 int *width, int *height);
/* qr.c: RGBA pixels of a QR code, for free(), or NULL for a text that is empty or too long */
#define KUI_QR_LONGEST 508 /* what a node's image name holds after "qr:" */
unsigned char *kui_qr_pixels(const char *text, int target_width, int target_height, int *width, int *height);
/* media/camera.c */
void kui_camera_abandon(KuiApp app);
void kui_camera_forget_textures(KuiAppRec *app);
void kui_camera_step(KuiAppRec *app);
bool kui_camera_due(KuiAppRec *app);
double kui_camera_wait_ms(KuiAppRec *app);
bool kui_camera_image_size(const char *name, int *width, int *height);
SDL_GPUTexture *kui_camera_image(KuiAppRec *app, const char *name, int target_width, int target_height,
                                 int *width, int *height);
/* Whether the package says why it uses the camera; Apple's systems end an app that does not. */
bool kui_camera_declared(char *why, size_t size);
bool kui_camera_is_main(const char *name);
void kui_camera_focus(const char *name, bool codes);
bool kui_codes_system(const unsigned char *grey, int width, int height, char *out, size_t size);
/* Three bytes a pixel. SDL_GetError says why it failed. */
bool kui_write_jpeg(const char *path, const unsigned char *rgb, int width, int height);
/* web/web.c */
int kui_node_index(KuiAppRec *app, const char *key); /* this frame's node with the key, or -1 */
void kui_web_abandon(KuiApp app);
void kui_web_forget_textures(KuiAppRec *app);
void kui_web_step(KuiAppRec *app);
void kui_web_place(KuiAppRec *app);
bool kui_web_due(KuiAppRec *app);
double kui_web_wait_ms(KuiAppRec *app);
bool kui_web_takes(KuiAppRec *app, const SDL_Event *event);
int kui_web_cursor(KuiAppRec *app);
bool kui_web_types(KuiAppRec *app);
bool kui_web_image_name(const char *name);
SDL_GPUTexture *kui_web_image(KuiAppRec *app, const char *name, int *width, int *height);
/* Set by kui_test_prepare: timers count the time of the frames. */
extern bool kui_simulated_time;
int kui_hover_test(KuiAppRec *app, double x, double y);
double kui_wheel_pixels(double ticks);
double kui_glide_at(const KuiGlide *glide, double now);
void kui_glide_to(KuiGlide *glide, double here, double goal, double now);
bool kui_glide_follow(KuiGlide *glide, double goal, double now);
void kui_glide_step(KuiGlide *glide, double now, double *value);

/* input/spring.c: the springs of SwiftUI, held as a curve whose first number is KUI_SPRING_MARK and whose second is the
 * bounce. Its time runs from 0 to 1 until it rests, which takes longer than the duration a designer gives. */
#define KUI_SPRING_MARK 2.0f
double kui_transition_ease(int easing, const float *bezier, int steps, int jump, double t);
double kui_spring_length(double bounce);
double kui_spring_at(double bounce, double t);
double kui_spring_carry(double bounce, double t);

/* input/finger.c */
void kui_fling_step(KuiFling *fling, double now, double *at);
double kui_fling_at(const KuiFling *fling, double now, double at);
void kui_fling_bound(const KuiAppRec *app, KuiFling *fling, double *at, double range);
bool kui_finger_down(KuiAppRec *app, double x, double y, double ms);
KuiFingerMove kui_finger_move(KuiAppRec *app, double x, double y, double ms);
bool kui_finger_up(KuiAppRec *app, double ms, bool canceled);
bool kui_finger_back(KuiAppRec *app, double ms, double *speed);
/* Whether a drag down from here pulls the element of kui_pull_ready. */
bool kui_finger_pulls(KuiAppRec *app, double x, double y);
void kui_slide_follow(KuiAppRec *app, double way);
void kui_slide_release(KuiAppRec *app, bool goes, double speed);
void kui_slide_step(KuiAppRec *app);
void kui_slide_forget(KuiAppRec *app);
void kui_finger_scroll(KuiAppRec *app);
bool kui_finger_coasts(KuiAppRec *app);
KuiScrollEntry *kui_scroll_find(KuiAppRec *app, uint64_t identity);
KuiScrollEntry *kui_scroll_entry(KuiAppRec *app, uint64_t identity, double x, double y);
void kui_scroll_ranges(const KuiAppRec *app, int index, double *range_x, double *range_y);
bool kui_text_selectable(const KuiAppRec *app, int index);
void kui_text_word_at(const char *text, int at, int *start, int *end);
void kui_text_selection_clear(KuiAppRec *app);
bool kui_text_selection_pointer_down(KuiAppRec *app, double x, double y, int clicks, int mods);
bool kui_text_selection_pointer_move(KuiAppRec *app, double x, double y);
void kui_text_selection_pointer_up(KuiAppRec *app, double x, double y);
void kui_text_selection_resolve(KuiAppRec *app);
bool kui_text_selection_range(const KuiAppRec *app, const KuiNodeRec *node, int *start, int *end);
bool kui_text_selection_key(KuiAppRec *app, int key, bool primary);
bool kui_clipboard_put(const KuiAppRec *app, const char *text);
char *kui_clipboard_take(const KuiAppRec *app);
bool kui_clipboard_holds_text(const KuiAppRec *app);
void kui_frame_missed(KuiAppRec *app);
void kui_frame_reached(KuiAppRec *app);
double kui_missed_wait_ms(const KuiAppRec *app);
extern bool kui_clipboard_apart; /* this process runs headless and leaves the system's clipboard alone */
void kui_edit_draw(KuiAppRec *app);
bool kui_edit_grab(KuiAppRec *app, double *x, double *y);
bool kui_edit_follow(KuiAppRec *app);
void kui_edit_leave(KuiAppRec *app, double x, double y);
void kui_edit_event(KuiAppRec *app, int kind, double x, double y);
/* The clock of touches in milliseconds. Under kui.testing it goes on with the frames. */
double kui_touch_clock(const KuiAppRec *app);
bool kui_platform_finger_waits(double ms);
int kui_script_load(KuiAppRec *app, const char *path);
bool kui_script_line(KuiAppRec *app, char *line);
KuiNode kui_node_handle(int index);

/* input/focus.c */
bool kui_focus_allowed(KuiAppRec *app, int index);
bool kui_focus_visible(const KuiAppRec *app, int index);
bool kui_focus_set_pointer(KuiAppRec *app, int index);
bool kui_pointer_allowed(KuiAppRec *app, int index);
/* The scale CSS applies to corner radii so adjacent ones fit inside the box. */
double kui_corner_scale(const double radius[4], double w, double h);
bool kui_focus_within_scope(KuiAppRec *app, int index);
bool kui_pointer_on(const KuiAppRec *app, int index);
uint64_t kui_node_identity(KuiAppRec *app, int index);
uint64_t kui_node_name(const KuiAppRec *app, int index);
int kui_node_find_name(KuiAppRec *app, uint64_t name);
/* Quiet scrollbars (app.c). The metrics are CSS-pixel rectangles {x, y, w, h} of the track and the thumb,
 * with the scroll range, the offset and the thumb's travel. False when the container draws no thumb. */
bool kui_scrollbar_metrics(KuiAppRec *app, int index, double track[4], double thumb[4], double *range,
                           double *offset, double *travel);
bool kui_scrollbar_shown(const KuiAppRec *app, int index);
bool kui_scrollbar_active(KuiAppRec *app, int index);
bool kui_scrollbar_press(KuiAppRec *app, double x, double y);
bool kui_scrollbar_drag(KuiAppRec *app, double y);
void kui_scrollbar_release(KuiAppRec *app);
int kui_node_find_identity(KuiAppRec *app, uint64_t id);
void kui_node_invalidate_identity(KuiAppRec *app, int index);
void kui_node_change_kind(KuiAppRec *app, int index, int kind);
bool kui_focus_set_rec(KuiAppRec *app, int index);
void kui_press_focus(KuiAppRec *app, int hit);
void kui_focus_window(KuiAppRec *app, bool active);
int kui_font_features(const char *words);
int kui_text_features(const KuiStyle *style);
const char *kui_stored_key(const char *key, char buffer[KUI_KEY_CAP]);
bool kui_focus_key_held(KuiAppRec *app, const char *key);
/* The click (a release on the pressed node) that a `<label for>` turns into focus on its field. */
void kui_click_focus(KuiAppRec *app, int hit);
int kui_label_target(KuiAppRec *app, int index);
int kui_focus_step(KuiAppRec *app, int direction);
int kui_click_message(KuiAppRec *app, int hit, double x, double y);
bool kui_is_link(const KuiNodeRec *node);
/* Gives a link its label and its place, or every link of the frame. */
void kui_link_place(KuiAppRec *app, int index);
void kui_links_place(KuiAppRec *app);
void kui_focus_reveal(KuiAppRec *app, int index);
int kui_focus_group_step(KuiAppRec *app, int direction);
bool kui_focus_scope_push_rec(KuiAppRec *app, int index);
bool kui_focus_scope_pop_rec(KuiAppRec *app);
void kui_focus_frame_begin(KuiAppRec *app);
void kui_focus_node_built(KuiAppRec *app, int index);
void kui_focus_frame_end(KuiAppRec *app);

/* PNG, JPEG, GIF, BMP and PPM files on every platform, and WebP on Linux (media/picture.c): the upright size, and
 * the pixels as malloc'd straight-alpha RGBA. `max_side` refuses a larger picture, 0 takes any size. */
bool kui_picture_size(const char *file, int *width, int *height);
unsigned char *kui_picture_load(const char *file, int *width, int *height);
unsigned char *kui_picture_decode(const void *data, size_t length, int max_side, int *width, int *height);
/* Turns malloc'd pixels the way that an Exif orientation from 1 to 8 asks for. Frees what it was given. */
unsigned char *kui_picture_turn(unsigned char *pixels, int orientation, int *width, int *height);
bool kui_picture_smaller(const char *from, const char *to, int longest);
/* Unpacks zlib data into `out`, for the tests that read a PDF file back. */
bool kui_unpack(const void *data, size_t length, void *out, size_t capacity, size_t *written);
/* The formats that the system knows besides, such as WebP and HEIC (media/decode_*). The scaled one may give
 * a picture whose longer side is about max_side; NULL when the platform always decodes all of it. */
bool kui_platform_image_size(const char *path, int *width, int *height);
unsigned char *kui_platform_decode_image(const char *path, int *width, int *height);
/* A symbol of Apple's systems, named "<points>:<weight>:<name>": its size in points, and its shape in white as
 * malloc'd straight-alpha RGBA. Other systems have none. */
bool kui_platform_symbol_size(const char *symbol, double *width, double *height);
unsigned char *kui_platform_symbol_pixels(const char *symbol, int width, int height);
/* The file that an asset's path stands for, and all its pixels as malloc'd straight-alpha RGBA. */
const char *kui_image_file(const char *path);
/* net/remote.c: pictures from the web. A node keeps the short key of its address. */
bool kui_web_address(const char *path);
bool kui_remote_key(KuiAppRec *app, const char *url, char *out, size_t size);
/* False when `path` is no such key. Otherwise the file to draw, or NULL with whether it is on its way. Asks for
 * the picture where it is missing or old, if it is `wanted`. */
bool kui_remote_file(KuiAppRec *app, const char *path, bool wanted, const char **file, bool *loading);
unsigned kui_remote_version(const char *path);
const char *kui_remote_ready(const char *url);
void kui_remote_take(KuiAppRec *app);
void kui_remote_start(KuiAppRec *app);
void kui_remote_shutdown(KuiAppRec *app);
unsigned char *kui_image_pixels(const char *file, int *width, int *height);
unsigned char *kui_platform_decode_image_scaled(const char *path, int max_side, int *width, int *height);

/* SDL's modifier bits as KUI_MOD_ bits. */
int kui_platform_mods(int mods);
bool kui_drags_window(KuiAppRec *app, double x, double y);
/* The window asks kui_drags_window about every press from now on. */
void kui_platform_window_drags(KuiAppRec *app);
#if defined(SDL_PLATFORM_MACOS)
/* A press on such a place: moves the window, or does what a double click on a title bar does. */
bool kui_native_platform_drag(KuiAppRec *app);
#endif
/* KUI_MOD_PRIMARY as the platform's command modifier: GUI on Apple platforms, CTRL elsewhere. */
int kui_resolve_mods(int mods);

/* The running program's file name without its folder or .exe, as UTF-8 (db.c). */
bool program_name(char *out, size_t size);
/* The folder that keeps what an app stores, ending in a separator, for SDL_free. `kestrel test` gives each
 * test an empty one in KESTREL_TEST_FOLDER, so a test never opens the files of the installed app (db.c). */
char *kui_app_folder(const char *name);
/* The folder of the running test, or NULL outside `kestrel test` (db.c). */
const char *kui_test_folder(void);
/* Whether this run keeps away from what a person has stored: a test, or KUI_HEADLESS other than 0 (db.c). */
bool kui_isolated(void);

/* Secure storage (secret.c). secret.c answers headless runs from memory and hands every other run to one
 * platform file. A platform read returns 1 with a value of length bytes and a zero after it, which the
 * caller wipes and frees; 0 when the name has no value; -1 when the store is unavailable or refuses. */
char *kui_secret_encode(const char *text);
void kui_secret_wipe(void *data, size_t length);
int kui_platform_secret_read(const char *app, const char *name, unsigned char **value, size_t *length);
#if defined(__APPLE__)
int kui_platform_earlier_secret(const char *service, const char *account, unsigned char **value, size_t *length);
int kui_platform_earlier_preference(const char *key, unsigned char **value, size_t *length);
#endif
bool kui_platform_secret_write(const char *app, const char *name, const unsigned char *value, size_t length);
bool kui_platform_secret_remove(const char *app, const char *name);

#endif
