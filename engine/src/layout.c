#include "internal.h"

#include <math.h>
#include <string.h>

#include <yoga/Yoga.h>

/* The style bytes Yoga reads. The transform block (translate, scale, rotate and origin) is applied
 * after Yoga, in project_layout, which runs on a cached layout too; hover and press transitions
 * rewrite those fields every frame, so hashing them would redo the whole layout for a moving
 * transform, and twice, since the frame lays out again after the transitions. */
static unsigned long long hash_layout_style(unsigned long long hash, const KuiStyle *style) {
    enum {
        BEFORE = offsetof(KuiStyle, translate_x),
        AFTER = offsetof(KuiStyle, transform_origin_y_px) + sizeof(style->transform_origin_y_px),
        END = offsetof(KuiStyle, scroll_x),
    };
    _Static_assert(BEFORE % 8 == 0 && (END - AFTER) % 8 == 0, "kui_hash_words reads whole words");
    hash = kui_hash_words(hash, style, BEFORE);
    return kui_hash_words(hash, (const char *)style + AFTER, END - AFTER);
}



static YGAlign to_align(int value) {
    switch (value) {
    case 1:
        return YGAlignFlexStart;
    case 2:
        return YGAlignCenter;
    case 3:
        return YGAlignFlexEnd;
    case 4:
        return YGAlignStretch;
    case 5:
        return YGAlignBaseline;
    case 6:
        return YGAlignSpaceBetween;
    case 7:
        return YGAlignSpaceAround;
    case 8:
        return YGAlignSpaceEvenly;
    default:
        return YGAlignAuto;
    }
}

static YGJustify to_justify(int value) {
    switch (value) {
    case 1:
        return YGJustifyFlexStart;
    case 2:
        return YGJustifyCenter;
    case 3:
        return YGJustifyFlexEnd;
    case 4:
        return YGJustifySpaceBetween;
    case 5:
        return YGJustifySpaceAround;
    case 6:
        return YGJustifySpaceEvenly;
    default:
        return YGJustifyFlexStart;
    }
}

/* A picture larger than its greatest width or height shrinks in both, as `max-width: 100%` with `height: auto` does
 * in CSS. Yoga alone cuts one side. `room_w` and `room_h` hold a greatest size that is a part of the parent's. */
static void fit_picture(const KuiStyle *s, float room_w, float room_h, YGSize *size) {
    float most_w = INFINITY, most_h = INFINITY;
    double edges_x = s->box_sizing ? 0.0 : s->padding[0] + s->padding[2] + s->border[0] + s->border[2];
    double edges_y = s->box_sizing ? 0.0 : s->padding[1] + s->padding[3] + s->border[1] + s->border[3];
    if (s->max_width > 0.0) most_w = (float)fmax(0.0, s->max_width - edges_x);
    else if (s->has_max_width_percent) most_w = room_w;
    if (s->max_height > 0.0) most_h = (float)fmax(0.0, s->max_height - edges_y);
    else if (s->has_max_height_percent) most_h = room_h;
    float scale = fminf(1.0f, fminf(most_w / size->width, most_h / size->height));
    size->width *= scale;
    size->height *= scale;
}

/* Where ALIGN_BASELINE puts a text: its first line. Yoga would take the bottom of the box. */
static float node_baseline(YGNodeConstRef ynode, float width, float height) {
    const KuiNodeRec *node = (const KuiNodeRec *)YGNodeGetContext(ynode);
    (void)width;
    if (node != NULL && node->kind == KUI_PATH) return (float)node->shape_up;
    if (node == NULL || node->owner == NULL || (node->kind != KUI_TEXT && node->kind != KUI_BUTTON && node->kind != KUI_INPUT))
        return height;
    KuiAppRec *app = (KuiAppRec *)node->owner;
    const KuiStyle *s = &node->style;
    double above = s->padding[0] + s->border[0], below = s->padding[2] + s->border[2];
    /* A button and a field of one line put their line in the middle. */
    if (node->kind != KUI_TEXT && !node->multiline)
        above += (height - above - below - kui_text_node_line_box(app, node)) / 2.0;
    return (float)(above + kui_text_node_baseline(app, node));
}

static YGSize measure_node(YGNodeConstRef ynode, float width, YGMeasureMode width_mode,
                           float height, YGMeasureMode height_mode) {
    KuiNodeRec *node = (KuiNodeRec *)YGNodeGetContext(ynode);
    YGSize size = {0.0f, 0.0f};
    if (node == NULL || node->owner == NULL) {
        return size;
    }
    KuiAppRec *owner = (KuiAppRec *)node->owner;
    double saved_line_height = owner->text_line_height;
    int saved_weight = owner->text_font_weight;
    owner->text_line_height = node->style.line_height;
    owner->text_font_weight = node->style.font_weight;
    (void)height;
    (void)height_mode;
    if (node->kind == KUI_TEXT) {
        double tw = 0.0;
        double th = 0.0;
        double max_width = width_mode == YGMeasureModeUndefined ? 0.0 : (double)width;
        kui_text_measure_node_width(owner, node, max_width, &tw, &th);
        if (width_mode == YGMeasureModeAtMost && node->style.word_break != KUI_WORD_BREAK_FIT) {
            double preferred, unused;
            kui_text_measure_node_width(owner, node, 0.0, &preferred, &unused);
            /* A shrink-to-fit block uses min(max-content, available), not the
             * width of its longest line after wrapping. */
            tw = fmin(preferred, (double)width);
        }
        size.width = (float)tw;
        size.height = (float)th;
    } else if (node->kind == KUI_BUTTON) {
        double tw = 0.0;
        double th = 0.0;
        kui_text_label_measure(owner, node, node->text, &tw, &th);
        /* Yoga adds the padding and border to a measured size, as it does for text and inputs.
         * Adding the padding here as well counted it twice. */
        size.width = (float)tw;
        size.height = (float)th;
    } else if (node->kind == KUI_IMAGE) {
        int iw = 0;
        int ih = 0;
        char key[520];
        kui_node_image_key(node, key, sizeof(key));
        kui_image_intrinsic(owner, key, &iw, &ih);
        size.width = (float)iw;
        size.height = (float)ih;
        /* A symbol is sized as a letter is, so a row that stretches its children does not enlarge it. */
        if (iw > 0 && ih > 0 && !kui_image_is_symbol(node->image_path)) {
            if (width_mode == YGMeasureModeExactly && height_mode != YGMeasureModeExactly)
                size.height = width * ih / iw;
            if (height_mode == YGMeasureModeExactly && width_mode != YGMeasureModeExactly)
                size.width = height * iw / ih;
            if (width_mode != YGMeasureModeExactly && height_mode != YGMeasureModeExactly)
                fit_picture(&node->style, width_mode == YGMeasureModeAtMost ? width : INFINITY,
                            height_mode == YGMeasureModeAtMost ? height : INFINITY, &size);
        }
    } else if (node->kind == KUI_INPUT) {
        /* An unset height is the line box, as CSS sizes an input with height: auto.
         * Yoga adds the padding and border to a measured size. */
        size.height = (float)kui_text_node_line_box(owner, node);
        if (kui_field_grows(node) && width_mode != YGMeasureModeUndefined) {
            const KuiStyle *s = &node->style;
            double beside = s->padding[0] + s->padding[2] + s->border[0] + s->border[2];
            double above = s->padding[1] + s->padding[3] + s->border[1] + s->border[3];
            size.height = (float)fmax(0.0, kui_field_height(owner, node, width + beside) - above);
        }
    }
    owner->text_line_height = saved_line_height;
    owner->text_font_weight = saved_weight;
    if (width_mode == YGMeasureModeExactly) {
        size.width = width;
    }
    if (height_mode == YGMeasureModeExactly) {
        size.height = height;
    }
    return size;
}

/* The least width of a node. A button can ask to be as wide as its text and padding, so that a long
 * label, such as a translated one, widens the button and does not run out of it. */
