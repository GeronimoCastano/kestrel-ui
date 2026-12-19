#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void check(bool ok, const char *message) {
    if (!ok) {
        fprintf(stderr, "transition: %s\n", message);
        failures++;
    }
}

/* One frame as the app drives the engine. An app rebuilds its style every frame: the engine writes
 * animated values back into the style, so the values the app set are restored before the transitions
 * are applied, as a rebuilt tree does. */
static void apply_frame(KuiAppRec *app) {
    static const double flex_basis[6] = {-1.0, 100.0, -1.0, 40.0, 40.0, 40.0};
    for (int i = 0; i < app->node_count; i++) {
        KuiStyle *style = &app->nodes[i].style;
        style->translate_x = 0.0;
        style->translate_y = 0.0;
        style->rotate = 0.0;
        style->visual_scale = 1.0;
        style->flex_basis = i < 6 ? flex_basis[i] : -1.0;
    }
    KuiStyle *panel = &app->nodes[0].style;
    panel->width = 100.0;
    panel->height = 100.0;
    panel->min_width = 0.0;
    panel->min_height = 0.0;
    for (int side = 0; side < 4; side++) {
        panel->padding[side] = 10.0;
        panel->margin[side] = 0.0;
    }
    kui_apply_box_transitions(app);
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    KuiNodeRec *nodes = calloc(6, sizeof(*nodes));
    check(app != NULL && nodes != NULL, "allocation");
    if (app == NULL || nodes == NULL) return 1;
    app->nodes = nodes;
    app->node_count = 2;
    app->root = 0;
    app->hovered = 0;
    app->press_node = -1;
    app->width = 200;
    app->height = 200;
    app->focused = -1;

    KuiNodeRec *node = &nodes[0];
    node->used = true;
    node->kind = KUI_BOX;
    node->parent = node->next_sibling = -1;
    node->first_child = node->last_child = 1;
    node->x = 50;
    node->y = 50;
    node->w = 100;
    node->h = 100;
    node->style.opacity = 1.0;
    node->style.hover_opacity = 0.5;
    node->style.has_hover_opacity = true;
    node->style.radius[0] = node->style.radius[1] = 16.0;
    node->style.radius[2] = node->style.radius[3] = 16.0;
    node->style.radius[1] = 40.0; /* already at its hover value */
    node->style.radius[2] = 0.0;
    node->style.hover_radius = 40.0;
    node->style.has_hover_radius = true;
    node->style.active_opacity = 0.25;
    node->style.has_active_opacity = true;
    node->style.active_radius = 4.0;
    node->style.has_active_radius = true;
    node->style.width = 100.0;
    node->style.hover_width = 160.0;
    node->style.has_hover_width = true;
    node->style.height = 100.0;
    node->style.hover_height = 140.0;
    node->style.has_hover_height = true;
    node->style.padding[0] = node->style.padding[1] = 10.0;
    node->style.padding[2] = node->style.padding[3] = 10.0;
    node->style.hover_padding = 24.0;
    node->style.has_hover_padding = true;
    node->style.hover_padding_side[0] = 30.0;
    node->style.has_hover_padding_side[0] = true;
    node->style.hover_padding_side[2] = 4.0;
    node->style.has_hover_padding_side[2] = true;
    node->style.hover_margin_side[1] = 12.0;
    node->style.has_hover_margin_side[1] = true;
    node->style.hover_translate_x = 40.0;
    node->style.has_hover_translate_x = true;
    node->style.active_translate_y = 20.0;
    node->style.has_active_translate_y = true;
    node->style.transition_ms = 100.0;
    node->style.transition_fill = true;
    node->style.transition_opacity = true;
    node->style.transition_radius = true;
    node->style.transition_layout = true;
    node->style.transition_shadow = true;
    node->style.transition_transform = true;
    node->style.transition_basis = true;
    node->style.transition_easing = 0;
    node->style.fill = 0x000000FFu;

    KuiNodeRec *child = &nodes[1];
    child->used = true;
    child->kind = KUI_BOX;
    child->parent = 0;
    child->first_child = child->last_child = child->next_sibling = -1;
    child->x = 60; child->y = 60; child->w = 20; child->h = 20;
    child->style.opacity = 1.0;
    child->style.fill = 0xFFFFFFFFu;

    app->time_ms = 0.0;
    kui_render_collect(app);
    check(app->quad_count > 0, "rest quad");
    float rest_alpha = app->quads[0].color[3];
    float rest_radius = app->quads[0].radii[0];
    check(fabsf(rest_alpha - 1.0f) < 0.01f, "rest opacity");
    check(fabsf(rest_radius - 16.0f) < 0.1f, "rest radius");

    app->time_ms = 50.0;
    kui_render_collect(app);
    float mid_alpha = (float)kui_node_state(app, 0)->opacity_value;
    float mid_radius = app->quads[0].radii[0];
    check(fabsf(app->quads[0].radii[1] - 40.0f) < 0.1f, "unchanged corner stays fixed");
    check(fabsf(app->quads[0].radii[2] - 20.0f) < 0.1f, "square corner starts at zero");
    check(mid_alpha > 0.5f && mid_alpha < 1.0f, "mid opacity");
    check(mid_radius > 16.0f && mid_radius < 40.0f, "mid radius");

    app->time_ms = 150.0;
    kui_render_collect(app);
    float end_alpha = (float)kui_node_state(app, 0)->opacity_value;
    float end_radius = app->quads[0].radii[0];
    check(fabsf(end_alpha - 0.5f) < 0.01f, "end opacity");
    check(app->quad_count > 1, "child quad");
    check(fabsf(app->quads[1].color[0] - 0.5f) < 0.01f, "group opacity preblends child");
    check(fabsf(app->quads[1].color[3] - 1.0f) < 0.01f, "group child stays opaque");
    check(fabsf(end_radius - 40.0f) < 0.1f, "end radius");

    app->press_node = 0;
    app->time_ms = 250.0;
    kui_render_collect(app);
    app->time_ms = 300.0;
    kui_render_collect(app);
    float press_alpha = (float)kui_node_state(app, 0)->opacity_value;
    check(press_alpha > 0.25f && press_alpha < 0.5f, "active opacity mid");

    app->time_ms = 400.0;
    kui_render_collect(app);
    float press_end_alpha = (float)kui_node_state(app, 0)->opacity_value;
    float press_end_radius = app->quads[0].radii[0];
    check(fabsf(press_end_alpha - 0.25f) < 0.01f, "active opacity end");
    check(fabsf(press_end_radius - 4.0f) < 0.1f, "active radius end");

    app->press_node = -1;
    app->hovered = 0;
    app->time_ms = 600.0;
    apply_frame(app);
    float layout_rest = (float)node->style.width;
    check(fabsf(layout_rest - 100.0f) < 0.1f, "layout rest width");

    app->time_ms = 650.0;
    apply_frame(app);
    float layout_mid = (float)node->style.width;
    check(layout_mid > 100.0f && layout_mid < 160.0f, "layout mid width");

    app->time_ms = 750.0;
    apply_frame(app);
    float layout_end = (float)node->style.width;
    check(fabsf(layout_end - 160.0f) < 0.1f, "layout end width");
    check(fabsf((float)node->style.height - 140.0f) < 0.1f, "layout end height");
    check(fabsf((float)node->style.padding[0] - 30.0f) < 0.1f, "layout left padding override");
    check(fabsf((float)node->style.padding[1] - 24.0f) < 0.1f, "layout top padding uniform");
    check(fabsf((float)node->style.padding[2] - 4.0f) < 0.1f, "layout right padding override");
    check(fabsf((float)node->style.margin[1] - 12.0f) < 0.1f, "layout top margin override");

    app->hovered = -1;
    app->time_ms = 800.0;
    apply_frame(app);
    app->time_ms = 850.0;
    apply_frame(app);
    check(node->style.width > 100.0f && node->style.width < 160.0f, "layout reverse mid");
    app->time_ms = 950.0;
    apply_frame(app);
    check(fabsf((float)node->style.width - 100.0f) < 0.1f, "layout reverse end");
    check(fabsf((float)node->style.padding[0] - 10.0f) < 0.1f, "layout reverse padding");

    app->hovered = 0;
    app->press_node = -1;
    app->time_ms = 1000.0;
    apply_frame(app);
    app->time_ms = 1050.0;
    apply_frame(app);
    check(node->style.translate_x > 0.0f && node->style.translate_x < 40.0f, "translate mid");

    app->time_ms = 1100.0;
    apply_frame(app);
    check(fabsf((float)node->style.translate_x - 40.0f) < 0.1f, "translate end");

    app->press_node = 0;
    app->time_ms = 1200.0;
    apply_frame(app);
    app->time_ms = 1250.0;
    apply_frame(app);
    check(node->style.translate_y > 0.0f && node->style.translate_y < 20.0f, "translate active mid");

    app->time_ms = 1350.0;
    apply_frame(app);
    check(fabsf((float)node->style.translate_y - 20.0f) < 0.1f, "translate active end");

    app->press_node = -1;
    app->hovered = 0;
    node->style.hover_min_width = 180.0;
    node->style.has_hover_min_width = true;
    app->time_ms = 1500.0;
    apply_frame(app);
    app->time_ms = 1550.0;
    apply_frame(app);
    check(node->style.min_width > 0.0f && node->style.min_width < 180.0f, "min width mid");
    app->time_ms = 1650.0;
    apply_frame(app);
    check(fabsf((float)node->style.min_width - 180.0f) < 0.1f, "min width end");

    node->style.has_hover_opacity = false;
    node->style.has_active_opacity = false;
    node->style.opacity = 1.0;
    node->style.hover_shadow_color = 0x000000FFu;
    node->style.has_hover_shadow = true;
    node->style.hover_shadow_y = 10.0;
    node->style.hover_shadow_blur = 5.0;
    app->hovered = 0;
    app->time_ms = 2000.0;
    kui_render_collect(app);
    app->time_ms = 2050.0;
    kui_render_collect(app);
    bool shadow_mid = false;
    for (int i = 0; i < app->quad_count; i++) {
        if (app->quads[i].kind == 3 && app->quads[i].color[3] > 0.0f && app->quads[i].color[3] < 1.0f) shadow_mid = true;
    }
    check(shadow_mid, "hover shadow mid");
    app->time_ms = 2150.0;
    kui_render_collect(app);
    bool shadow_end = false;
    for (int i = 0; i < app->quad_count; i++) {
        if (app->quads[i].kind == 3 && app->quads[i].color[3] > 0.99f) shadow_end = true;
    }
    check(shadow_end, "hover shadow end");

    /* Disabled property masks snap instead of animating. */
    node->style.transition_opacity = false;
    node->style.has_hover_opacity = true;
    node->style.opacity = 1.0;
    node->style.hover_opacity = 0.5;
    app->hovered = 0;
    app->time_ms = 2200.0;
    kui_render_collect(app);
    check(fabsf((float)kui_node_state(app, 0)->opacity_value - 0.5f) < 0.01f, "disabled opacity snaps");

    node->style.transition_radius = false;
    app->hovered = -1;
    app->time_ms = 2250.0;
    kui_render_collect(app);
    check(fabsf(app->quads[0].radii[0] - 16.0f) < 0.1f, "disabled radius snaps");


    node->style.transition_layout = false;
    node->style.width = 100.0;
    app->hovered = 0;
    app->time_ms = 2300.0;
    apply_frame(app);
    check(fabsf((float)node->style.width - 160.0f) < 0.1f, "disabled layout snaps");

    node->style.transition_shadow = false;
    app->time_ms = 2400.0;
    kui_render_collect(app);
    bool shadow_partial = false;
    for (int i = 0; i < app->quad_count; i++) {
        if (app->quads[i].kind == 3 && app->quads[i].color[3] > 0.0f && app->quads[i].color[3] < 0.99f)
            shadow_partial = true;
    }
    check(!shadow_partial, "disabled shadow snaps");


    /* Hover and active flex-basis animate between two lengths. */
    app->node_count = 3;
    KuiNodeRec *flex = child;
    flex->style.transition_layout = true;
    flex->style.transition_transform = true;
    flex->style.transition_basis = true;
    flex->style.transition_ms = 100.0;
    flex->style.flex_basis = 100.0;
    flex->style.hover_flex_basis = 160.0;
    flex->style.has_hover_flex_basis = true;
    flex->style.active_flex_basis = 120.0;
    flex->style.has_active_flex_basis = true;
    app->press_node = -1;
    app->hovered = 1;
    app->time_ms = 2500.0;
    apply_frame(app);
    app->time_ms = 2550.0;
    apply_frame(app);
    check(flex->style.flex_basis > 100.0 && flex->style.flex_basis < 160.0, "flex basis hover mid");
    app->time_ms = 2650.0;
    apply_frame(app);
    check(fabs(flex->style.flex_basis - 160.0) < 0.1, "flex basis hover end");
    app->hovered = -1;
    app->time_ms = 2700.0;
    apply_frame(app);
    app->time_ms = 2750.0;
    apply_frame(app);
    check(flex->style.flex_basis > 100.0 && flex->style.flex_basis < 160.0, "flex basis reverse mid");
    app->time_ms = 2850.0;
    apply_frame(app);
    check(fabs(flex->style.flex_basis - 100.0) < 0.1, "flex basis reverse end");
    app->press_node = 1;
    app->time_ms = 2950.0;
    apply_frame(app);
    app->time_ms = 3000.0;
    apply_frame(app);
    check(flex->style.flex_basis > 100.0 && flex->style.flex_basis < 120.0, "flex basis active mid");
    app->time_ms = 3100.0;
    apply_frame(app);
    check(fabs(flex->style.flex_basis - 120.0) < 0.1, "flex basis active end");
    app->press_node = -1;

    /* Auto has no length to interpolate, so a change to or from it is instant. */
    KuiNodeRec *auto_node = &nodes[2];
    auto_node->used = true;
    auto_node->kind = KUI_BOX;
    auto_node->parent = 0;
    auto_node->first_child = auto_node->last_child = auto_node->next_sibling = -1;
    auto_node->style.opacity = 1.0;
    auto_node->style.flex_basis = -1.0;
    auto_node->style.hover_flex_basis = 60.0;
    auto_node->style.has_hover_flex_basis = true;
    auto_node->style.transition_layout = true;
    auto_node->style.transition_basis = true;
    auto_node->style.transition_ms = 100.0;
    app->hovered = 2;
    app->time_ms = 3200.0;
    apply_frame(app);
    check(fabs(auto_node->style.flex_basis - 60.0) < 0.1, "auto to length is instant");
    app->hovered = -1;
    app->time_ms = 3210.0;
    apply_frame(app);
    check(auto_node->style.flex_basis < 0.0, "length to auto is instant");

    /* Rotate and the shadow offset each own a box transition slot, so both animate on one node. */
    flex->style.hover_rotate = 1.0;
    flex->style.has_hover_rotate = true;
    flex->style.hover_shadow_color = 0x000000FFu;
    flex->style.hover_shadow_x = 10.0;
    flex->style.has_hover_shadow = true;
    flex->style.transition_shadow = true;
    flex->style.has_hover_flex_basis = false;
    flex->style.has_active_flex_basis = false;
    flex->style.flex_basis = 100.0;
    app->hovered = 1;
    app->press_node = -1;
    double rotate_mid = 0.0, offset_mid = 0.0;
    /* Render restores style->shadow_x after it draws, so the animated offset is read from its slot. */
    for (double t = 3300.0; t <= 3400.0; t += 25.0) {
        app->time_ms = t;
        apply_frame(app);
        kui_render_collect(app);
        if (t == 3350.0) {
            rotate_mid = flex->style.rotate;
            offset_mid = kui_node_state(app, 1)->box_transition[18].value;
        }
    }
    check(rotate_mid > 0.0 && rotate_mid < 1.0, "rotate mid is not disturbed by the shadow offset");
    check(offset_mid > 0.0 && offset_mid < 10.0, "shadow offset mid is not disturbed by rotate");
    check(fabs(flex->style.rotate - 1.0) < 0.01, "rotate end");
    check(fabs(kui_node_state(app, 1)->box_transition[18].value - 10.0) < 0.1, "shadow offset end");

    /* Layout, transform and flex-basis are separate categories. Each node below lists one of them,
     * so only the listed property animates; the other two snap to their hover values. */
    for (int i = 3; i < 6; i++) {
        nodes[i].used = true;
        nodes[i].kind = KUI_BOX;
        nodes[i].parent = 0;
        nodes[i].first_child = nodes[i].last_child = nodes[i].next_sibling = -1;
        nodes[i].style.opacity = 1.0;
        nodes[i].style.transition_ms = 100.0;
        nodes[i].style.transition_layout = false;
        nodes[i].style.transition_transform = false;
        nodes[i].style.transition_basis = false;
        nodes[i].style.hover_rotate = 30.0;
        nodes[i].style.has_hover_rotate = true;
        nodes[i].style.hover_translate_x = 20.0;
        nodes[i].style.has_hover_translate_x = true;
        nodes[i].style.flex_basis = 40.0;
        nodes[i].style.hover_flex_basis = 80.0;
        nodes[i].style.has_hover_flex_basis = true;
    }
    KuiNodeRec *layout_only = &nodes[3];
    KuiNodeRec *transform_only = &nodes[4];
    KuiNodeRec *basis_only = &nodes[5];
    layout_only->style.transition_layout = true;
    transform_only->style.transition_transform = true;
    basis_only->style.transition_basis = true;
    app->node_count = 6;

    app->hovered = 3;
    app->time_ms = 3500.0;
    apply_frame(app);
    app->time_ms = 3550.0;
    apply_frame(app);
    check(fabs(layout_only->style.rotate - 30.0) < 0.1, "rotate snaps when only layout is listed");
    check(fabs(layout_only->style.translate_x - 20.0) < 0.1, "translate snaps when only layout is listed");
    check(fabs(layout_only->style.flex_basis - 80.0) < 0.1, "flex basis snaps when only layout is listed");

    app->hovered = 4;
    app->time_ms = 3600.0;
    apply_frame(app);
    app->time_ms = 3650.0;
    apply_frame(app);
    check(transform_only->style.rotate > 0.0 && transform_only->style.rotate < 30.0,
          "rotate animates when transform is listed");
    check(transform_only->style.translate_x > 0.0 && transform_only->style.translate_x < 20.0,
          "translate animates when transform is listed");
    check(fabs(transform_only->style.flex_basis - 80.0) < 0.1, "flex basis snaps when only transform is listed");

    app->hovered = 5;
    app->time_ms = 3700.0;
    apply_frame(app);
    app->time_ms = 3750.0;
    apply_frame(app);
    check(basis_only->style.flex_basis > 40.0 && basis_only->style.flex_basis < 80.0,
          "flex basis animates when it is listed");
    check(fabs(basis_only->style.rotate - 30.0) < 0.1, "rotate snaps when only flex-basis is listed");
    app->hovered = -1;

    /* `transition` declared in the :hover rule alone: entering eases, leaving snaps back. */
    node->style.transition_on_hover = true;
    app->time_ms = 5000.0;
    apply_frame(app);
    app->time_ms = 5200.0;
    apply_frame(app);
    check(fabs(node->style.translate_x) < 0.1, "hover-only transition rests");
    app->hovered = 0;
    app->time_ms = 5300.0;
    apply_frame(app);
    app->time_ms = 5350.0;
    apply_frame(app);
    check(node->style.translate_x > 0.0 && node->style.translate_x < 40.0, "hover-only transition eases in");
    app->hovered = -1;
    app->time_ms = 5360.0;
    apply_frame(app);
    check(fabs(node->style.translate_x) < 0.1, "hover-only transition snaps back");
    node->style.transition_on_hover = false;

    /* At half time, a 50% ellipse has 25% radii on each axis. A reversal
     * halfway through a linear transition returns in half the time. */
    app->hovered = -1;
    node->style.transition_ms = 100;
    node->style.transition_easing = KUI_EASE_LINEAR;
    node->style.transition_radius = true;
    node->style.has_hover_radius = true;
    node->style.hover_radius = 0;
    node->style.radius_percent_x = node->style.radius_percent_y = .5;
    app->time_ms = 3950;
    apply_frame(app);
    app->hovered = 0;
    app->time_ms = 3960;
    apply_frame(app);
    app->time_ms = 4010;
    apply_frame(app);
    check(fabs(node->style.radius_percent_x - .25) < .001 &&
          fabs(node->style.radius_percent_y - .25) < .001, "percentage radii interpolate");
    app->hovered = -1;
    node->style.radius_percent_x = node->style.radius_percent_y = .5;
    apply_frame(app);
    app->time_ms = 4060;
    node->style.radius_percent_x = node->style.radius_percent_y = .5;
    apply_frame(app);
    check(fabs(node->style.radius_percent_x - .5) < .001, "interrupted transition reverses in proportion");

    /* An opacity a keyframe animation writes starts no transition, even on a node that transitions
     * opacity (buttons-5's glitch labels each show for 60 ms under a 300 ms transition). */
    app->hovered = -1;
    child->style.transition_ms = 300.0;
    child->style.transition_opacity = true;
    child->style.opacity = 1.0;
    app->time_ms = 6000.0;
    kui_render_collect(app);
    child->style.opacity = 0.0;
    app->time_ms = 6016.0;
    kui_node_state(app, 1)->opacity_anim_ms = app->time_ms;
    kui_render_collect(app);
    check(fabs(kui_node_state(app, 1)->opacity_value) < 0.01, "animated opacity skips the transition");
    child->style.opacity = 1.0;
    app->time_ms = 6032.0;
    kui_render_collect(app);
    app->time_ms = 6100.0;
    kui_render_collect(app);
    check(kui_node_state(app, 1)->opacity_value > 0.0 && kui_node_state(app, 1)->opacity_value < 0.5,
          "a style change after the animation still transitions");

    free(nodes);
    free(app);
    return failures == 0 ? 0 : 1;
}
