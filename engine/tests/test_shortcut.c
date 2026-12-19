#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    setenv("KUI_HEADLESS", "1", 1);
    KuiApp app = kui_app_create("shortcut", 320, 200, KUI_APP_HEADLESS);
    if (app == 0) return 1;
    kui_app_shortcut(app, 'S', KUI_MOD_GUI, 41);
    kui_app_shortcut(app, 'K', KUI_MOD_GUI | KUI_MOD_SHIFT, 42);
    if (!kui_app_key(app, 'S', KUI_MOD_GUI)) return 1;
    if (!kui_event_is(app, KUI_EVENT_SHORTCUT) || kui_event_msg(app) != 41) return 1;
    if (kui_app_key(app, 'S', 0)) return 1;
    if (!kui_app_key(app, 'K', KUI_MOD_GUI | KUI_MOD_SHIFT)) return 1;
    if (kui_event_msg(app) != 42) return 1;
    kui_app_destroy(app);
    printf("shortcut tests passed\n");
    return 0;
}