static float least_width(KuiAppRec *app, KuiNodeRec *node) {
    const KuiStyle *s = &node->style;
    if (s->min_width != KUI_MIN_WIDTH_TEXT || node->kind != KUI_BUTTON)
        return s->min_width > 0.0 ? (float)s->min_width : YGUndefined;
    double width = 0.0, height = 0.0;
    kui_text_label_measure(app, node, node->text, &width, &height);
    return (float)(width + s->padding[0] + s->padding[2] + s->border[0] + s->border[2]);
}

/* A framework inset that is unset is NAN, and an unset inset moves nothing. */
static double inset_px(double value) {
    return isnan(value) ? 0.0 : value;
}

/* CSS margin collapsing: margins of one sign collapse to the larger magnitude,
 * and margins of mixed sign add. */
static double collapse_margins(double a, double b) {
    if (a >= 0.0 && b >= 0.0) return a > b ? a : b;
    if (a <= 0.0 && b <= 0.0) return a < b ? a : b;
    return a + b;
}

/* Children of a display: block container. Yoga does not collapse margins, so a
 * child after the first takes the collapsed gap less the previous child's bottom
 * margin. Every child is set, so turning block flow off restores the margins. */
static void apply_block_flow(KuiAppRec *app, KuiNodeRec *node) {
    bool has_previous = false;
    double previous_bottom = 0.0;
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        KuiNodeRec *c = &app->nodes[child];
        if (!c->used || c->hidden || c->style.position == 1 || c->style.position == 4) continue;
        double top = c->style.margin[1];
        if (node->style.block_flow && has_previous) top = collapse_margins(previous_bottom, top) - previous_bottom;
        YGNodeStyleSetMargin((YGNodeRef)kui_node_state(app, child)->yoga_node, YGEdgeTop, (float)top);
        previous_bottom = c->style.margin[3];
        has_previous = true;
    }
}

/* One node's layout inputs, hashed once per frame. layout_hash mixes the result into the tree
 * hash and build_node compares it with the previous frame, so the style bytes are read once. */
static unsigned long long node_layout_hash(const KuiAppRec *app, int index) {
    const KuiNodeRec *node = &app->nodes[index];
    unsigned long long hash = 1469598103934665603ULL;
    hash = kui_hash_bytes(hash, &node->kind, sizeof(node->kind));
    hash = kui_hash_bytes(hash, &node->hidden, sizeof(node->hidden));
    hash = kui_hash_bytes(hash, &node->clip, sizeof(node->clip));
    hash = hash_layout_style(hash, &node->style);
    hash = kui_hash_bytes(hash, node->text, strlen(node->text));
    /* An input's preedit is measured like text, and spans carry their own size and weight. */
    hash = kui_hash_bytes(hash, node->preedit, strlen(node->preedit));
    hash = kui_hash_bytes(hash, &node->style.wrap, sizeof(node->style.wrap));
    for (int i = 0; i < node->span_count && i < KUI_TEXT_SPAN_CAP; i++) {
        const KuiTextSpan *span = &app->text_span_arena[node->span_first + i];
        hash = kui_hash_bytes(hash, &span->start, sizeof(span->start));
        hash = kui_hash_bytes(hash, &span->end, sizeof(span->end));
        hash = kui_hash_bytes(hash, &span->family, sizeof(span->family));
        hash = kui_hash_bytes(hash, &span->font_size, sizeof(span->font_size));
        hash = kui_hash_bytes(hash, &span->weight, sizeof(span->weight));
        hash = kui_hash_bytes(hash, &span->flags, sizeof(span->flags));
    }
    /* What kui_node_image_key names, without writing the name out. */
    hash = kui_hash_bytes(hash, &node->image_document, sizeof(node->image_document));
    if (node->image_document == 0) {
        hash = kui_hash_bytes(hash, node->image_path, strlen(node->image_path));
        unsigned version = kui_remote_version(node->image_path);
        if (version != 0) hash = kui_hash_bytes(hash, &version, sizeof(version));
    }
    hash = kui_hash_bytes(hash, node->vector_points, sizeof(node->vector_points));
    return hash;
}

