#include "../internal.h"

void kui_platform_apply_chrome(KuiAppRec *app) {
    (void)app;
}

void kui_platform_order_window_back(KuiAppRec *app) {
    (void)app;
}

uint32_t kui_platform_selection_color(KuiAppRec *app) {
    (void)app;
    return 0x3F6BFF66u;
}

bool kui_platform_wheel_take(KuiAppRec *app, double sdl_x, double sdl_y, KuiWheel *out) {
    (void)app; (void)sdl_x; (void)sdl_y; (void)out;
    return false;
}

bool kui_platform_reduced_motion(void) {
    return false;
}
