#ifndef KUI_KUI_H
#define KUI_KUI_H

#define KUI_VERSION "1.6.0"

/*
 * The only public kestrel-ui engine header.
 *
 * The ABI is deliberately flat: scalars, opaque int64 handles, and UTF-8
 * strings. No structs by value, no callbacks, no pointer arithmetic. Kestrel
 * calls these functions from an unsafe block; the engine owns every resource.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int64_t KuiApp;
typedef int64_t KuiNode;
typedef int64_t KuiDb;

/* Node kinds. */
#define KUI_COLUMN 1
#define KUI_ROW 2
#define KUI_BOX 3
#define KUI_TEXT 4
#define KUI_BUTTON 5
#define KUI_IMAGE 6
#define KUI_SCROLL 7
#define KUI_INPUT 8
#define KUI_SPACER 9
#define KUI_VECTOR 10
#define KUI_TRIANGLE 11
#define KUI_PATH 12

/* Style properties. Mirrored by kui/theme/props.kes. */
#define KUI_PROP_WIDTH 1
#define KUI_PROP_HEIGHT 2
#define KUI_PROP_MIN_WIDTH 3
/* As a value of KUI_PROP_MIN_WIDTH: a button is never narrower than its text and padding. */
#define KUI_MIN_WIDTH_TEXT (-2.0)
#define KUI_PROP_MIN_HEIGHT 4
/* MIN_HEIGHT = -1 requests the content-based automatic minimum for a column
 * flex item. The default 0 retains unconstrained native flex behavior. */
#define KUI_PROP_MAX_WIDTH 5
#define KUI_PROP_MAX_HEIGHT 6
#define KUI_PROP_PADDING_LEFT 7
#define KUI_PROP_PADDING_TOP 8
#define KUI_PROP_PADDING_RIGHT 9
#define KUI_PROP_PADDING_BOTTOM 10
#define KUI_PROP_MARGIN_LEFT 11
#define KUI_PROP_MARGIN_TOP 12
#define KUI_PROP_MARGIN_RIGHT 13
#define KUI_PROP_MARGIN_BOTTOM 14
#define KUI_PROP_GAP 15
#define KUI_PROP_FLEX_GROW 16
#define KUI_PROP_FLEX_SHRINK 17
#define KUI_PROP_FLEX_BASIS 18
#define KUI_PROP_ALIGN_SELF 19
#define KUI_PROP_JUSTIFY_SELF 20
#define KUI_PROP_BORDER_LEFT 21
#define KUI_PROP_BORDER_TOP 22
#define KUI_PROP_BORDER_RIGHT 23
#define KUI_PROP_BORDER_BOTTOM 24
#define KUI_PROP_RADIUS_TL 25
#define KUI_PROP_RADIUS_TR 26
#define KUI_PROP_RADIUS_BL 27
#define KUI_PROP_RADIUS_BR 28
#define KUI_PROP_OPACITY 29
#define KUI_PROP_SCALE 30
#define KUI_PROP_ROTATE 31
#define KUI_PROP_Z_INDEX 32
#define KUI_PROP_FILL 40
#define KUI_PROP_TEXT_COLOR 41
#define KUI_PROP_BORDER_COLOR 42
#define KUI_PROP_SHADOW_COLOR 43
#define KUI_PROP_SHADOW_Y 44
#define KUI_PROP_SHADOW_BLUR 45
#define KUI_PROP_GRADIENT_A 46
#define KUI_PROP_GRADIENT_B 47
#define KUI_PROP_FONT_SIZE 50
#define KUI_PROP_FONT_WEIGHT 51
#define KUI_PROP_LINE_HEIGHT 52
#define KUI_PROP_LETTER_SPACING 53
#define KUI_PROP_GRADIENT_MODE 54
#define KUI_PROP_GRADIENT_ANGLE 55
#define KUI_PROP_IMAGE_FIT 56
#define KUI_PROP_FLEX_WRAP 57
#define KUI_PROP_POSITION 58
#define KUI_PROP_LEFT 59
#define KUI_PROP_TOP 60
#define KUI_PROP_RIGHT 61
#define KUI_PROP_BOTTOM 62
#define KUI_PROP_TEXT_ALIGN 70
#define KUI_PROP_ALIGN_ITEMS 63
#define KUI_PROP_JUSTIFY_CONTENT 64
#define KUI_PROP_ASPECT_RATIO 65
#define KUI_PROP_SCROLL_X 66
#define KUI_PROP_SCROLL_Y 67
#define KUI_PROP_WHITE_SPACE 71
#define KUI_PROP_HOVER_FILL 72
#define KUI_PROP_ACTIVE_FILL 73
#define KUI_PROP_CURSOR 74
#define KUI_PROP_CURSOR_IMAGE 156
#define KUI_PROP_OVERFLOW_WRAP 158
#define KUI_PROP_WORD_BREAK 159
/* A value of KUI_PROP_WORD_BREAK besides those of CSS (1 break-all, 2 keep-all): the text is as wide as its widest line,
 * and its last line has more than one word, as iOS sets text. */
#define KUI_WORD_BREAK_FIT 3
#define KUI_PROP_SHADOW2_COLOR 160
#define KUI_PROP_SHADOW2_X 161
#define KUI_PROP_SHADOW2_Y 162
#define KUI_PROP_SHADOW2_BLUR 163
#define KUI_PROP_SHADOW2_SPREAD 164
#define KUI_PROP_SHADOW_INSET 165
#define KUI_PROP_SHADOW2_INSET 166
#define KUI_PROP_TEXT_DECORATION 167
#define KUI_PROP_DECORATION_COLOR 168
#define KUI_PROP_DECORATION_THICKNESS 169
#define KUI_PROP_DECORATION_OFFSET 170
#define KUI_PROP_DECORATION_STYLE 171
#define KUI_PROP_WORD_SPACING 173
#define KUI_PROP_BORDER_STYLE 174
#define KUI_PROP_TEXT_INDENT 175
#define KUI_PROP_OUTLINE_WIDTH 176
#define KUI_PROP_OUTLINE_COLOR 177
#define KUI_PROP_OUTLINE_OFFSET 178
#define KUI_PROP_OUTLINE_STYLE 179
#define KUI_PROP_IMAGE_POSITION_X 180
#define KUI_PROP_IMAGE_POSITION_Y 181
#define KUI_PROP_ROW_GAP 182
#define KUI_PROP_COLUMN_GAP 183
#define KUI_PROP_BORDER_LEFT_STYLE 184
#define KUI_PROP_BORDER_TOP_STYLE 185
#define KUI_PROP_BORDER_RIGHT_STYLE 186
#define KUI_PROP_BORDER_BOTTOM_STYLE 187
#define KUI_PROP_ALIGN_CONTENT 188
#define KUI_PROP_BOX_SIZING 189
#define KUI_PROP_ITALIC 190
#define KUI_PROP_TRANSITION_BEZIER_X1 191
#define KUI_PROP_TRANSITION_BEZIER_Y1 192
#define KUI_PROP_TRANSITION_BEZIER_X2 193
#define KUI_PROP_TRANSITION_BEZIER_Y2 194
#define KUI_PROP_TRANSITION_STEPS 195
#define KUI_PROP_TRANSITION_STEPS_JUMP 196
#define KUI_PROP_TEXT_SHADOW_COLOR 197
#define KUI_PROP_TEXT_SHADOW_X 198
#define KUI_PROP_TEXT_SHADOW_Y 199
#define KUI_PROP_TEXT_SHADOW_BLUR 200
#define KUI_PROP_FLEX_DIRECTION 201
#define KUI_PROP_RADIUS_PERCENT_X 202
#define KUI_PROP_RADIUS_PERCENT_Y 203
#define KUI_PROP_GRADIENT_RADIAL_ELLIPSE 204
#define KUI_PROP_GRADIENT_RADIAL_SIZE 205
#define KUI_PROP_TEXT_OVERFLOW 206
/* The most lines that a text shows. The last one ends in an ellipsis when more follow. 0 shows all. */
#define KUI_PROP_LINE_LIMIT 644
/* CSS background tiling. IMAGE_REPEAT is 0 (no-repeat), 1 (repeat),
 * 2 (repeat-x), 3 (repeat-y), 4 (space), 5 (round), or one of 6-15 for the
 * mixed per-axis space/round combinations. Tile geometry is in CSS pixels;
 * the offset places the first tile's top-left corner relative to the node
 * box. For space the leftover is split into equal inter-tile gaps; for round
 * the tile is scaled so a whole number fills the box. */
#define KUI_PROP_IMAGE_REPEAT 207
#define KUI_PROP_IMAGE_TILE_WIDTH 208
#define KUI_PROP_IMAGE_TILE_HEIGHT 209
#define KUI_PROP_IMAGE_OFFSET_X 210
#define KUI_PROP_IMAGE_OFFSET_Y 211
#define KUI_PROP_HOVER_BORDER_COLOR 212
#define KUI_PROP_HOVER_TEXT_COLOR 213
#define KUI_PROP_ACTIVE_BORDER_COLOR 222
#define KUI_PROP_ACTIVE_TEXT_COLOR 223
#define KUI_PROP_HOVER_BORDER_LEFT_COLOR 224
#define KUI_PROP_HOVER_BORDER_TOP_COLOR 225
#define KUI_PROP_HOVER_BORDER_RIGHT_COLOR 226
#define KUI_PROP_HOVER_BORDER_BOTTOM_COLOR 227
#define KUI_PROP_ACTIVE_BORDER_LEFT_COLOR 228
#define KUI_PROP_ACTIVE_BORDER_TOP_COLOR 229
#define KUI_PROP_ACTIVE_BORDER_RIGHT_COLOR 230
#define KUI_PROP_ACTIVE_BORDER_BOTTOM_COLOR 231
#define KUI_PROP_SHADOW3_COLOR 232
#define KUI_PROP_SHADOW3_X 233
#define KUI_PROP_SHADOW3_Y 234
#define KUI_PROP_SHADOW3_BLUR 235
#define KUI_PROP_SHADOW3_SPREAD 236
#define KUI_PROP_SHADOW3_INSET 237
/* Box shadow layers past the third, as many as a node lists. The six ids from
 * KUI_PROP_SHADOW_LAYER_BASE + 6 * k address layer page + k, k from 0 to 15, where the page is the
 * last KUI_PROP_SHADOW_LAYER_PAGE value (0 until set): the colour through kui_node_color, then X, Y,
 * blur, spread and flags through kui_node_f32. The flags hold 1 for an inset layer, plus 2 * KUI_SHADOW_WHEN_* for a
 * layer that only a state paints, as `:hover { box-shadow }` adds one. The first listed layer is on top.
 * The block sits past every fixed property id, so raising the count never shadows a property. */
#define KUI_PROP_SHADOW_LAYER_BASE 400
#define KUI_SHADOW_WHEN_ALWAYS 0
#define KUI_SHADOW_WHEN_HOVER 1
#define KUI_SHADOW_WHEN_FOCUS 2
#define KUI_SHADOW_UNLESS_ACTIVE 3
#define KUI_PROP_HOVER_ROTATE 238
#define KUI_PROP_ACTIVE_ROTATE 239
#define KUI_PROP_HOVER_SCALE 240
#define KUI_PROP_ACTIVE_SCALE 241
#define KUI_PROP_HOVER_FLEX_BASIS 242
#define KUI_PROP_ACTIVE_FLEX_BASIS 243
/* CSS clip-path: inset(top right bottom left), in CSS pixels from the layout
 * border box. The four unambiguous values are set together; the style's
 * has_clip_inset flag records that the property was present (so inset(0) still
 * clips descendants). The inset clips the element's own fill, border and
 * shadow plus every descendant, without affecting layout. */
#define KUI_PROP_CLIP_INSET_TOP 214
#define KUI_PROP_CLIP_INSET_RIGHT 215
#define KUI_PROP_CLIP_INSET_BOTTOM 216
#define KUI_PROP_CLIP_INSET_LEFT 217
/* CSS clip-path: circle() that does not collapse exactly into the node's
 * scalar radius (non-square, off-centre, or a smaller radius).
 * CLIP_CIRCLE_X/Y are the centre from the border box's top-left and
 * CLIP_CIRCLE_RADIUS is the radius, all in CSS pixels. A negative radius clears
 * the circle. The renderer adds the circle as a square clip-chain record with
 * full corner radii, so fill, image, border and descendants stay inside the
 * exact circle rather than an ellipse. */
#define KUI_PROP_CLIP_CIRCLE_X 218
#define KUI_PROP_CLIP_CIRCLE_Y 219
#define KUI_PROP_CLIP_CIRCLE_RADIUS 220
/* Marks that a node's rounded `clip` is a clip-path circle mapped to the
 * scalar radius, so the renderer also clips absolutely positioned
 * descendants. Overflow-only clips leave this 0 and keep CSS overflow
 * semantics. */
#define KUI_PROP_CLIP_PATH_CLIP 221
#define KUI_PROP_TRANSLATE_X 75
#define KUI_PROP_TRANSLATE_Y 76
#define KUI_PROP_SHADOW_X 77
#define KUI_PROP_SHADOW_SPREAD 78
#define KUI_PROP_TRANSITION_MS 79
#define KUI_PROP_TRANSITION_DELAY_MS 80
#define KUI_PROP_TRANSITION_EASING 81
#define KUI_PROP_BORDER_LEFT_COLOR 82
#define KUI_PROP_BORDER_TOP_COLOR 83
#define KUI_PROP_BORDER_RIGHT_COLOR 84
#define KUI_PROP_BORDER_BOTTOM_COLOR 85
#define KUI_PROP_HOVER_OPACITY 86
#define KUI_PROP_ACTIVE_OPACITY 87
#define KUI_PROP_HOVER_RADIUS 88
#define KUI_PROP_ACTIVE_RADIUS 89
#define KUI_PROP_HOVER_WIDTH 90
#define KUI_PROP_ACTIVE_WIDTH 91
#define KUI_PROP_HOVER_HEIGHT 92
#define KUI_PROP_ACTIVE_HEIGHT 93
#define KUI_PROP_HOVER_PADDING 94
#define KUI_PROP_ACTIVE_PADDING 95
#define KUI_PROP_HOVER_MARGIN 96
#define KUI_PROP_ACTIVE_MARGIN 97
#define KUI_PROP_HOVER_TRANSLATE_X 98
#define KUI_PROP_ACTIVE_TRANSLATE_X 99
#define KUI_PROP_HOVER_TRANSLATE_Y 100
#define KUI_PROP_ACTIVE_TRANSLATE_Y 101
#define KUI_PROP_HOVER_PADDING_LEFT 102
#define KUI_PROP_HOVER_PADDING_TOP 103
#define KUI_PROP_HOVER_PADDING_RIGHT 104
#define KUI_PROP_HOVER_PADDING_BOTTOM 105
#define KUI_PROP_ACTIVE_PADDING_LEFT 106
#define KUI_PROP_ACTIVE_PADDING_TOP 107
#define KUI_PROP_ACTIVE_PADDING_RIGHT 108
#define KUI_PROP_ACTIVE_PADDING_BOTTOM 109
#define KUI_PROP_HOVER_MARGIN_LEFT 110
#define KUI_PROP_HOVER_MARGIN_TOP 111
#define KUI_PROP_HOVER_MARGIN_RIGHT 112
#define KUI_PROP_HOVER_MARGIN_BOTTOM 113
#define KUI_PROP_ACTIVE_MARGIN_LEFT 114
#define KUI_PROP_ACTIVE_MARGIN_TOP 115
#define KUI_PROP_ACTIVE_MARGIN_RIGHT 116
#define KUI_PROP_ACTIVE_MARGIN_BOTTOM 117
#define KUI_PROP_HOVER_MIN_WIDTH 118
#define KUI_PROP_ACTIVE_MIN_WIDTH 119
#define KUI_PROP_HOVER_MIN_HEIGHT 120
#define KUI_PROP_ACTIVE_MIN_HEIGHT 121
#define KUI_PROP_HOVER_MAX_WIDTH 122
#define KUI_PROP_ACTIVE_MAX_WIDTH 123
#define KUI_PROP_HOVER_MAX_HEIGHT 124
#define KUI_PROP_ACTIVE_MAX_HEIGHT 125
#define KUI_PROP_HOVER_SHADOW_COLOR 126
#define KUI_PROP_ACTIVE_SHADOW_COLOR 127
#define KUI_PROP_HOVER_SHADOW_X 128
#define KUI_PROP_ACTIVE_SHADOW_X 129
#define KUI_PROP_HOVER_SHADOW_Y 130
#define KUI_PROP_ACTIVE_SHADOW_Y 131
#define KUI_PROP_HOVER_SHADOW_BLUR 132
#define KUI_PROP_ACTIVE_SHADOW_BLUR 133
#define KUI_PROP_HOVER_SHADOW_SPREAD 134
#define KUI_PROP_ACTIVE_SHADOW_SPREAD 135
#define KUI_PROP_FONT_FAMILY 136
#define KUI_PROP_GRADIENT_C 137
#define KUI_PROP_GRADIENT_D 138
#define KUI_PROP_GRADIENT_C_POS 139
#define KUI_PROP_GRADIENT_D_POS 140
#define KUI_PROP_GRADIENT_CENTER_X 141
#define KUI_PROP_GRADIENT_CENTER_Y 142
/* Repeating gradient period. CSS px for linear and circular radial gradients, degrees for conic,
 * and a fraction of the ending shape for radial ellipse gradients (0.1 is 10%). 0 leaves the
 * gradient unrepeated. */
