/* Inline spans of text nodes: a heavier span is wider, a click on a span posts its message, and
 * spans stay with their node when another node's spans arrive between them. Headless, so no window
 * opens. */
#include "kui/kui.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

typedef struct Tree {
    KuiNode plain, bold, linked, mixed_a, mixed_b;
} Tree;

static KuiTextSpan span(int start, int end) {
    KuiTextSpan s;
    memset(&s, 0, sizeof(s));
    s.start = start;
    s.end = end;
    s.family = -1;
    return s;
}

/* Builds the same tree every frame, so each frame refills the span arena. */
static void build(KuiApp app, Tree *t) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");

    t->plain = kui_node(app, KUI_TEXT, root, "plain");
    kui_node_text(app, t->plain, "Hello world");
    kui_node_f32(app, t->plain, KUI_PROP_FONT_SIZE, 20.0);

    t->bold = kui_node(app, KUI_TEXT, root, "bold");
    kui_node_text(app, t->bold, "Hello world");
    kui_node_f32(app, t->bold, KUI_PROP_FONT_SIZE, 20.0);
    KuiTextSpan heavy = span(0, 11);
    heavy.weight = 800;
    kui_node_text_span(app, t->bold, &heavy);

    t->linked = kui_node(app, KUI_TEXT, root, "linked");
    kui_node_text(app, t->linked, "Open the page now");
    kui_node_f32(app, t->linked, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_msg(app, t->linked, 7);
    KuiTextSpan link = span(5, 13);
    link.message = 42;
    kui_node_text_span(app, t->linked, &link);

    t->mixed_a = kui_node(app, KUI_TEXT, root, "mixed-a");
    kui_node_text(app, t->mixed_a, "aaaa bbbb cccc");
    kui_node_f32(app, t->mixed_a, KUI_PROP_FONT_SIZE, 20.0);
    KuiTextSpan first = span(0, 4);
    first.message = 11;
    kui_node_text_span(app, t->mixed_a, &first);

    /* This node's spans land after the first node's first span, so the first node's second span
     * has to join its block at the end of the arena. */
    t->mixed_b = kui_node(app, KUI_TEXT, root, "mixed-b");
    kui_node_text(app, t->mixed_b, "xxxx");
    kui_node_f32(app, t->mixed_b, KUI_PROP_FONT_SIZE, 20.0);
    KuiTextSpan other = span(0, 4);
    other.weight = 700;
    kui_node_text_span(app, t->mixed_b, &other);

    KuiTextSpan second = span(10, 14);
    second.message = 12;
    kui_node_text_span(app, t->mixed_a, &second);
}

static void click(KuiApp app, double x, double y) {
    kui_app_touch_down(app, x, y);
    kui_app_touch_up(app, x, y);
}

/* A press and a release at a point, as a mouse or a finger sends them. The message of the release. */
static int press(KuiApp app, double x, double y, bool finger, bool raw) {
    kui_app_multi_pointer(app, raw);
    for (int part = 0; part < 2; part++) {
        SDL_Event event = {0};
        if (finger) {
            event.type = part == 0 ? SDL_EVENT_FINGER_DOWN : SDL_EVENT_FINGER_UP;
            event.tfinger.fingerID = 1;
            event.tfinger.x = (float)(x / 640.0);
            event.tfinger.y = (float)(y / 480.0);
        } else {
            event.type = part == 0 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.clicks = 1;
            event.button.x = (float)x;
            event.button.y = (float)y;
        }
        CHECK(SDL_PushEvent(&event));
        int wanted = part == 0 ? KUI_EVENT_POINTER_DOWN : KUI_EVENT_POINTER_UP;
        /* The window's own events can come first. */
        for (int tries = 0; tries < 8 && kui_event_poll(app, 50.0) && kui_event_kind(app) != wanted; tries++) {}
    }
    return kui_event_kind(app) == KUI_EVENT_POINTER_UP ? kui_event_msg(app) : -1;
}