static YGNodeRef build_node(KuiAppRec *app, int index, YGNodeRef parent, bool insert) {
    KuiNodeRec *node = &app->nodes[index];
    YGNodeRef ynode = (YGNodeRef)kui_node_state(app, index)->yoga_node;
    if (ynode == NULL) {
        if (app->yoga_config == NULL) {
            app->yoga_config = YGConfigNew();
            /* Preserve layout coordinates; the GPU rasterizes backing pixels.
             * Rounding each nested text line compounds visible vertical drift. */
            YGConfigSetPointScaleFactor((YGConfigRef)app->yoga_config, 0.0f);
        }
        ynode = YGNodeNewWithConfig((YGConfigRef)app->yoga_config);
        kui_node_state(app, index)->yoga_node = ynode;
    }
    unsigned long long hash = app->layout_scratch_valid ? kui_node_state(app, index)->layout_scratch
                                                        : node_layout_hash(app, index);
    bool changed = !app->has_layout || hash != kui_node_state(app, index)->node_hash;
    /* A pooled slot may have moved between parents since this owner was
     * last visited. Compare Yoga's actual edges to the current frame. */
    size_t count = 0;
    bool children_changed = false;
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        if (YGNodeGetChild(ynode, count) != (YGNodeRef)kui_node_state(app, child)->yoga_node) children_changed = true;
        ++count;
    }
    children_changed |= count != YGNodeGetChildCount(ynode);
    if (children_changed) {
        YGNodeRemoveAllChildren(ynode);
    }
    YGNodeSetContext(ynode, node);
    if (parent != NULL && insert) {
        YGNodeRef previous = YGNodeGetOwner(ynode);
        if (previous != NULL) YGNodeRemoveChild(previous, ynode);
        YGNodeInsertChild(parent, ynode, YGNodeGetChildCount(parent));
    }
    kui_node_state(app, index)->node_hash = hash;
    if (!changed && !children_changed) {
        /* A retained parent's own style can stay equal while a descendant's
         * text or constraints changed. Visit it so Yoga receives that update. */
        for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling)
            if (app->nodes[child].used) build_node(app, child, ynode, false);
        apply_block_flow(app, node);
        return ynode;
    }
    KuiStyle *s = &node->style;
    bool row = node->kind == KUI_ROW;
    bool leaf = node->kind == KUI_TEXT || node->kind == KUI_BUTTON ||
                node->kind == KUI_IMAGE || node->kind == KUI_VECTOR ||
                node->kind == KUI_TRIANGLE || node->kind == KUI_SPACER || node->kind == KUI_PATH ||
                node->kind == KUI_INPUT;
    int flex_direction = node->style.flex_direction;
    if (flex_direction == 1 || flex_direction == 3) row = true;
    if (flex_direction == 2 || flex_direction == 4) row = false;
    YGNodeStyleSetFlexDirection(ynode, row ? (flex_direction == 3 ? YGFlexDirectionRowReverse : YGFlexDirectionRow)
                                            : (flex_direction == 4 ? YGFlexDirectionColumnReverse : YGFlexDirectionColumn));
    if (!leaf || count != 0) {
        YGNodeStyleSetGap(ynode, YGGutterRow, (float)s->row_gap);
        YGNodeStyleSetGap(ynode, YGGutterColumn, (float)s->column_gap);
        YGNodeStyleSetFlexWrap(ynode, s->flex_wrap == 1 ? YGWrapWrap
                                 : (s->flex_wrap == 2 ? YGWrapWrapReverse : YGWrapNoWrap));
        YGNodeStyleSetAlignItems(ynode, s->align_items != 0 ? to_align(s->align_items)
                                                            : YGAlignStretch);
        YGNodeStyleSetJustifyContent(ynode, to_justify(s->justify_content));
        YGNodeSetMeasureFunc(ynode, NULL);
        YGNodeSetBaselineFunc(ynode, NULL);
        YGNodeStyleSetOverflow(ynode, node->clip ? YGOverflowHidden : YGOverflowVisible);
    } else {
        YGNodeSetMeasureFunc(ynode, measure_node);
        YGNodeSetBaselineFunc(ynode, node_baseline);
        /* Text/image content is external to Yoga's style cache. */
        YGNodeMarkDirty(ynode);
    }
    if (node->kind == KUI_PATH && node->shape_family > 0) YGNodeSetBaselineFunc(ynode, node_baseline);
    if (s->has_width_percent && s->width <= 0.0)
        YGNodeStyleSetWidthPercent(ynode, (float)s->width_percent);
    else
        YGNodeStyleSetWidth(ynode, (float)(s->width > 0.0 ? s->width : YGUndefined));
    if (s->has_height_percent && s->height <= 0.0)
        YGNodeStyleSetHeightPercent(ynode, (float)s->height_percent);
    else
        YGNodeStyleSetHeight(ynode, (float)(s->height > 0.0 ? s->height : YGUndefined));
    if (s->has_min_width_percent && s->min_width <= 0.0)
        YGNodeStyleSetMinWidthPercent(ynode, (float)s->min_width_percent);
    else
        YGNodeStyleSetMinWidth(ynode, least_width(app, node));
    if (s->has_min_height_percent && s->min_height <= 0.0)
        YGNodeStyleSetMinHeightPercent(ynode, (float)s->min_height_percent);
    else
        YGNodeStyleSetMinHeight(ynode, (float)(s->min_height == -2.0 ? 0.0 : (s->min_height > 0.0 ? s->min_height : YGUndefined)));
    if (s->has_max_width_percent && s->max_width <= 0.0)
        YGNodeStyleSetMaxWidthPercent(ynode, (float)s->max_width_percent);
    else
        YGNodeStyleSetMaxWidth(ynode, (float)(s->max_width > 0.0 ? s->max_width : YGUndefined));
    if (s->has_max_height_percent && s->max_height <= 0.0)
        YGNodeStyleSetMaxHeightPercent(ynode, (float)s->max_height_percent);
    else
        YGNodeStyleSetMaxHeight(ynode, (float)(s->max_height > 0.0 ? s->max_height : YGUndefined));
    YGNodeStyleSetPadding(ynode, YGEdgeLeft, (float)s->padding[0]);
    YGNodeStyleSetPadding(ynode, YGEdgeTop, (float)s->padding[1]);
    YGNodeStyleSetPadding(ynode, YGEdgeRight, (float)s->padding[2]);
    YGNodeStyleSetPadding(ynode, YGEdgeBottom, (float)s->padding[3]);
    YGNodeStyleSetMargin(ynode, YGEdgeLeft, (float)s->margin[0]);
    YGNodeStyleSetMargin(ynode, YGEdgeTop, (float)s->margin[1]);
    YGNodeStyleSetMargin(ynode, YGEdgeRight, (float)s->margin[2]);
    YGNodeStyleSetMargin(ynode, YGEdgeBottom, (float)s->margin[3]);
    YGNodeStyleSetBorder(ynode, YGEdgeLeft, (float)s->border[0]);
    YGNodeStyleSetBorder(ynode, YGEdgeTop, (float)s->border[1]);
    YGNodeStyleSetBorder(ynode, YGEdgeRight, (float)s->border[2]);
    YGNodeStyleSetBorder(ynode, YGEdgeBottom, (float)s->border[3]);
    YGNodeStyleSetFlexGrow(ynode, (float)s->flex_grow);
    YGNodeStyleSetFlexShrink(ynode, (float)s->flex_shrink);
    YGNodeStyleSetFlexBasis(ynode, (float)(s->flex_basis >= 0.0 ? s->flex_basis : YGUndefined));
    YGNodeStyleSetAspectRatio(ynode, (float)s->aspect_ratio);
    YGNodeStyleSetAlignSelf(ynode, s->align_self != 0 ? to_align(s->align_self) : YGAlignAuto);
    YGNodeStyleSetAlignContent(ynode, s->align_content != 0 ? to_align(s->align_content) : YGAlignAuto);
    YGNodeStyleSetBoxSizing(ynode, s->box_sizing ? YGBoxSizingContentBox : YGBoxSizingBorderBox);
    YGNodeStyleSetPositionType(ynode, (s->position == 1 || s->position == 4)
                                           ? YGPositionTypeAbsolute : YGPositionTypeRelative);
    YGNodeStyleSetPosition(ynode, YGEdgeLeft, isnan(s->left) ? YGUndefined : (float)s->left);
    /* The `top` of a sticky box says where it stops, and moves it only then (apply_sticky). */
    YGNodeStyleSetPosition(ynode, YGEdgeTop, isnan(s->top) || s->position == 2 ? YGUndefined : (float)s->top);
    YGNodeStyleSetPosition(ynode, YGEdgeRight, isnan(s->right) ? YGUndefined : (float)s->right);
    YGNodeStyleSetPosition(ynode, YGEdgeBottom, isnan(s->bottom) ? YGUndefined : (float)s->bottom);
    if (!isnan(s->left_percent)) YGNodeStyleSetPositionPercent(ynode, YGEdgeLeft, (float)s->left_percent);
    if (!isnan(s->top_percent) && s->position != 2) YGNodeStyleSetPositionPercent(ynode, YGEdgeTop, (float)s->top_percent);
    YGNodeStyleSetDisplay(ynode, node->hidden ? YGDisplayNone : YGDisplayFlex);
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        if (app->nodes[child].used) {
            build_node(app, child, ynode, children_changed);
        }
    }
    apply_block_flow(app, node);
    return ynode;
}

static void copy_layout(KuiAppRec *app, YGNodeRef ynode, double parent_x, double parent_y) {
    KuiNodeRec *node = (KuiNodeRec *)YGNodeGetContext(ynode);
    if (node == NULL) {
        return;
    }
    node->x = parent_x + (double)YGNodeLayoutGetLeft(ynode);
    node->y = parent_y + (double)YGNodeLayoutGetTop(ynode);
    node->w = (double)YGNodeLayoutGetWidth(ynode);
    node->h = (double)YGNodeLayoutGetHeight(ynode);
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
        if (app->nodes[child].used && app->nodes[child].layout != NULL) {
            copy_layout(app, (YGNodeRef)app->nodes[child].layout, node->x, node->y);
        }
    }
}

static unsigned long long layout_hash(KuiAppRec *app) {
    unsigned long long hash = 1469598103934665603ULL;
    hash = kui_hash_bytes(hash, &app->node_count, sizeof(app->node_count));
    hash = kui_hash_bytes(hash, &app->root, sizeof(app->root));
    hash = kui_hash_bytes(hash, &app->width, sizeof(app->width));
    hash = kui_hash_bytes(hash, &app->height, sizeof(app->height));
    hash = kui_hash_bytes(hash, &app->mirrored, sizeof(app->mirrored));
    hash = kui_hash_bytes(hash, &app->inset_left, sizeof(app->inset_left));
    hash = kui_hash_bytes(hash, &app->inset_right, sizeof(app->inset_right));
    hash = kui_hash_bytes(hash, &app->inset_top, sizeof(app->inset_top));
    hash = kui_hash_bytes(hash, &app->inset_bottom, sizeof(app->inset_bottom));
    /* Line metrics round to device pixels. */
    hash = kui_hash_bytes(hash, &app->render_scale, sizeof(app->render_scale));
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        unsigned long long own = node_layout_hash(app, i);
        kui_node_state(app, i)->layout_scratch = own;
        hash = kui_hash_bytes(hash, &node->parent, sizeof(node->parent));
        hash = kui_hash_bytes(hash, &node->first_child, sizeof(node->first_child));
        hash = kui_hash_bytes(hash, &node->next_sibling, sizeof(node->next_sibling));
        hash = kui_hash_bytes(hash, &own, sizeof(own));
    }
    app->layout_scratch_valid = true;
    return hash;
}

