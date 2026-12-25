/* Platforms without a native scroll view here: the app scrolls the node itself. */
#include "../internal.h"

bool kui_native_platform_scroll(KuiAppRec *app, const char *key, int flags) {
    (void)app; (void)key; (void)flags;
    return false;
}

bool kui_native_platform_scroll_offset(KuiAppRec *app, const char *key, double *y) {
    (void)app; (void)key; (void)y;
    return false;
}

bool kui_native_platform_scroll_has(KuiAppRec *app, int index) {
    (void)app;
    (void)index;
    return false;
}
void kui_native_platform_scroll_prelayout(KuiAppRec *app) { (void)app; }
void kui_native_platform_scroll_sync(KuiAppRec *app) { (void)app; }
void kui_native_platform_scroll_clear(KuiAppRec *app) { (void)app; }
