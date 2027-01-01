/* Texts and fields larger than what they show: a long text keeps every line, a field shows its caret and
 * scrolls with the wheel, a click leaves the view in place, and copying takes the whole selection. */
#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static KuiNode field(KuiApp app, const char *text, int caret, bool multiline) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode node = kui_node(app, KUI_INPUT, root, "field");
    kui_node_f32(app, node, KUI_PROP_WIDTH, 200);
    kui_node_f32(app, node, KUI_PROP_HEIGHT, multiline ? 120 : 40);
    kui_node_flag(app, node, KUI_FLAG_MULTILINE, multiline);
    kui_node_text(app, node, text);
    kui_node_caret(app, node, caret, true);
    kui_frame_end(app);
    return node;
}

/* A trackpad scroll over the field, in pixels. */
static void wheel(KuiApp app, KuiNode node, double dx, double dy) {
    KuiAppRec *state = kui_internal_app(app);
    state->event_node = (int)node - 1;
    state->event_wheel = (KuiWheel){.precise = true, .pixels = true, .px = -dx, .py = -dy};
    state->pending_default = KUI_EVENT_SCROLL;
    kui_event_resolve(app, false);
}

static bool caret_inside(KuiApp app, KuiNode node, int caret, double w, double h) {
    double x = kui_text_caret_x(app, node, caret), y = kui_text_caret_y(app, node, caret);
    return x >= 0.0 && x <= w && y >= 0.0 && y + kui_text_caret_h(app, node, caret) <= h;
}

static void multiline_field(KuiApp app) {
    char *text = malloc(60000);
    int length = 0;
    for (int i = 0; i < 2000; i++) length += snprintf(text + length, 60000 - (size_t)length, "Row %d\n", i);
    KuiNode node = field(app, text, 0, true);
    double top = kui_text_caret_y(app, node, 0), row = kui_text_caret_h(app, node, 0);
    CHECK(top == 10.0);

    /* The end of the text is there and the caret shows it. */
    node = field(app, text, length, true);
    CHECK(caret_inside(app, node, length, 200, 120));
    CHECK(fabs(kui_text_caret_y(app, node, length) - kui_text_caret_y(app, node, 0) - 2000 * row) < 0.01);
    double end = kui_text_caret_y(app, node, 0);

    /* A caret that is on screen already leaves the view alone, wherever it goes. */
    int above = (int)(strstr(text, "Row 1998\n") - text);
    node = field(app, text, above, true);
    CHECK(caret_inside(app, node, above, 200, 120));
    CHECK(kui_text_caret_y(app, node, 0) == end);

    /* The wheel shows other lines and the caret does not pull them back. */
    wheel(app, node, 0, -400);
    node = field(app, text, above, true);
    CHECK(fabs(kui_text_caret_y(app, node, 0) - (end + 400)) < 0.01);
    CHECK(!caret_inside(app, node, above, 200, 120));
    node = field(app, text, above, true);
    CHECK(fabs(kui_text_caret_y(app, node, 0) - (end + 400)) < 0.01);

    /* A click puts the caret on the line under the pointer and the text stays where it is. */
    int clicked = kui_text_index_at(app, node, 12, 60);
    double line = kui_text_caret_y(app, node, clicked);
    CHECK(line <= 60 && line + row > 60);
    node = field(app, text, clicked, true);
    CHECK(kui_text_caret_y(app, node, clicked) == line);

    /* The wheel stops at both ends. */
    wheel(app, node, 0, -1e6);
    node = field(app, text, clicked, true);
    CHECK(kui_text_caret_y(app, node, 0) == top);
    wheel(app, node, 0, 1e6);
    node = field(app, text, clicked, true);
    CHECK(kui_text_caret_y(app, node, 0) == end);

    /* Typing brings the caret back. */
    text[length++] = 'x';
    text[length] = '\0';
    wheel(app, node, 0, -5000);
    node = field(app, text, length, true);
    CHECK(caret_inside(app, node, length, 200, 120));

    /* A text that fits starts at the top again. */
    node = field(app, "Short", 5, true);
    CHECK(kui_text_caret_y(app, node, 0) == top);
    free(text);
}

static void single_line_field(KuiApp app) {
    const char *text = "A value that is a good deal wider than the field that shows it";
    int length = (int)strlen(text);
    KuiNode node = field(app, text, 0, false);
    double start = kui_text_caret_x(app, node, 0);
    CHECK(caret_inside(app, node, 0, 200, 40));
    node = field(app, text, length, false);
    CHECK(caret_inside(app, node, length, 200, 40));
    CHECK(kui_text_caret_x(app, node, 0) < start);
    int clicked = kui_text_index_at(app, node, 100, 20);
    double x = kui_text_caret_x(app, node, clicked);
    CHECK(fabs(x - 100) < 12);
    node = field(app, text, clicked, false);
    CHECK(kui_text_caret_x(app, node, clicked) == x);
    node = field(app, text, 0, false);
    CHECK(kui_text_caret_x(app, node, 0) == start);
    node = field(app, "Fits", 4, false);
    CHECK(kui_text_caret_x(app, node, 0) == start);
}

