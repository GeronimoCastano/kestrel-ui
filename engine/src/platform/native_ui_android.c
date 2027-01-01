#include "../internal.h"
#include "../net/java.h"
#include <jni.h>
#include <SDL3/SDL_system.h>

static JNIEnv *android_env(void) {
    return (JNIEnv *)SDL_GetAndroidJNIEnv();
}

static jclass native_ui_class(JNIEnv *env) {
    return (*env)->FindClass(env, "org/libsdl/app/KestrelNativeUI");
}

static jstring utf(JNIEnv *env, const char *text) {
    return java_text(env, text != NULL ? text : "");
}

static jobjectArray string_array(JNIEnv *env, const char *items) {
    const char *source = items != NULL ? items : "";
    int count = 1;
    for (const char *cursor = source; *cursor != '\0'; cursor++) {
        if (*cursor == '\n') count++;
    }
    jclass string_class = (*env)->FindClass(env, "java/lang/String");
    jobjectArray array = (*env)->NewObjectArray(env, count, string_class, NULL);
    const char *start = source;
    int index = 0;
    for (const char *cursor = source;; cursor++) {
        if (*cursor == '\n' || *cursor == '\0') {
            char line[512];
            size_t length = (size_t)(cursor - start);
            if (length >= sizeof(line)) length = sizeof(line) - 1;
            memcpy(line, start, length);
            line[length] = '\0';
            (*env)->SetObjectArrayElement(env, array, index++, utf(env, line));
            if (*cursor == '\0') break;
            start = cursor + 1;
        }
    }
    return array;
}

static int call_single_choice(const char *title, const char *items, int initial,
                              const char *method) {
    JNIEnv *env = android_env();
    if (env == NULL) return -1;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return -1;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, method,
        "(Ljava/lang/String;[Ljava/lang/String;I)I");
    if (call == NULL) return -1;
    jobjectArray array = string_array(env, items);
    int result = (*env)->CallStaticIntMethod(env, cls, call, utf(env, title), array, initial);
    return (*env)->ExceptionCheck(env) ? -1 : result;
}

void kui_android_words(void) {
    JNIEnv *env = android_env();
    jclass cls = env != NULL ? native_ui_class(env) : NULL;
    jmethodID call = cls == NULL ? NULL : (*env)->GetStaticMethodID(env, cls, "words",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
    if (call == NULL) return;
    char okay[64], cancel[64], enabled[64];
    kui_say(okay, sizeof(okay), "OK", NULL);
    kui_say(cancel, sizeof(cancel), "Cancel", NULL);
    kui_say(enabled, sizeof(enabled), "Enabled", NULL);
    (*env)->CallStaticVoidMethod(env, cls, call, utf(env, okay), utf(env, cancel), utf(env, enabled));
}

bool kui_native_platform_available(KuiAppRec *app, int control) {
    (void)app;
    return control == KUI_NATIVE_ALERT || control == KUI_NATIVE_PICKER ||
           control == KUI_NATIVE_LIST || control == KUI_NATIVE_TABS ||
           control == KUI_NATIVE_TOGGLE || control == KUI_NATIVE_NOTIFICATION;
}

/* Android has no system color chooser; kui_native_color reports it unavailable. */
int kui_native_platform_color(KuiAppRec *app, unsigned int initial) {
    (void)app; (void)initial;
    return -1;
}

int kui_native_platform_popup(KuiAppRec *app, const char *items, int x, int y) {
    (void)app; (void)x; (void)y;
    return call_single_choice("", items, -1, "singleChoice");
}

int kui_native_platform_alert(KuiAppRec *app, const char *title, const char *message,
                              const char *buttons) {
    (void)app;
    JNIEnv *env = android_env();
    if (env == NULL) return -1;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return -1;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, "alert",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I");
    if (call == NULL) return -1;
    int result = (*env)->CallStaticIntMethod(env, cls, call, utf(env, title),
                                             utf(env, message), utf(env, buttons));
    return (*env)->ExceptionCheck(env) ? -1 : result;
}

int kui_native_platform_picker(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return call_single_choice(title, items, initial, "singleChoice");
}

int kui_native_platform_list(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return call_single_choice(title, items, initial, "singleChoice");
}

int kui_native_platform_tabs(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return call_single_choice(title, items, initial, "singleChoice");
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

int kui_native_platform_toggle(KuiAppRec *app, const char *title, const char *message, int initial) {
    (void)app;
    JNIEnv *env = android_env();
    if (env == NULL) return -1;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return -1;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, "toggle",
        "(Ljava/lang/String;Ljava/lang/String;Z)I");
    if (call == NULL) return -1;
    int result = (*env)->CallStaticIntMethod(env, cls, call, utf(env, title), utf(env, message),
                                             initial != 0 ? JNI_TRUE : JNI_FALSE);
    return (*env)->ExceptionCheck(env) ? -1 : result;
}

bool kui_native_platform_tabbar_show(KuiAppRec *app, const char *items, int selected) {
    (void)app;
    JNIEnv *env = android_env();
    if (env == NULL) return false;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return false;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, "tabbarShow",
        "([Ljava/lang/String;I)Z");
    if (call == NULL) return false;
    jobjectArray labels = string_array(env, items);
    jboolean result = (*env)->CallStaticBooleanMethod(env, cls, call, labels, selected);
    return !(*env)->ExceptionCheck(env) && result == JNI_TRUE;
}

void kui_native_platform_tabbar_hide(KuiAppRec *app) {
    (void)app;
    JNIEnv *env = android_env();
    if (env == NULL) return;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, "tabbarHide", "()V");
    if (call != NULL) (*env)->CallStaticVoidMethod(env, cls, call);
}

int kui_native_platform_tabbar_height(KuiAppRec *app) {
    (void)app;
    JNIEnv *env = android_env();
    if (env == NULL) return 0;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return 0;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, "tabbarHeight", "()I");
    return call != NULL ? (*env)->CallStaticIntMethod(env, cls, call) : 0;
}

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

bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, uint32_t tint, int msg) {
    (void)app; (void)key; (void)on; (void)tint; (void)msg;
    return false;
}

void kui_native_platform_sync_switches(KuiAppRec *app) { (void)app; }
void kui_native_platform_commit(KuiAppRec *app) { (void)app; }

void kui_native_platform_switches_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_haptic(KuiAppRec *app, int style) {
    (void)app;
    JNIEnv *env = android_env();
    if (env == NULL) return false;
    jclass cls = native_ui_class(env);
    if (cls == NULL) return false;
    jmethodID call = (*env)->GetStaticMethodID(env, cls, "haptic", "(I)Z");
    if (call == NULL) return false;
    jboolean result = (*env)->CallStaticBooleanMethod(env, cls, call, style);
    return !(*env)->ExceptionCheck(env) && result == JNI_TRUE;
}