static int next_in_tree(const KuiAppRec *app, int index) {
    if (app->nodes[index].first_child >= 0) return app->nodes[index].first_child;
    while (index >= 0 && app->nodes[index].next_sibling < 0) index = app->nodes[index].parent;
    return index >= 0 ? app->nodes[index].next_sibling : -1;
}

/* `auto` as in CSS. A text that may shrink takes it in a scroll view too, which has room for all of it. */
static bool automatic_minimum(const KuiAppRec *app, const KuiNodeRec *node) {
    const KuiStyle *s = &node->style;
    if (s->min_height == -1.0) return true;
    return node->kind == KUI_TEXT && s->flex_shrink > 0.0 && s->min_height == 0.0 && !s->has_min_height_percent &&
           node->parent >= 0 && app->nodes[node->parent].kind == KUI_SCROLL;
}

/* Resolve column flex items' content-based automatic minimum after widths are
 * known. Use intrinsic content instead of the height shrunk by the first layout. */
static bool automatic_min_heights(KuiAppRec *app) {
    bool requested = false;
    for (int i = 0; i < app->node_count; i++)
        if (automatic_minimum(app, &app->nodes[i])) requested = true;
    if (!requested) return false;
    double *intrinsic = calloc((size_t)app->node_count, sizeof(double) + sizeof(int));
    if (intrinsic == NULL) return false;
    int *order = (int *)(intrinsic + app->node_count), count = 0;
    for (int index = app->root; index >= 0; index = next_in_tree(app, index))
        order[count++] = index;
    while (count > 0) {
        int i = order[--count];
        KuiNodeRec *node = &app->nodes[i];
        KuiStyle *s = &node->style;
        if (!node->used || node->hidden) continue;
        double edges_y = s->padding[1] + s->padding[3] + s->border[1] + s->border[3];
        double height = 0.0;
        if (node->kind == KUI_TEXT || node->kind == KUI_BUTTON || node->kind == KUI_INPUT) {
            double width = YGNodeLayoutGetWidth((YGNodeRef)kui_node_state(app, i)->yoga_node);
            width -= s->padding[0] + s->padding[2] + s->border[0] + s->border[2];
            double unused;
            /* A button's label stays on one line. */
            if (node->kind == KUI_BUTTON) kui_text_label_measure(app, node, node->text, &unused, &height);
            else kui_text_measure_node_width(app, node, fmax(0.0, width), &unused, &height);
        } else if (node->kind == KUI_IMAGE) {
            int w, h;
            char key[520];
            kui_node_image_key(node, key, sizeof(key));
            kui_image_intrinsic(app, key, &w, &h);
            height = h;
            double laid = YGNodeLayoutGetWidth((YGNodeRef)kui_node_state(app, i)->yoga_node) - s->padding[0] - s->padding[2]
                - s->border[0] - s->border[2];
            if (w > 0 && s->width > 0) height *= s->width / w;
            else if (w > 0 && laid > 0.0 && laid < w) height *= laid / w;
        } else {
            int count = 0;
            for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
                KuiNodeRec *c = &app->nodes[child];
                if (!c->used || c->hidden || c->style.position == 1 || c->style.position == 4) continue;
                /* Contributions are border-box heights. Under content-box sizing the explicit,
                 * min and max heights are content heights, so the vertical edges are added. */
                double child_extra = c->style.box_sizing
                    ? c->style.padding[1] + c->style.padding[3] + c->style.border[1] + c->style.border[3]
                    : 0.0;
                double contribution = c->style.height > 0.0 ? c->style.height + child_extra : intrinsic[child];
                if (c->style.max_height > 0.0) contribution = fmin(contribution, c->style.max_height + child_extra);
                if (c->style.min_height > 0.0) contribution = fmax(contribution, c->style.min_height + child_extra);
                contribution += c->style.margin[1] + c->style.margin[3];
                if (node->kind == KUI_ROW) height = fmax(height, contribution);
                else height += contribution;
                count++;
            }
            if (node->kind != KUI_ROW && count > 1) height += (count - 1) * s->gap;
        }
        intrinsic[i] = height + edges_y;
        if (automatic_minimum(app, node)) {
            /* Yoga reads a min height in content-box units for a content-box node, so the
             * automatic minimum leaves out the vertical edges there. */
            double minimum = s->box_sizing ? height : intrinsic[i];
            if (s->height > 0.0) minimum = fmin(minimum, s->height);
            if (s->max_height > 0.0) minimum = fmin(minimum, s->max_height);
            YGNodeStyleSetMinHeight((YGNodeRef)kui_node_state(app, i)->yoga_node, (float)minimum);
        }
    }
    free(intrinsic);
    return true;
}

/* The bottom edge of what a scroll container's content draws, before any scrolling moves it. A
 * nested scroll or clipping box shows only what lies inside its own border. */
static void content_bottom(const KuiAppRec *app, int index, double *bottom) {
    for (int child = app->nodes[index].first_child; child >= 0; child = app->nodes[child].next_sibling) {
        const KuiNodeRec *node = &app->nodes[child];
        if (node->hidden || node->style.position == 4) continue;
        *bottom = fmax(*bottom, node->y + node->h + fmax(node->style.margin[3], 0.0));
        if (node->kind != KUI_SCROLL && !(node->clip && !node->style.clip_path_clip)) content_bottom(app, child, bottom);
    }
}

/* An offset past the end by more than a whole viewport shows nothing at all: no rubber band reaches
 * that far. The app means the end, whose offset it cannot know before this layout (a chat thread
 * that opens at its newest message), so the first frame draws the end. `layout_y` is the
 * container's own position in the coordinates its unmoved children have. */
static void clamp_scroll_to_end(const KuiAppRec *app, int index, KuiNodeRec *node, double layout_y) {
    if (node->style.scroll_y <= node->h) return;
    double bottom = layout_y;
    content_bottom(app, index, &bottom);
    double range = fmax(0.0, bottom + node->style.padding[3] + node->style.border[3] - layout_y - node->h);
    if (node->style.scroll_y > range + node->h) node->style.scroll_y = range;
}

/* DOM reconciliation can move a node underneath a later arena slot. Project
 * each box in tree order so it inherits the final parent's scroll offsets. */
static void place_in_viewport(KuiAppRec *app) {
    for (int index = next_in_tree(app, app->root); index >= 0; index = next_in_tree(app, index)) {
        KuiNodeRec *node = &app->nodes[index];
        const KuiNodeRec *parent = &app->nodes[node->parent];
        node->ancestor_scroll_x = parent->ancestor_scroll_x;
        node->ancestor_scroll_y = parent->ancestor_scroll_y;
        if (node->style.position == 4) {
            node->ancestor_scroll_x = 0.0;
            node->ancestor_scroll_y = 0.0;
        } else if (parent->kind == KUI_SCROLL) {
            node->ancestor_scroll_x += parent->style.scroll_x;
            node->ancestor_scroll_y += parent->style.scroll_y;
        }
        /* Scrolled content moves by whole device pixels, as in Chromium: text stays on the pixel
         * grid it was rasterized for, so it stays sharp and its shaped glyphs can be reused. */
        double scale = app->render_scale > 0.0 ? app->render_scale : 1.0;
        if (node->kind == KUI_SCROLL) clamp_scroll_to_end(app, index, node, node->y);
        node->x -= round(node->ancestor_scroll_x * scale) / scale;
        node->y -= round(node->ancestor_scroll_y * scale) / scale;
    }
}

static void shift_subtree_x(KuiAppRec *app, int index, double dx) {
    if (index < 0 || index >= app->node_count || dx == 0.0) return;
    KuiNodeRec *node = &app->nodes[index];
    node->x += dx;
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling)
        shift_subtree_x(app, child, dx);
}

static void shift_subtree(KuiAppRec *app, int index, double dy) {
    if (index < 0 || index >= app->node_count || dy == 0.0) return;
    KuiNodeRec *node = &app->nodes[index];
    node->y += dy;
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling)
        shift_subtree(app, child, dy);
}

