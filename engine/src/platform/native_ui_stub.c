#include "../internal.h"

#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_LINUX)
#include <SDL3/SDL_messagebox.h>
#endif

bool kui_native_platform_available(KuiAppRec *app, int control) {
    (void)app;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_LINUX)
    return control == KUI_NATIVE_ALERT;
#else
    (void)control;
    return false;
#endif
}

int kui_native_platform_color(KuiAppRec *app, unsigned int initial) {
    (void)app; (void)initial;
    return -1;
}

int kui_native_platform_popup(KuiAppRec *app, const char *items, int x, int y) {
    (void)app; (void)items; (void)x; (void)y;
    return -1;
}

int kui_native_platform_alert(KuiAppRec *app, const char *title, const char *message,
                              const char *buttons) {
    (void)app; (void)buttons;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_LINUX)
    return SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,
                                    title != NULL ? title : "",
                                    message != NULL ? message : "", NULL) ? 0 : -1;
#else
    (void)title; (void)message;
    return -1;
#endif
}

int kui_native_platform_picker(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app; (void)title; (void)items; (void)initial;
    return -1;
}

int kui_native_platform_toggle(KuiAppRec *app, const char *title, const char *message, int initial) {
    (void)app; (void)title; (void)message; (void)initial;
    return -1;
}

int kui_native_platform_list(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app; (void)title; (void)items; (void)initial;
    return -1;
}

int kui_native_platform_tabs(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app; (void)title; (void)items; (void)initial;
    return -1;
}

bool kui_native_platform_window_material(KuiAppRec *app, int material) {
    (void)app; (void)material; return false;
}

bool kui_native_platform_glass_cluster(KuiAppRec *app, const char *first, const char *second,
                                       int style, uint32_t tint, double corner_radius, double spacing) {
    (void)app; (void)first; (void)second; (void)style; (void)tint;
    (void)corner_radius; (void)spacing; return false;
}

bool kui_native_platform_glass_styled(KuiAppRec *app, const char *title, const char *body,
                                      int style, uint32_t tint, double corner_radius, bool interactive) {
    (void)app; (void)title; (void)body; (void)style; (void)tint;
    (void)corner_radius; (void)interactive; return false;
}

bool kui_native_platform_glass(KuiAppRec *app, const char *title, const char *body) {
    (void)app; (void)title; (void)body; return false;
}

bool kui_native_platform_sheet(KuiAppRec *app, const char *title, const char *body) {
    (void)app; (void)title; (void)body; return false;
}

bool kui_native_platform_notify(KuiAppRec *app, const char *title, const char *body) {
    (void)app; (void)title; (void)body;
    return false;
}

bool kui_native_platform_tabbar_show(KuiAppRec *app, const char *items, int selected) {
    (void)app; (void)items; (void)selected;
    return false;
}

void kui_native_platform_tabbar_hide(KuiAppRec *app) { (void)app; }

int kui_native_platform_tabbar_height(KuiAppRec *app) { (void)app; return 0; }

bool kui_native_platform_button(KuiAppRec *app, const char *key, const char *symbol, const char *label,
                                int style, uint32_t tint, int msg) {
    (void)app; (void)key; (void)symbol; (void)label; (void)style; (void)tint; (void)msg;
    return false;
}

void kui_native_platform_sync_buttons(KuiAppRec *app) { (void)app; }

void kui_native_platform_buttons_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_date_picker(KuiAppRec *app, const char *key, int mode, int date, int time, int msg) {
    (void)app; (void)key; (void)mode; (void)date; (void)time; (void)msg;
    return false;
}

int kui_native_platform_date_value(KuiAppRec *app, const char *key) { (void)app; (void)key; return -1; }

int kui_native_platform_time_value(KuiAppRec *app, const char *key) { (void)app; (void)key; return -1; }

void kui_native_platform_sync_date_pickers(KuiAppRec *app) { (void)app; }

void kui_native_platform_date_pickers_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, int msg) {
    (void)app; (void)key; (void)on; (void)msg;
    return false;
}

void kui_native_platform_sync_switches(KuiAppRec *app) { (void)app; }
void kui_native_platform_commit(KuiAppRec *app) { (void)app; }

void kui_native_platform_switches_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_haptic(KuiAppRec *app, int style) {
    (void)app; (void)style;
    return false;
}
