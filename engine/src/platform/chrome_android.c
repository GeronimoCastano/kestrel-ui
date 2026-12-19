#include "../internal.h"
#include <jni.h>
#include <SDL3/SDL_system.h>
#include <android/log.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>

/* Android discards a native app's stdout and stderr, so engine and Kestrel runtime errors printed
 * there vanished and a failing app just exited. Their lines go to logcat under the tag "kui". */
static int stdio_pipe[2] = {-1, -1};

static void *stdio_forward(void *unused) {
    (void)unused;
    char buffer[1024];
    size_t used = 0;
    for (;;) {
        ssize_t got = read(stdio_pipe[0], buffer + used, sizeof(buffer) - 1 - used);
        if (got <= 0) break;
        used += (size_t)got;
        size_t start = 0;
        for (size_t i = 0; i < used; i++) {
            if (buffer[i] != '\n') continue;
            buffer[i] = '\0';
            __android_log_write(ANDROID_LOG_INFO, "kui", buffer + start);
            start = i + 1;
        }
        if (start == 0 && used == sizeof(buffer) - 1) {
            buffer[used] = '\0';
            __android_log_write(ANDROID_LOG_INFO, "kui", buffer);
            used = 0;
        } else if (start > 0) {
            memmove(buffer, buffer + start, used - start);
            used -= start;
        }
    }
    return NULL;
}

void kui_android_forward_stdio(void) {
    if (stdio_pipe[0] >= 0 || pipe(stdio_pipe) != 0) return;
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);
    dup2(stdio_pipe[1], STDOUT_FILENO);
    dup2(stdio_pipe[1], STDERR_FILENO);
    pthread_t thread;
    if (pthread_create(&thread, NULL, stdio_forward, NULL) == 0) pthread_detach(thread);
}

static JNIEnv *android_env(void) {
    return (JNIEnv *)SDL_GetAndroidJNIEnv();
}

static uint32_t argb(uint32_t rgba) {
    return ((rgba & 0xFF) << 24) | ((rgba >> 8) & 0xFFFFFF);
}

void kui_platform_apply_chrome(KuiAppRec *app) {
    if (app == NULL || app->headless) return;
    JNIEnv *env = android_env();
    if (env == NULL) return;
    jclass cls = (*env)->FindClass(env, "org/libsdl/app/KestrelChrome");
    if (cls == NULL) { (*env)->ExceptionClear(env); return; }
    jmethodID apply = (*env)->GetStaticMethodID(env, cls, "apply", "(IIZ)V");
    if (apply == NULL) { (*env)->ExceptionClear(env); (*env)->DeleteLocalRef(env, cls); return; }
    uint32_t color = app->bar_color != 0 ? app->bar_color : 0x0B0D12FF;
    uint32_t text = app->bar_text_color != 0 ? app->bar_text_color : 0xFFFFFFFF;
    double luma = (0.2126 * ((text >> 24) & 0xFF) + 0.7152 * ((text >> 16) & 0xFF) +
                   0.0722 * ((text >> 8) & 0xFF)) / 255.0;
    /* Dark bar text means light bars, which Android draws with dark icons. */
    (*env)->CallStaticVoidMethod(env, cls, apply, (jint)argb(color), (jint)argb(color), luma <= 0.5);
    (*env)->DeleteLocalRef(env, cls);
}

/* One full-screen activity: there is no window order to change. */
void kui_platform_order_window_back(KuiAppRec *app) {
    (void)app;
}

/* Material's default text selection highlight. */
uint32_t kui_platform_selection_color(KuiAppRec *app) {
    (void)app;
    return 0x3F6BFF66u;
}

bool kui_platform_wheel_take(KuiAppRec *app, double sdl_x, double sdl_y, KuiWheel *out) {
    (void)app; (void)sdl_x; (void)sdl_y; (void)out;
    return false;
}

/* "Remove animations" in the accessibility settings sets the animator scale to zero. */
bool kui_platform_reduced_motion(void) {
    JNIEnv *env = android_env();
    jobject activity = env != NULL ? (jobject)SDL_GetAndroidActivity() : NULL;
    if (activity == NULL) return false;
    bool reduced = false;
    if ((*env)->PushLocalFrame(env, 8) == 0) {
        jclass context = (*env)->GetObjectClass(env, activity);
        jmethodID get_resolver = (*env)->GetMethodID(env, context, "getContentResolver",
                                                     "()Landroid/content/ContentResolver;");
        jobject resolver = get_resolver != NULL ? (*env)->CallObjectMethod(env, activity, get_resolver) : NULL;
        jclass global = (*env)->FindClass(env, "android/provider/Settings$Global");
        jmethodID get_float = global != NULL
            ? (*env)->GetStaticMethodID(env, global, "getFloat",
                                        "(Landroid/content/ContentResolver;Ljava/lang/String;F)F")
            : NULL;
        if (resolver != NULL && get_float != NULL) {
            jstring name = (*env)->NewStringUTF(env, "animator_duration_scale");
            reduced = (*env)->CallStaticFloatMethod(env, global, get_float, resolver, name, (jfloat)1.0f) == 0.0f;
        }
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            reduced = false;
        }
        (*env)->PopLocalFrame(env, NULL);
    }
    (*env)->DeleteLocalRef(env, activity);
    return reduced;
}
