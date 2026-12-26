#include "../internal.h"
#include "../net/java.h"
#include <jni.h>
#include <SDL3/SDL_system.h>
#include <android/log.h>

static KuiApp g_accessibility_app;
static unsigned long long g_accessibility_hash;
static jclass g_accessibility_class;
static jmethodID g_accessibility_update;

static JNIEnv *android_env(void) {
    return (JNIEnv *)SDL_GetAndroidJNIEnv();
}

static bool resolve(JNIEnv *env) {
    if (g_accessibility_class != NULL) return true;
    jclass cls = (*env)->FindClass(env, "org/libsdl/app/KestrelAccessibility");
    if (cls == NULL) return false;
    g_accessibility_class = (jclass)(*env)->NewGlobalRef(env, cls);
    g_accessibility_update = (*env)->GetStaticMethodID(env, g_accessibility_class, "update",
        "([Ljava/lang/String;[Ljava/lang/String;[I[F[I[J)V");
    return g_accessibility_update != NULL;
}

static void visual_bounds(KuiAppRec *app, const KuiNodeRec *node, float out[4]) {
    double bounds[4] = {node->x, node->y, node->w, node->h};
    kui_transform_rect(node->transform, bounds);
    int pixel_width = 0, pixel_height = 0;
    if (app->window != NULL) SDL_GetWindowSizeInPixels(app->window, &pixel_width, &pixel_height);
    double sx = app->width > 0 && pixel_width > 0 ? (double)pixel_width / app->width : 1.0;
    double sy = app->height > 0 && pixel_height > 0 ? (double)pixel_height / app->height : 1.0;
    for (int i = 0; i < 2; i++) {
        out[i * 2] = (float)(bounds[i * 2] * sx);
        out[i * 2 + 1] = (float)(bounds[i * 2 + 1] * sy);
    }
}

/* What KestrelAccessibility.java calls a node, with its states in the bits above. */
enum { ROLE_TEXT, ROLE_BUTTON, ROLE_FIELD, ROLE_SLIDER, ROLE_CHECKBOX, ROLE_SWITCH, ROLE_RADIO, ROLE_HEADING, ROLE_IMAGE,
       STATE_DISABLED = 1 << 8, STATE_SELECTED = 1 << 9 };

static jint describe(const KuiAppRec *app, int index) {
    static const struct { const char *name; jint role; } roles[] = {
        {"slider", ROLE_SLIDER}, {"checkbox", ROLE_CHECKBOX}, {"switch", ROLE_SWITCH}, {"radio", ROLE_RADIO},
        {"heading", ROLE_HEADING}, {"image", ROLE_IMAGE}, {"img", ROLE_IMAGE},
    };
    const KuiNodeRec *node = &app->nodes[index];
    jint role = node->kind == KUI_INPUT ? ROLE_FIELD : node->msg != 0 || node->kind == KUI_BUTTON ? ROLE_BUTTON : ROLE_TEXT;
    for (size_t i = 0; node->kind != KUI_INPUT && i < SDL_arraysize(roles); i++)
        if (strcmp(node->role, roles[i].name) == 0) role = roles[i].role;
    if (node->selected) role |= STATE_SELECTED;
    for (int i = index; i >= 0; i = app->nodes[i].parent)
        if (app->nodes[i].disabled) return role | STATE_DISABLED;
    return role;
}

static unsigned long long tree_hash(KuiAppRec *app) {
    unsigned long long hash = 1469598103934665603ULL;
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!kui_accessibility_visible(app, i)) continue;
        const char *label = kui_accessibility_name(app, i);
        /* Negative screen coordinates are normal when content scrolls offscreen. */
        float frame[4];
        visual_bounds(app, node, frame);
        const unsigned char *bytes = (const unsigned char *)frame;
        for (size_t j = 0; j < sizeof(frame); j++)
            hash = (hash ^ bytes[j]) * 1099511628211ULL;
        hash ^= (unsigned long long)node->msg ^ ((unsigned long long)describe(app, i) << 40);
        const char *texts[2] = {label, kui_accessibility_value(app, i)};
        for (int part = 0; part < 2; part++) {
            for (const char *cursor = texts[part]; *cursor != '\0'; cursor++)
                hash = (hash ^ (unsigned char)*cursor) * 1099511628211ULL;
        }
    }
    return hash;
}

