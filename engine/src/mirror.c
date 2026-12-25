/* Right-to-left windows.
 *
 * The layout runs as in any window, from left to right. When it is done, each box moves to the other side
 * of the window, so the app's rows, paddings, positions and slides all turn around at once. Texts and
 * pictures inside the boxes keep their look.
 *
 * App code goes on working with the positions it laid out. Every coordinate it reads or hands over passes
 * through here, and so do the arrow keys. A drag toward the start of a slider lowers its value in both
 * directions, and no control has to know. */
#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { PLAIN, MIRRORED, KEPT, REFLECTED };

void kui_app_mirror(KuiApp handle, bool on) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return;
    /* KUI_MIRROR=1 shows any app from right to left, to try it without a translation. */
    static int always = -1;
    if (always < 0) {
        const char *asked = getenv("KUI_MIRROR");
        always = asked != NULL && strcmp(asked, "1") == 0;
    }
    on = on || always;
#ifdef SDL_PLATFORM_IOS
    if (app->mirrored != on) kui_uikit_mirror(on);
#endif
    app->mirrored = on;
}

double kui_lead_inset(const KuiAppRec *app) { return app->mirrored ? app->inset_right : app->inset_left; }
double kui_trail_inset(const KuiAppRec *app) { return app->mirrored ? app->inset_left : app->inset_right; }

static double across(const KuiAppRec *app, double x) { return (double)app->width - x; }

/* Boxes arrive where the layout put them, with scrolling and slides, in tree order. */
void kui_mirror_place(KuiAppRec *app, int index) {
    KuiNodeRec *node = &app->nodes[index];
    node->mirror_zone = PLAIN;
    node->mirror_dx = 0.0;
    if (!app->mirrored) return;
    const KuiNodeRec *parent = node->parent >= 0 ? &app->nodes[node->parent] : NULL;
    if (parent != NULL && parent->mirror_zone >= KEPT) {
        node->mirror_zone = parent->mirror_zone;
        node->mirror_dx = parent->mirror_dx;
    } else {
        node->mirror_zone = node->style.mirror == KUI_MIRROR_NEVER ? KEPT
                          : node->style.mirror == KUI_MIRROR_REFLECT ? REFLECTED : MIRRORED;
        node->mirror_dx = across(app, node->x + node->w) - node->x;
    }
    node->x += node->mirror_dx;
}

/* A link's box comes from the lines of its text, so it is in place already. */
void kui_mirror_link(const KuiAppRec *app, const KuiNodeRec *text, KuiNodeRec *link) {
    link->mirror_zone = text->mirror_zone;
    link->mirror_dx = text->mirror_zone == MIRRORED ? 2.0 * link->x + link->w - (double)app->width : text->mirror_dx;
}

/* The box that is turned around as a picture; its parts share its turn. */
bool kui_mirror_reflects(const KuiNodeRec *node) {
    return node->mirror_zone == REFLECTED && node->style.mirror == KUI_MIRROR_REFLECT;
}

/* A side of a node, 0 left and 2 right, as an index into the styles that the app wrote. */
int kui_mirror_side(const KuiNodeRec *node, int side) {
    return node->mirror_zone == MIRRORED && !node->mirror_swapped ? 2 - side : side;
}

/* The same for the side that the app calls left or right. */
int kui_mirror_written_side(const KuiNodeRec *node, int side) {
    return node->mirror_swapped ? 2 - side : side;
}

int kui_mirror_text_align(const KuiNodeRec *node) {
    int align = node->style.text_align;
    return align == 1 ? 1 : kui_mirror_side(node, align);
}

/* The left edge that the app's own layout gave this node. */
double kui_mirror_layout_x(const KuiNodeRec *node) { return node->x - node->mirror_dx; }

static double swapped_angle(double degrees) { return degrees == 0.0 ? 0.0 : 360.0 - degrees; }

static void swap_double(double *a, double *b) { double c = *a; *a = *b; *b = c; }
static void swap_int(int *a, int *b) { int c = *a; *a = *b; *b = c; }
static void swap_color(uint32_t *a, uint32_t *b) { uint32_t c = *a; *a = *b; *b = c; }
static void swap_bool(bool *a, bool *b) { bool c = *a; *a = *b; *b = c; }

/* Drawing reads the sides of a style in many places, so it gets styles whose sides are swapped, and the
 * app's own back when it is done. Shadows and gradients turn too: a fade that starts under a title has to
 * stay under it. */