/* A text laid out from the kept lines reads the same as one laid out for the first time. */
static void long_paragraph(KuiApp app) {
    char *text = malloc(40001);
    for (int i = 0; i < 40000; i++) text[i] = i % 7 == 6 ? ' ' : (char)('a' + i * 31 % 26);
    text[40000] = '\0';
    double seen[2][8];
    for (int pass = 0; pass < 2; pass++) {
        KuiApp fresh = pass == 0 ? app : kui_app_create_with_font("fresh", 360, 240, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
        text[20001] = 'q';
        if (pass == 0) { /* fill the caches with an earlier version first */
            text[20001] = 'w';
            field(fresh, text, 0, true);
            text[20001] = 'q';
        }
        KuiNode node = field(fresh, text, 20001, true);
        for (int i = 0; i < 4; i++) {
            seen[pass][2 * i] = kui_text_caret_x(fresh, node, 13000 * i);
            seen[pass][2 * i + 1] = kui_text_caret_y(fresh, node, 13000 * i) - kui_text_caret_y(fresh, node, 0);
        }
        if (pass == 1) kui_app_destroy(fresh);
    }
    for (int i = 0; i < 8; i++) CHECK(seen[0][i] == seen[1][i]);
    CHECK(seen[0][7] > 1000.0);
    free(text);
}

/* A field without a height, but with a greatest one, is as tall as its text and then scrolls. */
static void growing_field(KuiApp app) {
    double heights[4];
    const char *texts[4] = {"", "One line", "One line\nand a second", "1\n2\n3\n4\n5\n6\n7\n8\n9"};
    for (int i = 0; i < 4; i++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode node = kui_node(app, KUI_INPUT, root, "grows");
        kui_node_f32(app, node, KUI_PROP_WIDTH, 200);
        kui_node_f32(app, node, KUI_PROP_FONT_SIZE, 16);
        kui_node_f32(app, node, KUI_PROP_LINE_HEIGHT, 1.25);
        kui_node_f32(app, node, KUI_PROP_MIN_HEIGHT, 36);
        kui_node_f32(app, node, KUI_PROP_MAX_HEIGHT, 100);
        kui_node_flag(app, node, KUI_FLAG_MULTILINE, true);
        kui_node_text(app, node, texts[i]);
        kui_node_caret(app, node, 0, true);
        kui_frame_end(app);
        heights[i] = kui_node_h(app, node);
        /* The first line stays where it is while the field grows. */
        CHECK(fabs(kui_text_caret_y(app, node, 0) - 8.0) < 0.01);
    }
    CHECK(fabs(heights[0] - 36.0) < 0.01 && fabs(heights[1] - 36.0) < 0.01);
    CHECK(fabs(heights[2] - 56.0) < 0.01 && fabs(heights[3] - 100.0) < 0.01);
}

/* KUI_WORD_BREAK_FIT: as wide as the widest line, and no word alone at the end. */
static void fitted_text(KuiApp app) {
    double widths[2];
    for (int fit = 0; fit < 2; fit++) {
        kui_frame_begin(app);
        KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
        KuiNode line = kui_node(app, KUI_ROW, root, "line");
        kui_node_f32(app, line, KUI_PROP_WIDTH, 300);
        KuiNode node = kui_node(app, KUI_TEXT, line, "fits");
        kui_node_f32(app, node, KUI_PROP_FONT_SIZE, 16);
        kui_node_f32(app, node, KUI_PROP_MAX_WIDTH, 200);
        kui_node_f32(app, node, KUI_PROP_WORD_BREAK, fit ? KUI_WORD_BREAK_FIT : 0);
        kui_node_text(app, node, "The carrots fill the space below");
        kui_frame_end(app);
        widths[fit] = kui_node_w(app, node);
        int space = (int)strlen("The carrots fill the");
        double before = kui_text_caret_y(app, node, space - 2), after = kui_text_caret_y(app, node, space + 3);
        CHECK(fit ? after > before : after == before);
    }
    CHECK(widths[0] == 200.0 && widths[1] < 190.0 && widths[1] > 100.0);
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create_with_font("fields", 360, 240, KUI_APP_HEADLESS, "assets/fonts/InterVariable.ttf");
    CHECK(app != 0);
    if (app == 0) return 1;
    multiline_field(app);
    single_line_field(app);
    long_paragraph(app);
    growing_field(app);
    fitted_text(app);
    kui_app_destroy(app);
    if (failures == 0) printf("field text tests passed\n");
    return failures == 0 ? 0 : 1;
}
