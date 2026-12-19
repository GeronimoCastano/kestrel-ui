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

    free(app->nodes);
    free(app);
    if (failures) {
        fprintf(stderr, "%d text wrap checks failed\n", failures);
        return 1;
    }
    return 0;
}