void kui_mirror_draw(KuiAppRec *app, bool begin) {
    if (app->mirror_drawing == begin || (begin && !app->mirrored)) return;
    app->mirror_drawing = begin;
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!node->used || (begin ? node->mirror_zone != MIRRORED : !node->mirror_swapped)) continue;
        node->mirror_swapped = begin;
        KuiStyle *s = &node->style;
        swap_double(&s->padding[0], &s->padding[2]);
        swap_bool(&s->explicit_left, &s->explicit_right);
        swap_double(&s->border[0], &s->border[2]);
        swap_color(&s->border_side_color[0], &s->border_side_color[2]);
        swap_color(&s->hover_border_side_color[0], &s->hover_border_side_color[2]);
        swap_color(&s->active_border_side_color[0], &s->active_border_side_color[2]);
        swap_bool(&s->has_hover_border_side[0], &s->has_hover_border_side[2]);
        swap_bool(&s->has_active_border_side[0], &s->has_active_border_side[2]);
        swap_int(&s->border_side_style[0], &s->border_side_style[2]);
        swap_double(&s->radius[0], &s->radius[1]);
        swap_double(&s->radius[2], &s->radius[3]);
        swap_double(&s->clip_inset[1], &s->clip_inset[3]);
        if (s->has_clip_circle) s->clip_circle[0] = node->w - s->clip_circle[0];
        if (s->text_align != 1) s->text_align = 2 - s->text_align;
        s->shadow_x = -s->shadow_x;
        s->hover_shadow_x = -s->hover_shadow_x;
        s->active_shadow_x = -s->active_shadow_x;
        s->shadow2_x = -s->shadow2_x;
        s->shadow3_x = -s->shadow3_x;
        for (int k = 0; k < s->shadow_count; k++) {
            KuiShadowLayer *layer = kui_shadow_layer(app, s, k);
            layer->x = -layer->x;
        }
        s->gradient_angle = swapped_angle(s->gradient_angle);
        s->gradient_center_x = 1.0 - s->gradient_center_x;
        s->mask_angle = swapped_angle(s->mask_angle);
    }
}

/* Which way the coordinates of an event run. A drag keeps the way of the box where it began. */
void kui_mirror_event(KuiAppRec *app) {
    int kind = app->event_kind;
    bool holding = kind == KUI_EVENT_POINTER_UP || kind == KUI_EVENT_SWIPE || app->press_node >= 0 || app->touch_active;
    if (holding && kind != KUI_EVENT_POINTER_DOWN && app->mirror_held) {
        if (kind == KUI_EVENT_POINTER_UP || kind == KUI_EVENT_SWIPE) app->mirror_held = false;
        return;
    }
    double x = kind == KUI_EVENT_SCROLL ? app->pointer_x : app->event_x;
    double y = kind == KUI_EVENT_SCROLL ? app->pointer_y : app->event_y;
    int at = app->mirrored ? (app->event_node >= 0 ? app->event_node : kui_hit_test(app, x, y)) : -1;
    app->mirror_event_kept = at >= 0 && at < app->node_count && app->nodes[at].mirror_zone == KEPT;
    app->mirror_event_dx = app->mirror_event_kept ? app->nodes[at].mirror_dx : 0.0;
    app->mirror_held = kind == KUI_EVENT_POINTER_DOWN;
}

/* From the window to the app's layout, for the event being handled. */
double kui_mirror_to_app(const KuiAppRec *app, double x) {
    if (!app->mirrored) return x;
    return app->mirror_event_kept ? x - app->mirror_event_dx : across(app, x);
}

double kui_mirror_delta(const KuiAppRec *app, double dx) {
    return app->mirrored && !app->mirror_event_kept && dx != 0.0 ? -dx : dx;
}

/* From the app's layout to the window. The app hands back what it was given for this event, whole or
 * rounded, or a place it knows from its own layout. */
double kui_mirror_to_window(const KuiAppRec *app, const KuiNodeRec *node, double x) {
    if (!app->mirrored) return x;
    if (node != NULL) return node->mirror_zone == KEPT ? x + node->mirror_dx : across(app, x);
    const double given[] = {app->event_x, app->pointer_x};
    for (int i = 0; app->mirror_event_kept && i < 2; i++)
        if (fabs(kui_mirror_to_app(app, given[i]) - x) <= 1.0) return x + app->mirror_event_dx;
    return across(app, x);
}

/* The left edge of something `width` wide inside a node, such as its caret, in the app's layout. */
double kui_mirror_from_window(const KuiAppRec *app, const KuiNodeRec *node, double x, double width) {
    if (!app->mirrored) return x;
    return node->mirror_zone == KEPT ? x - node->mirror_dx : across(app, x) - width;
}

/* The arrow keys, unless they move the caret of a text or a part that stays as it is. */
bool kui_mirror_arrows(const KuiAppRec *app) {
    if (!app->mirrored || app->custom_text_input) return false;
    if (app->focused < 0 || app->focused >= app->node_count) return true;
    const KuiNodeRec *node = &app->nodes[app->focused];
    return node->kind != KUI_INPUT && node->mirror_zone != KEPT;
}
