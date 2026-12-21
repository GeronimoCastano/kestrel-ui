#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

#define MAX_LINES 32

/* Walks the caret over every index and records, for each line, the x of its first caret and
   the line's top.  Returns the number of lines found, capped at MAX_LINES. */
static int line_starts(KuiAppRec *app, const KuiNodeRec *node, double *starts, double *tops) {
    int lines = 0;
    double last = -1.0;
    size_t length = strlen(node->text);
    for (size_t index = 0; index <= length; index++) {
        double x, y, h;
        kui_text_node_caret(app, node, (int)index, &x, &y, &h);
        if (index == 0 || y != last) {
            if (lines < MAX_LINES) {
                starts[lines] = x;
                tops[lines] = y;
            }
            lines++;
            last = y;
        }
    }
    return lines < MAX_LINES ? lines : MAX_LINES;
}

/* One paragraph shape cut into lines has to give the lines, and the widths to the last bit, that
 * shaping every candidate line by itself gives. */
static void check_cut_lines(KuiAppRec *app) {
    static const char *texts[] = {
        "AVAWA To. WAVE Te, Yo; LT P. f) \"Ty\" 11/7 -- \xE2\x80\x94 end",
        "office affluent waffle -> != === <=> fjord ffi",
        "supercalifragilisticexpialidocious antidisestablishmentarianism",
        "(123) 456-789, 10:30; 50% & 3.14 (more) [x] text",
        "e\xCC\x81" "a\xCC\x80 n\xCC\x83o Vi\xE1\xBB\x87t Nam \xC2\xA0nbsp so\xC2\xAD" "ft zero\xE2\x80\x8Bwidth",
        "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xCE\xBA\xCF\x8C\xCF\x83\xCE\xBC\xCE\xB5 (hello) \xD0\xBC\xD0\xB8\xD1\x80!",
        "\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96\xE7\x95\x8C\xE3\x80\x82Hello\xEF\xBC\x8C\xE4\xB8\x96\xE7\x95\x8C 123",
        "\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF\xE3\x80\x81\xE4\xB8\x96\xE7\x95\x8C\xE3\x80\x82\xE3\x82\xAB\xE3\x83\x8A Kana (\xE6\xBC\xA2)",
        "\xEC\x95\x88\xEB\x85\x95\xED\x95\x98\xEC\x84\xB8\xEC\x9A\x94 \xEC\x84\xB8\xEA\xB3\x84 text",
        "\xE0\xB8\xAA\xE0\xB8\xA7\xE0\xB8\xB1\xE0\xB8\xAA\xE0\xB8\x94\xE0\xB8\xB5 \xE0\xA4\xA8\xE0\xA4\xAE\xE0\xA4\xB8\xE0\xA5\x8D\xE0\xA4\xA4\xE0\xA5\x87 \xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7",
        "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 world \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D 123 (abc)",
        "hi \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 fam \xE2\x9D\xA4\xEF\xB8\x8F love \xF0\x9F\x87\xAA\xF0\x9F\x87\xB8 ok",
        "tab\there and\tthere  double  spaces   \nsecond line of it\r\n\n  third",
        "", " ", "a", "   leading and trailing   ",
    };
    static const int modes[] = {KUI_WHITE_SPACE_NATIVE, KUI_WHITE_SPACE_NORMAL, KUI_WHITE_SPACE_PRE_WRAP,
                                KUI_WHITE_SPACE_BREAK_SPACES, KUI_WHITE_SPACE_PRE, KUI_WHITE_SPACE_NOWRAP};
    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.h = 400.0;
    long compared = 0, differ = 0;
    for (int variant = 0; variant < 12; variant++)
    for (size_t t = 0; t < sizeof(texts) / sizeof(texts[0]); t++)
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); m++) {
        strcpy(node.text, texts[t]);
        memset(&node.style, 0, sizeof(node.style));
        node.style.white_space = modes[m];
        node.style.font_size = variant % 2 ? 13.0 : 22.0;
        node.style.line_height = 1.3;
        node.style.font_family = variant % 5;
        node.style.font_weight = variant % 3 == 2 ? 700 : 400;
        node.style.italic = variant == 7;
        node.style.letter_spacing = variant == 4 ? 0.7 : variant == 8 ? -0.3 : 0.0;
        node.style.word_spacing = variant == 5 ? 2.3 : 0.0;
        node.style.text_indent = variant == 6 ? 17.0 : 0.0;
        node.style.overflow_wrap = variant % 4 == 1;
        node.style.word_break = variant == 3 ? 1 : variant == 9 ? 2 : 0;
        if (variant == 10) node.style.wrap = (KuiWrap){40.0f, 30.0f, 25.0f, 60.0f};
        int length = (int)strlen(node.text);
        node.span_count = 0;
        if (variant >= 8 && length > 12) {
            int from = length / 4, to = length / 2, last = length - 3;
            while (((unsigned char)node.text[from] & 0xC0) == 0x80) from--;
            while (((unsigned char)node.text[to] & 0xC0) == 0x80) to--;
            while (((unsigned char)node.text[last] & 0xC0) == 0x80) last--;
            app->text_span_arena[0] = (KuiTextSpan){.start = from, .end = to, .family = -1, .weight = 700,
                .pad_x = 3.3, .border = 1.0, .margin_left = 2.1, .margin_right = 4.7};
            app->text_span_arena[1] = (KuiTextSpan){.start = to, .end = last, .family = 1, .font_size = 17.5,
                .flags = KUI_SPAN_ITALIC, .pad_x = 2.2};
            node.span_count = 2;
        }
        for (double width = 0.0; width < 300.0; width += width < 40.0 ? 19.0 : 47.3) {
            double w[2], h[2], x[2][3] = {{0}}, y[2][3] = {{0}}, tall;
            for (int pass = 0; pass < 2; pass++) {
                kui_text_shape_each_line = pass == 0;
                for (int i = 0; i < app->measure_capacity; i++) app->measure_cache[i].used = false;
                node.w = 2000.0;
                kui_text_measure_node_width(app, &node, width, &w[pass], &h[pass]);
                node.w = width;
                for (int c = 1; c < 2; c++)
                    kui_text_node_caret(app, &node, length * (c + 1) / 3, &x[pass][c], &y[pass][c], &tall);
            }
            compared++;
            if (memcmp(&w[0], &w[1], sizeof(double)) != 0 || h[0] != h[1] ||
                memcmp(x[0], x[1], sizeof(x[0])) != 0 || memcmp(y[0], y[1], sizeof(y[0])) != 0) {
                if (differ++ < 8)
                    fprintf(stderr, "text %zu mode %d variant %d width %.1f: %.17g x %g, each line %.17g x %g\n",
                            t, modes[m], variant, width, w[1], h[1], w[0], h[0]);
            }
        }
    }
    kui_text_shape_each_line = false;
    printf("%ld wrapped texts compared, %ld differ\n", compared, differ);
    CHECK(differ == 0);
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    if (app == NULL) return 1;
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app->nodes == NULL || !kui_text_init_fonts(app)) {
        fprintf(stderr, "font initialization failed\n");
        return 1;
    }

    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.x = 20.0;
    node.y = 40.0;
    node.w = 180.0;
    node.h = 400.0;
    node.style.font_size = 20.0;
    node.style.line_height = 1.5;
    strcpy(node.text, "Alpha Beta Gamma Delta Epsilon Zeta Eta Theta Iota Kappa Lambda Mu");

    double starts[MAX_LINES], tops[MAX_LINES];
    int plain = line_starts(app, &node, starts, tops);
    CHECK(plain >= 4);
    for (int line = 0; line < plain; line++) CHECK(fabs(starts[line] - node.x) < 0.01);
    double plain_w, plain_h;
    kui_text_measure_node_width(app, &node, node.w, &plain_w, &plain_h);

    /* A float 60 px wide on the left whose margin box ends 40 px down.  The lines with a top
       above 40 (the first two, at 0 and 30) start 60 px in; the third line is full width. */
    node.style.wrap = (KuiWrap){60.0f, 40.0f, 0.0f, 0.0f};
    int left = line_starts(app, &node, starts, tops);
    CHECK(left >= plain);
    CHECK(fabs(starts[0] - (node.x + 60.0)) < 0.01);
    CHECK(fabs(starts[1] - (node.x + 60.0)) < 0.01);
    CHECK(fabs(starts[2] - node.x) < 0.01);
    double left_w, left_h;
    kui_text_measure_node_width(app, &node, node.w, &left_w, &left_h);
    CHECK(left_h > plain_h);

    /* A right float moves only the right edge of those lines, so every line still starts at
       the left edge. */
    node.style.wrap = (KuiWrap){0.0f, 0.0f, 60.0f, 40.0f};
    int right = line_starts(app, &node, starts, tops);
    CHECK(right >= plain);
    for (int line = 0; line < right; line++) CHECK(fabs(starts[line] - node.x) < 0.01);

    /* Without a float the node measures and lays out as it did before. */
    node.style.wrap = (KuiWrap){0};
    kui_text_measure_node_width(app, &node, node.w, &left_w, &left_h);
    CHECK(fabs(left_w - plain_w) < 0.01 && fabs(left_h - plain_h) < 0.01);

    app->text_span_arena = calloc(4, sizeof(KuiTextSpan));
    app->text_span_arena_capacity = 4;
    check_cut_lines(app);
    free(app->text_span_arena);

    free(app->nodes);
    free(app);
    if (failures) {
        fprintf(stderr, "%d text wrap checks failed\n", failures);
        return 1;
    }
    return 0;
}
