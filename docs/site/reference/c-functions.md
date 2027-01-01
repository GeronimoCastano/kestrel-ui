---
hide:
  - toc
---

# C functions

The 688 functions in the public headers, with the comments from the source.
Read [C ABI](c-abi.md) first for handles, strings and ownership.

<!-- Written by tools/docs/engine_reference.py from engine/include/kui. Do not edit. -->

## App and window

### `kui_app_animating`

```c
bool kui_app_animating(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_bind_dom`

```c
void kui_app_bind_dom(KuiApp app, KuiDom *dom);
```

Declared in `kui.h`.

### `kui_app_bounces`

```c
void kui_app_bounces(KuiApp app, bool on);
```

Whether a finger pulls a list past its edges, as on iOS, where it is on. For tests.

Declared in `kui.h`.

### `kui_app_create`

```c
KuiApp kui_app_create(const char *title, int width, int height, int flags);
```

Declared in `kui.h`.

### `kui_app_create_agent`

```c
KuiApp kui_app_create_agent(const char *name);
```

A windowless event-driven process: no window, renderer, GPU or font atlas.

Declared in `kui.h`.

### `kui_app_create_with_font`

```c
KuiApp kui_app_create_with_font(const char *title, int width, int height, int flags, const char *font);
```

Declared in `kui.h`.

### `kui_app_destroy`

```c
void kui_app_destroy(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_event_pointer_id`

```c
uint32_t kui_app_event_pointer_id(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_frame_due`

```c
double kui_app_frame_due(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_frame_in`

```c
void kui_app_frame_in(KuiApp app, double ms);
```

Asks the loop for a frame after some milliseconds; a negative number takes it back. The second gives the time left, 0 once when it has come, and -1 when nothing was asked.

Declared in `kui.h`.

### `kui_app_frame_interval`

```c
double kui_app_frame_interval(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_from_value`

```c
KuiApp kui_app_from_value(int64_t value);
```

Declared in `kui.h`.

### `kui_app_guard_close`

```c
void kui_app_guard_close(KuiApp app, bool guarded);
```

While guarded, closing the window sends KUI\_EVENT\_CLOSE and leaves the app running, so that it can ask about unsaved work and then call kui\_app\_stop. macOS marks the close button.

Declared in `kui.h`.

### `kui_app_headless`

```c
bool kui_app_headless(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_height`

```c
int kui_app_height(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_is_agent`

```c
bool kui_app_is_agent(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_key`

```c
bool kui_app_key(KuiApp app, int key, int mods);
```

Declared in `kui.h`.

### `kui_app_keyboard`

```c
double kui_app_keyboard(KuiApp app);
```

How far the keyboard on the screen covers the window from below. The safe area leaves that out. iOS only.

Declared in `kui.h`.

### `kui_app_mirror`

```c
void kui_app_mirror(KuiApp app, bool on);
```

Turns the window around for a language that is written from right to left. The app builds the same tree. Every box moves to the other side, and the coordinates and arrow keys that the app reads stay as if it had not.

Declared in `kui.h`.

### `kui_app_multi_pointer`

```c
void kui_app_multi_pointer(KuiApp app, bool enabled);
```

Declared in `kui.h`.

### `kui_app_native_window`

```c
void *kui_app_native_window(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_post`

```c
void kui_app_post(KuiApp app, int msg, void *data);
```

Declared in `kui.h`.

### `kui_app_post_step`

```c
void kui_app_post_step(KuiApp app, int msg, int step);
```