/* Tab and assistive technology meet a link as a thing of its own, after the text that holds it. */
static void link_checks(KuiApp app, const Tree *t) {
    double y = kui_node_y(app, t->linked) + kui_node_h(app, t->linked) / 2.0;
    double link = (kui_text_caret_x(app, t->linked, 5) + kui_text_caret_x(app, t->linked, 13)) / 2.0;
    double plain = kui_text_caret_x(app, t->linked, 0) + 2.0;
    for (int way = 0; way < 3; way++) {
        CHECK(press(app, link, y, way > 0, way == 2) == 42);
        CHECK(press(app, plain, y, way > 0, way == 2) == 7);
    }
    KuiNode found = kui_node_find(app, "linked/1");
    CHECK(found != 0);
    int links = 0;
    for (int i = 0, count = kui_test_nodes(app); i < count; i++) {
        if (kui_test_text_length(app, i, KUI_TEST_ROLE) != 4 || kui_test_text_byte(app, i, KUI_TEST_ROLE, 0) != 'l') continue;
        links++;
        if (links > 1) continue;
        CHECK(kui_test_text_length(app, i, KUI_TEST_LABEL) == 8); /* "the page" */
        CHECK(fabs(kui_test_number(app, i, KUI_TEST_X) - kui_text_caret_x(app, t->linked, 5)) < 1.0);
        CHECK(kui_test_number(app, i, KUI_TEST_REACHABLE) == 1.0);
    }
    CHECK(links == 3);
    kui_focus(app, t->linked);
    kui_focus_next(app, 1);
    CHECK(kui_node_is_focused(app, found));
}

/* A span's hover color paints its glyphs while the pointer is over them. A press paints the active
 * color, which wins over hover, and releasing returns the glyphs to hover while the pointer stays.
 * A headless app reads KUI_POINTER when it is created, so each pointer state gets its own app. The
 * frame is read back from a snapshot and its glyph pixels counted. */
static void build_hover(KuiApp app, KuiNode *text) {
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    *text = kui_node(app, KUI_TEXT, root, "hover");
    kui_node_text(app, *text, "Hover");
    kui_node_f32(app, *text, KUI_PROP_FONT_SIZE, 40.0);
    KuiTextSpan s = span(0, 5);
    s.hover_color = 0xFF0000FF;
    s.active_color = 0x0000FFFF;
    kui_node_text_span(app, *text, &s);
}

static void hover_frame(KuiApp app, KuiNode *text) {
    kui_frame_begin(app);
    build_hover(app, text);
    kui_frame_end(app);
}

/* Counts the pixels inside the node's box that are the pure red glyph color, or the blue one. */
static int count_glyph_color(KuiApp app, KuiNode text, int red) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/kui-hover-%llu.png", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp",
             (unsigned long long)SDL_GetTicksNS());
    CHECK(kui_snapshot(app, path));
    SDL_Surface *surface = SDL_LoadPNG(path);
    remove(path);
    CHECK(surface != NULL);
    if (surface == NULL) return -1;
    int x0 = (int)kui_node_x(app, text), y0 = (int)kui_node_y(app, text);
    int x1 = (int)(kui_node_x(app, text) + kui_node_w(app, text));
    int y1 = (int)(kui_node_y(app, text) + kui_node_h(app, text));
    if (x1 > surface->w) x1 = surface->w;
    if (y1 > surface->h) y1 = surface->h;
    int count = 0;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            Uint8 r, g, b, a;
            if (!SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a)) continue;
            int match = red ? (r > 200 && g < 80 && b < 80) : (b > 200 && r < 80 && g < 80);
            if (match) count++;
        }
    }
    SDL_DestroySurface(surface);
    return count;
}

/* A line cut short ends in an ellipsis, also when its white space is kept and spans color it. The ellipsis is
 * no part of the text, so it has the color of the node. */
