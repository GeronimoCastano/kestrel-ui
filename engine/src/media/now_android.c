/* The lock screen, the media controls and the headset keys of Android, through KestrelMedia.java. */
#include "now.h"
#include "../net/java.h"

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelMedia_nativeCommand(JNIEnv *env, jclass type, jint command, jdouble seconds) {
    (void)env; (void)type;
    kui_now_command(command, seconds);
}

static jclass media(JNIEnv *env) {
    if (env == NULL || (*env)->PushLocalFrame(env, 16) != 0) return NULL;
    jclass type = java_class(env, "org.libsdl.app.KestrelMedia");
    if (type == NULL) (*env)->PopLocalFrame(env, NULL);
    return type;
}

void kui_now_system_show(KuiAppRec *app, const KuiNowShown *now, bool words) {
    (void)app;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = media(env);
    if (type == NULL) return;
    jmethodID show = (*env)->GetStaticMethodID(env, type, "show",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ZZDDDZ)V");
    if (show != NULL)
        (*env)->CallStaticVoidMethod(env, type, show, java_text(env, now->title), java_text(env, now->artist), java_text(env, now->album),
                                     java_text(env, now->cover), (jboolean)now->skips, (jboolean)now->playing, (jdouble)now->position,
                                     (jdouble)now->duration, (jdouble)now->rate, (jboolean)words);
    java_failed(env);
    (*env)->PopLocalFrame(env, NULL);
}

void kui_now_system_hide(void) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = media(env);
    if (type == NULL) return;
    jmethodID hide = (*env)->GetStaticMethodID(env, type, "hide", "()V");
    if (hide != NULL) (*env)->CallStaticVoidMethod(env, type, hide);
    java_failed(env);
    (*env)->PopLocalFrame(env, NULL);
}

bool kui_now_system_stays(void) {
    static int known = -1;
    if (known >= 0) return known != 0;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = media(env);
    if (type == NULL) return false;
    jmethodID stays = (*env)->GetStaticMethodID(env, type, "stays", "()Z");
    known = stays != NULL && (*env)->CallStaticBooleanMethod(env, type, stays);
    if (java_failed(env)) known = 0;
    (*env)->PopLocalFrame(env, NULL);
    return known != 0;
}
