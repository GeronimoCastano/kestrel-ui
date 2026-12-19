#include "internal.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

/* A live control emits a fresh inline SVG string each frame. History must stay bounded while
 * the document drawn in the current frame remains valid and rasterised. */
int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    setenv("KUI_SCALE", "1", 1);
    KuiApp handle = kui_app_create("svg history", 120, 120, KUI_APP_HEADLESS);
    CHECK(handle != 0);
    if (!handle) return 1;
    KuiAppRec *app = kui_internal_app(handle);
    const char *snapshot = "/tmp/kui-svg-history.png";
    for (int frame = 0; frame < 80; frame++) {
        kui_frame_begin(handle);
        KuiNode root = kui_node(handle, KUI_COLUMN, 0, "root");
        kui_node_color(handle, root, KUI_PROP_FILL, 0xF3EFE5FF);
        KuiNode art = kui_node(handle, KUI_IMAGE, root, "dynamic");
        char markup[512];
        snprintf(markup, sizeof(markup),
                 "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'>"
                 "<circle cx='50' cy='50' r='%d' fill='#dd5734'/></svg>", 12 + (frame % 35));
        kui_node_svg(handle, art, markup, 0);
        kui_node_f32(handle, art, KUI_PROP_POSITION, 1);
        kui_node_f32(handle, art, KUI_PROP_LEFT, 10);
        kui_node_f32(handle, art, KUI_PROP_TOP, 10);
        kui_node_f32(handle, art, KUI_PROP_WIDTH, 100);
        kui_node_f32(handle, art, KUI_PROP_HEIGHT, 100);
        kui_frame_end(handle);
        CHECK(kui_snapshot(handle, snapshot));
        CHECK(app->svg_document_count <= 17);
        CHECK(app->image_count <= 17);
    }
    remove(snapshot);
    kui_app_destroy(handle);
    if (failures) fprintf(stderr, "svg history: %d failures\n", failures);
    else printf("svg history passed\n");
    return failures ? 1 : 0;
}