static void apply_sticky(KuiAppRec *app) {
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!node->used || node->hidden || node->style.position != 2) continue;
        double anchor = node->style.top;
        for (int parent = node->parent; parent >= 0; parent = app->nodes[parent].parent) {
            if (app->nodes[parent].kind == KUI_SCROLL) {
                anchor += app->nodes[parent].y;
                break;
            }
        }
        if (node->y < anchor) {
            double dy = anchor - node->y;
            if (node->parent >= 0) {
                KuiNodeRec *parent = &app->nodes[node->parent];
                double limit = parent->y + parent->h - (node->y + node->h);
                if (limit < dy) dy = fmax(0.0, limit);
            }
            node->sticky_dy = dy;
            shift_subtree(app, i, dy);
        }
    }
}

static void apply_translate(KuiAppRec *app) {
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!node->used || node->hidden) continue;
        double dx = node->style.translate_x + node->style.translate_x_percent * node->w / 100.0;
        double dy = node->style.translate_y + node->style.translate_y_percent * node->h / 100.0;
        if (node->style.local_translate_x) {
            dy += sin(node->style.rotate) * dx;
            dx *= cos(node->style.rotate);
        }
        if (node->style.scaled_translation) {
            dx *= node->style.visual_scale;
            dy *= node->style.visual_scale;
        }
        if (dx == 0.0 && dy == 0.0) continue;
        shift_subtree_x(app, i, dx);
        shift_subtree(app, i, dy);
    }
}

/* The homogeneous divisor at a point of the node's own plane; positive in front of the viewer. */
double kui_transform_w(KuiTransform t, double x, double y) {
    return t.px * x + t.py * y + 1.0 + t.pw;
}

void kui_transform_point(KuiTransform t, double *x, double *y) {
    if (kui_transform_is_identity(t)) return;
    double px = *x, py = *y;
    double X = t.a * px + t.c * py + t.tx;
    double Y = t.b * px + t.d * py + t.ty;
    double w = kui_transform_w(t, px, py);
    if (w != 1.0) {
        if (fabs(w) < 1e-12) return;
        X /= w;
        Y /= w;
    }
    *x = X;
    *y = Y;
}

static double transform_det(KuiTransform t) {
    double h = 1.0 + t.pw;
    return t.a * (t.d * h - t.ty * t.py) - t.c * (t.b * h - t.ty * t.px) + t.tx * (t.b * t.py - t.d * t.px);
}

/* How much a small shape at a point of the node's plane grows on screen, as a length. */
double kui_transform_scale_at(KuiTransform t, double x, double y) {
    if (kui_transform_is_identity(t)) return 1.0;
    double w = fabs(kui_transform_w(t, x, y));
    return w == 1.0 ? sqrt(fabs(t.a * t.d - t.b * t.c)) : sqrt(fabs(transform_det(t)) / fmax(w * w * w, 1e-12));
}

/* The most that the plane is stretched along either of its own axes at a point. A card squeezed to its
 * edge as it turns over keeps its height, so this holds still where the area does not. */
double kui_transform_stretch_at(KuiTransform t, double x, double y) {
    if (kui_transform_is_identity(t)) return 1.0;
    double w = kui_transform_w(t, x, y);
    if (fabs(w) < 1e-9) return 1.0;
    double X = x, Y = y;
    kui_transform_point(t, &X, &Y);
    return fmax(hypot(t.a - X * t.px, t.b - Y * t.px), hypot(t.c - X * t.py, t.d - Y * t.py)) / fabs(w);
}

/* The inverse of the 3x3 matrix, from its adjugate. Its own divisor is the reciprocal of the forward
 * one, so a point of the screen that only a part behind the viewer would project to has none. */
bool kui_transform_inverse(KuiTransform t, double *x, double *y) {
    if (kui_transform_is_identity(t)) return true;
    double X = *x, Y = *y, h = 1.0 + t.pw;
    double a00 = t.d * h - t.ty * t.py, a01 = t.tx * t.py - t.c * h, a02 = t.c * t.ty - t.tx * t.d;
    double a10 = t.ty * t.px - t.b * h, a11 = t.a * h - t.tx * t.px, a12 = t.tx * t.b - t.a * t.ty;
    double a20 = t.b * t.py - t.d * t.px, a21 = t.c * t.px - t.a * t.py, a22 = t.a * t.d - t.c * t.b;
    double w = a20 * X + a21 * Y + a22;
    if (!isfinite(w) || fabs(w) < 1e-12 || w * transform_det(t) <= 0.0) return false;
    *x = (a00 * X + a01 * Y + a02) / w;
    *y = (a10 * X + a11 * Y + a12) / w;
    return true;
}

/* The bounding box of the four transformed corners, in the same rect form. A box wholly behind the
 * viewer covers nothing, and one that passes the viewer has no far edge. */
void kui_transform_rect(KuiTransform t, double rect[4]) {
    if (kui_transform_is_identity(t)) return;
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    int behind = 0;
    for (int k = 0; k < 4; k++) {
        double x = rect[0] + ((k & 1) ? rect[2] : 0.0);
        double y = rect[1] + ((k & 2) ? rect[3] : 0.0);
        if (kui_transform_w(t, x, y) <= 1e-9) behind++;
        kui_transform_point(t, &x, &y);
        if (k == 0 || x < x0) x0 = x;
        if (k == 0 || x > x1) x1 = x;
        if (k == 0 || y < y0) y0 = y;
        if (k == 0 || y > y1) y1 = y;
    }
    if (behind == 4) x1 = x0, y1 = y0;
    else if (behind > 0) x0 = y0 = -1e6, x1 = y1 = 1e6;
    rect[0] = x0;
    rect[1] = y0;
    rect[2] = x1 - x0;
    rect[3] = y1 - y0;
}

/* Measures a perspective transform from a point of `rect` in front of the viewer, the centre when it
 * is one, and scales the record so its divisor is 1 there. The caller subtracts `origin` from the
 * plane's coordinates. Flat transforms stay as they are, with a zero origin. False when the whole
 * rect is behind the viewer. */
bool kui_transform_recenter(KuiTransform *t, const double rect[4], double origin[2]) {
    origin[0] = origin[1] = 0.0;
    if (t->px == 0.0 && t->py == 0.0 && t->pw == 0.0) return true;
    double x = rect[0] + rect[2] * 0.5, y = rect[1] + rect[3] * 0.5, w = kui_transform_w(*t, x, y);
    if (w <= 1e-6) {
        for (int k = 0; k < 4; k++) {
            double cx = rect[0] + ((k & 1) ? rect[2] : 0.0), cy = rect[1] + ((k & 2) ? rect[3] : 0.0);
            double cw = kui_transform_w(*t, cx, cy);
            if (cw > w) x = cx, y = cy, w = cw;
        }
        if (w <= 1e-6) return false;
    }
    *t = (KuiTransform){t->a / w, t->b / w, t->c / w, t->d / w, (t->a * x + t->c * y + t->tx) / w,
                        (t->b * x + t->d * y + t->ty) / w, t->px / w, t->py / w, 0.0};
    origin[0] = x;
    origin[1] = y;
    return true;
}

KuiTransform kui_transform_compose(KuiTransform p, KuiTransform l) {
    if (kui_transform_is_identity(p)) return l;
    if (kui_transform_is_identity(l)) return p;
    /* The 3x3 product P*L. Its scale is kept, because the sign of the divisor carries depth. */
    double ph = 1.0 + p.pw, lh = 1.0 + l.pw;
    return (KuiTransform){p.a * l.a + p.c * l.b + p.tx * l.px, p.b * l.a + p.d * l.b + p.ty * l.px,
                          p.a * l.c + p.c * l.d + p.tx * l.py, p.b * l.c + p.d * l.d + p.ty * l.py,
                          p.a * l.tx + p.c * l.ty + p.tx * lh, p.b * l.tx + p.d * l.ty + p.ty * lh,
                          p.px * l.a + p.py * l.b + ph * l.px, p.px * l.c + p.py * l.d + ph * l.py,
                          p.px * l.tx + p.py * l.ty + ph * lh - 1.0};
}