static void ellipsis_checks(void) {
    for (int space = KUI_WHITE_SPACE_NOWRAP; space <= KUI_WHITE_SPACE_PRE; space++) {
        for (int width = 90; width <= 600; width += 510) {
            KuiApp app = kui_app_create("text ellipsis", 640, 80, KUI_APP_HEADLESS);
            CHECK(app != 0);
            if (app == 0) return;
            kui_frame_begin(app);
            KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
            kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
            KuiNode text = kui_node(app, KUI_TEXT, root, "cut");
            kui_node_text(app, text, "HHHHHHHHHHHHHH");
            kui_node_f32(app, text, KUI_PROP_FONT_SIZE, 30.0);
            kui_node_f32(app, text, KUI_PROP_WIDTH, width);
            kui_node_i32(app, text, KUI_PROP_WHITE_SPACE, space);
            kui_node_i32(app, text, KUI_PROP_TEXT_OVERFLOW, KUI_TEXT_OVERFLOW_ELLIPSIS);
            kui_node_color(app, text, KUI_PROP_TEXT_COLOR, 0x0000FFFF);
            KuiTextSpan s = span(0, 14);
            s.color = 0xFF0000FF;
            kui_node_text_span(app, text, &s);
            kui_frame_end(app);
            CHECK(count_glyph_color(app, text, 1) > 20);
            CHECK((count_glyph_color(app, text, 0) > 0) == (width == 90));
            kui_app_destroy(app);
        }
    }
}

static double limited(KuiApp app, int limit, int align, int *black) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, 0xFFFFFFFF);
    KuiNode text = kui_node(app, KUI_TEXT, root, "limited");
    kui_node_text(app, text, "one two three four five six seven eight nine ten eleven twelve");
    kui_node_f32(app, text, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_f32(app, text, KUI_PROP_WIDTH, 120.0);
    kui_node_i32(app, text, KUI_PROP_TEXT_ALIGN, align);
    kui_node_i32(app, text, KUI_PROP_LINE_LIMIT, limit);
    kui_node_color(app, text, KUI_PROP_TEXT_COLOR, 0x0000FFFF);
    KuiTextSpan s = span(0, 62);
    s.color = 0xFF0000FF;
    kui_node_text_span(app, text, &s);
    kui_frame_end(app);
    *black = count_glyph_color(app, text, 0);
    return kui_node_h(app, text);
}

