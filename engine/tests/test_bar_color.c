/* The title bar and a phone's system bars match the page, unless the app chose their color. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void draw(KuiApp app, uint32_t fill) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    if (fill != 0) kui_node_color(app, root, KUI_PROP_FILL, fill);
    kui_frame_end(app);
}

/* A page above the scene, as ui.window shows it on a phone. */
static void draw_page(KuiApp app, uint32_t fill, uint32_t page, double height) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    kui_node_color(app, root, KUI_PROP_FILL, fill);
    KuiNode layer = kui_node(app, KUI_BOX, root, "layer");
    kui_node_i32(app, layer, KUI_PROP_POSITION, 4);
    kui_node_i32(app, layer, KUI_PROP_LEFT, 0);
    kui_node_i32(app, layer, KUI_PROP_TOP, 0);
    kui_node_i32(app, layer, KUI_PROP_WIDTH, 300);
    kui_node_i32(app, layer, KUI_PROP_HEIGHT, 200);
    KuiNode over = kui_node(app, KUI_BOX, layer, "page");
    kui_node_i32(app, over, KUI_PROP_WIDTH, 300);
    kui_node_i32(app, over, KUI_PROP_HEIGHT, height);
    kui_node_color(app, over, KUI_PROP_FILL, page);
    kui_frame_end(app);
}

static void expect(KuiAppRec *app, uint32_t bar, uint32_t text, int line) {
    uint32_t have_bar, have_text;
    kui_bar_colors(app, &have_bar, &have_text);
    if (have_bar == bar && have_text == text) return;
    fprintf(stderr, "FAIL %d: bar %08X text %08X\n", line, have_bar, have_text);
    failures++;
}

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp handle = kui_app_create("bars", 300, 200, KUI_APP_HEADLESS);
    KuiAppRec *app = kui_internal_app(handle);
    CHECK(app != NULL);
    if (app == NULL) return 1;
    draw(handle, 0);
    expect(app, 0x0B0D12FF, 0xFFFFFFFF, __LINE__);
    draw(handle, 0xF4F5F7FF);
    expect(app, 0xF4F5F7FF, 0x1B1C1FFF, __LINE__);
    CHECK(!kui_bar_is_dark(app));
    draw(handle, 0x0F1013FF);
    expect(app, 0x0F1013FF, 0xFFFFFFFF, __LINE__);
    CHECK(kui_bar_is_dark(app));
    /* A page that lets the window through says nothing about the bar. */
    draw(handle, 0xFFFFFF80);
    expect(app, 0x0F1013FF, 0xFFFFFFFF, __LINE__);
    draw_page(handle, 0x0F1013FF, 0xF4F5F7FF, 200);
    expect(app, 0xF4F5F7FF, 0x1B1C1FFF, __LINE__);
    /* The shade behind a dialog and a sheet over half of the scene leave the bar as it was. */
    draw_page(handle, 0x0F1013FF, 0x00000080, 200);
    expect(app, 0x0F1013FF, 0xFFFFFFFF, __LINE__);
    draw_page(handle, 0x0F1013FF, 0xF4F5F7FF, 120);
    expect(app, 0x0F1013FF, 0xFFFFFFFF, __LINE__);
    kui_app_set_chrome(handle, 1, 0x112233FF, 0xEEDDCCFF);
    draw(handle, 0xF4F5F7FF);
    expect(app, 0x112233FF, 0xEEDDCCFF, __LINE__);
    kui_app_destroy(handle);
    if (failures == 0) puts("bar colors passed");
    return failures != 0;
}