#define KUI_PROP_GRADIENT_REPEAT 246
/* Mask: a linear alpha ramp over the box's own paint (fill, border, outline and shadows). Children
 * paint unmasked. MODE 1 turns it on. ANGLE uses CSS degrees, as KUI_PROP_GRADIENT_ANGLE. START,
 * PEAK and END are fractions of the mask line: alpha 0 at START, 1 at PEAK, 0 at END, 0 outside. */
#define KUI_PROP_MASK_MODE 254
#define KUI_PROP_MASK_ANGLE 255
#define KUI_PROP_MASK_START 256
#define KUI_PROP_MASK_PEAK 257
#define KUI_PROP_MASK_END 258
/* Percentage dimensions use the containing block and preserve the existing point ABI. */
#define KUI_PROP_WIDTH_PERCENT 259
#define KUI_PROP_HEIGHT_PERCENT 260
#define KUI_PROP_MIN_WIDTH_PERCENT 261
#define KUI_PROP_MIN_HEIGHT_PERCENT 262
#define KUI_PROP_MAX_WIDTH_PERCENT 263
#define KUI_PROP_MAX_HEIGHT_PERCENT 264
#define KUI_PROP_WRAP_LEFT 265
#define KUI_PROP_WRAP_LEFT_BOTTOM 266
#define KUI_PROP_WRAP_RIGHT 267
#define KUI_PROP_WRAP_RIGHT_BOTTOM 268
/* backdrop-filter: BLUR is the blur radius in CSS px (0 for none). SATURATE is the saturate() factor,
 * where 1 leaves colour unchanged; it applies once it is set. */
#define KUI_PROP_BACKDROP_BLUR 269
#define KUI_PROP_BACKDROP_SATURATE 270
/* CSS matrix() and perspective(): a, b, c, d, e and f (the translation), then the perspective row
 * px and py. The matrix is applied about the transform origin. A node with a matrix sends no rotate,
 * scale or translate of its own, because the converter folds the whole transform list into one
 * matrix whenever the list has skew, a non-uniform scale, matrix() or a perspective. */
#define KUI_PROP_TRANSFORM_MATRIX_A 271
#define KUI_PROP_TRANSFORM_MATRIX_B 272
#define KUI_PROP_TRANSFORM_MATRIX_C 273
#define KUI_PROP_TRANSFORM_MATRIX_D 274
#define KUI_PROP_TRANSFORM_MATRIX_E 275
#define KUI_PROP_TRANSFORM_MATRIX_F 276
#define KUI_PROP_TRANSFORM_MATRIX_PX 277
#define KUI_PROP_TRANSFORM_MATRIX_PY 278
/* backdrop-filter colour matrix: a row-major 3x3 matrix (ids 309 to 317), then its offset (318 to
 * 320), applied to each blurred backdrop pixel as c' = M c + o. When any is set, they replace
 * backdropSaturate. */
#define KUI_PROP_BACKDROP_MATRIX_BASE 309
#define KUI_PROP_FOCUS_FILL 143
#define KUI_PROP_FOCUS_BORDER_COLOR 144
#define KUI_PROP_FOCUS_RADIUS 145
/* :focus-visible styles: shown for keyboard focus and text fields, not for pointer focus. */
#define KUI_PROP_FOCUS_VISIBLE_FILL 321
#define KUI_PROP_FOCUS_VISIBLE_BORDER_COLOR 322
#define KUI_PROP_FOCUS_VISIBLE_RADIUS 323
/* filter: blur() and drop-shadow(). The blur is a standard deviation in CSS px. The shadow's blur is a
 * CSS blur radius, whose standard deviation is half of it. The shadow colour is RGBA; a zero alpha
 * draws no shadow. A zero blur draws no blur. */
#define KUI_PROP_FILTER_BLUR 324
/* CSS pointer-events. 1 is `none`: the node and, as the property inherits, its descendants are
 * transparent to the pointer. -1 is an explicit `auto`, which takes the pointer back under an
 * ancestor's `none`. */
#define KUI_PROP_POINTER_EVENTS 384
/* CSS pairs `pointer-events: none` with a `:hover` rule that sets `auto`, so a panel can be reached
 * once the thing it belongs to is hovered. A node with this set takes the pointer only while its
 * hover scope is already hovered. */
#define KUI_PROP_HOVER_POINTER_EVENTS 503
/* CSS `.cards:hover > .card:not(:hover)`: the node reacts while its hover scope is hovered but the
 * pointer is over a *different* node. */
#define KUI_PROP_HOVER_ELSEWHERE 504
/* The values a node takes while the pointer is over a *different* node in its hover scope, which is
 * what `.cards:hover > .card:not(:hover) { filter: blur(10px); transform: scale(0.9) }` does. */
#define KUI_PROP_HOVER_ELSEWHERE_SCALE 505
#define KUI_PROP_HOVER_ELSEWHERE_BLUR 506
/* Focus-scoped offsets, for a label that lifts out of a field while the field has focus. */
#define KUI_PROP_FOCUS_TRANSLATE_Y 507
#define KUI_PROP_FOCUS_TRANSLATE_X 508
/* A focused node's own scale, for a label that shrinks as it moves onto the field's border. */
#define KUI_PROP_FOCUS_SCALE 509
/* CSS puts `:hover` at two levels on one element — `.main:hover .card` for the group and `.card:hover`
 * for the card itself — and the nearer rule wins. These are the values a node takes when the pointer is
 * on the node itself, overriding the ones its hover scope gives it. */
#define KUI_PROP_HOVER_SELF_FILL 510
#define KUI_PROP_HOVER_SELF_BORDER 511
#define KUI_PROP_FOCUS_TEXT_COLOR 512
#define KUI_PROP_HOVER_TEXT_DECORATION 513
#define KUI_PROP_TEXT_TRANSFORM 514 /* 1 uppercase, 2 lowercase, 3 capitalize */
#define KUI_PROP_ROTATE_Y 515
#define KUI_PROP_HOVER_ROTATE_Y 516
#define KUI_PROP_BACKFACE_HIDDEN 517
#define KUI_PROP_SKEW_X 518
#define KUI_PROP_HOVER_SKEW_X 519
/* Up to 24 alternating input/output pairs for CSS linear(). */
#define KUI_PROP_LINEAR_STOP_BASE 520
#define KUI_PROP_IMAGE_BRIGHTNESS 568
#define KUI_PROP_FOCUS_OR_FILLED 569
/* CSS box-shadow excludes the interior, even on translucent boxes. */
#define KUI_PROP_SHADOW_OUTSIDE 570
#define KUI_PROP_HOVER_FILTER_BLUR 571
/* Animated offset in periods of the SVG stroke dash pattern. */
#define KUI_PROP_SVG_DASH_PHASE 572
/* The z-index a node takes while its hover scope is hovered, as `.scope:hover .node { z-index }`. */
#define KUI_PROP_HOVER_Z_INDEX 573
/* Padding sides (left, top, right, bottom) while the node's focus scope holds focus. */
#define KUI_PROP_FOCUS_PADDING_LEFT 574
#define KUI_PROP_FOCUS_PADDING_TOP 575
#define KUI_PROP_FOCUS_PADDING_RIGHT 576
#define KUI_PROP_FOCUS_PADDING_BOTTOM 577
/* A vertical translate in per cent of the node's height while its focus scope holds focus. */
#define KUI_PROP_FOCUS_TRANSLATE_Y_PERCENT 578
/* CSS perspective in px: a descendant's rotateY is projected from this distance through the box's centre. */
#define KUI_PROP_PERSPECTIVE 579
/* CSS 3D transforms. A box's own rotateX (radians) and translateZ (px) compose with its rotate (Z) and
 * rotateY as rotateZ * rotateY * rotateX * translateZ about the transform origin. PRESERVE_3D (1 or
 * 0) is `transform-style: preserve-3d`: children share this box's 3D space and paint back to front. */
#define KUI_PROP_ROTATE_X 580
#define KUI_PROP_TRANSLATE_Z 581
#define KUI_PROP_PRESERVE_3D 582
/* An inline SVG's stroke dashes, overriding every stroked shape's: up to four stroke-dasharray
 * lengths at DASH_BASE + 0..3, how many of them, and stroke-dashoffset, all in the drawing's user
 * units. A count above zero turns the override on. Changes ease over the node's transition, as a
 * CSS `transition: all` on the svg does. */
#define KUI_PROP_SVG_DASH_BASE 583
#define KUI_PROP_SVG_DASH_COUNT 587
#define KUI_PROP_SVG_DASH_OFFSET 588
/* CSS filter: grayscale(amount), 0 to 1, on the box and everything it paints. Changes ease. */
#define KUI_PROP_FILTER_GRAYSCALE 589
#define KUI_PROP_HOVER_ROTATE_X 590
/* Horizontal displacement of the paint clipped to a text run, in CSS px. */
#define KUI_PROP_TEXT_PAINT_X 591
/* Outline-only glyph ink, in CSS px. */
#define KUI_PROP_TEXT_STROKE_WIDTH 592
#define KUI_PROP_FOCUS_OPACITY 593
/* Transitions run only while the hover scope is hovered, as CSS does when `transition` is declared
 * in the :hover rule alone: entering eases, leaving snaps back. */
#define KUI_PROP_TRANSITION_ON_HOVER 594
/* Paints the box in the system accent colour, as a form control does under accent-color: auto.
 * Bit 1 takes the fill, bit 2 the border. KUI_ACCENT=RRGGBB overrides the system for tests. */
#define KUI_PROP_ACCENT 595
/* A field's placeholder colour while it has focus, as CSS `input:focus::placeholder` sets it;
 * 0 leaves the resting colour. The resting colour is a separate property, so focus can hide the
 * hint without losing what it looks like afterwards. */
#define KUI_PROP_FOCUS_PLACEHOLDER_COLOR 596
/* A second text shadow, the next layer of a CSS `text-shadow: a, b` list: the first shadow paints
 * on top, this one behind it. Same fields as the first. */
#define KUI_PROP_TEXT_SHADOW2_COLOR 597
#define KUI_PROP_TEXT_SHADOW2_X 598
#define KUI_PROP_TEXT_SHADOW2_Y 599
#define KUI_PROP_TEXT_SHADOW2_BLUR 600
/* Eases a node's `filter: blur()` when an app changes it, as CSS transitions `filter`; the hover
 * and elsewhere blurs already ease, this opens the same path for a state the view drives. */
#define KUI_PROP_TRANSITION_FILTER 601
/* Interpolate a pixel width to a percentage of the current parent content width. */
#define KUI_PROP_HOVER_WIDTH_PERCENT 602
#define KUI_PROP_HOVER_TRANSITION_DELAY_MS 603
/* The fill colour's own transition duration, as a per-property CSS transition entry. */
#define KUI_PROP_TRANSITION_FILL_MS 604
/* `:hover` letter-spacing of a text node, stepped with its layout transition. */
#define KUI_PROP_HOVER_LETTER_SPACING 605
/* CSS `visibility: hidden`: the box and its subtree are neither painted nor hit, while their
 * transitions keep running. KUI_PROP_HOVER_VISIBLE turns it back to visible, at once, while the
 * hover scope is hovered, as `.scope:hover .node { visibility: visible }` with no visibility
 * transition does. */
#define KUI_PROP_VISIBILITY_HIDDEN 606
#define KUI_PROP_HOVER_VISIBLE 607
/* An SVG part whose CSS rule sets `transform`: the CSS property replaces the element's own
 * transform attribute, as it does in a browser, instead of composing with it. */
#define KUI_PROP_SVG_CSS_TRANSFORM 608
/* CSS background-position for a repeating background paint, in px, added to the paint's own
 * offset. Keyframes animate it, as a `background-position` animation does. */
#define KUI_PROP_PAINT_SHIFT_X 609
#define KUI_PROP_PAINT_SHIFT_Y 610
/* The drop-shadow filter's offset while the hover scope is hovered. It eases with
 * KUI_PROP_TRANSITION_FILTER over the node's transition. */
#define KUI_PROP_HOVER_FILTER_SHADOW_X 611
#define KUI_PROP_HOVER_FILTER_SHADOW_Y 612
/* A press-only transition, as `:active { transition-duration: ... }` over a zero base duration:
 * values ease over the node's duration while its active scope is pressed and snap otherwise. */
#define KUI_PROP_TRANSITION_ON_PRESS 613
/* The first box shadow layer the KUI_PROP_SHADOW_LAYER_BASE ids address, for a node with more than
 * sixteen extra layers: set it to 16 before writing layers 16 to 31, and so on. */
#define KUI_PROP_SHADOW_LAYER_PAGE 614
/* The outline colour while the active scope is pressed, as `:active { outline-color }` sets it. */
#define KUI_PROP_ACTIVE_OUTLINE_COLOR 615
#define KUI_PROP_HOVER_TRANSLATE_Z 616
#define KUI_PROP_ACTIVE_TRANSLATE_Z 617
#define KUI_PROP_ACTIVE_ROTATE_X 618
#define KUI_PROP_TRANSLATE_Z_FIRST 619
#define KUI_PROP_ROTATE_X_FIRST 620
#define KUI_PROP_FOCUS_BORDER_WIDTH 621
#define KUI_PROP_FOCUS_WIDTH 622
#define KUI_PROP_VERTICAL_LR 623 /* single-line vertical writing, mixed orientation */
#define KUI_PROP_HOVER_BRIGHTNESS 624
#define KUI_PROP_LOCAL_TRANSLATE_X 625 /* rotate() translateX() */
#define KUI_PROP_SCALED_TRANSLATION 626 /* scale() translate() */
#define KUI_PROP_FOCUS_VISIBLE_OUTLINE_COLOR 627
#define KUI_PROP_ANIMATION_REPLACES_TRANSFORM 629
#define KUI_PROP_ACTIVE_BRIGHTNESS 630 /* brightness() while pressed, negative unset */
/* CSS mix-blend-mode: 0 normal, 1 multiply, 2 screen, 3 overlay, 4 darken, 5 lighten,
 * 6 color-dodge, 7 color-burn, 8 hard-light, 9 soft-light, 10 difference, 11 exclusion,
 * 12 hue, 13 saturation, 14 color, 15 luminosity. A non-zero mode isolates its subtree. */