void kui_accessibility_update(KuiAppRec *app) {
    if (app == NULL) return;
    kui_links_place(app);
    unsigned long long hash = tree_hash(app);
    if (hash == g_accessibility_hash) return;
    JNIEnv *env = android_env();
    if (env == NULL || !resolve(env)) return;
    /* The app's main function never returns to Java, which would release these. */
    if ((*env)->PushLocalFrame(env, 16) != 0) return;
    jclass string_class = (*env)->FindClass(env, "java/lang/String");
    int capacity = 0;
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (kui_accessibility_visible(app, i) &&
            (node->msg != 0 || kui_accessibility_name(app, i)[0] != '\0')) capacity++;
    }
    if (capacity == 0) {
        (*env)->PopLocalFrame(env, NULL);
        return;
    }
    jobjectArray labels = (*env)->NewObjectArray(env, capacity, string_class, NULL);
    jobjectArray values = (*env)->NewObjectArray(env, capacity, string_class, NULL);
    jintArray types = (*env)->NewIntArray(env, capacity);
    jfloatArray bounds = (*env)->NewFloatArray(env, capacity * 4);
    jintArray messages = (*env)->NewIntArray(env, capacity);
    jlongArray nodes = (*env)->NewLongArray(env, capacity);
    jint *type_values = malloc(sizeof(jint) * (size_t)capacity);
    jfloat *bound_values = malloc(sizeof(jfloat) * (size_t)capacity * 4);
    jint *message_values = malloc(sizeof(jint) * (size_t)capacity);
    jlong *node_values = malloc(sizeof(jlong) * (size_t)capacity);
    int index = 0;
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!kui_accessibility_visible(app, i)) continue;
        const char *label = kui_accessibility_name(app, i);
        if (label[0] == '\0' && node->msg == 0) continue;
        jstring name = java_text(env, label);
        jstring value = java_text(env, kui_accessibility_value(app, i));
        (*env)->SetObjectArrayElement(env, labels, index, name);
        (*env)->SetObjectArrayElement(env, values, index, value);
        (*env)->DeleteLocalRef(env, name);
        (*env)->DeleteLocalRef(env, value);
        type_values[index] = describe(app, i);
        node_values[index] = (jlong)kui_node_identity(app, i);
        visual_bounds(app, node, bound_values + index * 4);
        message_values[index] = node->msg;
        index++;
    }
    (*env)->SetIntArrayRegion(env, types, 0, capacity, type_values);
    (*env)->SetFloatArrayRegion(env, bounds, 0, capacity * 4, bound_values);
    (*env)->SetIntArrayRegion(env, messages, 0, capacity, message_values);
    (*env)->SetLongArrayRegion(env, nodes, 0, capacity, node_values);
    (*env)->CallStaticVoidMethod(env, g_accessibility_class, g_accessibility_update,
                                 labels, values, types, bounds, messages, nodes);
    free(type_values);
    free(bound_values);
    free(message_values);
    free(node_values);
    if (!(*env)->ExceptionCheck(env)) {
        g_accessibility_hash = hash;
        g_accessibility_app = app->handle;
    }
    (*env)->PopLocalFrame(env, NULL);
}

void kui_accessibility_say(KuiAppRec *app, const char *text, bool urgent) {
    (void)app; (void)urgent; /* TalkBack has one kind of announcement. */
    JNIEnv *env = android_env();
    if (env == NULL || !resolve(env) || (*env)->PushLocalFrame(env, 4) != 0) return;
    jmethodID say = (*env)->GetStaticMethodID(env, g_accessibility_class, "say", "(Ljava/lang/String;)V");
    if (say != NULL) (*env)->CallStaticVoidMethod(env, g_accessibility_class, say, java_text(env, text));
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

bool kui_accessibility_mark_stale(KuiAppRec *app) {
    (void)app;
    return true;
}

void kui_accessibility_shutdown(KuiAppRec *app) {
    (void)app;
    g_accessibility_hash = 0;
    g_accessibility_app = 0;
}

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelAccessibility_nativeActivate(
    JNIEnv *env, jclass cls, jint message, jlong node) {
    (void)env; (void)cls;
    if (g_accessibility_app != 0) {
        kui_app_post_assistive(g_accessibility_app, message, 0, (uint64_t)node);
        kui_wake(g_accessibility_app);
    }
}

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelAccessibility_nativeStep(
    JNIEnv *env, jclass cls, jint message, jint step, jlong node) {
    (void)env; (void)cls;
    if (g_accessibility_app != 0) {
        kui_app_post_assistive(g_accessibility_app, message, step, (uint64_t)node);
        kui_wake(g_accessibility_app);
    }
}
