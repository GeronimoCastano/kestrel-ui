#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

/* A scroll container of the given border-box size. */
static KuiNode scroll_box(KuiApp app, KuiNode parent, const char *key, double w, double h) {
    KuiNode node = kui_node(app, KUI_SCROLL, parent, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    kui_node_f32(app, node, KUI_PROP_FLEX_SHRINK, 0);
    return node;
}

/* A plain box of the given size. It keeps that size inside a shrinking parent. */
static KuiNode sized_box(KuiApp app, KuiNode parent, const char *key, double w, double h) {
    KuiNode node = kui_node(app, KUI_COLUMN, parent, key);
    kui_node_f32(app, node, KUI_PROP_WIDTH, w);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, h);
    kui_node_f32(app, node, KUI_PROP_FLEX_SHRINK, 0);
    return node;
}

/* A 100 px list over 450 px of content: a row at 0, a 250 px spacer, a row at 300, and a 100 px tail. */
static KuiNode build_reveal_list(KuiApp app, KuiNode *first) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode list = scroll_box(app, root, "reveal-list", 100, 100);
    KuiNode content = sized_box(app, list, "reveal-content", 50, 450);
    /* A message makes a row the hit target at its place, so the hit test names the row. */
    *first = sized_box(app, content, "reveal-first", 50, 50);
    kui_node_msg(app, *first, 1);
    KuiNode spacer = sized_box(app, content, "reveal-spacer", 50, 250);
    kui_node_msg(app, spacer, 2);
    KuiNode row = sized_box(app, content, "reveal-row", 50, 50);
    kui_node_msg(app, row, 3);
    sized_box(app, content, "reveal-tail", 50, 100);
    return row;
}

/* A node brought into view ends at the bottom of its container, as a browser's scrollIntoView(false)
 * does. The next layout clamps the offset to the range, so a node above the top ends at the top. */
