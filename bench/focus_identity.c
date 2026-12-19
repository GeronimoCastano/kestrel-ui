/* Focused frame construction + one identity lookup per accessible control.
 * Layout, paint, GPU and app startup are outside this CPU measurement. */
#include "internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int bench(bool nested) {
    KuiApp handle = kui_app_create("Identity benchmark", 640, 480, KUI_APP_HEADLESS);
    if (!handle) return 1;
    KuiAppRec *app = kui_internal_app(handle);
    for (int trial = 0; trial < 10; ++trial) {
        Uint64 start = SDL_GetPerformanceCounter();
        kui_frame_begin(handle);
        KuiNode parent = kui_node(handle, KUI_COLUMN, 0, "root");
        KuiNode last = 0;
        for (int i = 0; i < 1024; ++i) {
            if (nested && i % 16 == 0) parent = kui_node(handle, KUI_COLUMN, parent, "section");
            last = kui_node(handle, KUI_BUTTON, parent, i % 31 == 0 ? "anchor" : "");
        }
        uint64_t checksum = 1;
        for (int i = 0; i < app->node_count; ++i)
            checksum = checksum * UINT64_C(31) + kui_node_identity(app, i);
        double ms = (SDL_GetPerformanceCounter() - start) * 1000.0 / SDL_GetPerformanceFrequency();
        if (trial > 0) printf("%s\t%d\t%.6f\t%016" PRIx64 "\n", nested ? "nested" : "wide", trial, ms, checksum);
        if (trial > 0 && kui_focused(handle) != last) return 2;
        kui_focus(handle, last);
        kui_frame_end(handle);
    }
    kui_app_destroy(handle);
    return 0;
}
int main(void) { return bench(false) || bench(true); }