#define KUI_PROP_MIX_BLEND_MODE 631 /* CSS transform list, not independent tracks */
#define KUI_PROP_ACTIVE_CURSOR 632 /* CSS :active cursor override */
#define KUI_PROP_TABULAR_NUMS 633 /* OpenType tnum */
#define KUI_PROP_DRAG_CURSOR 634 /* Cursor held across the press subtree during pointer capture */
/* Cubic-bezier easing for the fill alone, as a CSS transition list gives background-color its own curve. */
#define KUI_PROP_TRANSITION_FILL_BEZIER_X1 635
#define KUI_PROP_TRANSITION_FILL_BEZIER_Y1 636
#define KUI_PROP_TRANSITION_FILL_BEZIER_X2 637
#define KUI_PROP_TRANSITION_FILL_BEZIER_Y2 638
#define KUI_PROP_FILE_PICKER 628 /* activation opens a single-file dialog, result via KUI_EVENT_DROP_FILES */
/* What an input takes, so the platform keyboard, autofill and screen reader know: an email
 * address opens an email keyboard with an @ key, a password offers password managers and hides
 * the text, a phone field opens a phone pad. The engine hands the kind to SDL's text input
 * properties, which platforms map to their native keyboards and autofill. KUI_INPUT_TEXT is the
 * default. */
#define KUI_INPUT_TEXT 0
#define KUI_INPUT_NAME 1
#define KUI_INPUT_EMAIL 2
#define KUI_INPUT_USERNAME 3
#define KUI_INPUT_PASSWORD 4
#define KUI_INPUT_NEW_PASSWORD 5
#define KUI_INPUT_NUMBER 6
#define KUI_INPUT_PIN 7
#define KUI_INPUT_PHONE 8
#define KUI_INPUT_URL 9
#define KUI_INPUT_SEARCH 10
#define KUI_INPUT_ONE_TIME_CODE 11
#define KUI_INPUT_CARD_NUMBER 12
#define KUI_INPUT_CARD_EXPIRY 13
#define KUI_INPUT_CARD_CVC 14
#define KUI_INPUT_DATE 15
#define KUI_INPUT_TIME 16
#define KUI_INPUT_DATETIME 17
#define KUI_PROP_INPUT_TYPE 389
/* Capitals that a phone keyboard starts with: 0 what fits the kind, 1 sentences, 2 words, 3 all characters. */
#define KUI_PROP_INPUT_CAPITALIZATION 390
/* 1 to allow autocorrect and the predictive bar, 0 to turn them off. */
#define KUI_PROP_INPUT_AUTOCORRECT 391
/* An Android android.text.InputType value that overrides the kind, for a keyboard SDL has no
 * kind for. Zero leaves the kind's own value. */
#define KUI_PROP_INPUT_ANDROID_TYPE 392
/* Focus-within scoped transform: a node can turn when another node holds focus, as a CSS
 * :focus-within rule does, with its own duration and easing. */
#define KUI_PROP_FOCUS_SCOPE 393
#define KUI_PROP_FOCUS_ROTATE 394
#define KUI_PROP_FOCUS_MS 395
#define KUI_PROP_FOCUS_EASING 396
/* Non-uniform scale, so a card can flatten horizontally for a rotateY flip. Negative values mirror,
 * which is how backface-visibility is expressed without a 3D pipeline. */
#define KUI_PROP_SCALE_X 497
#define KUI_PROP_SCALE_Y 498
#define KUI_PROP_HOVER_SCALE_X 499
#define KUI_PROP_HOVER_SCALE_Y 500
#define KUI_PROP_ACTIVE_SCALE_X 501
#define KUI_PROP_ACTIVE_SCALE_Y 502

/* A second drop-shadow for the filter, applied under the first, as a second drop-shadow() in the
 * CSS filter list is. */
#define KUI_PROP_FILTER_SHADOW2_X 385
#define KUI_PROP_FILTER_SHADOW2_Y 386
#define KUI_PROP_FILTER_SHADOW2_BLUR 387
#define KUI_PROP_FILTER_SHADOW2_COLOR 388
#define KUI_PROP_FILTER_SHADOW_X 325
#define KUI_PROP_FILTER_SHADOW_Y 326
#define KUI_PROP_FILTER_SHADOW_BLUR 327
#define KUI_PROP_FILTER_SHADOW_COLOR 328
/* A multiline text input can draw a line-number gutter on its left: the gutter's width in
 * points (a number), and its fill and number colours (colours). A width of 0 draws none. */
#define KUI_PROP_GUTTER_WIDTH 329
#define KUI_PROP_GUTTER_FILL 330
#define KUI_PROP_GUTTER_TEXT 331
/* A quiet scrollbar (a number, one of KUI_SCROLLBAR_*) and the colour of its thumb. A vertical scroll container
 * with KUI_SCROLLBAR_QUIET draws a thin thumb at its right edge while the pointer is over it or keyboard focus is
 * inside it. The thumb can be dragged, and a press on its track pages toward the press. KUI_SCROLLBAR_NONE draws none. */
#define KUI_PROP_SCROLLBAR 332
#define KUI_PROP_SCROLLBAR_COLOR 333
#define KUI_SCROLLBAR_NONE 0
#define KUI_SCROLLBAR_QUIET 1
/* Moves a scroll container to a vertical offset for this frame (a number). KUI_PROP_SCROLL_Y makes the app the
 * owner of the offset; this one leaves the wheel, the keyboard and the scrollbar in charge of it. Layout clamps it. */
#define KUI_PROP_SCROLL_TO_Y 639
/* Milliseconds that KUI_PROP_SCROLL_TO_Y takes to get there. Without it, or with reduced motion, it jumps. */
#define KUI_PROP_SCROLL_MS 642
/* The curve it takes meanwhile. Without one it keeps the speed of a wheel that turned before. */
#define KUI_PROP_SCROLL_BEZIER_X1 646
#define KUI_PROP_SCROLL_BEZIER_Y1 647
#define KUI_PROP_SCROLL_BEZIER_X2 648
#define KUI_PROP_SCROLL_BEZIER_Y2 649
/* Milliseconds that the children of a container take to their new places when others come, go or grow. A child that
 * comes fades in meanwhile. The children need keys, so that each is known again. */
#define KUI_PROP_SETTLE_MS 643
/* The lists inside belong to this node, as to a sheet. 1 keeps where each was scrolled to. 2 says that the node has just
 * opened anew, so its lists start over. */
#define KUI_PROP_SCROLL_HOME 645
/* What a right-to-left window does with a box: turns it around with the rest, leaves it and its parts as they
 * are written, or reflects it like a picture in a mirror, for an arrow. See kui_app_mirror. */
#define KUI_PROP_MIRROR 640
#define KUI_MIRROR_AUTO 0
#define KUI_MIRROR_NEVER 1
#define KUI_MIRROR_REFLECT 2
#define KUI_PROP_PLACEHOLDER_COLOR 146
#define KUI_PROP_TRANSITION_FILL 147
#define KUI_PROP_TRANSITION_OPACITY 148
#define KUI_PROP_TRANSITION_RADIUS 149
#define KUI_PROP_TRANSITION_LAYOUT 150
#define KUI_PROP_TRANSITION_SHADOW 151
#define KUI_PROP_TRANSITION_TRANSFORM 244
#define KUI_PROP_TRANSITION_BASIS 245
/* Percent insets are of the containing block; percent translates are of the box itself. */
#define KUI_PROP_LEFT_PERCENT 247
#define KUI_PROP_TOP_PERCENT 248
#define KUI_PROP_TRANSLATE_X_PERCENT 249
#define KUI_PROP_TRANSLATE_Y_PERCENT 250
/* display: block children collapse vertical margins; the strut is the block's font size and line-height. */
#define KUI_PROP_BLOCK_FLOW 251
#define KUI_PROP_STRUT_SIZE 252
#define KUI_PROP_STRUT_LINE_HEIGHT 253
/* Width kept free after the last line of wrapped text, so a trailing
 * overlay (a timestamp, a badge) can share that line or claim a new one. */
#define KUI_PROP_TEXT_END_RESERVE 334
/* CSS @starting-style: the values a node's transitions start from on the first frame it exists.
 * The offsets are relative to the node's resting translate. */
#define KUI_PROP_START_OPACITY 335
#define KUI_PROP_START_SCALE 336
#define KUI_PROP_START_DX 337
#define KUI_PROP_START_DY 338
#define KUI_PROP_TRANSFORM_ORIGIN_X 152
#define KUI_PROP_TRANSFORM_ORIGIN_Y 153
#define KUI_PROP_TRANSFORM_ORIGIN_X_PX 154
#define KUI_PROP_TRANSFORM_ORIGIN_Y_PX 155

#define KUI_CURSOR_AUTO 0
#define KUI_CURSOR_POINTER 1
#define KUI_CURSOR_TEXT 2
#define KUI_CURSOR_CROSSHAIR 3
#define KUI_CURSOR_MOVE 4
#define KUI_CURSOR_RESIZE_NS 5
#define KUI_CURSOR_RESIZE_EW 6
#define KUI_CURSOR_NOT_ALLOWED 7
#define KUI_CURSOR_GRAB 8
#define KUI_CURSOR_DEFAULT 9
#define KUI_CURSOR_OPEN_HAND 21

/* Zero preserves the existing native text behavior. CSS modes are explicit. */
#define KUI_WHITE_SPACE_NATIVE 0
#define KUI_WHITE_SPACE_NORMAL 1
#define KUI_WHITE_SPACE_NOWRAP 2
#define KUI_WHITE_SPACE_PRE 3
#define KUI_WHITE_SPACE_PRE_WRAP 4
#define KUI_WHITE_SPACE_PRE_LINE 5
#define KUI_WHITE_SPACE_BREAK_SPACES 6

#define KUI_TEXT_OVERFLOW_CLIP 0
#define KUI_TEXT_OVERFLOW_ELLIPSIS 1

/* Node flags. */
#define KUI_FLAG_DISABLED 1
#define KUI_FLAG_HIDDEN 2
#define KUI_FLAG_FOCUSED 3
#define KUI_FLAG_SELECTED 4
#define KUI_FLAG_CLIP 5
#define KUI_FLAG_MULTILINE 6
#define KUI_FLAG_PLACEHOLDER 7
#define KUI_FLAG_NO_FOCUS_RING 8
/* Pressing the node, away from what it holds that takes a press, moves the window, as a title bar does. */
#define KUI_FLAG_DRAGS_WINDOW 11
/* transition-behavior: allow-discrete. When the node is hidden it keeps drawing, without taking input,
 * until the transitions toward its hidden style finish, so it can animate out. */
#define KUI_FLAG_ALLOW_DISCRETE 9
/* user-select: text. The text inside the node can be selected with the pointer and copied. */
#define KUI_FLAG_SELECTABLE 10

/* App flags. */
#define KUI_APP_HEADLESS 1
#define KUI_APP_AGENT 16
#define KUI_APP_RESIZABLE 2
#define KUI_APP_VSYNC 4
#define KUI_APP_FULLSCREEN 8
#define KUI_APP_SHEET 32
#define KUI_PRESENT_VSYNC 0
#define KUI_PRESENT_IMMEDIATE 1
#define KUI_PRESENT_MAILBOX 2

/* Event kinds. */
#define KUI_EVENT_NONE 0
#define KUI_EVENT_POINTER_MOVE 1
#define KUI_EVENT_POINTER_DOWN 2
#define KUI_EVENT_POINTER_UP 3
#define KUI_EVENT_KEY_DOWN 4
#define KUI_EVENT_KEY_UP 5
#define KUI_EVENT_TEXT 6
#define KUI_EVENT_SCROLL 7
#define KUI_EVENT_RESIZE 8
#define KUI_EVENT_FOCUS 9
#define KUI_EVENT_BLUR 10
#define KUI_EVENT_IME_PREEDIT 11
#define KUI_EVENT_IME_COMMIT 12
#define KUI_EVENT_DROP_FILES 13
#define KUI_EVENT_CLOSE 14
/* Sent once a touch has been held for 500 ms. The release of that touch reports POINTER_UP with no
 * message, so a long press never also activates the node it started on. */
#define KUI_EVENT_LONG_PRESS 15
#define KUI_EVENT_SWIPE 16
#define KUI_EVENT_PAN 17
#define KUI_EVENT_PINCH 18
#define KUI_EVENT_PINCH_END 19
#define KUI_EVENT_WORKER 20
#define KUI_EVENT_SHORTCUT 21
/* A request for a context menu: a secondary click (Control-click on macOS). eventMsg is the
 * message of the nearest node under the pointer that has one. Touch platforms send LONG_PRESS. */
#define KUI_EVENT_CONTEXT_MENU 22
#define KUI_EVENT_POINTER_CANCEL 23
/* A repeating application timer. eventMsg is the message registered with timer_every,
 * eventTimer is its id and eventMissed counts elapsed periods coalesced into this delivery. */
#define KUI_EVENT_TIMER 24
/* The system asks the app to open a link or a file, or someone started the app again.
 * kui_opened_next returns what to open. */
#define KUI_EVENT_OPEN 25
/* Someone goes back: the Back key or gesture of Android, a swipe from the edge on iOS, the side button of a mouse. */
#define KUI_EVENT_BACK 26
/* The system answered a question of the app. kui_answer_next returns whose. */
#define KUI_EVENT_ANSWER 27
/* A shortcut of kui_hotkeys_set, or from 1000 on an item of kui_tray_set. eventMsg is its number. */
#define KUI_EVENT_COMMAND 28
/* An agent sent a request. kui_agent_next returns it. */
#define KUI_EVENT_AGENT 29
/* A finger pulls down the element of kui_pull_ready: `y` is how far and `dy` how fast, in points a millisecond. `x` is 1
 * once the finger has left. */
#define KUI_EVENT_PULL 30
/* The system changed the field with the keyboard. The event text is all of its text, the key is where the selection
 * starts and the preedit caret where it ends, in bytes. Only after kui_native_text. */
#define KUI_EVENT_TEXT_EDIT 31
#define KUI_MOD_SHIFT 1
#define KUI_MOD_CTRL 2
#define KUI_MOD_ALT 4
#define KUI_MOD_GUI 8
/* The platform's shortcut modifier: Command on macOS, Control elsewhere, as Electron's
 * CommandOrControl. kui_app_shortcut and kui_native_menu_add resolve it to KUI_MOD_GUI
 * or KUI_MOD_CTRL before they store it. */
#define KUI_MOD_PRIMARY 16

/* Lifecycle. */
KuiApp kui_app_create(const char *title, int width, int height, int flags);
/* A windowless event-driven process: no window, renderer, GPU or font atlas. */
KuiApp kui_app_create_agent(const char *name);
KuiApp kui_app_from_value(int64_t value);
KuiNode kui_node_from_value(int64_t value);
KuiDb kui_db_from_value(int64_t value);
int64_t kui_db_value(KuiDb db);
int64_t kui_node_value(KuiNode node);
KuiApp kui_app_create_with_font(const char *title, int width, int height, int flags, const char *font);
void kui_app_destroy(KuiApp app);
bool kui_app_running(KuiApp app);
void kui_app_stop(KuiApp app);
/* While guarded, closing the window sends KUI_EVENT_CLOSE and leaves the app running, so that it can
 * ask about unsaved work and then call kui_app_stop. macOS marks the close button. */
void kui_app_guard_close(KuiApp app, bool guarded);
/* Closes the app as its close button does: at once, or by asking a guarded app. */
void kui_app_request_close(KuiApp app);
/* Another window of an app that is open, for a desktop. It takes the owner's fonts, theme and languages, opens
 * beside it, and always sends KUI_EVENT_CLOSE instead of closing. kui_event_poll of the owner waits for the events of
 * all its windows, and kui_event_window says which of them the last one was for. 0 when it could not open. */
KuiApp kui_window_open(KuiApp owner, const char *key, const char *title, int width, int height, int flags);
/* The app's window with this key, from any of its windows, or 0. An empty key names the first window. */
KuiApp kui_window_named(KuiApp app, const char *key);
KuiApp kui_event_window(KuiApp owner);
void kui_window_title(KuiApp app, const char *title);
/* A scene on paper. A sheet is an app without a window or a renderer, so a frame in it is laid out only. It takes the
 * owner's fonts, and kui_app_destroy ends it. kui_sheet_page starts a page of a size in scene units, 96 to the inch.
 * kui_sheet_draw puts the part of the scene between top and bottom on that page, with its top left corner at x, y.
 * kui_sheet_cut says where a page that starts at `top` should end, so that no line, row or picture is cut through: at
 * most `height` lower, and at a node with the role KUI_PAGE_BREAK. kui_sheet_save writes the pages as a PDF file and
 * kui_sheet_print hands them to the printer; either ends the document. The dialog belongs to the window `app`, and
 * kui_native_error says why there is none. Windows opens the pages in the program that shows PDF files.
 * A sheet that a sheet opens has a scene of its own and draws on the pages of the first one. */
