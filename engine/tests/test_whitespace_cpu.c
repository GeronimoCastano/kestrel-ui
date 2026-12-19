#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); failures++; } } while (0)

static void measure(KuiAppRec *app, KuiNodeRec *node, const char *text, int mode,
                    double width, double *w, double *h) {
    SDL_strlcpy(node->text, text, sizeof(node->text));
    node->style.white_space = mode;
    node->w = width;
    kui_text_measure_node_width(app, node, width, w, h);
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (app == NULL || !kui_text_init_fonts(app)) return 1;
    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.style.font_size = 20;
    node.style.line_height = 1.5;
    node.parent = -1;
    double w, h, expected_w, expected_h;
    measure(app, &node, "a b c", KUI_WHITE_SPACE_NORMAL, 600, &expected_w, &expected_h);
    measure(app, &node, "  a \t b\r\n c  ", KUI_WHITE_SPACE_NORMAL, 600, &w, &h);
    CHECK(w == expected_w && h == expected_h && h == 30);
    node.style.text_indent = 12;
    measure(app, &node, "a b c", KUI_WHITE_SPACE_NORMAL, 600, &w, &h);
    CHECK(fabs(w - (expected_w + 12)) < 0.01 && h == 30);
    node.style.text_indent = 0;
    node.style.word_spacing = 6;
    measure(app, &node, "a b c", KUI_WHITE_SPACE_NORMAL, 600, &w, &h);
    CHECK(fabs(w - (expected_w + 12)) < 0.01 && h == 30);
    node.style.word_spacing = 0;
    measure(app, &node, "abc", KUI_WHITE_SPACE_NORMAL, 600, &w, &h);
    double base_abc = w;
    node.style.letter_spacing = 3;
    measure(app, &node, "abc", KUI_WHITE_SPACE_NORMAL, 600, &w, &h);
    CHECK(fabs(w - (base_abc + 9)) < 0.01 && h == 30);
    node.style.letter_spacing = 0;
    measure(app, &node, "One two three four five six seven eight", KUI_WHITE_SPACE_NORMAL, 90, &w, &h);
    CHECK(h > 30);
    node.style.overflow_wrap = 0;
    node.style.word_break = 0;
    node.style.overflow_wrap = 0;
    measure(app, &node, "\xE6\xBC\xA2\xE5\xAD\x97\xE6\xBC\xA2\xE5\xAD\x97", KUI_WHITE_SPACE_NORMAL, 20, &w, &h);
    CHECK(h > 30);
    node.style.word_break = 2;
    measure(app, &node, "\xE6\xBC\xA2\xE5\xAD\x97\xE6\xBC\xA2\xE5\xAD\x97", KUI_WHITE_SPACE_NORMAL, 20, &w, &h);
    CHECK(h == 30 && w > 20);
    node.style.word_break = 0;
    measure(app, &node, "abcdefghijklmnop", KUI_WHITE_SPACE_NORMAL, 20, &w, &h);
    CHECK(h == 30 && w > 20);
    node.style.overflow_wrap = 2;
    measure(app, &node, "abcdefghijklmnop", KUI_WHITE_SPACE_NORMAL, 20, &w, &h);
    CHECK(h > 30 && w <= 20.5);
    /* overflow-wrap only breaks inside a word when the line has no other break: "hello world"
     * in the width of "hello wo" wraps at the space, never as "hello wo" / "rld". */
    {
        double hello, world, partial, lh;
        node.style.overflow_wrap = 0;
        measure(app, &node, "hello", KUI_WHITE_SPACE_NORMAL, 600, &hello, &lh);
        measure(app, &node, "world", KUI_WHITE_SPACE_NORMAL, 600, &world, &lh);
        measure(app, &node, "hello wo", KUI_WHITE_SPACE_NORMAL, 600, &partial, &lh);
        for (int wrap = 1; wrap <= 2; wrap++) {
            node.style.overflow_wrap = wrap;
            measure(app, &node, "hello world", KUI_WHITE_SPACE_NORMAL, partial + 0.5, &w, &h);
            CHECK(h == 60 && fabs(w - fmax(hello, world)) < 0.01);
            measure(app, &node, "hello world", KUI_WHITE_SPACE_PRE_WRAP, partial + 0.5, &w, &h);
            CHECK(h == 60 && fabs(w - fmax(hello, world)) < 0.01);
        }
    }
    node.style.overflow_wrap = 0;
    node.style.word_break = 1;
    measure(app, &node, "abcdefghijklmnop", KUI_WHITE_SPACE_NORMAL, 20, &w, &h);
    CHECK(h > 30 && w <= 20.5);
    node.style.word_break = 0;
    measure(app, &node, "One two three four five six seven eight", KUI_WHITE_SPACE_NOWRAP, 90, &w, &h);
    CHECK(h == 30 && w > 90);
    measure(app, &node, "a  b\nc ", KUI_WHITE_SPACE_PRE, 20, &w, &h);
    CHECK(h == 60 && w > 20);
    measure(app, &node, " a  b \n c ", KUI_WHITE_SPACE_PRE_LINE, 600, &w, &h);
    measure(app, &node, "a b\nc", KUI_WHITE_SPACE_PRE, 600, &expected_w, &expected_h);
    CHECK(w == expected_w && h == expected_h);
    measure(app, &node, "a b c d", KUI_WHITE_SPACE_PRE_WRAP, 40, &w, &h);
    CHECK(h > 30);

    double aw, ah, space, sh;
    kui_text_measure(app, "a", 20, &aw, &ah);
    kui_text_measure(app, " ", 20, &space, &sh);
    measure(app, &node, "a        ", KUI_WHITE_SPACE_PRE_WRAP, aw + space + 1, &w, &h);
    CHECK(h == 30); /* pre-wrap hangs trailing spaces. */
    measure(app, &node, "a        ", KUI_WHITE_SPACE_BREAK_SPACES, aw + space + 1, &w, &h);
    CHECK(h > 30 && w <= aw + space + 1);

    measure(app, &node, "a  b", KUI_WHITE_SPACE_NORMAL, 600, &w, &h);
    double x1, y1, ch, x2, y2;
    kui_text_node_caret(app, &node, 1, &x1, &y1, &ch);
    kui_text_node_caret(app, &node, 2, &x2, &y2, &ch);
    CHECK(x1 == x2);
    kui_text_node_caret(app, &node, 3, &x2, &y2, &ch);
    CHECK(x2 > x1);
    CHECK(kui_text_node_index(app, &node, x2, y2 + 1) == 3);
    measure(app, &node, "a\r\nb", KUI_WHITE_SPACE_PRE_LINE, 600, &w, &h);
    kui_text_node_caret(app, &node, 3, &x1, &y1, &ch);
    CHECK(x1 == 0 && y1 == 30);

    measure(app, &node, "a\tb", KUI_WHITE_SPACE_PRE, 600, &w, &h);
    kui_text_node_caret(app, &node, 2, &x1, &y1, &ch);
    double exact_space = kui_text_caret_offset(app, " ", 20, 1);
    CHECK(fabs(x1 - exact_space * 8) < 0.1);
    KuiQuad glyphs[16];
    int count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, glyphs, 16);
    CHECK(count == 2);
    CHECK(glyphs[1].x >= x1 && glyphs[1].x < x1 + 5);

    unsigned long long hits = app->measure_hits;
    kui_text_measure_node_width(app, &node, 600, &w, &h);
    CHECK(app->measure_hits == hits + 1);
    node.style.white_space = KUI_WHITE_SPACE_NORMAL;
    kui_text_measure_node_width(app, &node, 600, &expected_w, &expected_h);
    CHECK(w > expected_w);
    kui_text_shutdown(app);
    free(app);
    if (!failures) puts("whitespace CPU tests passed");
    return failures ? 1 : 0;
}