static void shift_absolute_subtree(KuiAppRec *app, int index, double dx, double dy) {
    if (index < 0 || index >= app->node_count) return;
    KuiNodeRec *node = &app->nodes[index];
    node->x += dx;
    node->y += dy;
    for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling)
        shift_absolute_subtree(app, child, dx, dy);
}

static void fix_absolute_containing_blocks(KuiAppRec *app) {
    for (int i = app->root; i >= 0; i = next_in_tree(app, i)) {
        KuiNodeRec *node = &app->nodes[i];
        if (!node->used || node->hidden ||
            (node->style.position != 1 && node->style.position != 4) || node->parent < 0) continue;
        int cb = -1;
        if (node->style.position != 4) {
            for (int parent = node->parent; parent >= 0; parent = app->nodes[parent].parent) {
                int position = app->nodes[parent].style.position;
                if (position == 1 || position == 3 || position == 4) {
                    cb = parent;
                    break;
                }
            }
        }
        /* Offsets are measured from the containing block's padding box even when it is the
           direct parent. Yoga's own placement adds the parent's padding to left and top, so
           a direct child must not keep it. */
        double left, top, width, height;
        if (cb >= 0) {
            KuiNodeRec *box = &app->nodes[cb];
            left = box->x + box->style.border[0];
            top = box->y + box->style.border[1];
            width = box->w - box->style.border[0] - box->style.border[2];
            height = box->h - box->style.border[1] - box->style.border[3];
        } else {
            left = kui_lead_inset(app);
            top = app->inset_top;
            width = (double)app->width - app->inset_left - app->inset_right;
            height = (double)app->height - app->inset_top - app->inset_bottom;
        }
        double nx = node->x;
        double ny = node->y;
        if (!isnan(node->style.left) || !isnan(node->style.left_percent)) {
            nx = left + node->style.margin[0] + inset_px(node->style.left) + inset_px(node->style.left_percent) * width / 100.0;
        } else if (!isnan(node->style.right)) nx = left + width - node->style.right - node->w - node->style.margin[2];
        if (!isnan(node->style.top) || !isnan(node->style.top_percent)) {
            ny = top + node->style.margin[1] + inset_px(node->style.top) + inset_px(node->style.top_percent) * height / 100.0;
        } else if (!isnan(node->style.bottom)) ny = top + height - node->style.bottom - node->h - node->style.margin[3];
        shift_absolute_subtree(app, i, nx - node->x, ny - node->y);
    }
}

/* rotateY(ry) about the node's origin (ox, oy), seen from its nearest perspective ancestor: the
 * ancestor's `perspective` distance d through its centre (px, py). A point at x turns to
 * X = ox + (x - ox) cos and depth Z = -(x - ox) sin, and projects by d / (d - Z), so with
 * s = sin / d the divide is w = 1 + s (x - ox). The left edge comes toward the viewer for a
 * positive angle, as CSS turns it, and past ninety degrees the face reads mirrored. */
static KuiTransform perspective_rotate_y(const KuiAppRec *app, int index, double ox, double oy) {
    (void)oy;
    const KuiNodeRec *node = &app->nodes[index];
    double distance = 0.0, px = ox, py = node->y + node->h * 0.5;
    for (int up = node->parent; up >= 0; up = app->nodes[up].parent) {
        const KuiNodeRec *ancestor = &app->nodes[up];
        if (ancestor->style.perspective > 0.0) {
            distance = ancestor->style.perspective;
            px = ancestor->x + ancestor->w * 0.5;
            py = ancestor->y + ancestor->h * 0.5;
            break;
        }
    }
    double ry = node->style.rotate_y_now;
    double co = cos(ry), s = distance > 0.0 ? sin(ry) / distance : 0.0;
    return (KuiTransform){px * s + co, py * s, 0.0, 1.0, ox - ox * co - px * s * ox, -py * s * ox, s, 0.0, -s * ox};
}


/* ---- CSS 3D -------------------------------------------------------------------------------
 * Matrices are 4x4, row-major, acting on column vectors (x, y, z, 1) in page px with +z toward
 * the viewer, as CSS defines them. A node's full matrix maps its own plane into page space; the
 * renderer draws a plane through the 3x3 homography taken from rows and columns x, y and w. */
static void m4_mul(const double *a, const double *b, double *out) {
    double r[16];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
    memcpy(out, r, sizeof(r));
}

static void m4_identity(double *m) {
    memset(m, 0, 16 * sizeof(double));
    m[0] = m[5] = m[10] = m[15] = 1.0;
}

/* A flattened 2D transform as a 4x4 that leaves z alone. */
static void m4_from_transform(KuiTransform t, double *m) {
    bool zero = t.a == 0.0 && t.b == 0.0 && t.c == 0.0 && t.d == 0.0;
    if (zero) t.a = t.d = 1.0;
    double v[16] = {t.a, t.c, 0.0, t.tx,  t.b, t.d, 0.0, t.ty,  0.0, 0.0, 1.0, 0.0,  t.px, t.py, 0.0, 1.0 + t.pw};
    memcpy(m, v, sizeof(v));
}

static KuiTransform m4_plane(const double *m) {
    return (KuiTransform){m[0], m[4], m[1], m[5], m[3], m[7], m[12], m[13], m[15] - 1.0};
}

static bool uses_3d(const KuiAppRec *app) {
    for (int i = 0; i < app->node_count; i++) {
        const KuiNodeRec *node = &app->nodes[i];
        if (node->used && (node->style.preserve_3d || node->style.rotate_x != 0.0 || node->style.translate_z != 0.0))
            return true;
    }
    return false;
}

static bool node_in_3d(const KuiAppRec *app, const KuiNodeRec *node) {
    return node->style.rotate_x != 0.0 || node->style.translate_z != 0.0 ||
           (node->parent >= 0 && app->nodes[node->parent].style.preserve_3d);
}

static KuiTransform style_matrix(const KuiStyle *s) {
    const double *m = s->matrix;
    return (KuiTransform){m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], 0.0};
}

/* A node's own transform about (cx, cy) outside a 3D context, and whether it collapses the node. */
static double transform_origin_x(const KuiNodeRec *node) {
    double from_left = !isnan(node->style.transform_origin_x_px) ? node->style.transform_origin_x_px
                                                                : node->w * node->style.transform_origin_x;
    return kui_mirror_side(node, 0) == 0 ? node->x + from_left : node->x + node->w - from_left;
}

static KuiTransform flat_local(KuiAppRec *app, int index, double cx, double cy) {
    KuiNodeRec *node = &app->nodes[index];
    node->transform_collapsed = false;
    KuiTransform matrix = style_matrix(&node->style);
    if (!kui_transform_is_identity(matrix)) {
        /* matrix() and perspective() are about the transform origin: T(o) * M * T(-o). A node
         * with a matrix takes it in place of rotate and scale, since the converter never sets both. */
        KuiTransform to_origin = {1.0, 0.0, 0.0, 1.0, cx, cy, 0.0, 0.0, 0.0};
        KuiTransform from_origin = {1.0, 0.0, 0.0, 1.0, -cx, -cy, 0.0, 0.0, 0.0};
        return kui_transform_compose(to_origin, kui_transform_compose(matrix, from_origin));
    }
    double scale = node->style.visual_scale >= 0.0 ? node->style.visual_scale : 1.0;
    double sx = node->style.scale_x * scale, sy = node->style.scale_y * scale;
    /* An explicit scale(0) covers nothing. The all-zero matrix is
     * reserved for an absent transform in scene and GPU records. */
    node->transform_collapsed = sx == 0.0 && sy == 0.0;
    double angle = kui_mirror_reflects(node) ? -node->style.rotate : node->style.rotate;
    double shear = node->style.skew_x != 0.0 ? tan(node->style.skew_x) : 0.0;
    /* R * S: a horizontal squash of sx with a vertical squash of sy, then the rotation. A
     * negative sx mirrors the node, which is how a rotateY past ninety degrees reads. */
    double co = cos(angle), sn = sin(angle);
    double a = co * sx, b = sn * sx, c = (co * shear - sn) * sy, d = (co + sn * shear) * sy;
    KuiTransform local = {a, b, c, d, cx - a * cx - c * cy, cy - b * cx - d * cy, 0.0, 0.0, 0.0};
    if (node->style.rotate_y_projected && node->style.rotate_y_now != 0.0)
        local = kui_transform_compose(perspective_rotate_y(app, index, cx, cy), local);
    if (kui_mirror_reflects(node))
        local = kui_transform_compose(local, (KuiTransform){-1.0, 0.0, 0.0, 1.0, 2.0 * node->x + node->w, 0.0, 0.0, 0.0, 0.0});
    return local;
}