static void check_scroll_into_view(void) {
    KuiApp app = kui_app_create("scroll into view", 400, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    KuiNode first = 0, row = 0;
    kui_frame_begin(app);
    row = build_reveal_list(app, &first);
    kui_frame_end(app);
    /* The row's bottom is at 350 in the content, so the offset is 350 - 100 = 250 and the row spans
     * 50 to 100 on screen. */
    kui_scroll_into_view(app, row);
    kui_frame_begin(app);
    row = build_reveal_list(app, &first);
    kui_frame_end(app);
    CHECK(kui_node_at(app, 25, 75) == row);
    CHECK(kui_node_at(app, 25, 40) != row);
    /* The first row's bottom is at 50, so the offset would be -50. The next layout clamps it to 0, and
     * the first row spans 0 to 50 on screen. */
    kui_scroll_into_view(app, first);
    kui_frame_begin(app);
    row = build_reveal_list(app, &first);
    kui_frame_end(app);
    CHECK(kui_node_at(app, 25, 25) == first);
    kui_app_destroy(app);
}

/* An offset far past the end is the app asking for the end of content whose height it cannot know
 * yet, as a chat that opens at its newest message does: the first frame already draws the end. One
 * just past the end is a rubber band and stays where the app put it. */
static void check_far_offset(void) {
    KuiApp app = kui_app_create("far offset", 400, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    const double asked[] = {100000.0, 380.0};
    const double drawn[] = {-350.0, -380.0};
    for (int i = 0; i < 2; i++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode list = scroll_box(app, root, "far-list", 100, 100);
        kui_node_f32(app, list, KUI_PROP_SCROLL_Y, asked[i]);
        KuiNode content = sized_box(app, list, "far-content", 50, 450);
        kui_frame_end(app);
        CHECK(fabs(kui_node_viewport_y(app, content) - drawn[i]) < 0.001);
    }
    kui_app_destroy(app);
}

/* A one-time move leaves the wheel in charge, and the offset for the next frame is known before it is built. */
static void check_scroll_to(void) {
    KuiApp app = kui_app_create("scroll to", 400, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    const double asked[] = {-1.0, 120.0, -1.0, 9000.0, -1.0};
    const double drawn[] = {0.0, 120.0, 120.0, 350.0, 350.0};
    KuiNode list = 0;
    for (int i = 0; i < 5; i++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        list = scroll_box(app, root, "to-list", 100, 100);
        if (asked[i] >= 0.0) kui_node_f32(app, list, KUI_PROP_SCROLL_TO_Y, asked[i]);
        KuiNode content = sized_box(app, list, "to-content", 50, 450);
        kui_frame_end(app);
        CHECK(fabs(kui_node_viewport_y(app, content) + drawn[i]) < 0.001);
        CHECK(fabs(kui_node_scroll_y(app, list) - drawn[i]) < 0.001);
        CHECK(kui_node_scroll_y(app, content) == 0.0);
    }
    CHECK(kui_node_scroll_y(app, 0) == 0.0);
    /* Two notches down glide. Every offset read before a frame is the one the frame draws. */
    KuiAppRec *state = kui_internal_app(app);
    state->event_node = (int)list - 1;
    state->event_wheel = (KuiWheel){0};
    state->event_dy = 2;
    state->pending_default = KUI_EVENT_SCROLL;
    kui_event_resolve(app, false);
    double last = 350.0;
    for (int i = 0; i < 20; i++) {
        while (kui_event_poll(app, 0)) {}
        kui_app_tick(app, 16);
        double ahead = kui_node_scroll_y(app, list);
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        list = scroll_box(app, root, "to-list", 100, 100);
        KuiNode content = sized_box(app, list, "to-content", 50, 450);
        kui_frame_end(app);
        CHECK(fabs(kui_node_viewport_y(app, content) + ahead) <= 0.5);
        CHECK(ahead <= last);
        last = ahead;
    }
    CHECK(fabs(last - 270.0) < 0.001);
    kui_app_destroy(app);
}

/* One frame of a list with keyed rows of 50 px. */
static void rows_frame(KuiApp app, const char *names, double to, KuiNode *list, KuiNode rows[8]) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    *list = scroll_box(app, root, "rows", 100, 100);
    kui_node_f32(app, *list, KUI_PROP_SETTLE_MS, 300);
    kui_node_f32(app, *list, KUI_PROP_SCROLL_MS, 320);
    if (to >= 0.0) kui_node_f32(app, *list, KUI_PROP_SCROLL_TO_Y, to);
    for (int i = 0; names[i] != '\0'; i++) {
        const char key[2] = {names[i], '\0'};
        rows[i] = sized_box(app, *list, key, 50, 50);
    }
    kui_frame_end(app);
}

static double drawn_y(KuiApp app, KuiNode node) {
    KuiNodeRec *record = &kui_internal_app(app)->nodes[(int)node - 1];
    double rect[4] = {record->x, record->y, record->w, record->h};
    kui_transform_rect(record->transform, rect);
    return rect[1];
}

static double alpha(KuiApp app, KuiNode node) { return kui_internal_app(app)->nodes[(int)node - 1].style.opacity; }

/* The end of a page moves by less than a point while its rows round to pixels. A glide to it still arrives on time. */
static void check_moving_goal(void) {
    KuiGlide glide = {0};
    double here = 0.0;
    kui_glide_to(&glide, here, 250.0, 0.0);
    glide.ms = 300.0;
    double last = 0.0;
    for (int frame = 0; frame <= 20; frame++) {
        double now = frame * 16.0;
        if (glide.active) CHECK(kui_glide_follow(&glide, 250.0 + (frame % 3) * 0.4, now));
        kui_glide_step(&glide, now, &here);
        CHECK(here >= last - 0.5);
        last = here;
    }
    CHECK(!glide.active && here >= 250.0 && here < 251.0);
    /* A page that grows early on the way is followed without a jump, and late on the way it takes a new glide. */
    kui_glide_to(&glide, here = 0.0, 100.0, 0.0);
    kui_glide_step(&glide, 0.0, &here);
    kui_glide_step(&glide, glide.ms * 0.2, &here);
    double before = here;
    CHECK(kui_glide_follow(&glide, 180.0, glide.ms * 0.2));
    CHECK(fabs(kui_glide_at(&glide, glide.ms * 0.2) - before) < 0.01);
    kui_glide_step(&glide, glide.ms * 0.9, &here);
    CHECK(!kui_glide_follow(&glide, 400.0, glide.ms * 0.9));
}

/* A list that scrolls by parts of a pixel does not make its rows settle, as they stand still in it. */
static void check_scroll_settles_nothing(void) {
    KuiApp app = kui_app_create("settle", 400, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    for (int i = 0; i < 40; i++) {
        kui_app_tick(app, 16);
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode list = scroll_box(app, root, "rows", 100, 100);
        kui_node_f32(app, list, KUI_PROP_SETTLE_MS, 300);
        kui_node_f32(app, list, KUI_PROP_SCROLL_TO_Y, 54900.0 + i * 0.37);
        sized_box(app, list, "above", 50, 55000);
        sized_box(app, list, "last", 50, 50);
        kui_frame_end(app);
    }
    const KuiAppRec *state = kui_internal_app(app);
    CHECK(state->side_count > 0);
    for (int i = 0; i < state->side_count; i++) CHECK(!state->side_tr[i].slot.active);
    kui_app_destroy(app);
}

/* Rows slide to their places when one goes or comes, a new one fades in, and a move that takes time eases. */
static void check_settling(void) {
    KuiApp app = kui_app_create("settle", 400, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return;
    KuiNode list = 0, rows[8] = {0};
    rows_frame(app, "abcd", -1, &list, rows);
    CHECK(drawn_y(app, rows[3]) == 150.0 && alpha(app, rows[3]) == 1.0);
    /* b goes: c and d start where they stood. */
    kui_app_tick(app, 16);
    rows_frame(app, "acd", -1, &list, rows);
    CHECK(drawn_y(app, rows[0]) == 0.0 && fabs(drawn_y(app, rows[1]) - 100.0) < 0.5);
    CHECK(kui_app_animating(app));
    double last = 100.0;
    for (int i = 0; i < 25; i++) {
        kui_app_tick(app, 16);
        rows_frame(app, "acd", -1, &list, rows);
        CHECK(drawn_y(app, rows[1]) <= last + 0.001);
        last = drawn_y(app, rows[1]);
    }
    CHECK(last == 50.0 && !kui_app_animating(app));
    /* It comes back in its place, and the others make room. */
    kui_app_tick(app, 16);
    rows_frame(app, "abcd", -1, &list, rows);
    CHECK(drawn_y(app, rows[1]) == 50.0 && alpha(app, rows[1]) < 0.05 && fabs(drawn_y(app, rows[2]) - 50.0) < 0.5);
    for (int i = 0; i < 25; i++) {
        kui_app_tick(app, 16);
        rows_frame(app, "abcd", -1, &list, rows);
    }
    CHECK(alpha(app, rows[1]) == 1.0 && drawn_y(app, rows[2]) == 100.0);
    /* A scroll moves the rows with the list, not after it. */
    kui_app_tick(app, 16);
    rows_frame(app, "abcd", 9000, &list, rows);
    kui_app_tick(app, 100);
    rows_frame(app, "abcd", 9000, &list, rows);
    double way = kui_node_scroll_y(app, list);
    CHECK(way > 0.0 && way < 100.0);
    CHECK(fabs(drawn_y(app, rows[2]) - (100.0 - way)) < 0.51);
    for (int i = 0; i < 25; i++) {
        kui_app_tick(app, 16);
        rows_frame(app, "abcd", -1, &list, rows);
    }
    CHECK(kui_node_scroll_y(app, list) == 100.0);
    /* Reduced motion moves everything at once. */
    kui_internal_app(app)->reduced_motion = true;
    kui_app_tick(app, 16);
    rows_frame(app, "abd", 0, &list, rows);
    CHECK(kui_node_scroll_y(app, list) == 0.0 && drawn_y(app, rows[2]) == 100.0);
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    check_moving_goal();
    check_settling();
    check_scroll_settles_nothing();
    KuiApp app = kui_app_create("scroll range", 400, 1400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (!app) return 1;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");

    /* A 300 px child in a 100 px container lets the content move 200 px. */
    KuiNode plain = scroll_box(app, root, "plain", 100, 100);
    KuiNode plain_child = sized_box(app, plain, "plain-child", 50, 300);

    /* The child starts inside the 4 px top border. The 10 px far padding adds to the
     * extent: (4 + 300 + 10) - (100 - 4) = 218. */
    KuiNode padded = scroll_box(app, root, "padded", 100, 100);
    kui_node_f32(app, padded, KUI_PROP_BORDER_TOP, 4);
    kui_node_f32(app, padded, KUI_PROP_BORDER_BOTTOM, 4);
    kui_node_f32(app, padded, KUI_PROP_BORDER_LEFT, 4);
    kui_node_f32(app, padded, KUI_PROP_BORDER_RIGHT, 4);
    kui_node_f32(app, padded, KUI_PROP_PADDING_BOTTOM, 10);
    sized_box(app, padded, "padded-child", 50, 300);

    /* The container's own offset does not change its range. */
    KuiNode scrolled = scroll_box(app, root, "scrolled", 100, 100);
    kui_node_f32(app, scrolled, KUI_PROP_SCROLL_Y, 50);
    sized_box(app, scrolled, "scrolled-child", 50, 300);

    /* The inner box clips its child, so the outer box sees only the inner box's 50 px.
     * The inner box itself can move 500 - 50 = 450 px. */
    KuiNode outer = scroll_box(app, root, "outer", 100, 100);
    KuiNode inner = scroll_box(app, outer, "inner", 60, 50);
    sized_box(app, inner, "inner-child", 60, 500);

    /* A fixed box leaves the flow, so it does not extend the range. */
    KuiNode fixed_host = scroll_box(app, root, "fixed-host", 100, 100);
    KuiNode fixed = sized_box(app, fixed_host, "fixed", 50, 300);
    kui_node_i32(app, fixed, KUI_PROP_POSITION, 4);
    kui_node_f32(app, fixed, KUI_PROP_TOP, 500);

    /* A hidden box draws nothing. */
    KuiNode hidden_host = scroll_box(app, root, "hidden-host", 100, 100);
    KuiNode hidden = sized_box(app, hidden_host, "hidden", 50, 300);
    kui_node_flag(app, hidden, KUI_FLAG_HIDDEN, true);

    /* A 300 px wide child in a 100 px container lets the content move 200 px sideways. */
    KuiNode wide = scroll_box(app, root, "wide", 100, 100);
    sized_box(app, wide, "wide-child", 300, 50);

    /* A box that fits has no range. */
    KuiNode fits = scroll_box(app, root, "fits", 100, 100);
    sized_box(app, fits, "fits-child", 50, 50);

    /* A sticky box taller than its container is pinned to the top while the container
     * scrolls. Its natural box ends at 150, so the range is 150 - 100 = 50, and the pin
     * must not add to it. Without the pin's shift taken back, the range would be 80. */
    KuiNode sticky_host = scroll_box(app, root, "sticky-host", 100, 100);
    kui_node_f32(app, sticky_host, KUI_PROP_SCROLL_Y, 80);
    KuiNode sticky = sized_box(app, sticky_host, "sticky", 50, 150);
    kui_node_i32(app, sticky, KUI_PROP_POSITION, 2);
    kui_node_f32(app, sticky, KUI_PROP_TOP, 0);

    /* `top` says where a sticky box stops. Until it gets there it stays in its place, 40 below the top. */
    KuiNode waits_host = scroll_box(app, root, "waits-host", 100, 100);
    KuiNode sticks_host = scroll_box(app, root, "sticks-host", 100, 100);
    kui_node_f32(app, sticks_host, KUI_PROP_SCROLL_Y, 60);
    KuiNode hosts[2] = {waits_host, sticks_host}, pinned[2];
    for (int i = 0; i < 2; i++) {
        sized_box(app, hosts[i], i ? "above-1" : "above-0", 50, 40);
        pinned[i] = sized_box(app, hosts[i], i ? "pinned-1" : "pinned-0", 50, 20);
        kui_node_i32(app, pinned[i], KUI_PROP_POSITION, 2);
        kui_node_f32(app, pinned[i], KUI_PROP_TOP, 10);
        sized_box(app, hosts[i], i ? "below-1" : "below-0", 50, 300);
    }

    /* Overflow clipping hides a box's children, so they do not count. A clip-path circle
     * sets the clip flag too, but it paints over the children and does not move their
     * boxes, so the 300 px grandchild counts: 300 - 100 = 200. */
    KuiNode clip_host = scroll_box(app, root, "clip-host", 100, 100);
    KuiNode clip_path = sized_box(app, clip_host, "clip-path", 50, 50);
    kui_node_flag(app, clip_path, KUI_FLAG_CLIP, true);
    kui_node_f32(app, clip_path, KUI_PROP_CLIP_PATH_CLIP, 1);
    sized_box(app, clip_path, "clip-path-child", 50, 300);
    KuiNode clip_host_overflow = scroll_box(app, root, "clip-host-overflow", 100, 100);
    KuiNode overflow_clip = sized_box(app, clip_host_overflow, "overflow-clip", 50, 50);
    kui_node_flag(app, overflow_clip, KUI_FLAG_CLIP, true);
    sized_box(app, overflow_clip, "overflow-clip-child", 50, 300);

    kui_frame_end(app);

    CHECK(fabs(kui_node_max_scroll_y(app, plain) - 200) < 0.001);
    CHECK(fabs(kui_node_max_scroll_x(app, plain) - 0) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, padded) - 218) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, scrolled) - 200) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, outer)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, inner) - 450) < 0.001);
    CHECK(fabs(kui_node_max_scroll_x(app, inner)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, fixed_host)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, hidden_host)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_x(app, wide) - 200) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, wide)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, fits)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_x(app, fits)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, sticky_host) - 50) < 0.001);
    CHECK(fabs(kui_node_viewport_y(app, pinned[0]) - kui_node_viewport_y(app, waits_host) - 40) < 0.001);
    CHECK(fabs(kui_node_viewport_y(app, pinned[1]) - kui_node_viewport_y(app, sticks_host) - 10) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, clip_host) - 200) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, clip_host_overflow)) < 0.001);
    /* Only scroll containers have a range. */
    CHECK(fabs(kui_node_max_scroll_y(app, plain_child)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, root)) < 0.001);
    CHECK(fabs(kui_node_max_scroll_y(app, 0)) < 0.001);

    kui_app_destroy(app);
    check_scroll_into_view();
    check_far_offset();
    check_scroll_to();
    if (failures == 0) { printf("scroll range tests passed\n"); return 0; }
    return 1;
}