#define KUI_PAGE_BREAK "page-break"
KuiApp kui_sheet_open(KuiApp owner, const char *title, int width, int height);
bool kui_sheet_page(KuiApp sheet, double width, double height);
bool kui_sheet_draw(KuiApp sheet, double top, double bottom, double x, double y);
double kui_sheet_cut(KuiApp sheet, double top, double height);
int kui_sheet_pages(KuiApp sheet);
bool kui_sheet_save(KuiApp sheet, const char *path);
bool kui_sheet_print(KuiApp sheet, KuiApp app);
/* The place the next resizable window opens at, in screen points. A place that no display shows any
 * more is ignored; a size larger than the display is reduced. */
void kui_window_restore(int x, int y, int width, int height, bool maximized);
/* The window's place while it is neither maximized nor fullscreen: x, y, width and height as fields 0
 * to 3, and 1 for a maximized window as field 4. The width is 0 in a headless run. */
int kui_window_frame(KuiApp app, int field);
/* Shows the window in front of others, also after it was minimized. */
void kui_window_raise(KuiApp app);
/* Asks for a file with the system's dialog and waits for the answer. extensions is "txt;md", or empty
 * for any file; name is the suggested name for a file to save. Returns the length of the chosen path,
 * or -1 when there is none; kui_chosen_byte reads it. */
int kui_choose_file(KuiApp app, const char *name, const char *extensions, bool save);
int kui_chosen_byte(KuiApp app, int index);

/* Links and files to open. kui_open_argument keeps one word of the command line for later.
 * kui_instance_claim names the app. It returns false when the app is `single` and another copy runs, which
 * then opens the kept words; this copy should end. kui_instance_listen makes this window receive them, and kui_instance_release
 * lets a new copy start. */
void kui_open_push(KuiApp app, const char *what); /* 0: the app that listens, now or later */

/* What an app asks of the system. kui_native_error says why one returned false or 0.
 *
 * kui_share offers text, which may be a link, and files, one absolute path a line, to other apps in the
 * system's sheet. kui_shared_byte reads what a headless run shared. */
bool kui_share(KuiApp app, const char *text, const char *files);
int kui_shared_byte(KuiApp app, int index);
/* Opens the system's photo picker. The answer lists absolute paths, one a line; phones give copies in a
 * temporary folder. */
int kui_pick_photos(KuiApp app, int limit);
/* Opens the system's file picker, which answers as kui_pick_photos does. extensions is "csv;txt", or empty for any
 * file. A phone may offer other files too. */
int kui_pick_files(KuiApp app, const char *extensions, int limit);
/* Opens the system's picker for one folder. iOS gives a copy of it in a temporary folder. Android has none. */
int kui_pick_folder(KuiApp app);
/* Shows a file over the app on iOS, and in the system's own app on a computer. */
bool kui_preview(KuiApp app, const char *path);
/* Writes the words of a PDF to a text file, with a form feed after each page. macOS and iOS. */
bool kui_pdf_text(const char *from, const char *to);
/* Draws one page of a PDF, from 0 on, as a PNG whose longer side has `longest` pixels. Gives the number of pages, or 0
 * when the file is no PDF or has no such page. macOS and iOS. */
int kui_pdf_page(const char *from, int page, const char *to, int longest);
/* How much larger than usual the person wants text, 1 where the system does not say. */
double kui_text_scale(KuiApp app);
void kui_text_scale_set(KuiApp app, double scale);
/* The way to the network. The app hears of a change as an answer without a question. */
#define KUI_NETWORK_UNKNOWN 0
#define KUI_NETWORK_NONE 1
#define KUI_NETWORK_FREE 2
#define KUI_NETWORK_METERED 3
int kui_network(KuiApp app);
void kui_network_set(KuiApp app, int state);
/* Asks where a copy of the file goes, under the file's name, and puts it there. The answer is "yes", or closed when
 * the person chose no place. The file and its folder are the engine's from here on, and it removes them. */
int kui_save_file(KuiApp app, const char *path);
/* Asks once where the device is, and for permission first. The answer is "latitude longitude metres". */
int kui_locate(KuiApp app);
/* Asks the person to show that the device is theirs, with a fingerprint, their face or the device's own code.
 * The answer is "yes", or closed when they did not. It fails where the device has no such lock. */
int kui_unlock(KuiApp app, const char *reason);
/* What an app leaves on a desktop besides its window. kui_hotkeys_set asks for shortcuts that work in every
 * program, each a line "scancode mods name" with Command or Control implied; it replaces the last list. A
 * refusal can come later, after a KUI_EVENT_WORKER with message 0. */
void kui_hotkeys_set(KuiApp app, const char *list);
bool kui_hotkey_refused(int index);
/* An icon beside the clock whose menu lists `items`, one a line, between Open and Quit. An empty icon is the
 * app's own. Returns whether the desktop shows it. */
bool kui_tray_set(KuiApp app, bool shown, const char *icon, const char *items);
/* The items a headless run shows; -1 without an icon. */
int kui_tray_byte(int index);
/* Closing the window hides it, where the person can bring it back. */
void kui_keep_running(KuiApp app, bool keep);
bool kui_window_visible(KuiApp app);
/* The next window opens hidden, until kui_window_raise. */
void kui_window_start_hidden(void);
/* Whether the app opens when the person logs in. kui_native_error says why a change failed. */
bool kui_login_set(KuiApp app, bool on);
bool kui_login_get(KuiApp app);
/* The id of the next answer, which kui_pick_photos, kui_pick_files, kui_save_file, kui_locate or kui_unlock
 * returned, or 0 when none is left. The
 * other three describe that answer: its state, and its text byte by byte. */
int kui_answer_next(void);
int kui_answer_state(void);
int kui_answer_length(void);
int kui_answer_byte(int index);
#define KUI_ANSWER_GIVEN 0
#define KUI_ANSWER_CLOSED 1
#define KUI_ANSWER_FAILED 2
void kui_open_argument(const char *argument);
/* The next link or file, as its length in bytes for kui_opened_byte, or -1 when there is no more. */
int kui_opened_next(void);
int kui_opened_byte(int index);
bool kui_instance_claim(const char *id, const char *title, bool single);
void kui_instance_listen(KuiApp app);
void kui_instance_release(void);

/* AI agents that use the running app, over a socket that only its user can open. kui_agent_listen
 * opens it, and returns false when another copy of the app has it or on a phone. Each request is one
 * line: kui_agent_next returns the length of the oldest, or -1, and kui_agent_answer sends one line
 * back for it. Every request needs an answer. */
bool kui_agent_listen(KuiApp app, const char *id);
int kui_agent_next(void);
void kui_agent_answer(const char *line);
void kui_agent_close(void);
/* The other end, for a copy that an agent started. kui_agent_connect is false when the app does not
 * run, which kui_agent_start changes. kui_agent_ask sends a request and waits for the answer: its
 * length, or -1 when the app ended. */
bool kui_agent_connect(const char *id);
bool kui_agent_start(void);
int kui_agent_ask(const char *line);
/* A byte of the text that kui_agent_next or kui_agent_ask returned last. */
int kui_agent_byte(int index);

/* Crash reports. From kui_crash_watch until kui_crash_done, a crash or a Kestrel error that ends the
 * app leaves crash.txt in folder, which must end with a slash. app is its name and version. Standard
 * error goes to a file there meanwhile, unless a terminal shows it. */
bool kui_crash_watch(const char *folder, const char *app);
void kui_crash_done(void);
bool kui_app_headless(KuiApp app);
bool kui_app_is_agent(KuiApp app);
int kui_app_width(KuiApp app);
int kui_app_height(KuiApp app);
void *kui_app_native_window(KuiApp app);
double kui_app_scale(KuiApp app);

/* Frame building. */
void kui_frame_begin(KuiApp app);
KuiNode kui_node(KuiApp app, int kind, KuiNode parent, const char *key);
/* Finds a unique nonempty key in the current tree; ambiguous keys return 0. */
KuiNode kui_node_find(KuiApp app, const char *key);
/* Whether the frame holds as many nodes as a frame can, so kui_node returns 0. */
bool kui_nodes_full(KuiApp app);
/* Every node whose key is `key`, in tree order. A CSS rule applies to the whole class of elements
 * that match it, so a key can name that set where kui_node_find answers only a single node:
 * `count` gives the size and `index` (0..count-1) the node. A key no node carries counts zero. */
int kui_node_key_count(KuiApp app, const char *key);
KuiNode kui_node_key_at(KuiApp app, const char *key, int index);
/* Whether any node with this key is focused: the `:focus` question asked of a key's whole set. */
bool kui_node_key_focused(KuiApp app, const char *key);
KuiNode kui_node_parent(KuiApp app, KuiNode node);
bool kui_node_reparent(KuiApp app, KuiNode child, KuiNode new_parent);
void kui_node_f32(KuiApp app, KuiNode node, int prop, double value);
/* Reads back a numeric property a node was given, which is how a test checks that a property reached
 * the style at all. Ancestor-style properties such as focus scopes are not reported here. */
double kui_node_get_f32(KuiApp app, KuiNode node, int prop);
void kui_node_i32(KuiApp app, KuiNode node, int prop, int value);
void kui_node_color(KuiApp app, KuiNode node, int prop, uint32_t rgba);
void kui_node_text(KuiApp app, KuiNode node, const char *utf8);
/* Inline spans of a text node: byte offsets into its text, painted over the glyphs they cover.
 * Padding and border move the text that follows, as CSS inline padding does. A span's weight,
 * italic flag, decorations and baseline shift apply to its glyphs. A click on its glyphs posts its
 * message. Setting the text drops the spans, so set the spans after the text. */
#define KUI_TEXT_SPAN_CAP 64
#define KUI_SPAN_ITALIC 1u
#define KUI_SPAN_UNDERLINE 2u
#define KUI_SPAN_STRIKE 4u
typedef struct KuiTextSpan {
    int start;             /* byte offset of the first covered character */
    int end;               /* byte offset just past the last covered character */
    int family;            /* font family index; -1 keeps the node's family */
    double font_size;      /* px, may be fractional; 0 keeps the node's size */
    uint32_t color;        /* text color; 0 keeps the node's color */
    uint32_t background;   /* box fill; alpha 0 paints none */
    uint32_t border_color; /* box border, painted when border is above 0 */
    double radius;         /* box corner radius */
    double pad_x;          /* horizontal padding on each side: moves the text */
    double pad_y;          /* vertical padding on each side: paints only */
    double border;         /* border width on each side: moves the text and paints */
    int weight;            /* font weight 100 to 900; 0 keeps the node's weight */
    uint32_t flags;        /* KUI_SPAN_ITALIC, KUI_SPAN_UNDERLINE and KUI_SPAN_STRIKE */
    double shift;          /* px the glyphs rise above the baseline; negative sinks them */
    int message;           /* posted by a click on the span's glyphs; 0 posts none */
    uint32_t hover_color;  /* text color while the pointer is over the span's glyphs; 0 keeps the color */
    uint32_t active_color; /* text color while the span is pressed, over hover; 0 keeps the color */
    double margin_left;    /* px of space before the span's box: moves the text and paints nothing */
    double margin_right;   /* px of space after the span's box: moves the text and paints nothing */
} KuiTextSpan;
/* Appends a span to the node's text. Spans beyond KUI_TEXT_SPAN_CAP are dropped. */
void kui_node_text_span(KuiApp app, KuiNode node, const KuiTextSpan *span);
void kui_node_image(KuiApp app, KuiNode node, const char *path, int fit);
/* Paints a CSS gradient stack over the node's border box, under its border and children. The
 * spec is the text format documented in engine/src/paint.c: a tile line, then one line per
 * gradient layer with any number of stops. Returns 0 stops or a bad spec by painting nothing. */
void kui_node_paint(KuiApp app, KuiNode node, const char *spec);
/* Attach an SVG filter element (or an SVG document carrying one) to the node. */
void kui_node_svg_filter(KuiApp app, KuiNode node, const char *markup);
/* Draws an SVG document held in memory. The engine parses and caches it by content, so the markup
 * has no size limit and an icon reused by many nodes is parsed once. `fit` is KUI_PROP_IMAGE_FIT. */
void kui_node_svg(KuiApp app, KuiNode node, const char *markup, int fit);
/* The same, with `currentColor` replaced by colour. The substitution is cached per document and
 * colour, so a view that rebuilds its tree every frame does not rewrite multi-kilobyte markup — that
 * cost 284 ms a frame on ten 3.8 KB icons before it was cached. */
void kui_node_svg_color(KuiApp app, KuiNode node, const char *markup, unsigned int color, int fit);
void kui_node_vector(KuiApp app, KuiNode node, double x0, double y0, double x1, double y1, double radius);
/* Local strokes share one retained node and a bounded per-frame arena. */
bool kui_node_path_line(KuiApp app, KuiNode node, double x0, double y0, double x1, double y1, double radius);
/* Fills and strokes SVG path data in a KUI_PATH node, in the node's own points. The fill is
 * KUI_PROP_FILL and the stroke KUI_PROP_BORDER_COLOR; ends and corners are round. The points can change
 * every frame, since no texture is made. False means the data holds no path, or the frame's shapes are
 * full. */
bool kui_node_shape(KuiApp app, KuiNode node, const char *data, double stroke_width);
/* A formula for a KUI_PATH node, once kui_math_keep has it. It sets the size of the node. */
bool kui_node_formula(KuiApp app, KuiNode node, const char *tex, double size, int family, bool display);
void kui_math_keep(const char *tex, int family, bool display, const char *marks, double width, double up, double down);
/* What a font for mathematics says, in parts of the font size. `family` is 100 + slot, or any other for the bundled
 * font. engine/src/math.c says what the numbers of each part mean. */
int kui_math_family(int family);
double kui_math_constant(int family, int which);
double kui_math_shaped(int family, const char *text, int level, int index, int part);
double kui_math_glyph(int family, int glyph, int part);
double kui_math_variant(int family, int glyph, bool across, int index, int part);
double kui_math_part(int family, int glyph, bool across, int index, int part);
double kui_math_overlap(int family, bool across);
double kui_math_kern(int family, int glyph, int corner, double height);
void kui_node_triangle(KuiApp app, KuiNode node, double x0, double y0, double x1, double y1, double x2, double y2);
void kui_node_msg(KuiApp app, KuiNode node, int msg_id);
void kui_node_role(KuiApp app, KuiNode node, const char *role);
/* OpenType features for the text of the node, as in CSS: "calt" 0, "ss01". */
void kui_node_font_features(KuiApp app, KuiNode node, const char *features);
const char *kui_node_key_text(KuiApp app, KuiNode node);
bool kui_node_key_is(KuiApp app, KuiNode node, const char *key);
KuiNode kui_node_at(KuiApp app, double x, double y);
/* The topmost painted node under (x, y), as a browser's elementFromPoint: a plain box counts, where
 * kui_node_at climbs to the nearest interactive ancestor. */
KuiNode kui_node_under(KuiApp app, double x, double y);
/* True when (x, y) lies inside the node's own box, including parts no child covers. kui_node_at returns
 * the nearest interactive node instead, which can be an ancestor of the node being asked about. */
bool kui_node_contains(KuiApp app, KuiNode node, double x, double y);
/* Whether a box transition still moves the node. A caller that keeps native controls on screen until a slide
 * ends asks this each frame; the answer is the state after the last transition pass. */
