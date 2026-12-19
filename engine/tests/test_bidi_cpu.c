#include "../src/internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static double caret(KuiAppRec *app, const char *text, int index) {
    return kui_text_caret_offset(app, text, 24, index);
}

int main(void) {
    KuiAppRec *app = calloc(1, sizeof(*app));
    app->node_capacity = KUI_MAX_NODES;
    app->nodes = calloc((size_t)app->node_capacity, sizeof(KuiNodeRec));
    if (!app || !kui_text_init_fonts(app)) return 1;
    const char *hebrew = "אבג";
    double right = caret(app, hebrew, 0);
    CHECK(right > caret(app, hebrew, 2));
    CHECK(caret(app, hebrew, 2) > caret(app, hebrew, 4));
    CHECK(caret(app, hebrew, 6) == 0);
    CHECK(kui_text_index_at_offset(app, hebrew, 24, -10) == 6);
    CHECK(kui_text_index_at_offset(app, hebrew, 24, right + 10) == 0);
    for (int index = 0; index <= 6; index += 2)
        CHECK(kui_text_index_at_offset(app, hebrew, 24, caret(app, hebrew, index)) == index);

    /* UBA visual order: abc 123 גבא. The digit run stays LTR inside RTL. */
    const char *mixed = "abc אבג 123";
    CHECK(caret(app, mixed, 11) < caret(app, mixed, 12));
    CHECK(caret(app, mixed, 12) < caret(app, mixed, 13));
    CHECK(caret(app, mixed, 4) > caret(app, mixed, 6));
    CHECK(caret(app, mixed, 6) > caret(app, mixed, 8));
    CHECK(caret(app, mixed, 8) > caret(app, mixed, 13));

    /* Explicit RTL override reverses Latin; the following paragraph resets. */
    const char *override = "\xE2\x80\xAE" "ABC" "\xE2\x80\xAC";
    CHECK(caret(app, override, 3) > caret(app, override, 4));
    CHECK(caret(app, override, 4) > caret(app, override, 5));
    const char *isolate = "A \xE2\x81\xA7" "אב 12" "\xE2\x81\xA9" " B";
    CHECK(caret(app, isolate, 5) > caret(app, isolate, 7));
    CHECK(caret(app, isolate, 10) < caret(app, isolate, 11));
    CHECK(caret(app, isolate, 16) > caret(app, isolate, 0));

    /* Combining sequences are one shaped cluster, even for pointer hits. */
    const char *combining = "e\xCC\x81x";
    CHECK(caret(app, combining, 1) == caret(app, combining, 0));
    double boundary = caret(app, combining, 3);
    CHECK(boundary > 0);
    for (double x = 0; x <= boundary; x += 0.1) {
        int index = kui_text_index_at_offset(app, combining, 24, x);
        CHECK(index == 0 || index == 3);
    }
    /* Ligatures retain caret stops between their constituent graphemes. */
    CHECK(caret(app, "office", 2) > caret(app, "office", 1));
    CHECK(caret(app, "office", 3) > caret(app, "office", 2));
    CHECK(caret(app, "office", 4) > caret(app, "office", 3));

    /* CJK is loaded on demand by the script-specific fallback path. */
    (void)caret(app, "中", 0);
    bool bundled_cjk = false;
    for (int i = 0; i < app->face_count; i++) {
        if (app->faces[i] != NULL &&
            strstr(app->faces[i]->family_name, "Noto Sans CJK") != NULL) {
            bundled_cjk = true;
            CHECK(FT_Get_Char_Index(app->faces[i], 0x4E2D) != 0);
            CHECK(FT_Get_Char_Index(app->faces[i], 0x65E5) != 0);
            CHECK(FT_Get_Char_Index(app->faces[i], 0xD55C) != 0);
        }
    }
    CHECK(bundled_cjk);

    KuiNodeRec node = {0};
    node.kind = KUI_TEXT;
    node.style.font_size = 24;
    node.style.line_height = 1.5;
    node.x = 20; node.y = 30; node.w = 400; node.h = 300;
    strcpy(node.text, mixed);
    /* Logical abc + first Hebrew letter occupies two disjoint visual areas. */
    CHECK(kui_text_node_ranges(app, &node, 0, 6) == 2);
    CHECK(app->range_rects[0][0] < app->range_rects[1][0]);
    CHECK(app->range_rects[0][0] + app->range_rects[0][2] < app->range_rects[1][0]);
    CHECK(kui_text_node_ranges(app, &node, 0, (int)strlen(node.text)) == 1);

    /* A wrapped Latin-only line keeps the full RTL paragraph's base level. */
    strcpy(node.text, "אבג ABC DEF GHI");
    node.w = 65;
    double x, y, h, x2, y2, h2;
    kui_text_node_caret(app, &node, 7, &x, &y, &h);
    kui_text_node_caret(app, &node, 8, &x2, &y2, &h2);
    CHECK(y > node.y && y == y2 && x < x2);
    CHECK(kui_text_node_index(app, &node, x2, y2 + 1) == 8);
    strcpy(node.text, "אבג\nABC\n");
    node.w = 400;
    kui_text_node_caret(app, &node, 7, &x, &y, &h);
    CHECK(x == node.x && y == node.y + 36);
    CHECK(kui_text_node_index(app, &node, node.x, node.y + 73) == 11);

    KuiQuad *quads = calloc(KUI_TEXT_CAP * 3, sizeof(*quads));
    CHECK(quads != NULL);
    if (quads) {
        char alternating[KUI_TEXT_CAP] = "";
        for (int i = 0; i < 100; i++) strcat(alternating, "aא");
        int count = kui_text_emit(app, alternating, 24, 0, 0, 0xFFFFFFFFu, quads, KUI_TEXT_CAP * 3);
        CHECK(count == 200); /* No old 64-run truncation. */
        CHECK(quads[count - 1].x > quads[0].x + 500);
        strcpy(node.text, "مرحبا 123 بالعالم");
        int length = (int)strlen(node.text);
        CHECK(kui_text_node_ranges(app, &node, 0, length) == 1);
        double width = app->range_rects[0][2];
        count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, quads, KUI_TEXT_CAP * 3);
        CHECK(count >= 10);
        for (int i = 0; i < count; i++) CHECK(quads[i].x >= node.x - 5 && quads[i].x < node.x + width + 5);

        /* IME geometry uses the composed paragraph, including an RTL number run. */
        node.kind = KUI_INPUT;
        node.style.text_align = 2;
        strcpy(node.text, "אבג");
        strcpy(node.preedit, "12");
        node.caret_index = 0;
        node.preedit_caret = 2;
        CHECK(kui_text_node_preedit_geometry(app, &node, &x, &y, &h) == 1);
        CHECK(fabs(x - (app->range_rects[0][0] + app->range_rects[0][2])) < 0.01);
        CHECK(fabs(x - (node.x + node.w - 10)) < 0.01);
        node.preedit_caret = 0;
        kui_text_node_preedit_geometry(app, &node, &x2, &y2, &h2);
        CHECK(x2 < x && fabs(x2 - app->range_rects[0][0]) < 0.01);

        /* Full committed buffer plus full preedit must fit without truncation. */
        memset(node.text, 'a', sizeof(node.text) - 1);
        node.text[sizeof(node.text) - 1] = '\0';
        memset(node.preedit, 'b', sizeof(node.preedit) - 1);
        node.preedit[sizeof(node.preedit) - 1] = '\0';
        node.caret_index = KUI_TEXT_CAP - 1;
        node.preedit_caret = KUI_EVENT_TEXT_CAP - 1;
        count = kui_text_node_emit(app, &node, 0xFFFFFFFFu, quads, KUI_TEXT_CAP * 3);
        CHECK(count == KUI_TEXT_CAP + KUI_EVENT_TEXT_CAP - 2);
        CHECK(kui_text_node_preedit_geometry(app, &node, &x, &y, &h) == 1);
        CHECK(isfinite(x) && app->range_rects[0][2] > 0);
        free(quads);
    }
    kui_text_shutdown(app);
    free(app);
    if (!failures) puts("bidi CPU tests passed");
    return failures ? 1 : 0;
}
