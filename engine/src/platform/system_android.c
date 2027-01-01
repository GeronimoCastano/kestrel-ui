/* Sharing, photos, location and notifications on Android, through KestrelSystem.java and KestrelNotices.java. */
#include "../internal.h"
#include "../net/java.h"

#include <jni.h>

/* An Android program has one window. */
static KuiApp g_asking;

static jclass system_class(JNIEnv *env) {
    return env != NULL ? (*env)->FindClass(env, "org/libsdl/app/KestrelSystem") : NULL;
}

/* A Java exception that stays pending would end the program at the next call. */
static bool clean(JNIEnv *env) {
    if (!(*env)->ExceptionCheck(env)) return true;
    (*env)->ExceptionClear(env);
    return false;
}

/* Java answers with why it could not, or an empty text. Ends the frame of the call. */
static bool done(KuiAppRec *app, JNIEnv *env, jstring why) {
    bool shown = clean(env) && why != NULL && (*env)->GetStringLength(env, why) == 0;
    if (!shown && why != NULL) {
        const char *problem = (*env)->GetStringUTFChars(env, why, NULL);
        if (problem != NULL) {
            kui_system_error(app, problem);
            (*env)->ReleaseStringUTFChars(env, why, problem);
        }
    }
    (*env)->PopLocalFrame(env, NULL);
    return shown;
}

/* Asks for the keyboard of the field that SDL has just started. SDL does so itself, but not while it still takes
 * the keyboard of the field before for shown, although it has told Android to hide that one. */
void kui_android_keyboard(SDL_Window *window, int type) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (env == NULL || (*env)->PushLocalFrame(env, 8) != 0) return;
    SDL_Rect area = {0};
    SDL_GetTextInputArea(window, &area, NULL);
    jclass activity = (*env)->FindClass(env, "org/libsdl/app/SDLActivity");
    jmethodID show = activity != NULL ? (*env)->GetStaticMethodID(env, activity, "showTextInput", "(IIIII)Z") : NULL;
    if (show != NULL) (*env)->CallStaticBooleanMethod(env, activity, show, type, area.x, area.y, area.w, area.h);
    clean(env);
    (*env)->PopLocalFrame(env, NULL);
}

void kui_android_leave(void) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (env == NULL || (*env)->PushLocalFrame(env, 8) != 0) return;
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass type = activity != NULL ? (*env)->GetObjectClass(env, activity) : NULL;
    jmethodID leave = type != NULL ? (*env)->GetMethodID(env, type, "moveTaskToBack", "(Z)Z") : NULL;
    if (leave != NULL) (*env)->CallBooleanMethod(env, activity, leave, JNI_TRUE);
    clean(env);
    (*env)->PopLocalFrame(env, NULL);
}

bool kui_system_share(KuiAppRec *app, const char *text, const char *files) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 16) != 0) return false;
    jmethodID share = (*env)->GetStaticMethodID(env, type, "share", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
    jstring why = share != NULL ? (*env)->CallStaticObjectMethod(env, type, share, java_text(env, text), java_text(env, files)) : NULL;
    return done(app, env, why);
}

bool kui_system_print(KuiAppRec *app, const KuiPrintJob *job) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || job->size > 0x7fffffff || (*env)->PushLocalFrame(env, 16) != 0) return false;
    jmethodID print = (*env)->GetStaticMethodID(env, type, "print", "(Ljava/lang/String;IDD[B)Ljava/lang/String;");
    jbyteArray bytes = print != NULL ? (*env)->NewByteArray(env, (jsize)job->size) : NULL;
    if (bytes != NULL) (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)job->size, job->pdf);
    jstring why = bytes != NULL ? (*env)->CallStaticObjectMethod(env, type, print, java_text(env, job->title), job->pages, job->width, job->height, bytes) : NULL;
    return done(app, env, why);
}

static bool picture(KuiAppRec *app, const char *name, const char *path) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 16) != 0) return false;
    jmethodID method = (*env)->GetStaticMethodID(env, type, name, "(Ljava/lang/String;)Ljava/lang/String;");
    jstring why = method != NULL ? (*env)->CallStaticObjectMethod(env, type, method, java_text(env, path)) : NULL;
    return done(app, env, why);
}

bool kui_system_copy_image(KuiAppRec *app, const char *path) { return picture(app, "copyImage", path); }
bool kui_system_paste_image(KuiAppRec *app, const char *path) { return picture(app, "pasteImage", path); }

bool kui_system_notify(KuiAppRec *app, const KuiNotice *notice) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = env != NULL ? (*env)->FindClass(env, "org/libsdl/app/KestrelNotices") : NULL;
    if (type == NULL || (*env)->PushLocalFrame(env, 32) != 0) return false;
    jmethodID send = (*env)->GetStaticMethodID(env, type, "send",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;JI)Ljava/lang/String;");
    jstring why = send == NULL ? NULL : (*env)->CallStaticObjectMethod(env, type, send, java_text(env, notice->key),
        java_text(env, notice->title), java_text(env, notice->body), java_text(env, notice->link), (jlong)notice->at,
        (jint)notice->days);
    return done(app, env, why);
}

bool kui_system_notify_allowed(KuiAppRec *app, int id, bool ask) {
    (void)app;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = env != NULL ? (*env)->FindClass(env, "org/libsdl/app/KestrelNotices") : NULL;
    if (type == NULL || (*env)->PushLocalFrame(env, 8) != 0) return false;
    jmethodID allowed = (*env)->GetStaticMethodID(env, type, "allowed", "(IZ)V");
    if (allowed != NULL) (*env)->CallStaticVoidMethod(env, type, allowed, (jint)id, (jboolean)ask);
    bool asked = clean(env) && allowed != NULL;
    (*env)->PopLocalFrame(env, NULL);
    return asked;
}