bool kui_node_transitioning(KuiApp app, KuiNode node);
void kui_node_label(KuiApp app, KuiNode node, const char *label);
/* What a screen reader says for the control's current value: "40%" on a slider. The name stays the label. */
void kui_node_value_text(KuiApp app, KuiNode node, const char *value);
void kui_node_hint(KuiApp app, KuiNode node, const char *hint);
void kui_node_class(KuiApp app, KuiNode node, int class_id);
void kui_node_flag(KuiApp app, KuiNode node, int flag, bool on);
double kui_node_x(KuiApp app, KuiNode node);
double kui_node_y(KuiApp app, KuiNode node);
/* Viewport Y after ancestor scrolling and before transforms; unlike kui_node_y this is not unscrolled. */
double kui_node_viewport_y(KuiApp app, KuiNode node);
double kui_node_w(KuiApp app, KuiNode node);
double kui_node_h(KuiApp app, KuiNode node);
double kui_node_max_scroll_x(KuiApp app, KuiNode node);
double kui_node_max_scroll_y(KuiApp app, KuiNode node);
/* The vertical offset a scroll container has in the next frame. It counts the input handled since the last frame
 * and the next step of a wheel notch, so an app can build the rows that frame shows. */
double kui_node_scroll_y(KuiApp app, KuiNode node);
/* How far a finger pulls a scroll node down past its top, as it shows, in points. Only iOS lets it. */
double kui_node_scroll_pull(KuiApp app, KuiNode node);
/* Whether a text field takes several lines, as KUI_FLAG_MULTILINE set it. */
bool kui_node_multiline(KuiApp app, KuiNode node);
/* Scrolls the containers above a node so that the node's bottom edge meets their visible bottom,
 * as a browser's scrollIntoView(false) does. The next layout clamps the offset to the range. */
void kui_scroll_into_view(KuiApp app, KuiNode node);
/* Scrolls the containers around the node with this key while something is dragged at a point near their edges,
 * faster the nearer it is. Call it once a frame. True while there is more to show on that side. */
bool kui_drag_scroll(KuiApp app, const char *key, double x, double y, double elapsed_ms);
/* Scrolls the containers around the node with this key as little as shows it, as Tab does for the focus. */
void kui_node_reveal(KuiApp app, const char *key);
void kui_frame_end(KuiApp app);

/* Events. Poll returns false when the timeout expires with no event. A negative
 * timeout waits for the next event with no deadline; pass it only when no timer
 * is pending. */
bool kui_event_poll(KuiApp app, double timeout_ms);
/* Receive composition and committed text outside ordinary fields. Caret in window points. */
void kui_custom_text_input(KuiApp app, bool enabled, double x, double y, double height);
/* Opt in before polling. Resolve the current event once after capture and bubbling. */
void kui_event_routing(KuiApp app, bool enabled);
void kui_event_resolve(KuiApp app, bool prevent);
int kui_event_kind(KuiApp app);
int kui_event_modifiers(KuiApp app);
int kui_key_length(KuiApp app, KuiNode node);
int kui_key_byte(KuiApp app, KuiNode node, int index);
double kui_profile_allocations(KuiApp app);
double kui_profile_clock(void);
bool kui_event_is(KuiApp app, int kind);
bool kui_event_msg_is(KuiApp app, int msg_id);
/* True when this event activated kui_event_node, even with no message ID. */
bool kui_event_activated(KuiApp app);
KuiNode kui_event_node(KuiApp app);
/* Focus before the current press applied its default action. */
KuiNode kui_event_press_focus(KuiApp app);
int kui_event_msg(KuiApp app);
double kui_event_x(KuiApp app);
double kui_event_y(KuiApp app);
double kui_event_dx(KuiApp app);
/* A scroll event in pixels the content moves (positive: right and down, toward the start).
 * Precise is true for trackpads and other pixel devices, false for wheel notches, which a
 * scroller animates. Phase and momentum: 0 none, 1 began, 2 changed, 3 ended, 4 may begin. */
/* The pointer location remains available when event x/y carry wheel deltas. */
double kui_pointer_x(KuiApp app);
double kui_pointer_y(KuiApp app);
double kui_event_scroll_px(KuiApp app);
double kui_event_scroll_py(KuiApp app);
bool kui_event_scroll_precise(KuiApp app);
int kui_event_scroll_phase(KuiApp app);
int kui_event_scroll_momentum(KuiApp app);
double kui_event_dy(KuiApp app);
double kui_event_scale(KuiApp app);
void *kui_event_data(KuiApp app);
void kui_app_post(KuiApp app, int msg, void *data);
/* Repeating coalescing timer on the app event loop. interval_ms must be finite and positive.
 * Returns a nonzero id, or zero for invalid input or a full 32-slot table. */
int kui_app_timer_every(KuiApp app, double interval_ms, int msg);
void kui_app_timer_cancel(KuiApp app, int timer_id);
/* Blocks until an event, due timer or posted work is available. */
bool kui_app_wait_event(KuiApp app);
/* Posts `msg` as an adjustment of a slider: +1 to increment, -1 to decrement (assistive
 * technology's increment and decrement actions). kui_event_step reads it back; it is 0 for
 * every other event. */
void kui_app_post_step(KuiApp app, int msg, int step);
int kui_event_step(KuiApp app);
int kui_event_timer(KuiApp app);
int kui_event_missed(KuiApp app);
void kui_app_shortcut(KuiApp app, int key, int mods, int msg);
bool kui_app_key(KuiApp app, int key, int mods);
typedef void (*KuiKeyHandler)(KuiApp app, int key, int mods);
void kui_app_set_key_handler(KuiApp app, KuiKeyHandler handler);
bool kui_open_url(KuiApp app, const char *url);
/* Seconds east of UTC for the local zone right now, daylight time included. */
int kui_local_utc_offset(void);
/* Reads a file into the app as text, replacing any text read before: an app uses it for its own
 * data files (a manifest, a playlist, a notes file) as it uses paths for images. The framework
 * reads the text back with kui_text_file_length and kui_text_file_byte, so no C string crosses
 * to Kestrel. */
#define KUI_TEXT_FILE_MAX (16u * 1024u * 1024u)
bool kui_text_file_load(KuiApp app, const char *path);
/* Writes a UTF-8 text file for an attachment copy or exported data. The app supplies its own
 * destination; the call replaces that file, returns false on I/O failure and never opens a picker. */
bool kui_text_file_save(KuiApp app, const char *path, const char *text);
int kui_text_file_length(KuiApp app);
/* The byte at index, or -1 past the end. */
int kui_text_file_byte(KuiApp app, int index);
bool kui_clipboard_set(const char *text);
const char *kui_clipboard_get(void);
void kui_app_multi_pointer(KuiApp app, bool enabled);
/* Keeps the drag of the finger that is down for the app, along one axis or both, so the list around it does
 * not scroll with it. Call it while the app handles the pointer-down event. */
void kui_touch_hold(KuiApp app, bool sideways, bool up_down);
/* The element that a finger can pull down, such as a sheet, or "" for none. A drag that starts downwards inside it makes
 * KUI_EVENT_PULL, unless a list under the finger still has something above. What was pressed lets go. */
void kui_pull_ready(KuiApp app, const char *key);
/* Whether the app has a page to go back to. A swipe from the edge on iOS then makes KUI_EVENT_BACK. */
void kui_back_ready(KuiApp app, bool ready);
/* The same, with the name of the page that the next frame shows, or "" for the first page and for one without a
 * name. Call it before kui_frame_begin. On iOS a new name slides its page in over a picture of the page that it
 * covers, a name from before slides the page above it out, and the page follows the finger of the swipe. `top` is
 * where the sheet with the pages begins, or 0, and `level` counts the open sheets. A change of the level slides
 * nothing, since the sheet moves itself. */
void kui_back_page(KuiApp app, const char *page, bool ready, double top, int level);
/* Puts the app in the background, as Back does on the first page of an Android app. Elsewhere it does nothing. */
void kui_back_leave(KuiApp app);

/* What a menu offers for the text under a pointer. */
#define KUI_EDIT_CUT 1
#define KUI_EDIT_COPY 2
#define KUI_EDIT_PASTE 4
#define KUI_EDIT_ALL 8
#define KUI_EDIT_MOVING 16 /* a finger moves an end of the selection */
#define KUI_EDIT_DARK 32   /* the text is light, so a dark menu fits it */
/* Takes the field or the selectable text at a point for a menu. False when there is none. Text that can only be
 * selected gets a selection there; a field selects by the event itself. `finger` gives the selection handles. */
bool kui_edit_at(KuiApp app, double x, double y, bool finger);
/* Lets the system's own text controls edit the fields of an app that takes KUI_EVENT_TEXT_EDIT. Only iOS has them. */
void kui_native_text(KuiApp app, bool on);
/* Whether the system edits the field with the keyboard now. Typing and its keys are then not for the app. */
bool kui_native_text_edits(KuiApp app);
/* The actions that make sense for that text now, as KUI_EDIT bits. */
int kui_edit_actions(KuiApp app);
/* Does one of them. A field gets the key press that a keyboard would send, with the next events. */
void kui_edit_run(KuiApp app, int action);
/* The box around the selection, or the caret, in the window: 0 left, 1 top, 2 width, 3 height. */
double kui_edit_box(KuiApp app, int side);
uint32_t kui_app_event_pointer_id(KuiApp app);
void kui_app_touch_down(KuiApp app, double x, double y);
void kui_app_touch_move(KuiApp app, double x, double y);
void kui_app_touch_up(KuiApp app, double x, double y);
void kui_app_touch2_down(KuiApp app, double x, double y);
void kui_app_touch2_move(KuiApp app, double x, double y);
void kui_app_touch2_up(KuiApp app, double x, double y);
int kui_event_key(KuiApp app);
/* Physical SDL key position (zero if unavailable) and OS auto-repeat. */
int kui_event_scancode(KuiApp app);
bool kui_event_repeat(KuiApp app);
/* Suppress activation dispatch for the current event only. */
void kui_prevent_activation(KuiApp app);
/* The KUI_MOD_ bits held during the event, and those of them held on the right side of the keyboard. */
int kui_event_mods(KuiApp app);
int kui_event_right_mods(KuiApp app);
int kui_event_clicks(KuiApp app);
bool kui_event_primary(KuiApp app);
bool kui_event_shift(KuiApp app);
/* UTF-8 byte position of the IME caret within event_text. */
int kui_event_preedit_caret(KuiApp app);
int kui_event_text_len(KuiApp app);
int kui_event_text_byte(KuiApp app, int index);

/* Custom fonts. kui_font_load reads a TTF, OTF or TTC file into face slot KUI_FONT_SLOT_FIRST + n,
 * for n below KUI_FONT_SLOT_COUNT. weight and italic are the ones the file's @font-face rule
 * declares. Text whose font family is KUI_FONT_FAMILY_CUSTOM + slot draws from that face, or from
 * the sans face while the file has not loaded. Load faces before the first frame. Returns false when
 * the slot is out of range or the file does not open as a font. */
#define KUI_FONT_SLOT_FIRST 17
#define KUI_FONT_SLOT_COUNT 23
#define KUI_FONT_FAMILY_CUSTOM 100
bool kui_font_load(KuiApp app, int slot, const char *path, int weight, bool italic);

/* Family 6 is the platform's rounded UI face, SF Pro Rounded on Apple platforms. Where that face is
 * absent it draws from the platform UI face, family 4. */
#define KUI_FONT_FAMILY_SYSTEM_ROUNDED 6
/* Family 9 is the platform's serif face, New York on Apple platforms, and the bundled one elsewhere. */
#define KUI_FONT_FAMILY_SYSTEM_SERIF 9

/* Width in pixels of one unwrapped line of text in a font family. family takes the numbers that text
 * nodes take: 0 to 6 for the built-in families, KUI_FONT_FAMILY_CUSTOM + slot for a loaded file. weight
 * and italic are the face's own, so a layout can size a label exactly as it will be drawn. */
double kui_text_line_width(KuiApp app, const char *text, double size, int family, int weight, bool italic);
/* One part of a line of text, from its base line: 0 ascent, 1 descent and 2 x-height of the font, then 3 left, 4 top,
 * 5 right and 6 bottom of the ink. */
double kui_text_extent_of(KuiApp app, const char *text, double size, int family, int weight, bool italic, int part);

/* Text oracle. */
int kui_text_index_at(KuiApp app, KuiNode node, double x, double y);
double kui_text_caret_x(KuiApp app, KuiNode node, int index);
double kui_text_caret_y(KuiApp app, KuiNode node, int index);
double kui_text_caret_h(KuiApp app, KuiNode node, int index);
int kui_text_range_rect_count(KuiApp app, KuiNode node, int start, int end);
double kui_text_range_rect_x(KuiApp app, int index);
double kui_text_range_rect_y(KuiApp app, int index);
double kui_text_range_rect_w(KuiApp app, int index);
double kui_text_range_rect_h(KuiApp app, int index);
int kui_clipboard_set_text(KuiApp app, const char *text);
int kui_clipboard_get_text(KuiApp app);
int kui_clipboard_text_len(KuiApp app);
int kui_clipboard_text_byte(KuiApp app, int index);
/* The picture of an image file onto the clipboard, and the picture there into a PNG file. */
bool kui_clipboard_set_image(KuiApp app, const char *path);
bool kui_clipboard_get_image(KuiApp app, const char *path);
int kui_text_direction(KuiApp app, const char *text);
typedef int64_t KuiDb;
KuiDb kui_db_open(const char *path);
/* Use an environment override, the empty folder that `kestrel test` gives each test, an isolated in-memory DB
 * for other headless runs, or the platform's application preferences directory. */
KuiDb kui_db_open_app(const char *name, const char *override_env);
/* The running program's key and value preferences, opened on first use and kept open.
 * KUI_PREFERENCES_DB names another file. Headless runs keep them in memory, and tests in their own folder. */
KuiDb kui_db_preferences(void);
/* Snapshot one UTF-8 value once; byte reads remain stable until the next read
 * on this connection or close, including across writes to the database. */
int kui_db_read_text(KuiDb db, const char *key);
int kui_db_read_byte(KuiDb db, int index);
void kui_db_close(KuiDb db);
int kui_db_exec(KuiDb db, const char *sql);
int kui_db_put_int(KuiDb db, const char *key, int value);
int kui_db_get_int(KuiDb db, const char *key, int fallback);
int kui_db_put_text(KuiDb db, const char *key, const char *value);
int kui_db_get_text_len(KuiDb db, const char *key);
int kui_db_get_text_byte(KuiDb db, const char *key, int index);
int kui_db_query(KuiDb db, const char *sql);
int kui_db_query_columns(KuiDb db);
const char *kui_db_query_text(KuiDb db, int row, int column);
int kui_db_query_text_len(KuiDb db, int row, int column);
int kui_db_query_text_byte(KuiDb db, int row, int column, int index);
/* An integer cell is read as 64 bits, so a yyyymmddhhmm stamp reads back exactly.
 * A missing row or column, or a value that is not an integer, reads as 0. */
int64_t kui_db_query_int(KuiDb db, int row, int column);
/* Values for the next kui_db_exec or kui_db_query on this connection. That call consumes them
 * whether it succeeds or fails. The ABI carries integers as doubles, so an integer must lie in
 * -(2^53 - 1) to 2^53 - 1; a larger one could round to a neighbour and is refused. length is the
 * text's in bytes, and text that ends before it holds a zero byte and is refused too. */
void kui_db_bind_text(KuiDb db, const char *text, double length);
void kui_db_bind_int(KuiDb db, double value);
void kui_db_bind_real(KuiDb db, double value);
void kui_db_bind_null(KuiDb db);
/* The SQLite message of the last failed kui_db_exec or kui_db_query on this connection, or
 * empty after a success. */
int kui_db_error_len(KuiDb db);
int kui_db_error_byte(KuiDb db, int index);
int kui_db_open_default(const char *path);
void kui_db_close_default(void);
int kui_db_exec_default(const char *sql);
int kui_db_put_int_default(const char *key, int value);
int kui_db_get_int_default(const char *key, int fallback);
int kui_db_put_text_default(const char *key, const char *value);
int kui_db_get_text_len_default(const char *key);
int kui_db_get_text_byte_default(const char *key, int index);
int kui_audio_play_wav(const char *path);
int kui_audio_play(const char *path);
void kui_audio_stop(void);
int kui_audio_queued(void);
bool kui_audio_playing(void);
/* Records the microphone into a 16-bit mono WAV file, one recording at a time. kui_record_start
 * returns the new state. ASKING means the system asks the person first: the recording starts by itself
 * when they agree, and kui_wake runs the loop either way. kui_record_level is the loudest sample since
 * the last call, from 0 to 1. A headless app records silence for as long as its clock runs. */
