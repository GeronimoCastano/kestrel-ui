/* Reading text aloud on Android, through KestrelSpeech.java. */
#include "../internal.h"
#include "../net/java.h"

#include <jni.h>

static jclass speech(JNIEnv *env) {
    return env != NULL && (*env)->PushLocalFrame(env, 16) == 0 ? (*env)->FindClass(env, "org/libsdl/app/KestrelSpeech") : NULL;
}

/* A Java exception that stays pending would end the program at the next call. */
static bool done(JNIEnv *env) {
    bool fine = !(*env)->ExceptionCheck(env);
    if (!fine) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return fine;
}

bool kui_system_say(KuiAppRec *app, const char *text, const char *language, double rate) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = speech(env);
    if (type == NULL) return false;
    jmethodID say = (*env)->GetStaticMethodID(env, type, "say", "(Ljava/lang/String;Ljava/lang/String;F)Z");
    bool said = say != NULL && (*env)->CallStaticBooleanMethod(env, type, say, java_text(env, text), java_text(env, language), (jfloat)rate);
    if (!said) kui_system_error(app, "this device has no voice for the language");
    return done(env) && said;
}

void kui_system_hush(KuiAppRec *app) {
    (void)app;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = speech(env);
    if (type == NULL) return;
    jmethodID stop = (*env)->GetStaticMethodID(env, type, "stop", "()V");
    if (stop != NULL) (*env)->CallStaticVoidMethod(env, type, stop);
    done(env);
}

bool kui_system_voice(KuiAppRec *app, const char *language) {
    (void)app;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jclass type = speech(env);
    if (type == NULL) return false;
    jmethodID has = (*env)->GetStaticMethodID(env, type, "hasVoice", "(Ljava/lang/String;)Z");
    bool found = has != NULL && (*env)->CallStaticBooleanMethod(env, type, has, java_text(env, language));
    return done(env) && found;
}
