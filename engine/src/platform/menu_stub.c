#include "../internal.h"

bool kui_native_menu_platform_add(KuiApp app, const char *menu, const char *item,
                                  int key, int mods, int msg) {
    (void)app; (void)menu; (void)item; (void)key; (void)mods; (void)msg;
    return false;
}

void kui_native_menu_platform_clear(KuiApp app) {
    (void)app;
}


void kui_native_menu_platform_words(void) {}