/* T(o) * Rz * Ry * Rx * Tz * skew * S * T(-o): the order the CSS functions read in the designs that
 * combine them (rotateZ(..) rotateY(..), rotateX(..) translateZ(..)). matrix() takes the place of the
 * flat parts, rotate, skew and scale, as it does outside a 3D context. */
static void node_local_3d(const KuiNodeRec *node, double cx, double cy, double *out) {
    const KuiStyle *s = &node->style;
    double scale = s->visual_scale >= 0.0 ? s->visual_scale : 1.0;
    double sx = s->scale_x * scale, sy = s->scale_y * scale;
    double z = s->rotate, y = s->rotate_y_now, x = s->rotate_x, shear = tan(s->skew_x);
    KuiTransform matrix = style_matrix(s);
    bool flat_matrix = !kui_transform_is_identity(matrix);
    if (flat_matrix) z = 0.0;
    double t1[16] = {1, 0, 0, cx,  0, 1, 0, cy,  0, 0, 1, 0,  0, 0, 0, 1};
    double rz[16] = {cos(z), -sin(z), 0, 0,  sin(z), cos(z), 0, 0,  0, 0, 1, 0,  0, 0, 0, 1};
    double ry[16] = {cos(y), 0, sin(y), 0,  0, 1, 0, 0,  -sin(y), 0, cos(y), 0,  0, 0, 0, 1};
    double rx[16] = {1, 0, 0, 0,  0, cos(x), -sin(x), 0,  0, sin(x), cos(x), 0,  0, 0, 0, 1};
    double tz[16] = {1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, s->translate_z,  0, 0, 0, 1};
    double sk[16] = {sx, shear * sy, 0, 0,  0, sy, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1};
    double t2[16] = {1, 0, 0, -cx,  0, 1, 0, -cy,  0, 0, 1, 0,  0, 0, 0, 1};
    if (flat_matrix) m4_from_transform(matrix, sk);
    m4_mul(t1, rz, out);
    if (s->translate_z_first) m4_mul(out, tz, out);
    m4_mul(out, s->rotate_x_first ? rx : ry, out);
    m4_mul(out, s->rotate_x_first ? ry : rx, out);
    if (!s->translate_z_first) m4_mul(out, tz, out);
    m4_mul(out, sk, out);
    m4_mul(out, t2, out);
}

/* The 3D pass: each node's full matrix is its parent's (whole when the parent preserves 3D,
 * flattened otherwise), then the parent's perspective, then its own transform. Nodes in a 3D
 * context take the projected plane as their transform; the rest keep the 2D one already built.
 * A plane seen mirrored shows its back face. */
static void project_3d(KuiAppRec *app) {
    app->space3d_active = uses_3d(app);
    if (!app->space3d_active) return;
    if (app->space3d_capacity < app->node_count) {
        int capacity = app->node_count + 64;
        struct KuiSpace3D *grown = realloc(app->space3d, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) { app->space3d_active = false; return; }
        app->space3d = grown;
        app->space3d_capacity = capacity;
    }
    for (int i = app->root; i >= 0; i = next_in_tree(app, i)) {
        KuiNodeRec *node = &app->nodes[i];
        struct KuiSpace3D *space = &app->space3d[i];
        double cx = transform_origin_x(node);
        double cy = !isnan(node->style.transform_origin_y_px) ? node->y + node->style.transform_origin_y_px
                                                             : node->y + node->h * node->style.transform_origin_y;
        bool in_3d = node_in_3d(app, node);
        /* A 2D node under one the pass moved takes its own flat transform on its parent's new plane. */
        bool moved = in_3d || (node->parent >= 0 && app->space3d[node->parent].moved);
        space->moved = moved;
        if (!moved) {
            m4_from_transform(node->transform, space->m);
            space->depth = 0.0;
            continue;
        }
        double parent[16];
        const KuiNodeRec *up = node->parent >= 0 ? &app->nodes[node->parent] : NULL;
        if (up == NULL) m4_identity(parent);
        else if (up->style.preserve_3d) memcpy(parent, app->space3d[node->parent].m, sizeof(parent));
        else m4_from_transform(up->transform, parent);
        if (in_3d && up != NULL && up->style.perspective > 0.0) {
            /* `perspective` on the parent: T(o) * P(d) * T(-o) about the parent's centre. */
            double ox = up->x + up->w * 0.5, oy = up->y + up->h * 0.5, d = up->style.perspective;
            double p[16];
            double t1[16] = {1, 0, 0, ox,  0, 1, 0, oy,  0, 0, 1, 0,  0, 0, 0, 1};
            double pp[16] = {1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, -1.0 / d, 1};
            double t2[16] = {1, 0, 0, -ox,  0, 1, 0, -oy,  0, 0, 1, 0,  0, 0, 0, 1};
            m4_mul(t1, pp, p);
            m4_mul(p, t2, p);
            m4_mul(parent, p, parent);
        }
        double local[16];
        if (in_3d) node_local_3d(node, cx, cy, local);
        else m4_from_transform(flat_local(app, i, cx, cy), local);
        m4_mul(parent, local, space->m);
        const double *m = space->m;
        double mx = node->x + node->w * 0.5, my = node->y + node->h * 0.5;
        double w = m[12] * mx + m[13] * my + m[15];
        space->depth = (m[8] * mx + m[9] * my + m[11]) / (fabs(w) > 1e-12 ? w : 1e-12);
        node->transform = m4_plane(m);
        node->style.backface_culled = node->style.backface_hidden && transform_det(node->transform) <= 1e-9;
    }
}