/* A limit gives the text the height of that many lines, and the last one ends in an ellipsis in the node's colour. */
static void limit_checks(void) {
    KuiApp app = kui_app_create("line limit", 320, 400, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return;
    int dots = 0;
    double one = limited(app, 1, 0, &dots);
    CHECK(one > 0.0 && dots > 0);
    CHECK(fabs(limited(app, 2, 0, &dots) - 2.0 * one) < 0.01 && dots > 0);
    CHECK(fabs(limited(app, 2, 1, &dots) - 2.0 * one) < 0.01 && dots > 0);
    double all = limited(app, 0, 0, &dots);
    CHECK(all > 3.0 * one && dots == 0);
    CHECK(limited(app, 50, 0, &dots) == all && dots == 0);
    kui_app_destroy(app);
}

static void hover_checks(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiNode text = 0;

    /* The pointer over the text: the span takes its hover color, and no glyph keeps black. */
    setenv("KUI_POINTER", "10,20", 1);
    KuiApp app = kui_app_create("text hover", 320, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return;
    hover_frame(app, &text);
    CHECK(count_glyph_color(app, text, 1) > 20);
    CHECK(count_glyph_color(app, text, 0) == 0);
    /* A press takes the active color, which wins over hover. */
    kui_app_touch_down(app, 10, 20);
    hover_frame(app, &text);
    CHECK(count_glyph_color(app, text, 0) > 20);
    CHECK(count_glyph_color(app, text, 1) == 0);
    /* Releasing returns the glyphs to hover, since the pointer is still over them. */
    kui_app_touch_up(app, 10, 20);
    hover_frame(app, &text);
    CHECK(count_glyph_color(app, text, 1) > 20);
    CHECK(count_glyph_color(app, text, 0) == 0);
    kui_app_destroy(app);

    /* With the pointer away from the text, the glyphs keep their own color. */
    setenv("KUI_POINTER", "300,110", 1);
    app = kui_app_create("text away", 320, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return;
    hover_frame(app, &text);
    CHECK(count_glyph_color(app, text, 1) == 0);
    CHECK(count_glyph_color(app, text, 0) == 0);
    kui_app_destroy(app);
    unsetenv("KUI_POINTER");
}

/* A span's margins move the text beside its box and paint nothing. The plain node is the reference:
 * the caret before the span's first glyph moves by the left margin, and the carets after the span
 * move by the left and right margins together. */
static void margin_checks(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("text margins", 640, 120, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) return;
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode plain = kui_node(app, KUI_TEXT, root, "plain");
    kui_node_text(app, plain, "ABCD");
    kui_node_f32(app, plain, KUI_PROP_FONT_SIZE, 20.0);
    KuiNode spaced = kui_node(app, KUI_TEXT, root, "spaced");
    kui_node_text(app, spaced, "ABCD");
    kui_node_f32(app, spaced, KUI_PROP_FONT_SIZE, 20.0);
    KuiTextSpan s = span(1, 2);
    s.margin_left = 10.0;
    s.margin_right = 6.0;
    kui_node_text_span(app, spaced, &s);
    kui_frame_end(app);
    CHECK(fabs(kui_text_caret_x(app, spaced, 0) - kui_text_caret_x(app, plain, 0)) < 0.5);
    CHECK(fabs(kui_text_caret_x(app, spaced, 1) - kui_text_caret_x(app, plain, 1) - 10.0) < 0.5);
    CHECK(fabs(kui_text_caret_x(app, spaced, 2) - kui_text_caret_x(app, plain, 2) - 16.0) < 0.5);
    CHECK(fabs(kui_text_caret_x(app, spaced, 3) - kui_text_caret_x(app, plain, 3) - 16.0) < 0.5);
    kui_app_destroy(app);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("text spans", 640, 480, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) {
        return 1;
    }
    Tree t;
    for (int frame = 0; frame < 2; frame++) {
        kui_frame_begin(app);
        build(app, &t);
        kui_frame_end(app);

        CHECK(kui_text_caret_x(app, t.bold, 11) > kui_text_caret_x(app, t.plain, 11));

        double link_y = kui_node_y(app, t.linked) + kui_node_h(app, t.linked) / 2.0;
        double link_x = (kui_text_caret_x(app, t.linked, 5) + kui_text_caret_x(app, t.linked, 13)) / 2.0;
        click(app, link_x, link_y);
        CHECK(kui_event_msg(app) == 42);
        click(app, kui_text_caret_x(app, t.linked, 0) + 1.0, link_y);
        CHECK(kui_event_msg(app) == 7);

        double a_y = kui_node_y(app, t.mixed_a) + kui_node_h(app, t.mixed_a) / 2.0;
        click(app, (kui_text_caret_x(app, t.mixed_a, 0) + kui_text_caret_x(app, t.mixed_a, 4)) / 2.0, a_y);
        CHECK(kui_event_msg(app) == 11);
        click(app, (kui_text_caret_x(app, t.mixed_a, 10) + kui_text_caret_x(app, t.mixed_a, 14)) / 2.0, a_y);
        CHECK(kui_event_msg(app) == 12);
        link_checks(app, &t);
    }
    kui_app_destroy(app);
    hover_checks();
    ellipsis_checks();
    limit_checks();
    margin_checks();
    if (failures != 0) {
        fprintf(stderr, "%d text span check(s) failed\n", failures);
        return 1;
    }
    puts("text span tests passed");
    return 0;
}
