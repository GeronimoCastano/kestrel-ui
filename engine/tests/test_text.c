#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("text test", 640, 480, KUI_APP_HEADLESS);
    CHECK(app != 0);
    if (app == 0) {
        return 1;
    }
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode latin = kui_node(app, KUI_TEXT, root, "latin");
    kui_node_text(app, latin, "HarfBuzz shapes Latin");
    kui_node_f32(app, latin, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_f32(app, latin, KUI_PROP_ALIGN_SELF, 1.0);
    KuiNode arabic = kui_node(app, KUI_TEXT, root, "arabic");
    kui_node_text(app, arabic, "مرحبا بالعالم");
    kui_node_f32(app, arabic, KUI_PROP_FONT_SIZE, 22.0);
    KuiNode hebrew = kui_node(app, KUI_TEXT, root, "hebrew");
    kui_node_text(app, hebrew, "שלום עולם");
    kui_node_f32(app, hebrew, KUI_PROP_FONT_SIZE, 22.0);
    KuiNode devanagari = kui_node(app, KUI_TEXT, root, "devanagari");
    kui_node_text(app, devanagari, "नमस्ते दुनिया");
    kui_node_f32(app, devanagari, KUI_PROP_FONT_SIZE, 22.0);
    KuiNode cjk = kui_node(app, KUI_TEXT, root, "cjk");
    kui_node_text(app, cjk, "你好世界");
    kui_node_f32(app, cjk, KUI_PROP_FONT_SIZE, 22.0);
    KuiNode ligature = kui_node(app, KUI_TEXT, root, "ligature");
    kui_node_text(app, ligature, "office");
    kui_node_f32(app, ligature, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_f32(app, ligature, KUI_PROP_ALIGN_SELF, 1.0);
    KuiNode ligature_spaced = kui_node(app, KUI_TEXT, root, "ligature-spaced");
    kui_node_text(app, ligature_spaced, "office");
    kui_node_f32(app, ligature_spaced, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_f32(app, ligature_spaced, KUI_PROP_LETTER_SPACING, 5.0);
    kui_node_f32(app, ligature_spaced, KUI_PROP_ALIGN_SELF, 1.0);
    KuiNode spaced = kui_node(app, KUI_TEXT, root, "spaced");
    kui_node_text(app, spaced, "HarfBuzz shapes Latin");
    kui_node_f32(app, spaced, KUI_PROP_FONT_SIZE, 20.0);
    kui_node_f32(app, spaced, KUI_PROP_LETTER_SPACING, 2.0);
    kui_node_f32(app, spaced, KUI_PROP_ALIGN_SELF, 1.0);
    KuiNode wrapped = kui_node(app, KUI_TEXT, root, "wrapped");
    kui_node_text(app, wrapped, "This paragraph needs a second line because it is wider than the available box.");
    kui_node_f32(app, wrapped, KUI_PROP_WIDTH, 220.0);
    kui_node_f32(app, wrapped, KUI_PROP_FONT_SIZE, 18.0);
    KuiNode digits[2];
    for (int i = 0; i < 2; ++i) {
        digits[i] = kui_node(app, KUI_TEXT, root, i ? "ones" : "zeros");
        kui_node_text(app, digits[i], i ? "11:11" : "00:00");
        kui_node_f32(app, digits[i], KUI_PROP_FONT_SIZE, 28);
        kui_node_f32(app, digits[i], KUI_PROP_FONT_FAMILY, 4);
        kui_node_f32(app, digits[i], KUI_PROP_LETTER_SPACING, -1);
        kui_node_f32(app, digits[i], KUI_PROP_TABULAR_NUMS, 1);
        kui_node_f32(app, digits[i], KUI_PROP_ALIGN_SELF, 1);
    }
    kui_frame_end(app);
    CHECK(kui_node_w(app, digits[0]) > 0);
    CHECK(kui_node_w(app, digits[0]) == kui_node_w(app, digits[1]));
    CHECK(kui_node_w(app, latin) > 100.0);
    CHECK(kui_node_w(app, spaced) >= kui_node_w(app, latin) + 30.0);
    CHECK(kui_node_w(app, ligature_spaced) >= kui_node_w(app, ligature) + 25.0);
    CHECK(kui_node_h(app, latin) > 10.0);
    CHECK(kui_node_w(app, arabic) > 50.0);
    CHECK(kui_node_w(app, hebrew) > 40.0);
    CHECK(kui_node_w(app, devanagari) > 50.0);
    CHECK(kui_node_w(app, cjk) > 40.0);
    CHECK(kui_node_h(app, wrapped) > 40.0);
    CHECK(kui_node_w(app, wrapped) <= 221.0);
    CHECK(kui_text_index_at(app, latin, 0.0, 0.0) == 0);
    CHECK(kui_text_caret_x(app, latin, 1) > 0.0);
    CHECK(kui_text_caret_x(app, latin, 5) > kui_text_caret_x(app, latin, 1));
    CHECK(kui_text_range_rect_count(app, latin, 0, 5) == 1);
    CHECK(kui_text_range_rect_w(app, 0) > 0.0);
    CHECK(kui_clipboard_set_text(app, "kestrel clipboard") > 0);
    CHECK(kui_clipboard_get_text(app) == 17);
    CHECK(kui_clipboard_text_byte(app, 0) == 'k');
    CHECK(kui_text_direction(app, "hello") == 0);
    CHECK(kui_text_direction(app, "مرحبا hello") == 1);
    CHECK(kui_text_direction(app, "123") == 0);

    kui_app_destroy(app);
    if (failures == 0) {
        printf("text tests passed\n");
        return 0;
    }
    return 1;
}