static void project_layout(KuiAppRec *app) {
    place_in_viewport(app);
    apply_sticky(app);
    apply_translate(app);
    for (int i = app->root; i >= 0; i = next_in_tree(app, i)) {
        KuiNodeRec *node = &app->nodes[i];
        kui_mirror_place(app, i);
        KuiTransform parent = node->parent >= 0 ? app->nodes[node->parent].transform
                                                : (KuiTransform){1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        node->transform = parent;
        double cx = transform_origin_x(node);
        double cy = !isnan(node->style.transform_origin_y_px)
            ? node->y + node->style.transform_origin_y_px
            : node->y + node->h * node->style.transform_origin_y;
        KuiTransform local = flat_local(app, i, cx, cy);
        if (kui_transform_is_identity(local)) continue;
        node->transform = kui_transform_compose(parent, local);
    }
    project_3d(app);
}

void kui_layout(KuiAppRec *app) {
    if (app == NULL || app->root < 0) {
        return;
    }
    app->layout_scratch_valid = false;
    unsigned long long hash = layout_hash(app);
    static int layout_trace = -1;
    if (layout_trace < 0) layout_trace = getenv("KUI_LAYOUT_TRACE") != NULL;
    if (layout_trace) {
        /* Grown on demand, only while tracing, so other runs carry no copy of every style. */
        enum { STYLE_BYTES = offsetof(KuiStyle, scroll_x) };
        static unsigned long long *previous = NULL;
        static char (*previous_style)[STYLE_BYTES] = NULL;
        static int capacity = 0;
        if (app->node_count > capacity) {
            int grown = app->node_count * 2;
            unsigned long long *hashes = SDL_realloc(previous, (size_t)grown * sizeof(*previous));
            char (*styles)[STYLE_BYTES] = hashes != NULL
                ? SDL_realloc(previous_style, (size_t)grown * sizeof(*previous_style)) : NULL;
            if (hashes != NULL) previous = hashes;
            if (styles != NULL) {
                memset(hashes + capacity, 0, (size_t)(grown - capacity) * sizeof(*previous));
                memset(styles + capacity, 0, (size_t)(grown - capacity) * sizeof(*previous_style));
                previous_style = styles;
                capacity = grown;
            }
        }
        int shown = 0;
        for (int i = 0; i < app->node_count && i < capacity; i++) {
            KuiNodeRec *node = &app->nodes[i];
            unsigned long long h = 1469598103934665603ULL;
            h = hash_layout_style(h, &node->style);
            h = kui_hash_bytes(h, node->text, strlen(node->text));
            if (h != previous[i] && app->has_layout && shown < 6) {
                size_t at = 0;
                while (at < STYLE_BYTES && ((char *)&node->style)[at] == previous_style[i][at]) at++;
                fprintf(stderr, "layout input changed: %s (style byte %zu of %zu)\n", node->key, at, offsetof(KuiStyle, scroll_x));
                shown++;
            }
            previous[i] = h;
            memcpy(previous_style[i], &node->style, STYLE_BYTES);
        }
    }
    if (app->has_layout && hash == app->layout_hash) {
        for (int i = 0; i < app->node_count; i++) {
            app->nodes[i].x = kui_node_state(app, i)->cached_layout[0];
            app->nodes[i].y = kui_node_state(app, i)->cached_layout[1];
            app->nodes[i].w = kui_node_state(app, i)->cached_layout[2];
            app->nodes[i].h = kui_node_state(app, i)->cached_layout[3];
        }
        project_layout(app);
        return;
    }
    for (int i = 0; i < app->node_count; i++) {
        app->nodes[i].owner = app;
        app->nodes[i].layout = NULL;
    }
    YGNodeRef root = build_node(app, app->root, NULL, true);
    double root_w = (double)app->width - app->inset_left - app->inset_right;
    double root_h = (double)app->height - app->inset_top - app->inset_bottom;
    if (root_w < 0.0) {
        root_w = 0.0;
    }
    if (root_h < 0.0) {
        root_h = 0.0;
    }
    YGNodeStyleSetWidth(root, (float)root_w);
    YGNodeStyleSetHeight(root, (float)root_h);
    for (int i = 0; i < app->node_count; i++)
        if (app->nodes[i].style.min_height == -1.0)
            YGNodeStyleSetMinHeight((YGNodeRef)kui_node_state(app, i)->yoga_node, YGUndefined);
    YGNodeCalculateLayout(root, (float)root_w, (float)root_h, YGDirectionLTR);
    /* A px -> % transition is a calc() until it settles. Resolve its percentage
     * against this pass's parent, including simultaneous parent size changes. */
    bool mixed = false;
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!node->style.mixed_width_percent || node->parent < 0 || !node->used) continue;
        YGNodeRef child = (YGNodeRef)kui_node_state(app, i)->yoga_node;
        if (!child) continue;
        YGNodeRef parent = YGNodeGetOwner(child);
        if (!parent) continue;
        double content = YGNodeLayoutGetWidth(parent) - YGNodeLayoutGetPadding(parent, YGEdgeLeft)
            - YGNodeLayoutGetPadding(parent, YGEdgeRight) - YGNodeLayoutGetBorder(parent, YGEdgeLeft)
            - YGNodeLayoutGetBorder(parent, YGEdgeRight);
        double width = node->style.width + content * node->style.mixed_width_percent / 100;
        YGNodeStyleSetWidth(child, (float)fmax(0, width));
        mixed = true;
    }
    if (mixed) YGNodeCalculateLayout(root, (float)root_w, (float)root_h, YGDirectionLTR);
    if (automatic_min_heights(app))
        YGNodeCalculateLayout(root, (float)root_w, (float)root_h, YGDirectionLTR);
    for (int i = 0; i < app->node_count; i++) {
        app->nodes[i].layout = NULL;
    }
    app->nodes[app->root].layout = root;
    for (int index = app->root; index >= 0; index = next_in_tree(app, index)) {
        YGNodeRef ynode = app->nodes[index].layout;
        if (ynode == NULL) continue;
        int count = (int)YGNodeGetChildCount(ynode);
        int child = app->nodes[index].first_child;
        for (int c = 0; c < count && child >= 0; c++) {
            if (!app->nodes[child].used) {
                child = app->nodes[child].next_sibling;
                c--;
                continue;
            }
            YGNodeRef ychild = YGNodeGetChild(ynode, (size_t)c);
            app->nodes[child].layout = ychild;
            child = app->nodes[child].next_sibling;
        }
    }
    copy_layout(app, root, kui_lead_inset(app), app->inset_top);
    /* Root dimensions are the safe area, not Yoga's window-relative values. */
    KuiNodeRec *root_node = &app->nodes[app->root];
    root_node->x = kui_lead_inset(app);
    root_node->y = app->inset_top;
    root_node->w = root_w;
    root_node->h = root_h;
    fix_absolute_containing_blocks(app);
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!node->used) {
            continue;
        }
        if (node->kind == KUI_VECTOR) {
            double r = node->vector_points[4];
            double x0 = node->vector_points[0];
            double y0 = node->vector_points[1];
            double x1 = node->vector_points[2];
            double y1 = node->vector_points[3];
            node->x = (x0 < x1 ? x0 : x1) - r;
            node->y = (y0 < y1 ? y0 : y1) - r;
            node->w = (x0 > x1 ? x0 : x1) + r - node->x;
            node->h = (y0 > y1 ? y0 : y1) + r - node->y;
        } else if (node->kind == KUI_TRIANGLE) {
            double x0 = node->vector_points[0];
            double y0 = node->vector_points[1];
            double x1 = node->vector_points[2];
            double y1 = node->vector_points[3];
            double x2 = node->vector_points[4];
            double y2 = node->vector_points[5];
            double min_x = x0 < x1 ? x0 : x1;
            min_x = min_x < x2 ? min_x : x2;
            double min_y = y0 < y1 ? y0 : y1;
            min_y = min_y < y2 ? min_y : y2;
            double max_x = x0 > x1 ? x0 : x1;
            max_x = max_x > x2 ? max_x : x2;
            double max_y = y0 > y1 ? y0 : y1;
            max_y = max_y > y2 ? max_y : y2;
            node->x = min_x;
            node->y = min_y;
            node->w = max_x - min_x;
            node->h = max_y - min_y;
        }
        node->layout = NULL;
        kui_node_state(app, i)->cached_layout[0] = (float)node->x;
        kui_node_state(app, i)->cached_layout[1] = (float)node->y;
        kui_node_state(app, i)->cached_layout[2] = (float)node->w;
        kui_node_state(app, i)->cached_layout[3] = (float)node->h;
    }
    project_layout(app);
    app->layout_hash = hash;
    app->has_layout = true;
}

void kui_layout_shutdown(KuiAppRec *app) {
    if (app == NULL) {
        return;
    }
    for (int i = 0; i < app->node_state_capacity; i++) {
        /* Slots outside the last frame's root can still own cached Yoga nodes. */
        if (app->node_state[i].yoga_node != NULL) YGNodeFree((YGNodeRef)app->node_state[i].yoga_node);
        app->node_state[i].yoga_node = NULL;
    }
    if (app->yoga_config != NULL) {
        YGConfigFree((YGConfigRef)app->yoga_config);
        app->yoga_config = NULL;
    }
}