#define KUI_RECORD_IDLE 0
#define KUI_RECORD_ASKING 1
#define KUI_RECORD_RUNNING 2
#define KUI_RECORD_REFUSED 3
#define KUI_RECORD_FAILED 4
int kui_record_start(KuiApp app, const char *path, int rate);
int kui_record_state(void);
double kui_record_level(void);
double kui_record_seconds(void);
bool kui_record_finish(void);
void kui_record_cancel(void);
int kui_record_error_length(void);
int kui_record_error_byte(int index);
/* Plays video and sound with the player of the system. The address is a file or starts with https://. A
 * player starts paused. It posts `msg` with its id as the data (kui_event_http reads it) when its state
 * or size changes, and four times a second while it plays. The image "video:<id>" shows the picture.
 * kui_player_open returns 0 when sixteen players are open. A headless app plays a minute of nothing by
 * its own clock unless KUI_PLAYER_LIVE is set. */
#define KUI_PLAYER_LOADING 0
#define KUI_PLAYER_PAUSED 1
#define KUI_PLAYER_PLAYING 2
#define KUI_PLAYER_WAITING 3 /* it should play, and the network is too slow */
#define KUI_PLAYER_ENDED 4
#define KUI_PLAYER_FAILED 5
int kui_player_open(KuiApp app, const char *address, int msg);
void kui_player_close(int id);
void kui_player_play(int id, bool playing); /* from the start again after the end */
void kui_player_seek(int id, double seconds);
void kui_player_volume(int id, double volume); /* 0 to 1 */
void kui_player_rate(int id, double rate);     /* 0.25 to 4 */
void kui_player_loop(int id, bool loops);
int kui_player_state(int id);
double kui_player_position(int id);
double kui_player_duration(int id); /* 0 while it is unknown, and for a live stream */
double kui_player_buffered(int id); /* what is loaded, as a position */
int kui_player_width(int id);       /* 0 for sound alone */
int kui_player_height(int id);
int kui_player_problem_length(int id);
int kui_player_problem_byte(int id, int index);
/* Shows a player on the lock screen, in the media controls of the system and to the media keys, which then play,
 * pause and seek it. An empty title takes it away. `cover` is a picture file or empty. A phone app keeps playing it
 * behind other apps. With `skips` the system has buttons for the next and the previous sound; a press posts the
 * player's message, and kui_player_skip then returns 1 or -1 once, and else 0. Without `skips` there
 * are buttons that go `leap` seconds forward and back; less than a second means 15. With both `skips` and `leap` an
 * iPhone and a Mac show the seconds, and a headset still asks for the next sound. */
void kui_player_show(int id, const char *title, const char *artist, const char *album, const char *cover, bool skips,
                     double leap);
int kui_player_skip(int id);
/* A page of the web on the place of the node `key`, drawn by the web view of the system. `sites` holds the
 * hosts that may open there, one on a line; names under a host count too. A link to anywhere else opens in
 * the person's browser. A page keeps cookies after the app closes only when `remembers` is set. It posts
 * `msg` with its id as the data when anything below changes. The image "web:<id>" shows a picture of the
 * page while the app draws something above it. kui_web_open returns 0 when eight pages are open. A headless
 * app opens no page, and each one is ready at once. */
#define KUI_WEB_LOADING 0
#define KUI_WEB_READY 1
#define KUI_WEB_FAILED 2
#define KUI_WEB_TITLE 0
#define KUI_WEB_ADDRESS 1
#define KUI_WEB_PROBLEM 2
int kui_web_open(KuiApp app, const char *key, const char *sites, bool remembers, bool scripts, int msg);
void kui_web_close(int id);
void kui_web_go(int id, const char *address); /* https, or http on this computer */
void kui_web_show(int id, const char *html);
void kui_web_move(int id, int step); /* -1 back, 1 forward, 0 loads it again */
bool kui_web_can_move(int id, int step);
int kui_web_state(int id);
int kui_web_text_length(int id, int what); /* KUI_WEB_TITLE, KUI_WEB_ADDRESS or KUI_WEB_PROBLEM */
int kui_web_text_byte(int id, int what, int index);
/* The address for messages that a server sends while the app is closed: from Apple on iOS and macOS, from Firebase on
 * Android. `ask` asks the person first; without it an app only gets its address when they allowed notifications
 * before. `msg` arrives as a worker event after each change. A program has one address, and a headless app gets the
 * one that the test event "push" names. */
#define KUI_PUSH_NONE 0 /* this system has no such service */
#define KUI_PUSH_OFF 1
#define KUI_PUSH_ASKING 2
#define KUI_PUSH_ON 3
#define KUI_PUSH_REFUSED 4
#define KUI_PUSH_FAILED 5
int kui_push_open(KuiApp app, bool ask, int msg);
void kui_push_close(void); /* the address stops working */
int kui_push_state(void);
int kui_push_text_length(int field); /* 0 is the service: apple, apple-test or google; 1 the address, 2 why it failed */
int kui_push_text_byte(int index);   /* of the text that kui_push_text_length measured */
/* The App Store on iOS and Google Play on Android. `products` holds one product on a line: "o" for one that is
 * bought once, "c" for one that is used up or "s" for a subscription, then a space and its id. `msg` arrives as a
 * worker event after each change, and the state is JSON then. A program has one store. A headless app and one
 * with KUI_STORE_PRETEND=1 get KUI_STORE_PRETEND, and the caller plays the store. */
#define KUI_STORE_NONE 0
#define KUI_STORE_OPEN 1
#define KUI_STORE_PRETEND 2
int kui_store_open(KuiApp app, const char *products, int msg);
void kui_store_buy(const char *product);
void kui_store_finish(const char *purchase); /* the app has handed over what is used up */
void kui_store_restore(void);
int kui_store_state_length(void);
int kui_store_state_byte(int index); /* of the state that kui_store_state_length measured */
/* Run a Git command in `dir`; output remains available until the next call. */
int kui_ts_highlight(const char *source);
int kui_ts_token_count(void);
int kui_ts_token_start(double index);
int kui_ts_token_length(double index);
int kui_ts_token_kind(double index);

bool kui_lsp_start(KuiApp app);
int kui_lsp_command(KuiApp app, int kind);
int kui_lsp_pump(KuiApp app, const char *node_key);
int kui_lsp_output_length(void);
int kui_lsp_output_byte(int index);
void kui_lsp_stop(KuiApp app);

void kui_app_set_light_theme(KuiApp app, bool enabled);
void kui_app_set_light_adapt(KuiApp app, bool enabled);
/* Native window chrome. Colors are 0xRRGGBBAA. */
void kui_app_set_chrome(KuiApp app, int titlebar_visible, uint32_t bar_color, uint32_t text_color);
/* How the window's title bar relates to the app's own pixels. Overlay (the default) lets the app
 * draw under the traffic lights; Standard keeps the platform's title bar above the content, so
 * ordinary layouts never collide with those controls. */
#define KUI_TITLEBAR_OVERLAY 0
#define KUI_TITLEBAR_STANDARD 1
void kui_app_set_titlebar_style(KuiApp app, int style);
int kui_app_titlebar_style(KuiApp app);
/* Puts the standard window buttons on a line of the app's own title bar: the first
 * button's centre, the shared centre line, and the distance between centres. */
void kui_app_set_window_buttons(KuiApp app, double first_x, double center_y, double spacing);
/* Starts one helper program with the app and stops it when the app is destroyed. Stopping it
 * reaches anything it started. Returns the process id, or 0 when it could not start.
 * kui_child_start runs a command line under /bin/sh, or cmd.exe on Windows. For a program and
 * its arguments without a shell, add each word with kui_child_word and call kui_child_run. */
int kui_child_start(KuiApp app, const char *command);
void kui_child_word(KuiApp app, const char *word);
int kui_child_run(KuiApp app);
void kui_child_stop(KuiApp app);
void kui_app_set_app_icon(KuiApp app, const char *path);
/* The system's appearance setting: 0 unknown, 1 light, 2 dark. A change arrives as a resize event.
 * kui_app_system_theme_set stands in for the system's setting; 0 ends that. */
int kui_app_system_theme(KuiApp app);
void kui_app_system_theme_set(KuiApp app, int theme);
/* Whether a finger pulls a list past its edges, as on iOS, where it is on. For tests. */
void kui_app_bounces(KuiApp app, bool on);
/* The person's languages as tags with commas between them, such as "de-CH,en", with the favourite first.
 * A change arrives as a resize event. kui_languages_set stands in for the system's list; "" ends that. */
int kui_languages_length(KuiApp app);
int kui_languages_byte(KuiApp app, int index);
void kui_languages_set(KuiApp app, const char *languages);
/* The person's region, the first day of their week, with 0 for Monday, and the hours of their clock, 12 or 24, such
 * as "DE 0 24". The region is empty where the system does not say. kui_region_set stands in for it; "" ends that. */
int kui_region_length(KuiApp app);
int kui_region_byte(KuiApp app, int index);
void kui_region_set(KuiApp app, const char *region);
/* Keeps the screen on while a window of the program asks for it. The system otherwise turns it off as the person
 * set it. */
void kui_keep_awake(KuiApp app, bool awake);
bool kui_kept_awake(KuiApp app);
/* Hides the clock and the battery at the top of an iPhone or an Android phone. Other systems have none. */
void kui_status_bar(KuiApp app, bool shown);
bool kui_status_bar_shown(KuiApp app);
/* The family of each text that names none: one of the codes of KUI_PROP_FONT_FAMILY. */
void kui_font_default(KuiApp app, int family);
/* Leaves a file or a folder out of the backups of an iPhone or a Mac, for what the app can download again. */
bool kui_skip_backup(const char *path);
/* Writes the picture in `from` to `to` as a JPEG whose longer side is `longest` pixels at most, upright and on white.
 * A smaller one keeps its size. */
bool kui_picture_shrink(const char *from, const char *to, int longest);
/* True on Apple platforms, where MOD_PRIMARY is Command: for showing shortcuts as ⌘N, not Ctrl+N. */
bool kui_platform_apple_keys(void);

/* Native scrolling. Asks, for this frame, that the platform's own scroll view drive the KUI_SCROLL
 * node with this key: NSScrollView on macOS, UIScrollView on iOS, with their momentum, rubber
 * banding and scroll bars. Returns false where the platform has none (and headless), so the app
 * scrolls the node itself. While it returns true, read the node's offset each frame with
 * kui_native_scroll_offset and draw that offset; a different scrollY the app sets moves the scroll
 * view there. The app's loop wakes whenever the scroll view moves. */
/* Input timing, for resampling scroll input to the display as browsers do. Both are milliseconds on
 * one clock: when the platform saw the current event, and now. Headless runs use the app clock. */
double kui_event_time_ms(KuiApp app);
double kui_frame_time_ms(KuiApp app);

#define KUI_NATIVE_SCROLL_INDICATOR 1
/* Stops at the edges instead of rubber-banding past them, as an inner scroller on a web page does
 * in Chromium. Momentum and tracking stay the platform's. */
#define KUI_NATIVE_SCROLL_NO_BOUNCE 2
bool kui_native_scroll(KuiApp app, const char *key, int flags);
/* The vertical offset of a native scroll region, past its edges while it rubber-bands; 0 if none. */
double kui_native_scroll_offset(KuiApp app, const char *key);

bool kui_pty_start(KuiApp app, const char *command, int cols, int rows);
int kui_pty_write(KuiApp app, const char *data);
int kui_pty_resize(KuiApp app, int cols, int rows);
int kui_pty_pump(KuiApp app, const char *out_key, const char *color_key, const char *size_key);
int kui_pty_output_length(void);
int kui_pty_output_byte(int index);
int kui_pty_cols(void);
int kui_pty_rows(void);
uint32_t kui_pty_color(void);
void kui_pty_stop(KuiApp app);

int kui_git_run(KuiApp app, const char *dir, const char *command, const char *node_key);

/* The camera of the device. A program has one open at a time, and opening another closes it. It asks for
 * permission first. `front` prefers the side of the screen. The image "camera:<id>" shows the live picture upright,
 * and as in a mirror unless the camera faces away. A KUI_EVENT_WORKER with `msg` comes when the state, the size or
 * the code changes. A headless run sees the picture that the test event "camera" names. */
#define KUI_CAMERA_OPENING 0
#define KUI_CAMERA_OPEN 1
#define KUI_CAMERA_REFUSED 2
#define KUI_CAMERA_FAILED 3
int kui_camera_open(KuiApp app, bool front, bool codes, int msg);
void kui_camera_close(int id);
int kui_camera_state(int id);
int kui_camera_width(int id);
int kui_camera_height(int id);
bool kui_camera_front(int id);
bool kui_camera_flips(int id); /* whether there is another camera for kui_camera_flip */
void kui_camera_flip(int id);
/* Saves the newest picture as .jpg or .png, not mirrored. */
bool kui_camera_photo(int id, const char *path);
/* field 0 is why it failed, 1 the text of the QR code it saw last, until kui_camera_code_done, and 2 why the last
 * photo was not saved. */
int kui_camera_text_length(int id, int field);
int kui_camera_text_byte(int id, int field, int index);
void kui_camera_code_done(int id);
/* The older calls write the newest picture to a file. */
bool kui_camera_start(KuiApp app, int width, int height);
bool kui_camera_update(KuiApp app, const char *path);
bool kui_camera_active(void);
void kui_camera_stop(KuiApp app);
int kui_audio_import(const char *path);
int kui_audio_import_length(int field);
int kui_audio_import_byte(int field, int index);
void kui_node_selection(KuiApp app, KuiNode node, int start, int end);
void kui_node_caret(KuiApp app, KuiNode node, int index, bool visible);
void kui_node_preedit(KuiApp app, KuiNode node, const char *text, int caret);
void kui_node_secure(KuiApp app, KuiNode node, bool secure);

/* Animation. Tick advances every active animation by dt_ms. */
#define KUI_ANIM_ONCE 0
#define KUI_ANIM_LOOP 1
#define KUI_ANIM_PINGPONG 2
#define KUI_EASE_LINEAR 0
#define KUI_EASE_OUT 1
#define KUI_EASE_IN 2
#define KUI_EASE_IN_OUT 3
#define KUI_EASE_CSS 4
#define KUI_EASE_CSS_IN 5
#define KUI_EASE_CSS_OUT 6
#define KUI_EASE_CSS_IN_OUT 7
void kui_node_animate(KuiApp app, KuiNode node, int prop, double from, double to,
                      double duration_ms, int repeat);
void kui_node_animate_eased(KuiApp app, KuiNode node, int prop, double from, double to,
                            double duration_ms, int repeat, int easing);
void kui_node_transition(KuiApp app, KuiNode node, int prop, double to,
                         double duration_ms, int easing);
void kui_node_keyframes(KuiApp app, KuiNode node, int prop, const double *values, int count,
                        double duration_ms, int repeat, int easing);
void kui_node_keyframes_color(KuiApp app, KuiNode node, int prop, const double *values, int count,
                              double duration_ms, int repeat, int easing);

/* The offset slots a timing array reserves. A keyframe track may hold any number of stops; one
 * with more stops than this reserves one offset slot per stop, and its segments follow them. */
#define KUI_TIMING_OFFSET_SLOTS 16

/* Turns the window around for a language that is written from right to left. The app builds the same tree. Every
 * box moves to the other side, and the coordinates and arrow keys that the app reads stay as if it had not. */
void kui_app_mirror(KuiApp app, bool on);

/* The words that the engine shows itself, such as Cancel in a system dialog and the items of a Mac app's menus.
 * Each line of `words` is the English text, a tab and what to say instead. An empty string goes back to
 * English. Call it when the language changes, not in every frame. */
void kui_app_words(KuiApp app, const char *words);