Posts `msg` as an adjustment of a slider: +1 to increment, -1 to decrement (assistive technology's increment and decrement actions). kui\_event\_step reads it back; it is 0 for every other event.

Declared in `kui.h`.

### `kui_app_present_mode`

```c
int kui_app_present_mode(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_reduced_motion`

```c
bool kui_app_reduced_motion(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_refresh_rate`

```c
int kui_app_refresh_rate(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_request_close`

```c
void kui_app_request_close(KuiApp app);
```

Closes the app as its close button does: at once, or by asking a guarded app.

Declared in `kui.h`.

### `kui_app_running`

```c
bool kui_app_running(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_safe_bottom`

```c
double kui_app_safe_bottom(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_safe_left`

```c
double kui_app_safe_left(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_safe_right`

```c
double kui_app_safe_right(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_safe_top`

```c
double kui_app_safe_top(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_scale`

```c
double kui_app_scale(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_set_app_icon`

```c
void kui_app_set_app_icon(KuiApp app, const char *path);
```

Declared in `kui.h`.

### `kui_app_set_chrome`

```c
void kui_app_set_chrome(KuiApp app, int titlebar_visible, uint32_t bar_color, uint32_t text_color);
```

Native window chrome. Colors are 0xRRGGBBAA.

Declared in `kui.h`.

### `kui_app_set_font_smoothing`

```c
void kui_app_set_font_smoothing(KuiApp app, bool enabled);
```

Whether macOS text is drawn with font smoothing, which thickens it as native apps and browsers do by default. Off draws the plain glyph outlines, as CSS `-webkit-font-smoothing: antialiased`. Other platforms always draw the plain outlines.

Declared in `kui.h`.

### `kui_app_set_fullscreen`

```c
bool kui_app_set_fullscreen(KuiApp app, bool fullscreen);
```

Declared in `kui.h`.

### `kui_app_set_key_handler`

```c
void kui_app_set_key_handler(KuiApp app, KuiKeyHandler handler);
```

Declared in `kui.h`.

### `kui_app_set_light_adapt`

```c
void kui_app_set_light_adapt(KuiApp app, bool enabled);
```

Declared in `kui.h`.

### `kui_app_set_light_theme`

```c
void kui_app_set_light_theme(KuiApp app, bool enabled);
```

Declared in `kui.h`.

### `kui_app_set_line_height_rounding`

```c
void kui_app_set_line_height_rounding(KuiApp app, bool enabled);
```

Declared in `kui.h`.

### `kui_app_set_present_mode`

```c
bool kui_app_set_present_mode(KuiApp app, int mode);
```

Declared in `kui.h`.

### `kui_app_set_reduced_motion`

```c
void kui_app_set_reduced_motion(KuiApp app, bool enabled);
```

Declared in `kui.h`.

### `kui_app_set_safe_area`

```c
void kui_app_set_safe_area(KuiApp app, double top, double right, double bottom, double left);
```

Declared in `kui.h`.

### `kui_app_set_target_hz`

```c
bool kui_app_set_target_hz(KuiApp app, int hz);
```

Declared in `kui.h`.

### `kui_app_set_titlebar_style`

```c
void kui_app_set_titlebar_style(KuiApp app, int style);
```

Declared in `kui.h`.

### `kui_app_set_window_buttons`

```c
void kui_app_set_window_buttons(KuiApp app, double first_x, double center_y, double spacing);
```

Puts the standard window buttons on a line of the app's own title bar: the first button's centre, the shared centre line, and the distance between centres.

Declared in `kui.h`.

### `kui_app_shortcut`

```c
void kui_app_shortcut(KuiApp app, int key, int mods, int msg);
```

Declared in `kui.h`.

### `kui_app_stop`

```c
void kui_app_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_system_theme`

```c
int kui_app_system_theme(KuiApp app);
```

The system's appearance setting: 0 unknown, 1 light, 2 dark. A change arrives as a resize event. kui\_app\_system\_theme\_set stands in for the system's setting; 0 ends that.

Declared in `kui.h`.

### `kui_app_system_theme_set`

```c
void kui_app_system_theme_set(KuiApp app, int theme);
```

Declared in `kui.h`.

### `kui_app_target_hz`

```c
int kui_app_target_hz(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_tick`

```c
void kui_app_tick(KuiApp app, double dt_ms);
```

Advances the clock by dt\_ms. A loop that never calls this has its clock advanced by kui\_app\_wait\_frame, in real time.

Declared in `kui.h`.

### `kui_app_time`

```c
double kui_app_time(KuiApp app);
```

Monotonic milliseconds, independent of the manually advanced animation clock.

Declared in `kui.h`.

### `kui_app_timer_cancel`

```c
void kui_app_timer_cancel(KuiApp app, int timer_id);
```

Declared in `kui.h`.

### `kui_app_timer_every`

```c
int kui_app_timer_every(KuiApp app, double interval_ms, int msg);
```

Repeating coalescing timer on the app event loop. interval\_ms must be finite and positive. Returns a nonzero id, or zero for invalid input or a full 32-slot table.

Declared in `kui.h`.

### `kui_app_titlebar_style`

```c
int kui_app_titlebar_style(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_touch2_down`

```c
void kui_app_touch2_down(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_app_touch2_move`

```c
void kui_app_touch2_move(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_app_touch2_up`

```c
void kui_app_touch2_up(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_app_touch_down`

```c
void kui_app_touch_down(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_app_touch_move`

```c
void kui_app_touch_move(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_app_touch_up`

```c
void kui_app_touch_up(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_app_wait_event`

```c
bool kui_app_wait_event(KuiApp app);
```

Blocks until an event, due timer or posted work is available.

Declared in `kui.h`.

### `kui_app_wait_frame`

```c
void kui_app_wait_frame(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_width`

```c
int kui_app_width(KuiApp app);
```

Declared in `kui.h`.

### `kui_app_words`

```c
void kui_app_words(KuiApp app, const char *words);
```

The words that the engine shows itself, such as Cancel in a system dialog and the items of a Mac app's menus. Each line of `words` is the English text, a tab and what to say instead. An empty string goes back to English. Call it when the language changes, not in every frame.

Declared in `kui.h`.

## Nodes

### `kui_node`

```c
KuiNode kui_node(KuiApp app, int kind, KuiNode parent, const char *key);
```

Declared in `kui.h`.

### `kui_node_active_scope`

```c
void kui_node_active_scope(KuiApp app, KuiNode node, const char *key);
```

Declared in `kui.h`.

### `kui_node_animate`

```c
void kui_node_animate(KuiApp app, KuiNode node, int prop, double from, double to, double duration_ms, int repeat);
```

Declared in `kui.h`.

### `kui_node_animate_eased`

```c
void kui_node_animate_eased(KuiApp app, KuiNode node, int prop, double from, double to, double duration_ms, int repeat, int easing);
```

Declared in `kui.h`.

### `kui_node_animating`

```c
bool kui_node_animating(KuiApp app, KuiNode node, int prop);
```

Declared in `kui.h`.

### `kui_node_at`

```c
KuiNode kui_node_at(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_node_bind_dom_style`

```c
bool kui_node_bind_dom_style(KuiApp app, KuiDom *dom, const char *key, KuiDomNode *node, const char *css_property, int property);
```

Declared in `kui.h`.

### `kui_node_bind_dom_style_transition`

```c
bool kui_node_bind_dom_style_transition(KuiApp app, KuiDom *dom, const char *key, KuiDomNode *node, const char *css_property, int property, double duration_ms, int easing);
```

Declared in `kui.h`.

### `kui_node_bind_dom_text`

```c
bool kui_node_bind_dom_text(KuiApp app, const char *key, KuiDomNode *node);
```

Bind a Kestrel text/button node key to a retained DOM node. The frame copies the DOM textContent into the node before layout.

Declared in `kui.h`.

### `kui_node_cancel_animation`

```c
void kui_node_cancel_animation(KuiApp app, KuiNode node, int prop);
```

Declared in `kui.h`.

### `kui_node_caret`

```c
void kui_node_caret(KuiApp app, KuiNode node, int index, bool visible);
```

Declared in `kui.h`.

### `kui_node_class`

```c
void kui_node_class(KuiApp app, KuiNode node, int class_id);
```

Declared in `kui.h`.

### `kui_node_clear_dom_bindings`

```c
void kui_node_clear_dom_bindings(KuiApp app);
```

Declared in `kui.h`.

### `kui_node_color`

```c
void kui_node_color(KuiApp app, KuiNode node, int prop, uint32_t rgba);
```

Declared in `kui.h`.

### `kui_node_contains`

```c
bool kui_node_contains(KuiApp app, KuiNode node, double x, double y);
```

True when (x, y) lies inside the node's own box, including parts no child covers. kui\_node\_at returns the nearest interactive node instead, which can be an ancestor of the node being asked about.

Declared in `kui.h`.

### `kui_node_cursor_image`

```c
void kui_node_cursor_image(KuiApp app, KuiNode node, const char *path, double hotspot_x, double hotspot_y);
```

Declared in `kui.h`.

### `kui_node_f32`

```c
void kui_node_f32(KuiApp app, KuiNode node, int prop, double value);
```

Declared in `kui.h`.

### `kui_node_find`

```c
KuiNode kui_node_find(KuiApp app, const char *key);
```

Finds a unique nonempty key in the current tree; ambiguous keys return 0.

Declared in `kui.h`.

### `kui_node_flag`

```c
void kui_node_flag(KuiApp app, KuiNode node, int flag, bool on);
```

Declared in `kui.h`.

### `kui_node_focus_scope`

```c
void kui_node_focus_scope(KuiApp app, KuiNode node, const char *key);
```

Declared in `kui.h`.

### `kui_node_focus_visible`

```c
bool kui_node_focus_visible(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_font_features`

```c
void kui_node_font_features(KuiApp app, KuiNode node, const char *features);
```

OpenType features for the text of the node, as in CSS: "calt" 0, "ss01".

Declared in `kui.h`.

### `kui_node_formula`

```c
bool kui_node_formula(KuiApp app, KuiNode node, const char *tex, double size, int family, bool display);
```

A formula for a KUI\_PATH node, once kui\_math\_keep has it. It sets the size of the node.

Declared in `kui.h`.

### `kui_node_from_value`

```c
KuiNode kui_node_from_value(int64_t value);
```

Declared in `kui.h`.

### `kui_node_get_f32`

```c
double kui_node_get_f32(KuiApp app, KuiNode node, int prop);
```

Reads back a numeric property a node was given, which is how a test checks that a property reached the style at all. Ancestor-style properties such as focus scopes are not reported here.

Declared in `kui.h`.

### `kui_node_h`

```c
double kui_node_h(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_hint`

```c
void kui_node_hint(KuiApp app, KuiNode node, const char *hint);
```

Declared in `kui.h`.

### `kui_node_hover_except`

```c
void kui_node_hover_except(KuiApp app, KuiNode node, const char *key);
```

Turns the node's hover state off while the pointer is over the node keyed `key`.

Declared in `kui.h`.

### `kui_node_hover_scope`

```c
void kui_node_hover_scope(KuiApp app, KuiNode node, const char *key);
```

Declared in `kui.h`.

### `kui_node_hover_state`

```c
bool kui_node_hover_state(KuiApp app, KuiNode node);
```

Whether the node is in its hovered \*state\*, which for a scoped node means the pointer is anywhere in its scope — the question `kui\_node\_is\_hovered` does not answer, since that one walks the pointer's own chain. Pair it with `kui\_node\_hover\_except` to test the nearer rule that overrides a scope.

Declared in `kui.h`.

### `kui_node_i32`

```c
void kui_node_i32(KuiApp app, KuiNode node, int prop, int value);
```

Declared in `kui.h`.

### `kui_node_image`

```c
void kui_node_image(KuiApp app, KuiNode node, const char *path, int fit);
```

Declared in `kui.h`.

### `kui_node_is_focused`

```c
bool kui_node_is_focused(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_is_hovered`

```c
bool kui_node_is_hovered(KuiApp app, const char *key);
```

Declared in `kui.h`.

### `kui_node_is_pressed`

```c
bool kui_node_is_pressed(KuiApp app, const char *key);
```

Declared in `kui.h`.

### `kui_node_key_at`

```c
KuiNode kui_node_key_at(KuiApp app, const char *key, int index);
```

Declared in `kui.h`.

### `kui_node_key_count`

```c
int kui_node_key_count(KuiApp app, const char *key);
```

Every node whose key is `key`, in tree order. A CSS rule applies to the whole class of elements that match it, so a key can name that set where kui\_node\_find answers only a single node: `count` gives the size and `index` (0..count-1) the node. A key no node carries counts zero.

Declared in `kui.h`.

### `kui_node_key_focused`

```c
bool kui_node_key_focused(KuiApp app, const char *key);
```

Whether any node with this key is focused: the `:focus` question asked of a key's whole set.

Declared in `kui.h`.

### `kui_node_key_is`

```c
bool kui_node_key_is(KuiApp app, KuiNode node, const char *key);
```

Declared in `kui.h`.

### `kui_node_key_text`

```c
const char *kui_node_key_text(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_keyframes`

```c
void kui_node_keyframes(KuiApp app, KuiNode node, int prop, const double *values, int count, double duration_ms, int repeat, int easing);
```

Declared in `kui.h`.

### `kui_node_keyframes_color`

```c
void kui_node_keyframes_color(KuiApp app, KuiNode node, int prop, const double *values, int count, double duration_ms, int repeat, int easing);
```

Declared in `kui.h`.

### `kui_node_keyframes_color_timed`

```c
void kui_node_keyframes_color_timed(KuiApp app, KuiNode node, int prop, const double *values, int count, double duration_ms, const double *timing, int timing_count);
```

Declared in `kui.h`.

### `kui_node_keyframes_timed`

```c
void kui_node_keyframes_timed(KuiApp app, KuiNode node, int prop, const double *values, int count, double duration_ms, const double *timing, int timing_count);
```

Declared in `kui.h`.

### `kui_node_kind`

```c
int kui_node_kind(KuiApp app, KuiNode node);
```

The node's kind (KUI\_BOX, KUI\_INPUT, ...), so a framework can decide which nodes edit text.

Declared in `kui.h`.

### `kui_node_label`

```c
void kui_node_label(KuiApp app, KuiNode node, const char *label);
```

Declared in `kui.h`.

### `kui_node_label_for`

```c
void kui_node_label_for(KuiApp app, KuiNode node, const char *key);
```

HTML `\<label for>`: a press on this node, or inside it, focuses the node with this key.

Declared in `kui.h`.

### `kui_node_max_scroll_x`

```c
double kui_node_max_scroll_x(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_max_scroll_y`

```c
double kui_node_max_scroll_y(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_message`

```c
int kui_node_message(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_msg`

```c
void kui_node_msg(KuiApp app, KuiNode node, int msg_id);
```

Declared in `kui.h`.

### `kui_node_multiline`

```c
bool kui_node_multiline(KuiApp app, KuiNode node);
```

Whether a text field takes several lines, as KUI\_FLAG\_MULTILINE set it.

Declared in `kui.h`.

### `kui_node_paint`

```c
void kui_node_paint(KuiApp app, KuiNode node, const char *spec);
```

Paints a CSS gradient stack over the node's border box, under its border and children. The spec is the text format documented in engine/src/paint.c: a tile line, then one line per gradient layer with any number of stops. Returns 0 stops or a bad spec by painting nothing.

Declared in `kui.h`.

### `kui_node_parent`

```c
KuiNode kui_node_parent(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_path_line`

```c
bool kui_node_path_line(KuiApp app, KuiNode node, double x0, double y0, double x1, double y1, double radius);
```

Local strokes share one retained node and a bounded per-frame arena.

Declared in `kui.h`.

### `kui_node_preedit`

```c
void kui_node_preedit(KuiApp app, KuiNode node, const char *text, int caret);
```

Declared in `kui.h`.

### `kui_node_reparent`

```c
bool kui_node_reparent(KuiApp app, KuiNode child, KuiNode new_parent);
```

Declared in `kui.h`.

### `kui_node_reveal`

```c
void kui_node_reveal(KuiApp app, const char *key);
```

Scrolls the containers around the node with this key as little as shows it, as Tab does for the focus.

Declared in `kui.h`.

### `kui_node_role`

```c
void kui_node_role(KuiApp app, KuiNode node, const char *role);
```

Declared in `kui.h`.

### `kui_node_scroll_pull`

```c
double kui_node_scroll_pull(KuiApp app, KuiNode node);
```

How far a finger pulls a scroll node down past its top, as it shows, in points. Only iOS lets it.

Declared in `kui.h`.

### `kui_node_scroll_y`

```c
double kui_node_scroll_y(KuiApp app, KuiNode node);
```

The vertical offset a scroll container has in the next frame. It counts the input handled since the last frame and the next step of a wheel notch, so an app can build the rows that frame shows.

Declared in `kui.h`.

### `kui_node_secure`

```c
void kui_node_secure(KuiApp app, KuiNode node, bool secure);
```

Declared in `kui.h`.

### `kui_node_selection`

```c
void kui_node_selection(KuiApp app, KuiNode node, int start, int end);
```

Declared in `kui.h`.

### `kui_node_shape`

```c
bool kui_node_shape(KuiApp app, KuiNode node, const char *data, double stroke_width);
```

Fills and strokes SVG path data in a KUI\_PATH node, in the node's own points. The fill is KUI\_PROP\_FILL and the stroke KUI\_PROP\_BORDER\_COLOR; ends and corners are round. The points can change every frame, since no texture is made. False means the data holds no path, or the frame's shapes are full.

Declared in `kui.h`.

### `kui_node_svg`

```c
void kui_node_svg(KuiApp app, KuiNode node, const char *markup, int fit);
```

Draws an SVG document held in memory. The engine parses and caches it by content, so the markup has no size limit and an icon reused by many nodes is parsed once. `fit` is KUI\_PROP\_IMAGE\_FIT.

Declared in `kui.h`.

### `kui_node_svg_color`

```c
void kui_node_svg_color(KuiApp app, KuiNode node, const char *markup, unsigned int color, int fit);
```

The same, with `currentColor` replaced by colour. The substitution is cached per document and colour, so a view that rebuilds its tree every frame does not rewrite multi-kilobyte markup — that cost 284 ms a frame on ten 3.8 KB icons before it was cached.

Declared in `kui.h`.

### `kui_node_svg_filter`

```c
void kui_node_svg_filter(KuiApp app, KuiNode node, const char *markup);
```

Attach an SVG filter element (or an SVG document carrying one) to the node.

Declared in `kui.h`.

### `kui_node_text`

```c
void kui_node_text(KuiApp app, KuiNode node, const char *utf8);
```

Declared in `kui.h`.

### `kui_node_text_span`

```c
void kui_node_text_span(KuiApp app, KuiNode node, const KuiTextSpan *span);
```

Appends a span to the node's text. Spans beyond KUI\_TEXT\_SPAN\_CAP are dropped.

Declared in `kui.h`.

### `kui_node_tooltip`

```c
void kui_node_tooltip(KuiApp app, KuiNode node, const char *text);
```

Declared in `kui.h`.

### `kui_node_transition`

```c
void kui_node_transition(KuiApp app, KuiNode node, int prop, double to, double duration_ms, int easing);
```

Declared in `kui.h`.

### `kui_node_transitioning`

```c
bool kui_node_transitioning(KuiApp app, KuiNode node);
```

Whether a box transition still moves the node. A caller that keeps native controls on screen until a slide ends asks this each frame; the answer is the state after the last transition pass.

Declared in `kui.h`.

### `kui_node_triangle`

```c
void kui_node_triangle(KuiApp app, KuiNode node, double x0, double y0, double x1, double y1, double x2, double y2);
```

Declared in `kui.h`.

### `kui_node_under`

```c
KuiNode kui_node_under(KuiApp app, double x, double y);
```

The topmost painted node under (x, y), as a browser's elementFromPoint: a plain box counts, where kui\_node\_at climbs to the nearest interactive ancestor.

Declared in `kui.h`.

### `kui_node_value`

```c
int64_t kui_node_value(KuiNode node);
```

Declared in `kui.h`.

### `kui_node_value_text`

```c
void kui_node_value_text(KuiApp app, KuiNode node, const char *value);
```

What a screen reader says for the control's current value: "40%" on a slider. The name stays the label.

Declared in `kui.h`.

### `kui_node_vector`

```c
void kui_node_vector(KuiApp app, KuiNode node, double x0, double y0, double x1, double y1, double radius);
```

Declared in `kui.h`.

### `kui_node_viewport_y`

```c
double kui_node_viewport_y(KuiApp app, KuiNode node);
```

Viewport Y after ancestor scrolling and before transforms; unlike kui\_node\_y this is not unscrolled.

Declared in `kui.h`.

### `kui_node_w`

```c
double kui_node_w(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_x`

```c
double kui_node_x(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_node_y`

```c
double kui_node_y(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

## Events

### `kui_event_activated`

```c
bool kui_event_activated(KuiApp app);
```

True when this event activated kui\_event\_node, even with no message ID.

Declared in `kui.h`.

### `kui_event_clicks`

```c
int kui_event_clicks(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_data`

```c
void *kui_event_data(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_dx`

```c
double kui_event_dx(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_dy`

```c
double kui_event_dy(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_http`

```c
int kui_event_http(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_is`

```c
bool kui_event_is(KuiApp app, int kind);
```

Declared in `kui.h`.

### `kui_event_key`

```c
int kui_event_key(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_kind`

```c
int kui_event_kind(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_missed`

```c
int kui_event_missed(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_modifiers`

```c
int kui_event_modifiers(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_mods`

```c
int kui_event_mods(KuiApp app);
```

The KUI\_MOD\_ bits held during the event, and those of them held on the right side of the keyboard.

Declared in `kui.h`.

### `kui_event_msg`

```c
int kui_event_msg(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_msg_is`

```c
bool kui_event_msg_is(KuiApp app, int msg_id);
```

Declared in `kui.h`.

### `kui_event_node`

```c
KuiNode kui_event_node(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_poll`

```c
bool kui_event_poll(KuiApp app, double timeout_ms);
```

Events. Poll returns false when the timeout expires with no event. A negative timeout waits for the next event with no deadline; pass it only when no timer is pending.

Declared in `kui.h`.

### `kui_event_preedit_caret`

```c
int kui_event_preedit_caret(KuiApp app);
```

UTF-8 byte position of the IME caret within event\_text.

Declared in `kui.h`.

### `kui_event_press_focus`

```c
KuiNode kui_event_press_focus(KuiApp app);
```

Focus before the current press applied its default action.

Declared in `kui.h`.

### `kui_event_primary`

```c
bool kui_event_primary(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_repeat`

```c
bool kui_event_repeat(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_resolve`

```c
void kui_event_resolve(KuiApp app, bool prevent);
```

Declared in `kui.h`.

### `kui_event_right_mods`

```c
int kui_event_right_mods(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_routing`

```c
void kui_event_routing(KuiApp app, bool enabled);
```

Opt in before polling. Resolve the current event once after capture and bubbling.

Declared in `kui.h`.

### `kui_event_scale`

```c
double kui_event_scale(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_scancode`

```c
int kui_event_scancode(KuiApp app);
```

Physical SDL key position (zero if unavailable) and OS auto-repeat.

Declared in `kui.h`.

### `kui_event_scroll_momentum`

```c
int kui_event_scroll_momentum(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_scroll_phase`

```c
int kui_event_scroll_phase(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_scroll_precise`

```c
bool kui_event_scroll_precise(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_scroll_px`

```c
double kui_event_scroll_px(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_scroll_py`

```c
double kui_event_scroll_py(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_shift`

```c
bool kui_event_shift(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_step`

```c
int kui_event_step(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_text_byte`

```c
int kui_event_text_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_event_text_len`

```c
int kui_event_text_len(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_time_ms`

```c
double kui_event_time_ms(KuiApp app);
```

Input timing, for resampling scroll input to the display as browsers do. Both are milliseconds on one clock: when the platform saw the current event, and now. Headless runs use the app clock.

Declared in `kui.h`.

### `kui_event_timer`

```c
int kui_event_timer(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_window`

```c
KuiApp kui_event_window(KuiApp owner);
```

Declared in `kui.h`.

### `kui_event_x`

```c
double kui_event_x(KuiApp app);
```

Declared in `kui.h`.

### `kui_event_y`

```c
double kui_event_y(KuiApp app);
```

Declared in `kui.h`.

## Native controls

### `kui_native_alert`

```c
int kui_native_alert(KuiApp app, const char *title, const char *message, const char *buttons);
```

Declared in `kui.h`.

### `kui_native_button`

```c
bool kui_native_button(KuiApp app, const char *key, const char *symbol, const char *label, int style, uint32_t tint, int msg);
```

A platform button drawn over the layout node named by key. Each frame it takes that node's position and size, and a tap posts msg as a worker event. A non-empty symbol is an SF Symbol name and draws that icon. An empty symbol makes a text button titled label. style 0 is clear glass: an icon keeps the system glyph colour and ignores tint, and a title takes tint. style 1 is a prominent capsule filled with tint, with a white glyph or title. Returns false where there is no native button, when the symbol is unknown, or when a text button has no label; the caller draws its own. Call it between kui\_frame\_begin and kui\_frame\_end.

Declared in `kui.h`.

### `kui_native_button_group`

```c
bool kui_native_button_group(KuiApp app, const char *key, const char *symbols, const char *labels, uint32_t tint, int first_msg, int step);
```

A native glass capsule containing icon buttons over the named layout node. symbols and labels are newline-separated lists of equal length (1 to 8). Button i posts first\_msg + i \* step. Returns false when unavailable or invalid so the caller can draw its own controls. Request each frame.

Declared in `kui.h`.

### `kui_native_color`

```c
int kui_native_color(KuiApp app, unsigned int initial);
```

Declared in `kui.h`.

### `kui_native_control_available`

```c
bool kui_native_control_available(KuiApp app, int control);
```

Declared in `kui.h`.

### `kui_native_date_picker`

```c
bool kui_native_date_picker(KuiApp app, const char *key, int mode, int date, int time, int msg);
```

A native wheel date or time picker over the layout node named by key, sized to that node. A date is yyyymmdd and a time is hhmm (0 to 2359), read in the Gregorian calendar and the device's local time zone. Pass 0 for the part the mode does not use. Each frame the app passes the value it wants. The picker moves to that value only when it differs from the value passed last frame, so a spin the user has made is not undone by an unchanged frame. A user change posts msg as a worker event; read the new value with kui\_native\_date\_value or kui\_native\_time\_value. Wheels need about 216 points of height. Returns false, with kui\_native\_error set, for an unknown mode, an invalid date or time, a local time that does not exist on that day, or a platform with no native picker. Call it between kui\_frame\_begin and kui\_frame\_end.

Declared in `kui.h`.

### `kui_native_date_value`

```c
int kui_native_date_value(KuiApp app, const char *key);
```

The day the picker shows, as yyyymmdd, or -1 when key names no picker or its mode has no day.

Declared in `kui.h`.

### `kui_native_error`

```c
const char *kui_native_error(KuiApp app);
```

Declared in `kui.h`.

### `kui_native_error_byte`

```c
int kui_native_error_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_native_error_length`

```c
int kui_native_error_length(KuiApp app);
```

The same text, for callers that read bytes.

Declared in `kui.h`.

### `kui_native_glass`

```c
bool kui_native_glass(KuiApp app, const char *title, const char *body);
```

Declared in `kui.h`.

### `kui_native_glass_cluster`

```c
bool kui_native_glass_cluster(KuiApp app, const char *first, const char *second, int style, uint32_t tint, double corner_radius, double spacing);
```

Declared in `kui.h`.

### `kui_native_glass_selection`

```c
int kui_native_glass_selection(KuiApp app);
```

Declared in `kui.h`.

### `kui_native_glass_styled`

```c
bool kui_native_glass_styled(KuiApp app, const char *title, const char *body, int style, uint32_t tint, double corner_radius, bool interactive);
```

Declared in `kui.h`.

### `kui_native_haptic`

```c
bool kui_native_haptic(KuiApp app, int style);
```

Declared in `kui.h`.

### `kui_native_list`

```c
int kui_native_list(KuiApp app, const char *title, const char *items, int initial);
```

Declared in `kui.h`.

### `kui_native_menu`

```c
bool kui_native_menu(KuiApp app, const char *key, const char *items);
```

The system's menu for a keyed node, whether that is a native button or one the app draws. `items` has a line for each entry: the message it posts, its marks, an SF Symbol or nothing, and its name, with | between them. The marks are d for one that destroys, c for one that is chosen and o for one that is off. A native button with a menu opens it itself. False without such menus, so the caller draws its own. Request it on each frame. iOS only.

Declared in `kui.h`.

### `kui_native_menu_add`

```c
bool kui_native_menu_add(KuiApp app, const char *menu, const char *item, int key, int mods, int msg);
```

Native application menu on macOS and Windows; other platforms return false. Two menu names mark a place instead of a title. "App" is the macOS application menu and File on Windows. "About" is the place under the application menu's About item, and Help on Windows.

Declared in `kui.h`.

### `kui_native_menu_clear`

```c
void kui_native_menu_clear(KuiApp app);
```

Declared in `kui.h`.

### `kui_native_menu_open`

```c
bool kui_native_menu_open(KuiApp app, const char *key);
```

Opens the menu of a node that the app draws. False when the last frame gave it none.

Declared in `kui.h`.

### `kui_native_notify`

```c
bool kui_native_notify(KuiApp app, const char *title, const char *body, const char *link, const char *key, double at, int days);
```

Shows a message outside the app's window, now or at a time in Unix seconds. A tap opens `link` through KUI\_EVENT\_OPEN. A message with the same key takes the place of the earlier one. With `days` 1 or 7 it comes back every day or every week, whenever the clock shows the time of `at`; 0 shows it once.

Declared in `kui.h`.

### `kui_native_notify_allowed`

```c
int kui_native_notify_allowed(KuiApp app, bool ask);
```

Whether the app may show messages. With `ask` the system puts the question to a person who has not answered it yet. The answer is "yes", "no" or, without `ask`, "open" while nobody asked.

Declared in `kui.h`.

### `kui_native_notify_cancel`

```c
bool kui_native_notify_cancel(KuiApp app, const char *key);
```

Takes back a message that waits or still shows.

Declared in `kui.h`.

### `kui_native_picker`

```c
int kui_native_picker(KuiApp app, const char *title, const char *items, int initial);
```

Declared in `kui.h`.

### `kui_native_popup_menu`

```c
int kui_native_popup_menu(KuiApp app, const char *items, int x, int y);
```

Declared in `kui.h`.

### `kui_native_question`

```c
bool kui_native_question(KuiApp app, const char *key, const char *title, const char *about, bool field, const char *value, const char *hint, const char *buttons);
```

The system's alert, open from the first frame that asks for it to the first that does not. Unlike kui\_native\_alert it does not wait, so the app draws on behind it. `buttons` has a line for each: the message it posts as a press, its marks and its name, with | between them. The marks are c for the one that changes nothing and d for one that destroys something. With `field` it has a line to write in, which starts with `value`. Pressing a button closes the alert, and it stays closed until a frame has left it out. Returns false where the system has none.

Declared in `kui.h`.

### `kui_native_question_byte`

```c
int kui_native_question_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_native_question_length`

```c
int kui_native_question_length(KuiApp app);
```

The same text for a language that cannot borrow a C string: its bytes, and one of them from 0 to 255.

Declared in `kui.h`.

### `kui_native_question_text`

```c
const char *kui_native_question_text(KuiApp app);
```

What the alert's field says now, or what it said when the last button was pressed.

Declared in `kui.h`.

### `kui_native_scroll`

```c
bool kui_native_scroll(KuiApp app, const char *key, int flags);
```

Declared in `kui.h`.

### `kui_native_scroll_offset`

```c
double kui_native_scroll_offset(KuiApp app, const char *key);
```

The vertical offset of a native scroll region, past its edges while it rubber-bands; 0 if none.

Declared in `kui.h`.

### `kui_native_sheet`

```c
bool kui_native_sheet(KuiApp app, const char *title, const char *body);
```

Declared in `kui.h`.

### `kui_native_switch`

```c
bool kui_native_switch(KuiApp app, const char *key, bool on, uint32_t tint, int msg);
```

A native on/off switch, centred on the layout node named by key. The switch keeps its platform size and ignores the node's size. Each frame the app passes the state it wants. The switch moves to that state only when the passed state differs from the one passed last frame, so a tap the user has made is not undone by an unchanged frame. tint colours it while it is on, and 0 keeps the colour of the system. A user change posts msg as a press. Returns false, with kui\_native\_error set, for a key with no node, in headless mode, or on a platform with no native switch. Call it between kui\_frame\_begin and kui\_frame\_end.

Declared in `kui.h`.

### `kui_native_tabbar_height`

```c
int kui_native_tabbar_height(KuiApp app);
```

Declared in `kui.h`.

### `kui_native_tabbar_hide`

```c
void kui_native_tabbar_hide(KuiApp app);
```

Declared in `kui.h`.

### `kui_native_tabbar_show`

```c
bool kui_native_tabbar_show(KuiApp app, const char *items, int selected);
```

Declared in `kui.h`.

### `kui_native_tabs`

```c
int kui_native_tabs(KuiApp app, const char *title, const char *items, int initial);
```

Declared in `kui.h`.

### `kui_native_text`

```c
void kui_native_text(KuiApp app, bool on);
```

Lets the system's own text controls edit the fields of an app that takes KUI\_EVENT\_TEXT\_EDIT. Only iOS has them.

Declared in `kui.h`.

### `kui_native_text_edits`

```c
bool kui_native_text_edits(KuiApp app);
```

Whether the system edits the field with the keyboard now. Typing and its keys are then not for the app.

Declared in `kui.h`.

### `kui_native_time_value`

```c
int kui_native_time_value(KuiApp app, const char *key);
```

The time the picker shows, as hhmm, or -1 when key names no picker or its mode has no time.

Declared in `kui.h`.

### `kui_native_toggle`

```c
int kui_native_toggle(KuiApp app, const char *title, const char *message, int initial);
```

Declared in `kui.h`.

### `kui_native_window_material`

```c
bool kui_native_window_material(KuiApp app, int material);
```

Declared in `kui.h`.

## Database

### `kui_db_bind_int`

```c
void kui_db_bind_int(KuiDb db, double value);
```

Declared in `kui.h`.

### `kui_db_bind_null`

```c
void kui_db_bind_null(KuiDb db);
```

Declared in `kui.h`.

### `kui_db_bind_real`

```c
void kui_db_bind_real(KuiDb db, double value);
```

Declared in `kui.h`.

### `kui_db_bind_text`

```c
void kui_db_bind_text(KuiDb db, const char *text, double length);
```

Values for the next kui\_db\_exec or kui\_db\_query on this connection. That call consumes them whether it succeeds or fails. The ABI carries integers as doubles, so an integer must lie in -(2^53 - 1) to 2^53 - 1; a larger one could round to a neighbour and is refused. length is the text's in bytes, and text that ends before it holds a zero byte and is refused too.

Declared in `kui.h`.

### `kui_db_close`

```c
void kui_db_close(KuiDb db);
```

Declared in `kui.h`.

### `kui_db_close_default`

```c
void kui_db_close_default(void);
```

Declared in `kui.h`.

### `kui_db_error_byte`

```c
int kui_db_error_byte(KuiDb db, int index);
```

Declared in `kui.h`.

### `kui_db_error_len`

```c
int kui_db_error_len(KuiDb db);
```

The SQLite message of the last failed kui\_db\_exec or kui\_db\_query on this connection, or empty after a success.

Declared in `kui.h`.

### `kui_db_exec`

```c
int kui_db_exec(KuiDb db, const char *sql);
```

Declared in `kui.h`.

### `kui_db_exec_default`

```c
int kui_db_exec_default(const char *sql);
```

Declared in `kui.h`.

### `kui_db_from_value`

```c
KuiDb kui_db_from_value(int64_t value);
```

Declared in `kui.h`.

### `kui_db_get_int`

```c
int kui_db_get_int(KuiDb db, const char *key, int fallback);
```

Declared in `kui.h`.

### `kui_db_get_int_default`

```c
int kui_db_get_int_default(const char *key, int fallback);
```

Declared in `kui.h`.

### `kui_db_get_text_byte`

```c
int kui_db_get_text_byte(KuiDb db, const char *key, int index);
```

Declared in `kui.h`.

### `kui_db_get_text_byte_default`

```c
int kui_db_get_text_byte_default(const char *key, int index);
```

Declared in `kui.h`.

### `kui_db_get_text_len`

```c
int kui_db_get_text_len(KuiDb db, const char *key);
```

Declared in `kui.h`.

### `kui_db_get_text_len_default`

```c
int kui_db_get_text_len_default(const char *key);
```

Declared in `kui.h`.

### `kui_db_open`

```c
KuiDb kui_db_open(const char *path);
```

Declared in `kui.h`.

### `kui_db_open_app`

```c
KuiDb kui_db_open_app(const char *name, const char *override_env);
```

Use an environment override, the empty folder that `kestrel test` gives each test, an isolated in-memory DB for other headless runs, or the platform's application preferences directory.

Declared in `kui.h`.

### `kui_db_open_default`

```c
int kui_db_open_default(const char *path);
```

Declared in `kui.h`.

### `kui_db_preferences`

```c
KuiDb kui_db_preferences(void);
```

The running program's key and value preferences, opened on first use and kept open. KUI\_PREFERENCES\_DB names another file. Headless runs keep them in memory, and tests in their own folder.

Declared in `kui.h`.

### `kui_db_put_int`

```c
int kui_db_put_int(KuiDb db, const char *key, int value);
```

Declared in `kui.h`.

### `kui_db_put_int_default`

```c
int kui_db_put_int_default(const char *key, int value);
```

Declared in `kui.h`.

### `kui_db_put_text`

```c
int kui_db_put_text(KuiDb db, const char *key, const char *value);
```

Declared in `kui.h`.

### `kui_db_put_text_default`

```c
int kui_db_put_text_default(const char *key, const char *value);
```

Declared in `kui.h`.

### `kui_db_query`

```c
int kui_db_query(KuiDb db, const char *sql);
```

Declared in `kui.h`.

### `kui_db_query_columns`

```c
int kui_db_query_columns(KuiDb db);
```

Declared in `kui.h`.

### `kui_db_query_int`

```c
int64_t kui_db_query_int(KuiDb db, int row, int column);
```

An integer cell is read as 64 bits, so a yyyymmddhhmm stamp reads back exactly. A missing row or column, or a value that is not an integer, reads as 0.

Declared in `kui.h`.

### `kui_db_query_text`

```c
const char *kui_db_query_text(KuiDb db, int row, int column);
```

Declared in `kui.h`.

### `kui_db_query_text_byte`

```c
int kui_db_query_text_byte(KuiDb db, int row, int column, int index);
```

Declared in `kui.h`.

### `kui_db_query_text_len`

```c
int kui_db_query_text_len(KuiDb db, int row, int column);
```

Declared in `kui.h`.

### `kui_db_read_byte`

```c
int kui_db_read_byte(KuiDb db, int index);
```

Declared in `kui.h`.

### `kui_db_read_text`

```c
int kui_db_read_text(KuiDb db, const char *key);
```

Snapshot one UTF-8 value once; byte reads remain stable until the next read on this connection or close, including across writes to the database.

Declared in `kui.h`.

### `kui_db_value`

```c
int64_t kui_db_value(KuiDb db);
```

Declared in `kui.h`.

## DOM and CSSOM

### `kui_dom_add_rule`

```c
bool kui_dom_add_rule(KuiDom *dom, const char *selector, const char *property, const char *value);
```

Declared in `kui_dom.h`.

### `kui_dom_append`

```c
bool kui_dom_append(KuiDom *dom, KuiDomNode *parent, KuiDomNode *child);
```

Declared in `kui_dom.h`.

### `kui_dom_append_event_text`

```c
bool kui_dom_append_event_text(KuiDom *dom, KuiDomNode *node, KuiApp app);
```

Declared in `kui.h`.

### `kui_dom_append_text`

```c
bool kui_dom_append_text(KuiDom *dom, KuiDomNode *node, const char *utf8);
```

Declared in `kui_dom.h`.

### `kui_dom_attribute`

```c
const char *kui_dom_attribute(KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_attribute_count`

```c
int kui_dom_attribute_count(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_attribute_name`

```c
const char *kui_dom_attribute_name(KuiDomNode *node, int index);
```

Declared in `kui_dom.h`.

### `kui_dom_attribute_value`

```c
const char *kui_dom_attribute_value(KuiDomNode *node, int index);
```

Declared in `kui_dom.h`.

### `kui_dom_backspace`

```c
bool kui_dom_backspace(KuiDom *dom, KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_class_add`

```c
bool kui_dom_class_add(KuiDom *dom, KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_class_contains`

```c
bool kui_dom_class_contains(KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_class_remove`

```c
bool kui_dom_class_remove(KuiDom *dom, KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_class_toggle`

```c
bool kui_dom_class_toggle(KuiDom *dom, KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_clear_focus`

```c
void kui_dom_clear_focus(KuiDom *dom, KuiDomNode *keep);
```

Declared in `kui_dom.h`.

### `kui_dom_computed`

```c
const char *kui_dom_computed(KuiDom *dom, KuiDomNode *node, const char *property);
```

Declared in `kui_dom.h`.

### `kui_dom_contains`

```c
bool kui_dom_contains(KuiDomNode *root, KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_copy_text`

```c
size_t kui_dom_copy_text(KuiDomNode *node, char *buffer, size_t capacity);
```

Declared in `kui_dom.h`.

### `kui_dom_create`

```c
KuiDom *kui_dom_create(void);
```

Declared in `kui_dom.h`.

### `kui_dom_destroy`

```c
void kui_dom_destroy(KuiDom *dom);
```

Declared in `kui_dom.h`.

### `kui_dom_dispatch_click`

```c
bool kui_dom_dispatch_click(KuiApp app, KuiDom *dom, KuiJs *js);
```

Declared in `kui.h`.

### `kui_dom_dispatch_click_event`

```c
bool kui_dom_dispatch_click_event(KuiApp app, KuiDom *dom, KuiJs *js);
```

Declared in `kui.h`.

### `kui_dom_dispatch_key_event`

```c
bool kui_dom_dispatch_key_event(KuiApp app, KuiDom *dom, KuiJs *js, const char *type);
```

Declared in `kui.h`.

### `kui_dom_element`

```c
KuiDomNode *kui_dom_element(KuiDom *dom, const char *tag);
```

Declared in `kui_dom.h`.

### `kui_dom_find_key`

```c
KuiDomNode *kui_dom_find_key(KuiDom *dom, const char *key);
```

Declared in `kui_dom.h`.

### `kui_dom_first_child`

```c
KuiDomNode *kui_dom_first_child(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_focus_from_native`

```c
void kui_dom_focus_from_native(KuiApp app, KuiDom *dom);
```

Declared in `kui.h`.

### `kui_dom_focused_backspace`

```c
bool kui_dom_focused_backspace(KuiApp app, KuiDom *dom, KuiJs *js);
```

Declared in `kui.h`.

### `kui_dom_focused_commit`

```c
bool kui_dom_focused_commit(KuiApp app, KuiDom *dom, KuiJs *js);
```

Declared in `kui.h`.

### `kui_dom_focused_preedit`

```c
bool kui_dom_focused_preedit(KuiApp app, KuiDom *dom, KuiJs *js);
```

Declared in `kui.h`.

### `kui_dom_focused_text_input`

```c
bool kui_dom_focused_text_input(KuiApp app, KuiDom *dom, KuiJs *js);
```

Declared in `kui.h`.

### `kui_dom_has_attribute`

```c
bool kui_dom_has_attribute(KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_has_declaration`

```c
bool kui_dom_has_declaration(KuiDom *dom, KuiDomNode *node, const char *property);
```

Declared in `kui_dom.h`.

### `kui_dom_insert_before`

```c
bool kui_dom_insert_before(KuiDom *dom, KuiDomNode *parent, KuiDomNode *child, KuiDomNode *reference);
```

Declared in `kui_dom.h`.

### `kui_dom_is_text`

```c
bool kui_dom_is_text(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_matches_selector`

```c
int kui_dom_matches_selector(KuiDomNode *node, const char *selector, int *specificity);
```

Supported selector subset: tag, .class, #id and compound forms such as "button.primary#save". Descendant combinators are intentionally absent.

Declared in `kui_dom.h`.

### `kui_dom_next_sibling`

```c
KuiDomNode *kui_dom_next_sibling(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_node_index`

```c
int kui_dom_node_index(KuiDom *dom, KuiDomNode *node);
```

Stable for the document lifetime, including while detached. Foreign nodes return -1.

Declared in `kui_dom.h`.

### `kui_dom_parent`

```c
KuiDomNode *kui_dom_parent(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_query`

```c
KuiDomNode *kui_dom_query(KuiDom *dom, KuiDomNode *root, const char *selector);
```

Declared in `kui_dom.h`.

### `kui_dom_remove`

```c
bool kui_dom_remove(KuiDom *dom, KuiDomNode *child);
```

Declared in `kui_dom.h`.

### `kui_dom_remove_attribute`

```c
bool kui_dom_remove_attribute(KuiDom *dom, KuiDomNode *node, const char *name);
```

Declared in `kui_dom.h`.

### `kui_dom_root`

```c
KuiDomNode *kui_dom_root(KuiDom *dom);
```

Declared in `kui_dom.h`.

### `kui_dom_set_attribute`

```c
bool kui_dom_set_attribute(KuiDom *dom, KuiDomNode *node, const char *name, const char *value);
```

Declared in `kui_dom.h`.

### `kui_dom_set_inline`

```c
bool kui_dom_set_inline(KuiDom *dom, KuiDomNode *node, const char *property, const char *value);
```

Inline declarations participate in the cascade with the highest priority.

Declared in `kui_dom.h`.

### `kui_dom_set_mutation_hook`

```c
void kui_dom_set_mutation_hook(KuiDom *dom, KuiDomMutationHook hook, void *opaque);
```

Declared in `kui_dom.h`.

### `kui_dom_set_state`

```c
bool kui_dom_set_state(KuiDom *dom, KuiDomNode *node, const char *state, bool on);
```

Declared in `kui_dom.h`.

### `kui_dom_set_text`

```c
bool kui_dom_set_text(KuiDom *dom, KuiDomNode *node, const char *text);
```

Declared in `kui_dom.h`.

### `kui_dom_state`

```c
bool kui_dom_state(KuiDomNode *node, const char *state);
```

Declared in `kui_dom.h`.

### `kui_dom_sync_focus`

```c
bool kui_dom_sync_focus(KuiApp app, KuiDom *dom);
```

Declared in `kui.h`.

### `kui_dom_sync_native`

```c
bool kui_dom_sync_native(KuiApp app, KuiDom *dom);
```

Reconcile keyed native parentage with the retained DOM tree after a frame is built and before layout. Currently handles moves of existing keyed nodes.

Declared in `kui.h`.

### `kui_dom_tag`

```c
const char *kui_dom_tag(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_text`

```c
KuiDomNode *kui_dom_text(KuiDom *dom, const char *text);
```

Declared in `kui_dom.h`.

### `kui_dom_text_length`

```c
size_t kui_dom_text_length(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_text_value`

```c
const char *kui_dom_text_value(KuiDomNode *node);
```

Declared in `kui_dom.h`.

### `kui_dom_version`

```c
unsigned long long kui_dom_version(KuiDom *dom);
```

Declared in `kui_dom.h`.

## QuickJS host

### `kui_js_console`

```c
const char *kui_js_console(KuiJs *js);
```

Declared in `kui_js.h`.

### `kui_js_create`

```c
KuiJs *kui_js_create(KuiDom *dom);
```

Declared in `kui_js.h`.

### `kui_js_destroy`

```c
void kui_js_destroy(KuiJs *js);
```

Declared in `kui_js.h`.

### `kui_js_dispatch`

```c
bool kui_js_dispatch(KuiJs *js, KuiDomNode *node, const char *event_type);
```

Declared in `kui_js.h`.

### `kui_js_error`

```c
const char *kui_js_error(KuiJs *js);
```

Declared in `kui_js.h`.

### `kui_js_eval`

```c
bool kui_js_eval(KuiJs *js, const char *source, const char *filename, char *error, size_t error_capacity);
```

Declared in `kui_js.h`.

### `kui_js_eval_int`

```c
int kui_js_eval_int(KuiJs *js, const char *source, int fallback);
```

Declared in `kui_js.h`.

### `kui_js_eval_simple`

```c
bool kui_js_eval_simple(KuiJs *js, const char *source);
```

Declared in `kui_js.h`.

### `kui_js_last_default_prevented`

```c
bool kui_js_last_default_prevented(KuiJs *js);
```

Declared in `kui.h`.

### `kui_js_last_default_prevented`

```c
bool kui_js_last_default_prevented(KuiJs *js);
```

Declared in `kui_js.h`.

### `kui_js_result`

```c
const char *kui_js_result(KuiJs *js);
```

Declared in `kui_js.h`.

### `kui_js_set_event_key`

```c
void kui_js_set_event_key(KuiJs *js, const char *key, int code, bool repeat, int mods);
```

Declared in `kui.h`.

### `kui_js_set_event_key`

```c
void kui_js_set_event_key(KuiJs *js, const char *key, int code, bool repeat, int mods);
```

Declared in `kui_js.h`.

### `kui_js_set_event_pointer`

```c
void kui_js_set_event_pointer(KuiJs *js, double x, double y, int button, int mods);
```

Declared in `kui.h`.

### `kui_js_set_event_pointer`

```c
void kui_js_set_event_pointer(KuiJs *js, double x, double y, int button, int mods);
```

Declared in `kui_js.h`.

### `kui_js_set_step_budget`

```c
void kui_js_set_step_budget(KuiJs *js, int steps);
```

Declared in `kui_js.h`.

### `kui_js_set_storage_from_env`

```c
void kui_js_set_storage_from_env(KuiJs *js);
```

Declared in `kui_js.h`.

### `kui_js_set_storage_path`

```c
void kui_js_set_storage_path(KuiJs *js, const char *path);
```

Declared in `kui_js.h`.

### `kui_js_set_viewport`

```c
void kui_js_set_viewport(KuiJs *js, int width, int height, double pixel_ratio);
```

Declared in `kui_js.h`.

### `kui_js_tick`

```c
void kui_js_tick(KuiJs *js, double delta_ms);
```

Advance one host frame by delta\_ms. Run ready timer tasks, then the animation-frame callbacks selected for this frame, then idle callbacks.

Declared in `kui_js.h`.

## Workers

### `kui_worker_join`

```c
void kui_worker_join(KuiWorker worker);
```

Declared in `kui_worker.h`.

### `kui_worker_running`

```c
bool kui_worker_running(KuiWorker worker);
```

Declared in `kui_worker.h`.

### `kui_worker_start`

```c
KuiWorker kui_worker_start(KuiWorkerFn fn, void *user);
```

Declared in `kui_worker.h`.

## Audio

### `kui_audio_import`

```c
int kui_audio_import(const char *path);
```

Declared in `kui.h`.

### `kui_audio_import_byte`

```c
int kui_audio_import_byte(int field, int index);
```

Declared in `kui.h`.

### `kui_audio_import_length`

```c
int kui_audio_import_length(int field);
```

Declared in `kui.h`.

### `kui_audio_play`

```c
int kui_audio_play(const char *path);
```

Declared in `kui.h`.

### `kui_audio_play_wav`

```c
int kui_audio_play_wav(const char *path);
```

Declared in `kui.h`.

### `kui_audio_playing`

```c
bool kui_audio_playing(void);
```

Declared in `kui.h`.

### `kui_audio_queued`

```c
int kui_audio_queued(void);
```

Declared in `kui.h`.

### `kui_audio_stop`

```c
void kui_audio_stop(void);
```

Declared in `kui.h`.

## HTTP

### `kui_http_byte`

```c
int kui_http_byte(KuiApp app, int id, int index);
```

Declared in `kui.h`.

### `kui_http_failure`

```c
int kui_http_failure(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_http_free`

```c
void kui_http_free(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_http_header_byte`

```c
int kui_http_header_byte(KuiApp app, int id, const char *name, int index);
```

Declared in `kui.h`.

### `kui_http_header_length`

```c
int kui_http_header_length(KuiApp app, int id, const char *name);
```

A response header value as stored after a completed request: the name is matched without case, leading and trailing whitespace is dropped, and an absent header has length 0 and byte -1. An empty name gives every line, "Name: value" each. The saved response body is not needed for a header lookup.

Declared in `kui.h`.

### `kui_http_length`

```c
int kui_http_length(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_http_received`

```c
double kui_http_received(KuiApp app, int id);
```

The bytes of the body received so far, also for a request with a save path.

Declared in `kui.h`.

### `kui_http_request`

```c
int kui_http_request(KuiApp app, const char *method, const char *url, const char *headers, const char *body, const char *save_path, const char *certificate, int msg);
```

HTTP. kui\_http\_request sends a request in the background and returns its id, or 0. headers holds "Name: value" lines separated by newlines; body may be NULL. With save\_path the body is written to that file (only on a 2xx status) instead of kept in memory. When the response is complete the app receives a worker event with message msg; kui\_event\_http gives the request id. The status is -1 while the request runs, 0 when the network failed, else the HTTP status. Free every request once read. Headless runs never reach the network unless KUI\_HTTP\_LIVE is set. certificate is NULL for the certificates that the system trusts. Or it is the SHA-256 of the one certificate that the server may show, as 64 hexadecimal digits with or without colons: then that one will do whatever the system thinks of it, and any other ends the request with status 0 before a byte of it is sent.

Declared in `kui.h`.

### `kui_http_shutdown`

```c
void kui_http_shutdown(KuiApp app);
```

Declared in `kui.h`.

### `kui_http_status`

```c
int kui_http_status(KuiApp app, int id);
```

Declared in `kui.h`.

## Clipboard

### `kui_clipboard_get`

```c
const char *kui_clipboard_get(void);
```

Declared in `kui.h`.

### `kui_clipboard_get_image`

```c
bool kui_clipboard_get_image(KuiApp app, const char *path);
```

Declared in `kui.h`.

### `kui_clipboard_get_text`

```c
int kui_clipboard_get_text(KuiApp app);
```

Declared in `kui.h`.

### `kui_clipboard_set`

```c
bool kui_clipboard_set(const char *text);
```

Declared in `kui.h`.

### `kui_clipboard_set_image`

```c
bool kui_clipboard_set_image(KuiApp app, const char *path);
```

The picture of an image file onto the clipboard, and the picture there into a PNG file.

Declared in `kui.h`.

### `kui_clipboard_set_text`

```c
int kui_clipboard_set_text(KuiApp app, const char *text);
```

Declared in `kui.h`.

### `kui_clipboard_text_byte`

```c
int kui_clipboard_text_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_clipboard_text_len`

```c
int kui_clipboard_text_len(KuiApp app);
```

Declared in `kui.h`.

## Text

### `kui_text_caret_h`

```c
double kui_text_caret_h(KuiApp app, KuiNode node, int index);
```

Declared in `kui.h`.

### `kui_text_caret_x`

```c
double kui_text_caret_x(KuiApp app, KuiNode node, int index);
```

Declared in `kui.h`.

### `kui_text_caret_y`

```c
double kui_text_caret_y(KuiApp app, KuiNode node, int index);
```

Declared in `kui.h`.

### `kui_text_direction`

```c
int kui_text_direction(KuiApp app, const char *text);
```

Declared in `kui.h`.

### `kui_text_extent_of`

```c
double kui_text_extent_of(KuiApp app, const char *text, double size, int family, int weight, bool italic, int part);
```

One part of a line of text, from its base line: 0 ascent, 1 descent and 2 x-height of the font, then 3 left, 4 top, 5 right and 6 bottom of the ink.

Declared in `kui.h`.

### `kui_text_file_byte`

```c
int kui_text_file_byte(KuiApp app, int index);
```

The byte at index, or -1 past the end.

Declared in `kui.h`.

### `kui_text_file_length`

```c
int kui_text_file_length(KuiApp app);
```

Declared in `kui.h`.

### `kui_text_file_load`

```c
bool kui_text_file_load(KuiApp app, const char *path);
```

Declared in `kui.h`.

### `kui_text_file_save`

```c
bool kui_text_file_save(KuiApp app, const char *path, const char *text);
```

Writes a UTF-8 text file for an attachment copy or exported data. The app supplies its own destination; the call replaces that file, returns false on I/O failure and never opens a picker.

Declared in `kui.h`.

### `kui_text_index_at`

```c
int kui_text_index_at(KuiApp app, KuiNode node, double x, double y);
```

Declared in `kui.h`.

### `kui_text_line_width`

```c
double kui_text_line_width(KuiApp app, const char *text, double size, int family, int weight, bool italic);
```

Width in pixels of one unwrapped line of text in a font family. family takes the numbers that text nodes take: 0 to 6 for the built-in families, KUI\_FONT\_FAMILY\_CUSTOM + slot for a loaded file. weight and italic are the face's own, so a layout can size a label exactly as it will be drawn.

Declared in `kui.h`.

### `kui_text_range_rect_count`

```c
int kui_text_range_rect_count(KuiApp app, KuiNode node, int start, int end);
```

Declared in `kui.h`.

### `kui_text_range_rect_h`

```c
double kui_text_range_rect_h(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_text_range_rect_w`

```c
double kui_text_range_rect_w(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_text_range_rect_x`

```c
double kui_text_range_rect_x(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_text_range_rect_y`

```c
double kui_text_range_rect_y(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_text_scale`

```c
double kui_text_scale(KuiApp app);
```

How much larger than usual the person wants text, 1 where the system does not say.

Declared in `kui.h`.

### `kui_text_scale_set`

```c
void kui_text_scale_set(KuiApp app, double scale);
```

Declared in `kui.h`.

## Images

### `kui_image_accent_color`

```c
uint32_t kui_image_accent_color(const char *path);
```

Declared in `kui.h`.

### `kui_image_bin`

```c
int kui_image_bin(KuiApp app, const char *key, int channel, int bin);
```

Declared in `kui.h`.

### `kui_image_cache_name`

```c
void kui_image_cache_name(const char *app_name);
```

Whose cache folder keeps the pictures that come from the web. Call it before the first frame.

Declared in `kui.h`.

### `kui_image_lookup`

```c
bool kui_image_lookup(KuiApp app, int slot, const double *values, int count);
```

Declared in `kui.h`.

### `kui_image_lookup_release`

```c
void kui_image_lookup_release(KuiApp app, const char *key);
```

Declared in `kui.h`.

### `kui_image_lookup_source`

```c
bool kui_image_lookup_source(KuiApp app, int slot, const char *path);
```

A named image with three consecutive 256-entry RGB lookup tables. Refer to the result by its lut: key. Histogram 0 is luma, 1..3 are RGB.

Declared in `kui.h`.

### `kui_image_ready`

```c
bool kui_image_ready(KuiApp app, const char *path);
```

Whether the picture can be drawn: true for a file, and for an address once it is downloaded.

Declared in `kui.h`.

### `kui_image_server`

```c
void kui_image_server(KuiApp app, const char *address, const char *headers, const char *certificate);
```

The header lines and the certificate, as for kui\_http\_request, that go with each picture under an address such as "https://example.com/photos". A later call for the same address takes their place, and two empty texts end it.

Declared in `kui.h`.

## Other functions

### `kui_agent_answer`

```c
void kui_agent_answer(const char *line);
```

Declared in `kui.h`.

### `kui_agent_ask`

```c
int kui_agent_ask(const char *line);
```

Declared in `kui.h`.

### `kui_agent_byte`

```c
int kui_agent_byte(int index);
```

A byte of the text that kui\_agent\_next or kui\_agent\_ask returned last.

Declared in `kui.h`.

### `kui_agent_close`

```c
void kui_agent_close(void);
```

Declared in `kui.h`.

### `kui_agent_connect`

```c
bool kui_agent_connect(const char *id);
```

The other end, for a copy that an agent started. kui\_agent\_connect is false when the app does not run, which kui\_agent\_start changes. kui\_agent\_ask sends a request and waits for the answer: its length, or -1 when the app ended.

Declared in `kui.h`.

### `kui_agent_listen`

```c
bool kui_agent_listen(KuiApp app, const char *id);
```

AI agents that use the running app, over a socket that only its user can open. kui\_agent\_listen opens it, and returns false when another copy of the app has it or on a phone. Each request is one line: kui\_agent\_next returns the length of the oldest, or -1, and kui\_agent\_answer sends one line back for it. Every request needs an answer.

Declared in `kui.h`.

### `kui_agent_next`

```c
int kui_agent_next(void);
```

Declared in `kui.h`.

### `kui_agent_start`

```c
bool kui_agent_start(void);
```

Declared in `kui.h`.

### `kui_answer_byte`

```c
int kui_answer_byte(int index);
```

Declared in `kui.h`.

### `kui_answer_length`

```c
int kui_answer_length(void);
```

Declared in `kui.h`.

### `kui_answer_next`

```c
int kui_answer_next(void);
```

The id of the next answer, which kui\_pick\_photos, kui\_pick\_files, kui\_save\_file, kui\_locate or kui\_unlock returned, or 0 when none is left. The other three describe that answer: its state, and its text byte by byte.

Declared in `kui.h`.

### `kui_answer_state`

```c
int kui_answer_state(void);
```

Declared in `kui.h`.

### `kui_back_leave`

```c
void kui_back_leave(KuiApp app);
```

Puts the app in the background, as Back does on the first page of an Android app. Elsewhere it does nothing.

Declared in `kui.h`.

### `kui_back_page`

```c
void kui_back_page(KuiApp app, const char *page, bool ready, double top, int level);
```

The same, with the name of the page that the next frame shows, or "" for the first page and for one without a name. Call it before kui\_frame\_begin. On iOS a new name slides its page in over a picture of the page that it covers, a name from before slides the page above it out, and the page follows the finger of the swipe. `top` is where the sheet with the pages begins, or 0, and `level` counts the open sheets. A change of the level slides nothing, since the sheet moves itself.

Declared in `kui.h`.

### `kui_back_ready`

```c
void kui_back_ready(KuiApp app, bool ready);
```

Whether the app has a page to go back to. A swipe from the edge on iOS then makes KUI\_EVENT\_BACK.

Declared in `kui.h`.

### `kui_biometry_available`

```c
bool kui_biometry_available(void);
```

Declared in `kui.h`.

### `kui_biometry_error`

```c
const char *kui_biometry_error(KuiApp app);
```

Declared in `kui.h`.

### `kui_biometry_kind`

```c
int kui_biometry_kind(void);
```

Declared in `kui.h`.

### `kui_biometry_request`

```c
bool kui_biometry_request(KuiApp app, const char *reason);
```

Declared in `kui.h`.

### `kui_biometry_state`

```c
int kui_biometry_state(KuiApp app);
```

Declared in `kui.h`.

### `kui_cache_dir_byte`

```c
int kui_cache_dir_byte(const char *app_name, int index);
```

A per-app cache folder (created on first use, ending in a slash), read byte by byte; -1 past the end.

Declared in `kui.h`.

### `kui_camera_active`

```c
bool kui_camera_active(void);
```

Declared in `kui.h`.

### `kui_camera_close`

```c
void kui_camera_close(int id);
```

Declared in `kui.h`.

### `kui_camera_code_done`

```c
void kui_camera_code_done(int id);
```

Declared in `kui.h`.

### `kui_camera_flip`

```c
void kui_camera_flip(int id);
```

whether there is another camera for kui\_camera\_flip

Declared in `kui.h`.

### `kui_camera_flips`

```c
bool kui_camera_flips(int id);
```

Declared in `kui.h`.

### `kui_camera_front`

```c
bool kui_camera_front(int id);
```

Declared in `kui.h`.

### `kui_camera_height`

```c
int kui_camera_height(int id);
```

Declared in `kui.h`.

### `kui_camera_open`

```c
int kui_camera_open(KuiApp app, bool front, bool codes, int msg);
```

Declared in `kui.h`.

### `kui_camera_photo`

```c
bool kui_camera_photo(int id, const char *path);
```

Saves the newest picture as .jpg or .png, not mirrored.

Declared in `kui.h`.

### `kui_camera_start`

```c
bool kui_camera_start(KuiApp app, int width, int height);
```

The older calls write the newest picture to a file.

Declared in `kui.h`.

### `kui_camera_state`

```c
int kui_camera_state(int id);
```

Declared in `kui.h`.

### `kui_camera_stop`

```c
void kui_camera_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_camera_text_byte`

```c
int kui_camera_text_byte(int id, int field, int index);
```

Declared in `kui.h`.

### `kui_camera_text_length`

```c
int kui_camera_text_length(int id, int field);
```

field 0 is why it failed, 1 the text of the QR code it saw last, until kui\_camera\_code\_done, and 2 why the last photo was not saved.

Declared in `kui.h`.

### `kui_camera_update`

```c
bool kui_camera_update(KuiApp app, const char *path);
```

Declared in `kui.h`.

### `kui_camera_width`

```c
int kui_camera_width(int id);
```

Declared in `kui.h`.

### `kui_child_run`

```c
int kui_child_run(KuiApp app);
```

Declared in `kui.h`.

### `kui_child_start`

```c
int kui_child_start(KuiApp app, const char *command);
```

Starts one helper program with the app and stops it when the app is destroyed. Stopping it reaches anything it started. Returns the process id, or 0 when it could not start. kui\_child\_start runs a command line under /bin/sh, or cmd.exe on Windows. For a program and its arguments without a shell, add each word with kui\_child\_word and call kui\_child\_run.

Declared in `kui.h`.

### `kui_child_stop`

```c
void kui_child_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_child_word`

```c
void kui_child_word(KuiApp app, const char *word);
```

Declared in `kui.h`.

### `kui_choose_file`

```c
int kui_choose_file(KuiApp app, const char *name, const char *extensions, bool save);
```

Asks for a file with the system's dialog and waits for the answer. extensions is "txt;md", or empty for any file; name is the suggested name for a file to save. Returns the length of the chosen path, or -1 when there is none; kui\_chosen\_byte reads it.

Declared in `kui.h`.

### `kui_chosen_byte`

```c
int kui_chosen_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_clear_focus`

```c
void kui_clear_focus(KuiApp app);
```

Declared in `kui.h`.

### `kui_crash_done`

```c
void kui_crash_done(void);
```

Declared in `kui.h`.

### `kui_crash_watch`

```c
bool kui_crash_watch(const char *folder, const char *app);
```

Crash reports. From kui\_crash\_watch until kui\_crash\_done, a crash or a Kestrel error that ends the app leaves crash.txt in folder, which must end with a slash. app is its name and version. Standard error goes to a file there meanwhile, unless a terminal shows it.

Declared in `kui.h`.

### `kui_custom_text_input`

```c
void kui_custom_text_input(KuiApp app, bool enabled, double x, double y, double height);
```

Receive composition and committed text outside ordinary fields. Caret in window points.

Declared in `kui.h`.

### `kui_data_dir_byte`

```c
int kui_data_dir_byte(const char *app_name, int index);
```

Persistent per-app data folder ending in a slash, with a documents subfolder. KUI\_DATA\_DIR replaces the platform preference path, and `kestrel test` gives each test an empty one. -1 past the path end.

Declared in `kui.h`.

### `kui_drag_scroll`

```c
bool kui_drag_scroll(KuiApp app, const char *key, double x, double y, double elapsed_ms);
```

Scrolls the containers around the node with this key while something is dragged at a point near their edges, faster the nearer it is. Call it once a frame. True while there is more to show on that side.

Declared in `kui.h`.

### `kui_draw_call_count`

```c
int kui_draw_call_count(KuiApp app);
```

Declared in `kui.h`.

### `kui_earlier_preference`

```c
int kui_earlier_preference(const char *key);
```

Declared in `kui.h`.

### `kui_earlier_secret`

```c
int kui_earlier_secret(const char *service, const char *account);
```

Reads what an earlier version of the app, written with Apple's own tools, left in the Keychain of an iPhone or a Mac, and under a key of its preferences. They return as kui\_secret\_read does, and -1 elsewhere.

Declared in `kui.h`.

### `kui_edit_actions`

```c
int kui_edit_actions(KuiApp app);
```

The actions that make sense for that text now, as KUI\_EDIT bits.

Declared in `kui.h`.

### `kui_edit_at`

```c
bool kui_edit_at(KuiApp app, double x, double y, bool finger);
```

Takes the field or the selectable text at a point for a menu. False when there is none. Text that can only be selected gets a selection there; a field selects by the event itself. `finger` gives the selection handles.

Declared in `kui.h`.

### `kui_edit_box`

```c
double kui_edit_box(KuiApp app, int side);
```

The box around the selection, or the caret, in the window: 0 left, 1 top, 2 width, 3 height.

Declared in `kui.h`.

### `kui_edit_run`

```c
void kui_edit_run(KuiApp app, int action);
```

Does one of them. A field gets the key press that a keyboard would send, with the next events.

Declared in `kui.h`.

### `kui_focus`

```c
void kui_focus(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_focus_next`

```c
KuiNode kui_focus_next(KuiApp app, int direction);
```

Declared in `kui.h`.

### `kui_focus_scope_depth`

```c
int kui_focus_scope_depth(KuiApp app);
```

Declared in `kui.h`.

### `kui_focus_scope_pop`

```c
bool kui_focus_scope_pop(KuiApp app);
```

Declared in `kui.h`.

### `kui_focus_scope_push`

```c
bool kui_focus_scope_push(KuiApp app, KuiNode root);
```

Declared in `kui.h`.

### `kui_focused`

```c
KuiNode kui_focused(KuiApp app);
```

Declared in `kui.h`.

### `kui_font_default`

```c
void kui_font_default(KuiApp app, int family);
```

The family of each text that names none: one of the codes of KUI\_PROP\_FONT\_FAMILY.

Declared in `kui.h`.

### `kui_font_load`

```c
bool kui_font_load(KuiApp app, int slot, const char *path, int weight, bool italic);
```

Declared in `kui.h`.

### `kui_frame_begin`

```c
void kui_frame_begin(KuiApp app);
```

Declared in `kui.h`.

### `kui_frame_end`

```c
void kui_frame_end(KuiApp app);
```

Declared in `kui.h`.

### `kui_frame_time_ms`

```c
double kui_frame_time_ms(KuiApp app);
```

Declared in `kui.h`.

### `kui_git_run`

```c
int kui_git_run(KuiApp app, const char *dir, const char *command, const char *node_key);
```

Declared in `kui.h`.

### `kui_gpu_wait`

```c
void kui_gpu_wait(KuiApp app);
```

Declared in `kui.h`.

### `kui_hit_test_node`

```c
KuiNode kui_hit_test_node(KuiApp app, double x, double y);
```

Declared in `kui.h`.

### `kui_hotkey_refused`

```c
bool kui_hotkey_refused(int index);
```

Declared in `kui.h`.

### `kui_hotkeys_set`

```c
void kui_hotkeys_set(KuiApp app, const char *list);
```

What an app leaves on a desktop besides its window. kui\_hotkeys\_set asks for shortcuts that work in every program, each a line "scancode mods name" with Command or Control implied; it replaces the last list. A refusal can come later, after a KUI\_EVENT\_WORKER with message 0.

Declared in `kui.h`.

### `kui_instance_claim`

```c
bool kui_instance_claim(const char *id, const char *title, bool single);
```

Declared in `kui.h`.

### `kui_instance_listen`

```c
void kui_instance_listen(KuiApp app);
```

Declared in `kui.h`.

### `kui_instance_release`

```c
void kui_instance_release(void);
```

Declared in `kui.h`.

### `kui_keep_awake`

```c
void kui_keep_awake(KuiApp app, bool awake);
```

Keeps the screen on while a window of the program asks for it. The system otherwise turns it off as the person set it.

Declared in `kui.h`.

### `kui_keep_running`

```c
void kui_keep_running(KuiApp app, bool keep);
```

Closing the window hides it, where the person can bring it back.

Declared in `kui.h`.

### `kui_kept_awake`

```c
bool kui_kept_awake(KuiApp app);
```

Declared in `kui.h`.

### `kui_key_byte`

```c
int kui_key_byte(KuiApp app, KuiNode node, int index);
```

Declared in `kui.h`.

### `kui_key_character_byte`

```c
int kui_key_character_byte(int scancode, int modifiers, int index);
```

The active layout's text for a physical key (an SDL scancode), as UTF-8 bytes; -1 past the end. modifiers adds 1 for Shift, 2 for Option or AltGr and 4 for Caps Lock. Keys that type nothing give no bytes. Before a window opens, and in headless runs, the layout is US.

Declared in `kui.h`.

### `kui_key_length`

```c
int kui_key_length(KuiApp app, KuiNode node);
```

Declared in `kui.h`.

### `kui_keymap_accept`

```c
void kui_keymap_accept(void);
```

Declared in `kui.h`.

### `kui_keymap_changed`

```c
bool kui_keymap_changed(void);
```

True once the system changes its keyboard layout, until kui\_keymap\_accept.

Declared in `kui.h`.

### `kui_languages_byte`

```c
int kui_languages_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_languages_length`

```c
int kui_languages_length(KuiApp app);
```

The person's languages as tags with commas between them, such as "de-CH,en", with the favourite first. A change arrives as a resize event. kui\_languages\_set stands in for the system's list; "" ends that.

Declared in `kui.h`.

### `kui_languages_set`

```c
void kui_languages_set(KuiApp app, const char *languages);
```

Declared in `kui.h`.

### `kui_last_layout_ms`

```c
double kui_last_layout_ms(KuiApp app);
```

Declared in `kui.h`.

### `kui_local_utc_offset`

```c
int kui_local_utc_offset(void);
```

Seconds east of UTC for the local zone right now, daylight time included.

Declared in `kui.h`.

### `kui_locate`

```c
int kui_locate(KuiApp app);
```

Asks once where the device is, and for permission first. The answer is "latitude longitude metres".

Declared in `kui.h`.

### `kui_login_get`

```c
bool kui_login_get(KuiApp app);
```

Declared in `kui.h`.

### `kui_login_set`

```c
bool kui_login_set(KuiApp app, bool on);
```

Whether the app opens when the person logs in. kui\_native\_error says why a change failed.

Declared in `kui.h`.

### `kui_loopback_byte`

```c
int kui_loopback_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_loopback_length`

```c
int kui_loopback_length(KuiApp app);
```

Declared in `kui.h`.

### `kui_loopback_port`

```c
int kui_loopback_port(KuiApp app);
```

Declared in `kui.h`.

### `kui_loopback_start`

```c
bool kui_loopback_start(KuiApp app, int port, int msg, const char *reply_html);
```

Listens on 127.0.0.1:port for one browser request (an OAuth redirect), answers it with reply\_html and posts msg. The request target ("/callback?code=...") is then readable. Port 0 takes a free port, which kui\_loopback\_port names. False when the port is taken.

Declared in `kui.h`.

### `kui_loopback_stop`

```c
void kui_loopback_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_lsp_command`

```c
int kui_lsp_command(KuiApp app, int kind);
```

Declared in `kui.h`.

### `kui_lsp_output_byte`

```c
int kui_lsp_output_byte(int index);
```

Declared in `kui.h`.

### `kui_lsp_output_length`

```c
int kui_lsp_output_length(void);
```

Declared in `kui.h`.

### `kui_lsp_pump`

```c
int kui_lsp_pump(KuiApp app, const char *node_key);
```

Declared in `kui.h`.

### `kui_lsp_start`

```c
bool kui_lsp_start(KuiApp app);
```

Declared in `kui.h`.

### `kui_lsp_stop`

```c
void kui_lsp_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_mac_defaults_read`

```c
int kui_mac_defaults_read(const char *key);
```

Declared in `kui.h`.

### `kui_mac_defaults_write`

```c
bool kui_mac_defaults_write(const char *key, const char *json);
```

Declared in `kui.h`.

### `kui_mac_layout_character`

```c
int kui_mac_layout_character(int code, bool shift, bool option, bool capsLock);
```

Declared in `kui.h`.

### `kui_mac_layout_dirty`

```c
bool kui_mac_layout_dirty(void);
```

Declared in `kui.h`.

### `kui_mac_layout_id`

```c
int kui_mac_layout_id(int index);
```

Declared in `kui.h`.

### `kui_mac_layout_key`

```c
int kui_mac_layout_key(int code);
```

Declared in `kui.h`.

### `kui_mac_layout_names`

```c
int kui_mac_layout_names(void);
```

Declared in `kui.h`.

### `kui_mac_layout_select`

```c
int kui_mac_layout_select(const char *identifier);
```

Declared in `kui.h`.

### `kui_mac_layout_title`

```c
int kui_mac_layout_title(void);
```

Declared in `kui.h`.

### `kui_mac_monitor`

```c
void kui_mac_monitor(bool enabled);
```

Only observe the specified virtual keys while this app is active.

Declared in `kui.h`.

### `kui_mac_peak_count`

```c
int kui_mac_peak_count(void);
```

Declared in `kui.h`.

### `kui_mac_peak_key`

```c
bool kui_mac_peak_key(int code);
```

Declared in `kui.h`.

### `kui_mac_text_byte`

```c
int kui_mac_text_byte(int index);
```

UTF-8 results are valid until the next text-producing call.

Declared in `kui.h`.

### `kui_mac_watch_key`

```c
void kui_mac_watch_key(int code);
```

Declared in `kui.h`.

### `kui_math_constant`

```c
double kui_math_constant(int family, int which);
```

Declared in `kui.h`.

### `kui_math_family`

```c
int kui_math_family(int family);
```

What a font for mathematics says, in parts of the font size. `family` is 100 + slot, or any other for the bundled font. engine/src/math.c says what the numbers of each part mean.

Declared in `kui.h`.

### `kui_math_glyph`

```c
double kui_math_glyph(int family, int glyph, int part);
```

Declared in `kui.h`.

### `kui_math_keep`

```c
void kui_math_keep(const char *tex, int family, bool display, const char *marks, double width, double up, double down);
```

Declared in `kui.h`.

### `kui_math_kern`

```c
double kui_math_kern(int family, int glyph, int corner, double height);
```

Declared in `kui.h`.

### `kui_math_overlap`

```c
double kui_math_overlap(int family, bool across);
```

Declared in `kui.h`.

### `kui_math_part`

```c
double kui_math_part(int family, int glyph, bool across, int index, int part);
```

Declared in `kui.h`.

### `kui_math_shaped`

```c
double kui_math_shaped(int family, const char *text, int level, int index, int part);
```

Declared in `kui.h`.

### `kui_math_variant`

```c
double kui_math_variant(int family, int glyph, bool across, int index, int part);
```

Declared in `kui.h`.

### `kui_midi_close`

```c
void kui_midi_close(void);
```

Declared in `kui.h`.

### `kui_midi_mix`

```c
void kui_midi_mix(int volume, int reverb);
```

Declared in `kui.h`.

### `kui_midi_note`

```c
void kui_midi_note(int pitch, int velocity);
```

Declared in `kui.h`.

### `kui_midi_open`

```c
bool kui_midi_open(int program);
```

One shared General MIDI instrument. Main-thread only. macOS plays its system sampler and Windows its MIDI synthesizer. Other platforms, and a Windows host with no MIDI output, use a small built-in synthesizer that models struck instruments and has no reverb.

Declared in `kui.h`.

### `kui_midi_silence`

```c
void kui_midi_silence(void);
```

Declared in `kui.h`.

### `kui_mock_stream`

```c
int kui_mock_stream(const char *prompt, char *out, int capacity);
```

Declared in `kui.h`.

### `kui_mock_token_count`

```c
int kui_mock_token_count(const char *text);
```

Declared in `kui.h`.

### `kui_network`

```c
int kui_network(KuiApp app);
```

Declared in `kui.h`.

### `kui_network_set`

```c
void kui_network_set(KuiApp app, int state);
```

Declared in `kui.h`.

### `kui_nodes_full`

```c
bool kui_nodes_full(KuiApp app);
```

Whether the frame holds as many nodes as a frame can, so kui\_node returns 0.

Declared in `kui.h`.

### `kui_notice_byte`

```c
int kui_notice_byte(KuiApp app, int index, int field, int byte);
```

Declared in `kui.h`.

### `kui_notice_length`

```c
int kui_notice_length(KuiApp app, int index, int field);
```

What a headless app sent: field 0 title, 1 body, 2 link, 3 key, 4 time, 5 days. -1 past the last message.

Declared in `kui.h`.

### `kui_oklch`

```c
uint32_t kui_oklch(double lightness, double chroma, double hue, double alpha);
```

Declared in `kui.h`.

### `kui_open_argument`

```c
void kui_open_argument(const char *argument);
```

Declared in `kui.h`.

### `kui_open_push`

```c
void kui_open_push(KuiApp app, const char *what);
```

Links and files to open. kui\_open\_argument keeps one word of the command line for later. kui\_instance\_claim names the app. It returns false when the app is `single` and another copy runs, which then opens the kept words; this copy should end. kui\_instance\_listen makes this window receive them, and kui\_instance\_release lets a new copy start.

Declared in `kui.h`.

### `kui_open_url`

```c
bool kui_open_url(KuiApp app, const char *url);
```

Declared in `kui.h`.

### `kui_opened_byte`

```c
int kui_opened_byte(int index);
```

Declared in `kui.h`.

### `kui_opened_next`

```c
int kui_opened_next(void);
```

The next link or file, as its length in bytes for kui\_opened\_byte, or -1 when there is no more.

Declared in `kui.h`.

### `kui_package_dir_byte`

```c
int kui_package_dir_byte(int index);
```

The folder that holds a packaged app's files, ending in a separator, read byte by byte; -1 past the end. In a macOS bundle it is Contents/Resources, elsewhere the program's folder.

Declared in `kui.h`.

### `kui_pdf_page`

```c
int kui_pdf_page(const char *from, int page, const char *to, int longest);
```

Draws one page of a PDF, from 0 on, as a PNG whose longer side has `longest` pixels. Gives the number of pages, or 0 when the file is no PDF or has no such page. macOS and iOS.

Declared in `kui.h`.

### `kui_pdf_text`

```c
bool kui_pdf_text(const char *from, const char *to);
```

Writes the words of a PDF to a text file, with a form feed after each page. macOS and iOS.

Declared in `kui.h`.

### `kui_pick_files`

```c
int kui_pick_files(KuiApp app, const char *extensions, int limit);
```

Opens the system's file picker, which answers as kui\_pick\_photos does. extensions is "csv;txt", or empty for any file. A phone may offer other files too.

Declared in `kui.h`.

### `kui_pick_folder`

```c
int kui_pick_folder(KuiApp app);
```

Opens the system's picker for one folder. iOS gives a copy of it in a temporary folder. Android has none.

Declared in `kui.h`.

### `kui_pick_photos`

```c
int kui_pick_photos(KuiApp app, int limit);
```

Opens the system's photo picker. The answer lists absolute paths, one a line; phones give copies in a temporary folder.

Declared in `kui.h`.

### `kui_picture_shrink`

```c
bool kui_picture_shrink(const char *from, const char *to, int longest);
```

Writes the picture in `from` to `to` as a JPEG whose longer side is `longest` pixels at most, upright and on white. A smaller one keeps its size.

Declared in `kui.h`.

### `kui_platform_apple_keys`

```c
bool kui_platform_apple_keys(void);
```

True on Apple platforms, where MOD\_PRIMARY is Command: for showing shortcuts as ⌘N, not Ctrl+N.

Declared in `kui.h`.

### `kui_player_buffered`

```c
double kui_player_buffered(int id);
```

0 while it is unknown, and for a live stream

Declared in `kui.h`.

### `kui_player_close`

```c
void kui_player_close(int id);
```

Declared in `kui.h`.

### `kui_player_duration`

```c
double kui_player_duration(int id);
```

Declared in `kui.h`.

### `kui_player_height`

```c
int kui_player_height(int id);
```

0 for sound alone

Declared in `kui.h`.

### `kui_player_loop`

```c
void kui_player_loop(int id, bool loops);
```

0.25 to 4

Declared in `kui.h`.

### `kui_player_open`

```c
int kui_player_open(KuiApp app, const char *address, int msg);
```

Declared in `kui.h`.

### `kui_player_play`

```c
void kui_player_play(int id, bool playing);
```

Declared in `kui.h`.

### `kui_player_position`

```c
double kui_player_position(int id);
```

Declared in `kui.h`.

### `kui_player_problem_byte`

```c
int kui_player_problem_byte(int id, int index);
```

Declared in `kui.h`.

### `kui_player_problem_length`

```c
int kui_player_problem_length(int id);
```

Declared in `kui.h`.

### `kui_player_rate`

```c
void kui_player_rate(int id, double rate);
```

0 to 1

Declared in `kui.h`.

### `kui_player_seek`

```c
void kui_player_seek(int id, double seconds);
```

from the start again after the end

Declared in `kui.h`.

### `kui_player_show`

```c
void kui_player_show(int id, const char *title, const char *artist, const char *album, const char *cover, bool skips, double leap);
```

Shows a player on the lock screen, in the media controls of the system and to the media keys, which then play, pause and seek it. An empty title takes it away. `cover` is a picture file or empty. A phone app keeps playing it behind other apps. With `skips` the system has buttons for the next and the previous sound; a press posts the player's message, and kui\_player\_skip then returns 1 or -1 once, and else 0. Without `skips` there are buttons that go `leap` seconds forward and back; less than a second means 15. With both `skips` and `leap` an iPhone and a Mac show the seconds, and a headset still asks for the next sound.

Declared in `kui.h`.

### `kui_player_skip`

```c
int kui_player_skip(int id);
```

Declared in `kui.h`.

### `kui_player_state`

```c
int kui_player_state(int id);
```

Declared in `kui.h`.

### `kui_player_volume`

```c
void kui_player_volume(int id, double volume);
```

Declared in `kui.h`.

### `kui_player_width`

```c
int kui_player_width(int id);
```

what is loaded, as a position

Declared in `kui.h`.

### `kui_pointer_x`

```c
double kui_pointer_x(KuiApp app);
```

The pointer location remains available when event x/y carry wheel deltas.

Declared in `kui.h`.

### `kui_pointer_y`

```c
double kui_pointer_y(KuiApp app);
```

Declared in `kui.h`.

### `kui_prevent_activation`

```c
void kui_prevent_activation(KuiApp app);
```

Suppress activation dispatch for the current event only.

Declared in `kui.h`.

### `kui_preview`

```c
bool kui_preview(KuiApp app, const char *path);
```

Shows a file over the app on iOS, and in the system's own app on a computer.

Declared in `kui.h`.

### `kui_profile_allocations`

```c
double kui_profile_allocations(KuiApp app);
```

Declared in `kui.h`.

### `kui_profile_clock`

```c
double kui_profile_clock(void);
```

Declared in `kui.h`.

### `kui_pty_color`

```c
uint32_t kui_pty_color(void);
```

Declared in `kui.h`.

### `kui_pty_cols`

```c
int kui_pty_cols(void);
```

Declared in `kui.h`.

### `kui_pty_output_byte`

```c
int kui_pty_output_byte(int index);
```

Declared in `kui.h`.

### `kui_pty_output_length`

```c
int kui_pty_output_length(void);
```

Declared in `kui.h`.

### `kui_pty_pump`

```c
int kui_pty_pump(KuiApp app, const char *out_key, const char *color_key, const char *size_key);
```

Declared in `kui.h`.

### `kui_pty_resize`

```c
int kui_pty_resize(KuiApp app, int cols, int rows);
```

Declared in `kui.h`.

### `kui_pty_rows`

```c
int kui_pty_rows(void);
```

Declared in `kui.h`.

### `kui_pty_start`

```c
bool kui_pty_start(KuiApp app, const char *command, int cols, int rows);
```

Declared in `kui.h`.

### `kui_pty_stop`

```c
void kui_pty_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_pty_write`

```c
int kui_pty_write(KuiApp app, const char *data);
```

Declared in `kui.h`.

### `kui_pull_ready`

```c
void kui_pull_ready(KuiApp app, const char *key);
```

The element that a finger can pull down, such as a sheet, or "" for none. A drag that starts downwards inside it makes KUI\_EVENT\_PULL, unless a list under the finger still has something above. What was pressed lets go.

Declared in `kui.h`.

### `kui_push_close`

```c
void kui_push_close(void);
```

Declared in `kui.h`.

### `kui_push_open`

```c
int kui_push_open(KuiApp app, bool ask, int msg);
```

Declared in `kui.h`.

### `kui_push_state`

```c
int kui_push_state(void);
```

the address stops working

Declared in `kui.h`.

### `kui_push_text_byte`

```c
int kui_push_text_byte(int index);
```

0 is the service: apple, apple-test or google; 1 the address, 2 why it failed

Declared in `kui.h`.

### `kui_push_text_length`

```c
int kui_push_text_length(int field);
```

Declared in `kui.h`.

### `kui_record_cancel`

```c
void kui_record_cancel(void);
```

Declared in `kui.h`.

### `kui_record_error_byte`

```c
int kui_record_error_byte(int index);
```

Declared in `kui.h`.

### `kui_record_error_length`

```c
int kui_record_error_length(void);
```

Declared in `kui.h`.

### `kui_record_finish`

```c
bool kui_record_finish(void);
```

Declared in `kui.h`.

### `kui_record_level`

```c
double kui_record_level(void);
```

Declared in `kui.h`.

### `kui_record_seconds`

```c
double kui_record_seconds(void);
```

Declared in `kui.h`.

### `kui_record_start`

```c
int kui_record_start(KuiApp app, const char *path, int rate);
```

Declared in `kui.h`.

### `kui_record_state`

```c
int kui_record_state(void);
```

Declared in `kui.h`.

### `kui_region_byte`

```c
int kui_region_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_region_length`

```c
int kui_region_length(KuiApp app);
```

The person's region, the first day of their week, with 0 for Monday, and the hours of their clock, 12 or 24, such as "DE 0 24". The region is empty where the system does not say. kui\_region\_set stands in for it; "" ends that.

Declared in `kui.h`.

### `kui_region_set`

```c
void kui_region_set(KuiApp app, const char *region);
```

Declared in `kui.h`.

### `kui_render_allocations`

```c
unsigned long long kui_render_allocations(KuiApp app);
```

Declared in `kui.h`.

### `kui_said_byte`

```c
int kui_said_byte(KuiApp app, int index, int field, int byte);
```

Declared in `kui.h`.

### `kui_said_length`

```c
int kui_said_length(KuiApp app, int index, int field);
```

What a headless app said: field 0 text, 1 language, 2 rate. -1 past the last text.

Declared in `kui.h`.

### `kui_save_file`

```c
int kui_save_file(KuiApp app, const char *path);
```

Asks where a copy of the file goes, under the file's name, and puts it there. The answer is "yes", or closed when the person chose no place. The file and its folder are the engine's from here on, and it removes them.

Declared in `kui.h`.

### `kui_script`

```c
int kui_script(KuiApp app, const char *path);
```

Headless evidence and scripted input.

Declared in `kui.h`.

### `kui_scroll_into_view`

```c
void kui_scroll_into_view(KuiApp app, KuiNode node);
```

Scrolls the containers above a node so that the node's bottom edge meets their visible bottom, as a browser's scrollIntoView(false) does. The next layout clamps the offset to the range.

Declared in `kui.h`.

### `kui_secret_byte`

```c
int kui_secret_byte(int index);
```

One byte of the value that kui\_secret\_read kept; 0 outside it.

Declared in `kui.h`.

### `kui_secret_clear`

```c
void kui_secret_clear(void);
```

Wipes and frees the buffer that kui\_secret\_read kept.

Declared in `kui.h`.

### `kui_secret_read`

```c
int kui_secret_read(const char *app, const char *name);
```

Copies the value into a buffer that stays until the next kui\_secret\_read or kui\_secret\_clear. Returns its length in bytes, -1 when the name has no value, or -2 when the store is unavailable or refuses. The buffer is shared by the whole process, so read and clear from one thread.

Declared in `kui.h`.

### `kui_secret_remove`

```c
bool kui_secret_remove(const char *app, const char *name);
```

Removes the value. Succeeds when the name has none.

Declared in `kui.h`.

### `kui_secret_write`

```c
bool kui_secret_write(const char *app, const char *name, const char *value);
```

Secure storage for tokens and passwords; kui/secrets.kes is the API that apps use. A value belongs to an app identifier and a name, both UTF-8, and the name must not be empty. An empty identifier means this program's file name. Values go to the system store: the Keychain, DPAPI, libsecret or the Android Keystore. Headless runs keep them in memory only. A store that is missing or refuses is an error, and no platform falls back to plain text.

Declared in `kui.h`.

### `kui_secure_random_byte`

```c
int kui_secure_random_byte(void);
```

One byte from the operating system's cryptographic random generator, or -1.

Declared in `kui.h`.

### `kui_share`

```c
bool kui_share(KuiApp app, const char *text, const char *files);
```

What an app asks of the system. kui\_native\_error says why one returned false or 0. kui\_share offers text, which may be a link, and files, one absolute path a line, to other apps in the system's sheet. kui\_shared\_byte reads what a headless run shared.

Declared in `kui.h`.

### `kui_shared_byte`

```c
int kui_shared_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_sheet_cut`

```c
double kui_sheet_cut(KuiApp sheet, double top, double height);
```

Declared in `kui.h`.

### `kui_sheet_draw`

```c
bool kui_sheet_draw(KuiApp sheet, double top, double bottom, double x, double y);
```

Declared in `kui.h`.

### `kui_sheet_open`

```c
KuiApp kui_sheet_open(KuiApp owner, const char *title, int width, int height);
```

Declared in `kui.h`.

### `kui_sheet_page`

```c
bool kui_sheet_page(KuiApp sheet, double width, double height);
```

Declared in `kui.h`.

### `kui_sheet_pages`

```c
int kui_sheet_pages(KuiApp sheet);
```

Declared in `kui.h`.

### `kui_sheet_print`

```c
bool kui_sheet_print(KuiApp sheet, KuiApp app);
```

Declared in `kui.h`.

### `kui_sheet_save`

```c
bool kui_sheet_save(KuiApp sheet, const char *path);
```

Declared in `kui.h`.

### `kui_signin_open`

```c
bool kui_signin_open(KuiApp app, const char *url, const char *scheme);
```

Shows a sign-in page. iOS shows Apple's sheet, which takes the address that starts with scheme and passes it to the app like an opened link. Other systems open the browser.

Declared in `kui.h`.

### `kui_skip_backup`

```c
bool kui_skip_backup(const char *path);
```

Leaves a file or a folder out of the backups of an iPhone or a Mac, for what the app can download again.

Declared in `kui.h`.

### `kui_snapshot`

```c
int kui_snapshot(KuiApp app, const char *path);
```

Declared in `kui.h`.

### `kui_socket_byte`

```c
int kui_socket_byte(KuiApp app, int id, int index);
```

Declared in `kui.h`.

### `kui_socket_close`

```c
void kui_socket_close(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_socket_code`

```c
int kui_socket_code(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_socket_failure`

```c
int kui_socket_failure(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_socket_next`

```c
int kui_socket_next(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_socket_open`

```c
int kui_socket_open(KuiApp app, const char *url, const char *headers, const char *certificate, int msg);
```

A live connection (WebSocket) to a server. kui\_socket\_open connects in the background and returns an id, or 0 for an address that is not http, https, ws or wss. News posts one worker event with msg, and kui\_event\_http gives the id: read the state (0 connecting, 1 open, 2 over, 3 over after it was open), then call kui\_socket\_next until it returns -1. It gives the byte length of the next message, which kui\_socket\_byte reads. Once over, kui\_socket\_code is the WebSocket close code, the HTTP status of a refusal, or 0 when the network failed. kui\_socket\_send queues text and returns at once. Close every connection, also one that is over. Headless runs stay offline as for requests. certificate is as for kui\_http\_request, and code 1015 says that the server showed another one.

Declared in `kui.h`.

### `kui_socket_reason_byte`

```c
int kui_socket_reason_byte(KuiApp app, int id, int index);
```

Declared in `kui.h`.

### `kui_socket_send`

```c
bool kui_socket_send(KuiApp app, int id, const char *text);
```

Declared in `kui.h`.

### `kui_socket_shutdown`

```c
void kui_socket_shutdown(KuiApp app);
```

Declared in `kui.h`.

### `kui_socket_state`

```c
int kui_socket_state(KuiApp app, int id);
```

Declared in `kui.h`.

### `kui_speech_say`

```c
bool kui_speech_say(KuiApp app, const char *text, const char *language, double rate);
```

Reads a text aloud in place of the one before. `language` is a tag such as "ru" and "" the person's own; `rate` 1 is the usual speed, above 0 and at most 10. Returns false without a voice for the language, and kui\_native\_error says so.

Declared in `kui.h`.

### `kui_speech_stop`

```c
void kui_speech_stop(KuiApp app);
```

Declared in `kui.h`.

### `kui_speech_voice`

```c
bool kui_speech_voice(KuiApp app, const char *language);
```

Whether the device has a voice for the language.

Declared in `kui.h`.

### `kui_status_bar`

```c
void kui_status_bar(KuiApp app, bool shown);
```

Hides the clock and the battery at the top of an iPhone or an Android phone. Other systems have none.

Declared in `kui.h`.

### `kui_status_bar_shown`

```c
bool kui_status_bar_shown(KuiApp app);
```

Declared in `kui.h`.

### `kui_store_buy`

```c
void kui_store_buy(const char *product);
```

Declared in `kui.h`.

### `kui_store_finish`

```c
void kui_store_finish(const char *purchase);
```

Declared in `kui.h`.

### `kui_store_open`

```c
int kui_store_open(KuiApp app, const char *products, int msg);
```

Declared in `kui.h`.

### `kui_store_restore`

```c
void kui_store_restore(void);
```

the app has handed over what is used up

Declared in `kui.h`.

### `kui_store_state_byte`

```c
int kui_store_state_byte(int index);
```

Declared in `kui.h`.

### `kui_store_state_length`

```c
int kui_store_state_length(void);
```

Declared in `kui.h`.

### `kui_test_answer`

```c
bool kui_test_answer(KuiApp app, int id, int status, const char *headers, const char *body);
```

Declared in `kui.h`.

### `kui_test_event`

```c
bool kui_test_event(KuiApp app, const char *line);
```

Declared in `kui.h`.

### `kui_test_nodes`

```c
int kui_test_nodes(KuiApp app);
```

Declared in `kui.h`.

### `kui_test_number`

```c
double kui_test_number(KuiApp app, int position, int what);
```

Declared in `kui.h`.

### `kui_test_pending`

```c
bool kui_test_pending(KuiApp app);
```

Declared in `kui.h`.

### `kui_test_picture`

```c
int kui_test_picture(void);
```

The next picture that the engine wants from the web and a test has not seen yet, or 0; its window, and its address byte by byte, -1 past the end. The body of its answer names a picture file.

Declared in `kui.h`.

### `kui_test_picture_byte`

```c
int kui_test_picture_byte(int id, int index);
```

Declared in `kui.h`.

### `kui_test_picture_window`

```c
KuiApp kui_test_picture_window(int id);
```

Declared in `kui.h`.

### `kui_test_prepare`

```c
void kui_test_prepare(void);
```

Declared in `kui.h`.

### `kui_test_serve`

```c
void kui_test_serve(bool on);
```

Declared in `kui.h`.

### `kui_test_text_byte`

```c
int kui_test_text_byte(KuiApp app, int position, int what, int index);
```

Declared in `kui.h`.

### `kui_test_text_length`

```c
int kui_test_text_length(KuiApp app, int position, int what);
```

Declared in `kui.h`.

### `kui_tooltip_byte`

```c
int kui_tooltip_byte(KuiApp app, int index);
```

Declared in `kui.h`.

### `kui_tooltip_len`

```c
int kui_tooltip_len(KuiApp app);
```

The tooltip of the element under the pointer, or of the nearest one around it. An app draws it on systems that have no tooltip of their own.

Declared in `kui.h`.

### `kui_touch_hold`

```c
void kui_touch_hold(KuiApp app, bool sideways, bool up_down);
```

Keeps the drag of the finger that is down for the app, along one axis or both, so the list around it does not scroll with it. Call it while the app handles the pointer-down event.

Declared in `kui.h`.

### `kui_tray_byte`

```c
int kui_tray_byte(int index);
```

The items a headless run shows; -1 without an icon.

Declared in `kui.h`.

### `kui_tray_set`

```c
bool kui_tray_set(KuiApp app, bool shown, const char *icon, const char *items);
```

An icon beside the clock whose menu lists `items`, one a line, between Open and Quit. An empty icon is the app's own. Returns whether the desktop shows it.

Declared in `kui.h`.

### `kui_tree_json`

```c
int kui_tree_json(KuiApp app, const char *path);
```

Declared in `kui.h`.

### `kui_ts_highlight`

```c
int kui_ts_highlight(const char *source);
```

Run a Git command in `dir`; output remains available until the next call.

Declared in `kui.h`.

### `kui_ts_token_count`

```c
int kui_ts_token_count(void);
```

Declared in `kui.h`.

### `kui_ts_token_kind`

```c
int kui_ts_token_kind(double index);
```

Declared in `kui.h`.

### `kui_ts_token_length`

```c
int kui_ts_token_length(double index);
```

Declared in `kui.h`.

### `kui_ts_token_start`

```c
int kui_ts_token_start(double index);
```

Declared in `kui.h`.

### `kui_unlock`

```c
int kui_unlock(KuiApp app, const char *reason);
```

Asks the person to show that the device is theirs, with a fingerprint, their face or the device's own code. The answer is "yes", or closed when they did not. It fails where the device has no such lock.

Declared in `kui.h`.

### `kui_update_install`

```c
bool kui_update_install(bool relaunch);
```

Puts the prepared release in place and optionally starts it. Call it after kui\_app\_destroy and exit soon after: on Windows the release's installer waits for this program to end.

Declared in `kui.h`.

### `kui_update_kind`

```c
int kui_update_kind(void);
```

Declared in `kui.h`.

### `kui_update_prepare`

```c
bool kui_update_prepare(KuiApp app, const char *file, const char *sha512, int msg);
```

Declared in `kui.h`.

### `kui_update_state`

```c
int kui_update_state(void);
```

Declared in `kui.h`.

### `kui_update_verify`

```c
bool kui_update_verify(const char *text, const char *signature, const char *key);
```

Whether text carries this Ed25519 signature (128 hex digits) of the key (64 hex digits).

Declared in `kui.h`.

### `kui_version`

```c
const char *kui_version(void);
```

Declared in `kui.h`.

### `kui_wake`

```c
void kui_wake(KuiApp app);
```

Wake the event loop after a worker posts a message.

Declared in `kui.h`.

### `kui_waker`

```c
double kui_waker(void);
```

The address of kk\_wake, for a library that ends work on its own threads and only knows how to call a function.

Declared in `kui.h`.

### `kui_web_can_move`

```c
bool kui_web_can_move(int id, int step);
```

-1 back, 1 forward, 0 loads it again

Declared in `kui.h`.

### `kui_web_close`

```c
void kui_web_close(int id);
```

Declared in `kui.h`.

### `kui_web_go`

```c
void kui_web_go(int id, const char *address);
```

Declared in `kui.h`.

### `kui_web_move`

```c
void kui_web_move(int id, int step);
```

Declared in `kui.h`.

### `kui_web_open`

```c
int kui_web_open(KuiApp app, const char *key, const char *sites, bool remembers, bool scripts, int msg);
```

Declared in `kui.h`.

### `kui_web_show`

```c
void kui_web_show(int id, const char *html);
```

https, or http on this computer

Declared in `kui.h`.

### `kui_web_state`

```c
int kui_web_state(int id);
```

Declared in `kui.h`.

### `kui_web_text_byte`

```c
int kui_web_text_byte(int id, int what, int index);
```

KUI\_WEB\_TITLE, KUI\_WEB\_ADDRESS or KUI\_WEB\_PROBLEM

Declared in `kui.h`.

### `kui_web_text_length`

```c
int kui_web_text_length(int id, int what);
```

Declared in `kui.h`.

### `kui_window_frame`

```c
int kui_window_frame(KuiApp app, int field);
```

The window's place while it is neither maximized nor fullscreen: x, y, width and height as fields 0 to 3, and 1 for a maximized window as field 4. The width is 0 in a headless run.

Declared in `kui.h`.

### `kui_window_named`

```c
KuiApp kui_window_named(KuiApp app, const char *key);
```

The app's window with this key, from any of its windows, or 0. An empty key names the first window.

Declared in `kui.h`.

### `kui_window_open`

```c
KuiApp kui_window_open(KuiApp owner, const char *key, const char *title, int width, int height, int flags);
```

Another window of an app that is open, for a desktop. It takes the owner's fonts, theme and languages, opens beside it, and always sends KUI\_EVENT\_CLOSE instead of closing. kui\_event\_poll of the owner waits for the events of all its windows, and kui\_event\_window says which of them the last one was for. 0 when it could not open.

Declared in `kui.h`.

### `kui_window_raise`

```c
void kui_window_raise(KuiApp app);
```

Shows the window in front of others, also after it was minimized.

Declared in `kui.h`.

### `kui_window_restore`

```c
void kui_window_restore(int x, int y, int width, int height, bool maximized);
```

The place the next resizable window opens at, in screen points. A place that no display shows any more is ignored; a size larger than the display is reduced.

Declared in `kui.h`.

### `kui_window_start_hidden`

```c
void kui_window_start_hidden(void);
```

The next window opens hidden, until kui\_window\_raise.

Declared in `kui.h`.

### `kui_window_title`

```c
void kui_window_title(KuiApp app, const char *title);
```

Declared in `kui.h`.

### `kui_window_visible`

```c
bool kui_window_visible(KuiApp app);
```

Declared in `kui.h`.