void kui_platform_status_bar(KuiAppRec *app, bool shown) {
    (void)app;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 4) != 0) return;
    jmethodID bar = (*env)->GetStaticMethodID(env, type, "statusBar", "(Z)V");
    if (bar != NULL) (*env)->CallStaticVoidMethod(env, type, bar, (jboolean)shown);
    clean(env);
    (*env)->PopLocalFrame(env, NULL);
}

/* The rules of Android's own backup are part of the package. */
bool kui_system_skip_backup(const char *path) {
    (void)path;
    return true;
}

bool kui_system_notify_cancel(KuiAppRec *app, const char *key) {
    (void)app;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = env != NULL ? (*env)->FindClass(env, "org/libsdl/app/KestrelNotices") : NULL;
    if (type == NULL || (*env)->PushLocalFrame(env, 16) != 0) return false;
    jmethodID cancel = (*env)->GetStaticMethodID(env, type, "cancel", "(Ljava/lang/String;)V");
    if (cancel != NULL) (*env)->CallStaticVoidMethod(env, type, cancel, java_text(env, key));
    bool gone = clean(env) && cancel != NULL;
    (*env)->PopLocalFrame(env, NULL);
    return gone;
}

bool kui_system_region(char *text, size_t size) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 8) != 0) return false;
    jmethodID region = (*env)->GetStaticMethodID(env, type, "region", "()Ljava/lang/String;");
    jstring found = region != NULL ? (*env)->CallStaticObjectMethod(env, type, region) : NULL;
    const char *words = clean(env) && found != NULL ? (*env)->GetStringUTFChars(env, found, NULL) : NULL;
    if (words != NULL) {
        SDL_strlcpy(text, words, size);
        (*env)->ReleaseStringUTFChars(env, found, words);
    }
    (*env)->PopLocalFrame(env, NULL);
    return words != NULL;
}

bool kui_system_photos(KuiAppRec *app, int id, int limit) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL) return false;
    g_asking = app->handle;
    jmethodID ask = (*env)->GetStaticMethodID(env, type, "photos", "(II)Z");
    bool asked = ask != NULL && (*env)->CallStaticBooleanMethod(env, type, ask, id, limit);
    return clean(env) && asked;
}

bool kui_system_files(KuiAppRec *app, int id, const char *extensions, int limit) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 16) != 0) return false;
    g_asking = app->handle;
    jmethodID ask = (*env)->GetStaticMethodID(env, type, "files", "(ILjava/lang/String;I)Z");
    bool asked = ask != NULL && (*env)->CallStaticBooleanMethod(env, type, ask, id, java_text(env, extensions), limit);
    asked = clean(env) && asked;
    (*env)->PopLocalFrame(env, NULL);
    return asked;
}

bool kui_system_save(KuiAppRec *app, int id, const char *path) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 16) != 0) return false;
    g_asking = app->handle;
    jmethodID ask = (*env)->GetStaticMethodID(env, type, "save", "(ILjava/lang/String;)Z");
    bool asked = ask != NULL && (*env)->CallStaticBooleanMethod(env, type, ask, id, java_text(env, path));
    asked = clean(env) && asked;
    (*env)->PopLocalFrame(env, NULL);
    return asked;
}

bool kui_system_locate(KuiAppRec *app, int id) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL) return false;
    g_asking = app->handle;
    jmethodID ask = (*env)->GetStaticMethodID(env, type, "locate", "(I)Z");
    bool asked = ask != NULL && (*env)->CallStaticBooleanMethod(env, type, ask, id);
    return clean(env) && asked;
}

bool kui_system_unlock(KuiAppRec *app, int id, const char *reason) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = system_class(env);
    if (type == NULL || (*env)->PushLocalFrame(env, 16) != 0) return false;
    g_asking = app->handle;
    jmethodID ask = (*env)->GetStaticMethodID(env, type, "unlock", "(ILjava/lang/String;)Ljava/lang/String;");
    jstring why = ask != NULL ? (*env)->CallStaticObjectMethod(env, type, ask, id, java_text(env, reason)) : NULL;
    return done(app, env, why);
}

/* The exact bytes of a path or link matter, and Java's own encoding differs above U+FFFF. */
static char *own_text(JNIEnv *env, jstring text) {
    jclass string = (*env)->FindClass(env, "java/lang/String");
    jmethodID bytes = (*env)->GetMethodID(env, string, "getBytes", "(Ljava/lang/String;)[B");
    jbyteArray raw = (*env)->CallObjectMethod(env, text, bytes, (*env)->NewStringUTF(env, "UTF-8"));
    if (!clean(env) || raw == NULL) return NULL;
    jsize length = (*env)->GetArrayLength(env, raw);
    char *copy = SDL_calloc(1, (size_t)length + 1);
    if (copy != NULL) (*env)->GetByteArrayRegion(env, raw, 0, length, (jbyte *)copy);
    return copy;
}

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelSystem_nativeAnswer(JNIEnv *env, jclass type, jint id, jint state,
                                                                       jstring text) {
    (void)type;
    char *copy = own_text(env, text);
    if (copy != NULL) kui_answer_push(g_asking, id, state, copy);
    SDL_free(copy);
}

/* A link can arrive before the app has a window. It waits in line until the app listens. */
JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelSystem_nativeOpened(JNIEnv *env, jclass type, jstring what) {
    (void)type;
    char *copy = own_text(env, what);
    if (copy != NULL) kui_open_push(0, copy);
    SDL_free(copy);
}