/* CSS-timed keyframes. `timing` is read by index; a missing entry takes the value in brackets:
 *   KUI_TIMING_DELAY              delay in ms, negative starts part-way through [0]
 *   KUI_TIMING_ITERATIONS         iteration count, negative for infinite [1]
 *   KUI_TIMING_DIRECTION          KUI_DIRECTION_* flags [0]
 *   KUI_TIMING_FILL               KUI_FILL_* flags [0]
 *   KUI_TIMING_PAUSED             1 holds the run at its start [0]
 *   KUI_TIMING_OFFSETS + i        position of stop i along one iteration, 0 to 1 [evenly spaced]
 *   KUI_TIMING_SEGMENTS + 7 * s   for segment s (a track of n > KUI_TIMING_OFFSET_SLOTS stops starts
 *                                 its segments at KUI_TIMING_OFFSETS + n instead): easing (KUI_EASE_*, 8 cubic-bezier, 9 steps) [0],
 *                                 steps [1], jump mode (0 end, 1 start, 2 none, 3 both) [0], and
 *                                 the four cubic-bezier values [0]. */
#define KUI_DIRECTION_REVERSE 1
#define KUI_DIRECTION_ALTERNATE 2
#define KUI_FILL_BACKWARDS 1
#define KUI_FILL_FORWARDS 2
#define KUI_TIMING_DELAY 0
#define KUI_TIMING_ITERATIONS 1
#define KUI_TIMING_DIRECTION 2
#define KUI_TIMING_FILL 3
#define KUI_TIMING_PAUSED 4
#define KUI_TIMING_OFFSETS 5
#define KUI_TIMING_SEGMENTS (KUI_TIMING_OFFSETS + KUI_TIMING_OFFSET_SLOTS)
void kui_node_keyframes_timed(KuiApp app, KuiNode node, int prop, const double *values, int count,
                              double duration_ms, const double *timing, int timing_count);
void kui_node_keyframes_color_timed(KuiApp app, KuiNode node, int prop, const double *values, int count,
                                    double duration_ms, const double *timing, int timing_count);
void kui_node_cancel_animation(KuiApp app, KuiNode node, int prop);
bool kui_node_animating(KuiApp app, KuiNode node, int prop);
/* Advances the clock by dt_ms. A loop that never calls this has its clock advanced by kui_app_wait_frame, in real time. */
void kui_app_tick(KuiApp app, double dt_ms);
bool kui_app_set_fullscreen(KuiApp app, bool fullscreen);
bool kui_app_set_present_mode(KuiApp app, int mode);
int kui_app_present_mode(KuiApp app);
int kui_app_refresh_rate(KuiApp app);
double kui_app_frame_interval(KuiApp app);
bool kui_app_set_target_hz(KuiApp app, int hz);
int kui_app_target_hz(KuiApp app);
void kui_app_wait_frame(KuiApp app);
bool kui_app_animating(KuiApp app);
bool kui_app_reduced_motion(KuiApp app);
void kui_app_set_reduced_motion(KuiApp app, bool enabled);
void kui_app_set_line_height_rounding(KuiApp app, bool enabled);
/* Whether macOS text is drawn with font smoothing, which thickens it as native apps and browsers do
 * by default. Off draws the plain glyph outlines, as CSS `-webkit-font-smoothing: antialiased`. Other
 * platforms always draw the plain outlines. */
void kui_app_set_font_smoothing(KuiApp app, bool enabled);
/* Monotonic milliseconds, independent of the manually advanced animation clock. */
double kui_app_time(KuiApp app);
void kui_app_set_safe_area(KuiApp app, double top, double right, double bottom, double left);
double kui_app_safe_top(KuiApp app);
double kui_app_safe_right(KuiApp app);
double kui_app_safe_bottom(KuiApp app);
/* How far the keyboard on the screen covers the window from below. The safe area leaves that out. iOS only. */
double kui_app_keyboard(KuiApp app);
double kui_app_safe_left(KuiApp app);
int kui_mock_stream(const char *prompt, char *out, int capacity);
int kui_mock_token_count(const char *text);
const char *kui_version(void);
bool kui_node_focus_visible(KuiApp app, KuiNode node);
void kui_clear_focus(KuiApp app);
void kui_focus(KuiApp app, KuiNode node);
KuiNode kui_focused(KuiApp app);
/* The node's kind (KUI_BOX, KUI_INPUT, ...), so a framework can decide which nodes edit text. */
int kui_node_kind(KuiApp app, KuiNode node);
KuiNode kui_focus_next(KuiApp app, int direction);
bool kui_focus_scope_push(KuiApp app, KuiNode root);
bool kui_focus_scope_pop(KuiApp app);
int kui_focus_scope_depth(KuiApp app);
bool kui_node_is_focused(KuiApp app, KuiNode node);
bool kui_node_is_hovered(KuiApp app, const char *key);
/* Whether the node is in its hovered *state*, which for a scoped node means the pointer is anywhere in
 * its scope — the question `kui_node_is_hovered` does not answer, since that one walks the pointer's own
 * chain. Pair it with `kui_node_hover_except` to test the nearer rule that overrides a scope. */
bool kui_node_hover_state(KuiApp app, KuiNode node);
bool kui_node_is_pressed(KuiApp app, const char *key);
void kui_node_tooltip(KuiApp app, KuiNode node, const char *text);
/* The tooltip of the element under the pointer, or of the nearest one around it. An app draws it on
 * systems that have no tooltip of their own. */
int kui_tooltip_len(KuiApp app);
int kui_tooltip_byte(KuiApp app, int index);
void kui_node_hover_scope(KuiApp app, KuiNode node, const char *key);
/* HTML `<label for>`: a press on this node, or inside it, focuses the node with this key. */
void kui_node_label_for(KuiApp app, KuiNode node, const char *key);
/* Turns the node's hover state off while the pointer is over the node keyed `key`. */
void kui_node_hover_except(KuiApp app, KuiNode node, const char *key);
void kui_node_focus_scope(KuiApp app, KuiNode node, const char *key);
void kui_node_active_scope(KuiApp app, KuiNode node, const char *key);
KuiNode kui_hit_test_node(KuiApp app, double x, double y);

typedef struct KuiDom KuiDom;
typedef struct KuiJs KuiJs;
typedef struct KuiDomNode KuiDomNode;

/* Bind a Kestrel text/button node key to a retained DOM node. The frame copies
 * the DOM textContent into the node before layout. */
bool kui_node_bind_dom_text(KuiApp app, const char *key, KuiDomNode *node);
/* Reconcile keyed native parentage with the retained DOM tree after a frame is
 * built and before layout. Currently handles moves of existing keyed nodes. */
bool kui_dom_sync_native(KuiApp app, KuiDom *dom);
bool kui_dom_sync_focus(KuiApp app, KuiDom *dom);
void kui_app_bind_dom(KuiApp app, KuiDom *dom);
void kui_dom_focus_from_native(KuiApp app, KuiDom *dom);
bool kui_dom_focused_text_input(KuiApp app, KuiDom *dom, KuiJs *js);
bool kui_dom_focused_backspace(KuiApp app, KuiDom *dom, KuiJs *js);
bool kui_dom_focused_preedit(KuiApp app, KuiDom *dom, KuiJs *js);
bool kui_dom_focused_commit(KuiApp app, KuiDom *dom, KuiJs *js);
bool kui_dom_dispatch_click(KuiApp app, KuiDom *dom, KuiJs *js);
void kui_node_cursor_image(KuiApp app, KuiNode node, const char *path,
                           double hotspot_x, double hotspot_y);
bool kui_dom_dispatch_click_event(KuiApp app, KuiDom *dom, KuiJs *js);
void kui_js_set_event_pointer(KuiJs *js, double x, double y, int button, int mods);
void kui_js_set_event_key(KuiJs *js, const char *key, int code, bool repeat, int mods);
bool kui_dom_dispatch_key_event(KuiApp app, KuiDom *dom, KuiJs *js, const char *type);
bool kui_js_last_default_prevented(KuiJs *js);
bool kui_dom_append_event_text(KuiDom *dom, KuiDomNode *node, KuiApp app);
bool kui_node_bind_dom_style(KuiApp app, KuiDom *dom, const char *key,
                             KuiDomNode *node, const char *css_property, int property);
bool kui_node_bind_dom_style_transition(KuiApp app, KuiDom *dom, const char *key,
                                        KuiDomNode *node, const char *css_property,
                                        int property, double duration_ms, int easing);
void kui_node_clear_dom_bindings(KuiApp app);

/* Native application menu on macOS and Windows; other platforms return false. Two menu names mark
 * a place instead of a title. "App" is the macOS application menu and File on Windows. "About" is
 * the place under the application menu's About item, and Help on Windows. */
bool kui_native_menu_add(KuiApp app, const char *menu, const char *item,
                         int key, int mods, int msg);
void kui_native_menu_clear(KuiApp app);

#define KUI_NATIVE_POPUP_MENU 1
#define KUI_NATIVE_ALERT 2
#define KUI_NATIVE_PICKER 3
#define KUI_NATIVE_TOGGLE 4
#define KUI_NATIVE_LIST 5
#define KUI_NATIVE_TABS 6
#define KUI_NATIVE_NOTIFICATION 7
#define KUI_NATIVE_SHEET 8
#define KUI_NATIVE_GLASS 9
#define KUI_NATIVE_BUTTON 10
#define KUI_NATIVE_DATE_PICKER 11
#define KUI_NATIVE_SWITCH 12
/* A menu that grows out of a button or out of a node of the app. */
#define KUI_NATIVE_MENU 13
/* An alert that stays open while the app asks for it. */
#define KUI_NATIVE_QUESTION 14

/* Modes for kui_native_date_picker: DATE picks a calendar day, TIME a wall-clock time, DATE_TIME both. */
#define KUI_DATE_PICKER_DATE 0
#define KUI_DATE_PICKER_TIME 1
#define KUI_DATE_PICKER_DATE_TIME 2

#define KUI_WINDOW_MATERIAL_NONE 0
#define KUI_WINDOW_MATERIAL_MICA 1
#define KUI_WINDOW_MATERIAL_ACRYLIC 2
#define KUI_WINDOW_MATERIAL_TABBED 3

#define KUI_HAPTIC_LIGHT 1
#define KUI_HAPTIC_MEDIUM 2
#define KUI_HAPTIC_HEAVY 3
#define KUI_HAPTIC_SUCCESS 4
#define KUI_HAPTIC_WARNING 5
#define KUI_HAPTIC_ERROR 6
#define KUI_HAPTIC_SOFT 7
#define KUI_HAPTIC_RIGID 8
#define KUI_HAPTIC_SELECTION 9
bool kui_native_control_available(KuiApp app, int control);
int kui_native_popup_menu(KuiApp app, const char *items, int x, int y);
int kui_native_color(KuiApp app, unsigned int initial);
int kui_native_alert(KuiApp app, const char *title, const char *message, const char *buttons);
int kui_native_picker(KuiApp app, const char *title, const char *items, int initial);
int kui_native_toggle(KuiApp app, const char *title, const char *message, int initial);
int kui_native_list(KuiApp app, const char *title, const char *items, int initial);
int kui_native_tabs(KuiApp app, const char *title, const char *items, int initial);
/* Reads a text aloud in place of the one before. `language` is a tag such as "ru" and "" the person's own; `rate` 1 is
 * the usual speed, above 0 and at most 10. Returns false without a voice for the language, and kui_native_error says so. */
bool kui_speech_say(KuiApp app, const char *text, const char *language, double rate);
void kui_speech_stop(KuiApp app);
/* Whether the device has a voice for the language. */
bool kui_speech_voice(KuiApp app, const char *language);
/* What a headless app said: field 0 text, 1 language, 2 rate. -1 past the last text. */
int kui_said_length(KuiApp app, int index, int field);
int kui_said_byte(KuiApp app, int index, int field, int byte);
/* Shows a message outside the app's window, now or at a time in Unix seconds. A tap opens `link` through
 * KUI_EVENT_OPEN. A message with the same key takes the place of the earlier one. With `days` 1 or 7 it comes back
 * every day or every week, whenever the clock shows the time of `at`; 0 shows it once. */
bool kui_native_notify(KuiApp app, const char *title, const char *body, const char *link, const char *key, double at, int days);
/* Takes back a message that waits or still shows. */
bool kui_native_notify_cancel(KuiApp app, const char *key);
/* Whether the app may show messages. With `ask` the system puts the question to a person who has not answered it yet.
 * The answer is "yes", "no" or, without `ask`, "open" while nobody asked. */
int kui_native_notify_allowed(KuiApp app, bool ask);
/* What a headless app sent: field 0 title, 1 body, 2 link, 3 key, 4 time, 5 days. -1 past the last message. */
int kui_notice_length(KuiApp app, int index, int field);
int kui_notice_byte(KuiApp app, int index, int field, int byte);
bool kui_native_sheet(KuiApp app, const char *title, const char *body);
bool kui_native_glass(KuiApp app, const char *title, const char *body);
bool kui_native_glass_styled(KuiApp app, const char *title, const char *body,
                             int style, uint32_t tint, double corner_radius, bool interactive);
bool kui_native_glass_cluster(KuiApp app, const char *first, const char *second,
                              int style, uint32_t tint, double corner_radius, double spacing);
bool kui_native_window_material(KuiApp app, int material);
int kui_native_glass_selection(KuiApp app);
bool kui_native_tabbar_show(KuiApp app, const char *items, int selected);
void kui_native_tabbar_hide(KuiApp app);
int kui_native_tabbar_height(KuiApp app);
/* A platform button drawn over the layout node named by key. Each frame it takes that node's
 * position and size, and a tap posts msg as a worker event. A non-empty symbol is an SF Symbol name
 * and draws that icon. An empty symbol makes a text button titled label. style 0 is clear glass: an
 * icon keeps the system glyph colour and ignores tint, and a title takes tint. style 1 is a prominent
 * capsule filled with tint, with a white glyph or title. Returns false where there is no native
 * button, when the symbol is unknown, or when a text button has no label; the caller draws its own.
 * Call it between kui_frame_begin and kui_frame_end. */
bool kui_native_button(KuiApp app, const char *key, const char *symbol, const char *label,
                       int style, uint32_t tint, int msg);
/* A native glass capsule containing icon buttons over the named layout node. symbols and labels
 * are newline-separated lists of equal length (1 to 8). Button i posts first_msg + i * step. Returns false
 * when unavailable or invalid so the caller can draw its own controls. Request each frame. */
bool kui_native_button_group(KuiApp app, const char *key, const char *symbols,
                             const char *labels, uint32_t tint, int first_msg, int step);
/* The system's menu for a keyed node, whether that is a native button or one the app draws. `items` has a line for
 * each entry: the message it posts, its marks, an SF Symbol or nothing, and its name, with | between them. The marks
 * are d for one that destroys, c for one that is chosen and o for one that is off. A native button with a menu opens
 * it itself. False without such menus, so the caller draws its own. Request it on each frame. iOS only. */
bool kui_native_menu(KuiApp app, const char *key, const char *items);
/* Opens the menu of a node that the app draws. False when the last frame gave it none. */
bool kui_native_menu_open(KuiApp app, const char *key);
/* The system's alert, open from the first frame that asks for it to the first that does not. Unlike kui_native_alert
 * it does not wait, so the app draws on behind it. `buttons` has a line for each: the message it posts as a press, its
 * marks and its name, with | between them. The marks are c for the one that changes nothing and d for one that destroys
 * something. With `field` it has a line to write in, which starts with `value`. Pressing a button closes the alert, and
 * it stays closed until a frame has left it out. Returns false where the system has none. */
bool kui_native_question(KuiApp app, const char *key, const char *title, const char *about, bool field,
                         const char *value, const char *hint, const char *buttons);
/* What the alert's field says now, or what it said when the last button was pressed. */
const char *kui_native_question_text(KuiApp app);
/* The same text for a language that cannot borrow a C string: its bytes, and one of them from 0 to 255. */
int kui_native_question_length(KuiApp app);
int kui_native_question_byte(KuiApp app, int index);
/* A native wheel date or time picker over the layout node named by key, sized to that node. A date is
 * yyyymmdd and a time is hhmm (0 to 2359), read in the Gregorian calendar and the device's local time
 * zone. Pass 0 for the part the mode does not use. Each frame the app passes the value it wants. The
 * picker moves to that value only when it differs from the value passed last frame, so a spin the user
 * has made is not undone by an unchanged frame. A user change posts msg as a worker event; read the new
 * value with kui_native_date_value or kui_native_time_value. Wheels need about 216 points of height.
 * Returns false, with kui_native_error set, for an unknown mode, an invalid date or time, a local time
 * that does not exist on that day, or a platform with no native picker. Call it between kui_frame_begin
 * and kui_frame_end. */
