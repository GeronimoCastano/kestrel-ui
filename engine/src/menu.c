#include "internal.h"
#include "kui/kui.h"

bool kui_native_menu_add(KuiApp app, const char *menu, const char *item,
                         int key, int mods, int msg) {
    return kui_native_menu_platform_add(app, menu, item, key, kui_resolve_primary_mods(mods), msg);
}

void kui_native_menu_clear(KuiApp app) {
    kui_native_menu_platform_clear(app);
}