bool kui_native_date_picker(KuiApp app, const char *key, int mode, int date, int time, int msg);
/* The day the picker shows, as yyyymmdd, or -1 when key names no picker or its mode has no day. */
int kui_native_date_value(KuiApp app, const char *key);
/* The time the picker shows, as hhmm, or -1 when key names no picker or its mode has no time. */
int kui_native_time_value(KuiApp app, const char *key);
/* A native on/off switch, centred on the layout node named by key. The switch keeps its platform size and
 * ignores the node's size. Each frame the app passes the state it wants. The switch moves to that state only
 * when the passed state differs from the one passed last frame, so a tap the user has made is not undone by an
 * unchanged frame. tint colours it while it is on, and 0 keeps the colour of the system. A user change posts msg
 * as a press. Returns false, with kui_native_error set, for a
 * key with no node, in headless mode, or on a platform with no native switch. Call it between kui_frame_begin
 * and kui_frame_end. */
bool kui_native_switch(KuiApp app, const char *key, bool on, uint32_t tint, int msg);
bool kui_native_haptic(KuiApp app, int style);
const char *kui_native_error(KuiApp app);
/* The same text, for callers that read bytes. */
int kui_native_error_length(KuiApp app);
int kui_native_error_byte(KuiApp app, int index);

/* Native biometry: Touch ID on macOS, Face ID/Touch ID on iOS. Other
 * platforms report unavailable until their adapters land. */
#define KUI_BIOMETRY_NONE 0
#define KUI_BIOMETRY_TOUCH_ID 1
#define KUI_BIOMETRY_FACE_ID 2
#define KUI_BIOMETRY_IDLE 0
#define KUI_BIOMETRY_PENDING 1
#define KUI_BIOMETRY_SUCCESS 2
#define KUI_BIOMETRY_FAILED 3
#define KUI_BIOMETRY_UNAVAILABLE 4

int kui_biometry_kind(void);
bool kui_biometry_available(void);
bool kui_biometry_request(KuiApp app, const char *reason);
int kui_biometry_state(KuiApp app);
const char *kui_biometry_error(KuiApp app);

/* Headless evidence and scripted input. */
int kui_script(KuiApp app, const char *path);
int kui_snapshot(KuiApp app, const char *path);
int kui_tree_json(KuiApp app, const char *path);

/* HTTP. kui_http_request sends a request in the background and returns its id, or 0. headers
 * holds "Name: value" lines separated by newlines; body may be NULL. With save_path the body is
 * written to that file (only on a 2xx status) instead of kept in memory. When the response is
 * complete the app receives a worker event with message msg; kui_event_http gives the request id.
 * The status is -1 while the request runs, 0 when the network failed, else the HTTP status. Free
 * every request once read. Headless runs never reach the network unless KUI_HTTP_LIVE is set.
 *
 * certificate is NULL for the certificates that the system trusts. Or it is the SHA-256 of the one certificate
 * that the server may show, as 64 hexadecimal digits with or without colons: then that one will do whatever
 * the system thinks of it, and any other ends the request with status 0 before a byte of it is sent. */
int kui_http_request(KuiApp app, const char *method, const char *url, const char *headers,
                     const char *body, const char *save_path, const char *certificate, int msg);
int kui_event_http(KuiApp app);
int kui_http_status(KuiApp app, int id);
/* Why a request or a live connection got no answer. Windows and Android know only KUI_FAILURE_OTHER. */
#define KUI_FAILURE_NONE 0
#define KUI_FAILURE_OTHER 1
#define KUI_FAILURE_OFFLINE 2     /* the device has no network */
#define KUI_FAILURE_HOST 3        /* nobody has this name */
#define KUI_FAILURE_REFUSED 4     /* the device is there, or not, and takes no connection */
#define KUI_FAILURE_TIMEOUT 5
#define KUI_FAILURE_CERTIFICATE 6 /* the server could not prove who it is */
int kui_http_failure(KuiApp app, int id);
/* The bytes of the body received so far, also for a request with a save path. */
double kui_http_received(KuiApp app, int id);
/* A response header value as stored after a completed request: the name is matched without
 * case, leading and trailing whitespace is dropped, and an absent header has length 0 and
 * byte -1. An empty name gives every line, "Name: value" each. The saved response body is not
 * needed for a header lookup. */
int kui_http_header_length(KuiApp app, int id, const char *name);
int kui_http_header_byte(KuiApp app, int id, const char *name, int index);
int kui_http_length(KuiApp app, int id);
int kui_http_byte(KuiApp app, int id, int index);
void kui_http_free(KuiApp app, int id);
void kui_http_shutdown(KuiApp app);

/* A live connection (WebSocket) to a server. kui_socket_open connects in the background and returns
 * an id, or 0 for an address that is not http, https, ws or wss. News posts one worker event with
 * msg, and kui_event_http gives the id: read the state (0 connecting, 1 open, 2 over, 3 over after
 * it was open), then call kui_socket_next until it returns -1. It gives the byte length of the
 * next message, which kui_socket_byte reads. Once over, kui_socket_code is the WebSocket close code, the HTTP status of a
 * refusal, or 0 when the network failed. kui_socket_send queues text and returns at once. Close
 * every connection, also one that is over. Headless runs stay offline as for requests. certificate is as for
 * kui_http_request, and code 1015 says that the server showed another one. */
int kui_socket_open(KuiApp app, const char *url, const char *headers, const char *certificate, int msg);
int kui_socket_state(KuiApp app, int id);
int kui_socket_code(KuiApp app, int id);
int kui_socket_failure(KuiApp app, int id);
int kui_socket_reason_byte(KuiApp app, int id, int index);
int kui_socket_next(KuiApp app, int id);
int kui_socket_byte(KuiApp app, int id, int index);
bool kui_socket_send(KuiApp app, int id, const char *text);
void kui_socket_close(KuiApp app, int id);
void kui_socket_shutdown(KuiApp app);

/* Listens on 127.0.0.1:port for one browser request (an OAuth redirect), answers it with
 * reply_html and posts msg. The request target ("/callback?code=...") is then readable. Port 0
 * takes a free port, which kui_loopback_port names. False when the port is taken. */
bool kui_loopback_start(KuiApp app, int port, int msg, const char *reply_html);
int kui_loopback_port(KuiApp app);
int kui_loopback_length(KuiApp app);
int kui_loopback_byte(KuiApp app, int index);
void kui_loopback_stop(KuiApp app);
/* Shows a sign-in page. iOS shows Apple's sheet, which takes the address that starts with scheme
 * and passes it to the app like an opened link. Other systems open the browser. */
bool kui_signin_open(KuiApp app, const char *url, const char *scheme);
/* A per-app cache folder (created on first use, ending in a slash), read byte by byte; -1 past the end. */
int kui_cache_dir_byte(const char *app_name, int index);
/* Whose cache folder keeps the pictures that come from the web. Call it before the first frame. */
void kui_image_cache_name(const char *app_name);
/* The header lines and the certificate, as for kui_http_request, that go with each picture under an address such as
 * "https://example.com/photos". A later call for the same address takes their place, and two empty texts end it. */
void kui_image_server(KuiApp app, const char *address, const char *headers, const char *certificate);
/* Whether the picture can be drawn: true for a file, and for an address once it is downloaded. */
bool kui_image_ready(KuiApp app, const char *path);
/* Persistent per-app data folder ending in a slash, with a documents subfolder. KUI_DATA_DIR
 * replaces the platform preference path, and `kestrel test` gives each test an empty one. -1 past the path end. */
int kui_data_dir_byte(const char *app_name, int index);
/* An image's accent tone for a header gradient (RGBA), darkened for white text; grey if unreadable. */
/* A named image with three consecutive 256-entry RGB lookup tables.
 * Refer to the result by its lut: key. Histogram 0 is luma, 1..3 are RGB. */
bool kui_image_lookup_source(KuiApp app, int slot, const char *path);
bool kui_image_lookup(KuiApp app, int slot, const double *values, int count);
int kui_image_bin(KuiApp app, const char *key, int channel, int bin);
void kui_image_lookup_release(KuiApp app, const char *key);
int kui_node_message(KuiApp app, KuiNode node);
uint32_t kui_image_accent_color(const char *path);
/* The folder that holds a packaged app's files, ending in a separator, read byte by byte; -1 past
 * the end. In a macOS bundle it is Contents/Resources, elsewhere the program's folder. */
int kui_package_dir_byte(int index);

/* App updates; kui/updates.kes is the API that apps use. kui_update_kind says how this copy was
 * installed, and so which file of a release replaces it. NONE is a copy that something else
 * updates or nothing can: a development build, an app store, Flatpak, Snap, or a phone. MANUAL is
 * one the app cannot replace, such as a .deb or a folder it may not write to. */
#define KUI_UPDATE_NONE 0
#define KUI_UPDATE_MAC_APP 1
#define KUI_UPDATE_WINDOWS_SETUP 2
#define KUI_UPDATE_APPIMAGE 3
#define KUI_UPDATE_FOLDER 4
#define KUI_UPDATE_MANUAL 5
int kui_update_kind(void);
/* Whether text carries this Ed25519 signature (128 hex digits) of the key (64 hex digits). */
bool kui_update_verify(const char *text, const char *signature, const char *key);
/* Checks a downloaded release against its SHA-512 (128 hex digits) and unpacks it next to the
 * installed copy, in the background; then posts msg. kui_update_state then says how it went. */
#define KUI_UPDATE_BUSY 1
#define KUI_UPDATE_READY 2
#define KUI_UPDATE_DAMAGED 3
#define KUI_UPDATE_FAILED 4
#define KUI_UPDATE_OLD_SYSTEM 5
bool kui_update_prepare(KuiApp app, const char *file, const char *sha512, int msg);
int kui_update_state(void);
/* Puts the prepared release in place and optionally starts it. Call it after kui_app_destroy and
 * exit soon after: on Windows the release's installer waits for this program to end. */
bool kui_update_install(bool relaunch);

/* One byte from the operating system's cryptographic random generator, or -1. */
int kui_secure_random_byte(void);

/* Secure storage for tokens and passwords; kui/secrets.kes is the API that apps use. A value belongs to
 * an app identifier and a name, both UTF-8, and the name must not be empty. An empty identifier means
 * this program's file name. Values go to the system store: the Keychain, DPAPI, libsecret or the Android
 * Keystore. Headless runs keep them in memory only. A store that is missing or refuses is an error, and
 * no platform falls back to plain text. */
bool kui_secret_write(const char *app, const char *name, const char *value);
/* Copies the value into a buffer that stays until the next kui_secret_read or kui_secret_clear. Returns
 * its length in bytes, -1 when the name has no value, or -2 when the store is unavailable or refuses.
 * The buffer is shared by the whole process, so read and clear from one thread. */
int kui_secret_read(const char *app, const char *name);
/* Reads what an earlier version of the app, written with Apple's own tools, left in the Keychain of an iPhone or a Mac,
 * and under a key of its preferences. They return as kui_secret_read does, and -1 elsewhere. */
int kui_earlier_secret(const char *service, const char *account);
int kui_earlier_preference(const char *key);
/* One byte of the value that kui_secret_read kept; 0 outside it. */
int kui_secret_byte(int index);
/* Wipes and frees the buffer that kui_secret_read kept. */
void kui_secret_clear(void);
/* Removes the value. Succeeds when the name has none. */
bool kui_secret_remove(const char *app, const char *name);

/* The active layout's text for a physical key (an SDL scancode), as UTF-8 bytes; -1 past the end.
 * modifiers adds 1 for Shift, 2 for Option or AltGr and 4 for Caps Lock. Keys that type nothing
 * give no bytes. Before a window opens, and in headless runs, the layout is US. */
int kui_key_character_byte(int scancode, int modifiers, int index);
/* True once the system changes its keyboard layout, until kui_keymap_accept. */
bool kui_keymap_changed(void);
void kui_keymap_accept(void);

/* One shared General MIDI instrument. Main-thread only. macOS plays its system sampler and
 * Windows its MIDI synthesizer. Other platforms, and a Windows host with no MIDI output, use a
 * small built-in synthesizer that models struck instruments and has no reverb. */
bool kui_midi_open(int program);
void kui_midi_note(int pitch, int velocity);
void kui_midi_silence(void);
void kui_midi_mix(int volume, int reverb);
void kui_midi_close(void);
/* macOS desktop services. Main-thread only. */
/* UTF-8 results are valid until the next text-producing call. */
int kui_mac_text_byte(int index);
int kui_mac_defaults_read(const char *key);
bool kui_mac_defaults_write(const char *key, const char *json);
bool kui_mac_layout_dirty(void);
int kui_mac_layout_select(const char *identifier);
int kui_mac_layout_names(void);
int kui_mac_layout_id(int index);
int kui_mac_layout_title(void);
int kui_mac_layout_key(int code);
int kui_mac_layout_character(int code, bool shift, bool option, bool capsLock);
/* Only observe the specified virtual keys while this app is active. */
void kui_mac_monitor(bool enabled);
void kui_mac_watch_key(int code);
int kui_mac_peak_count(void);
bool kui_mac_peak_key(int code);

/* Wake the event loop after a worker posts a message. */
void kui_wake(KuiApp app);
/* Asks the loop for a frame after some milliseconds; a negative number takes it back. The second gives the time
 * left, 0 once when it has come, and -1 when nothing was asked. */
void kui_app_frame_in(KuiApp app, double ms);
double kui_app_frame_due(KuiApp app);
/* The address of kk_wake, for a library that ends work on its own threads and only knows how to call a function. */
double kui_waker(void);
void kui_gpu_wait(KuiApp app);
int kui_draw_call_count(KuiApp app);
uint32_t kui_oklch(double lightness, double chroma, double hue, double alpha);
unsigned long long kui_render_allocations(KuiApp app);
double kui_last_layout_ms(KuiApp app);

/* For kui.testing. kui_test_prepare sets up a repeatable run without a window for the next app.
 * kui_test_event queues one line of the KUI_SCRIPT format, and kui_test_pending is true until the app
 * has read it. kui_test_nodes counts the nodes of the last frame, in tree order; the other calls read
 * the node at a position. After kui_test_serve(true), a request waits for kui_test_answer instead of
 * failing at once. A status of 0 stands for a network that failed. */
#define KUI_TEST_DEPTH 0
#define KUI_TEST_X 1
#define KUI_TEST_Y 2
#define KUI_TEST_WIDTH 3
#define KUI_TEST_HEIGHT 4
#define KUI_TEST_FOCUSED 5
#define KUI_TEST_DISABLED 6
#define KUI_TEST_SELECTED 7
#define KUI_TEST_REACHABLE 8
#define KUI_TEST_UNCOVERED 9
#define KUI_TEST_KEY 0
#define KUI_TEST_ROLE 1
#define KUI_TEST_LABEL 2
#define KUI_TEST_TEXT 3
void kui_test_prepare(void);
bool kui_test_event(KuiApp app, const char *line);
bool kui_test_pending(KuiApp app);
void kui_test_serve(bool on);
bool kui_test_answer(KuiApp app, int id, int status, const char *headers, const char *body);
/* The next picture that the engine wants from the web and a test has not seen yet, or 0; its window, and its
 * address byte by byte, -1 past the end. The body of its answer names a picture file. */
int kui_test_picture(void);
KuiApp kui_test_picture_window(int id);
int kui_test_picture_byte(int id, int index);
int kui_test_nodes(KuiApp app);
double kui_test_number(KuiApp app, int position, int what);
int kui_test_text_length(KuiApp app, int position, int what);
int kui_test_text_byte(KuiApp app, int position, int what, int index);

#ifdef __cplusplus
}
#endif

#endif
