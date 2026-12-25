/* Firebase Cloud Messaging on Android, through KestrelPush.java. The packager adds that class to an app that uses
 * kui.push. */
#include "push.h"
#include "../net/java.h"

#include <stdlib.h>

static char *text_of(JNIEnv *env, jbyteArray bytes) {
    jsize length = (*env)->GetArrayLength(env, bytes);
    char *text = calloc(1, (size_t)length + 1);
    if (text != NULL) (*env)->GetByteArrayRegion(env, bytes, 0, length, (jbyte *)text);
    return text;
}

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelPush_nativeTell(JNIEnv *env, jclass type, jint state, jbyteArray token, jbyteArray why) {
    (void)type;
    char *address = text_of(env, token), *reason = text_of(env, why);
    if (address != NULL && reason != NULL) kui_push_tell(state, address[0] != '\0' ? "google" : "", address, reason);
    free(address);
    free(reason);
}

static bool call(const char *name) {
    static jclass g_push;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if ((*env)->PushLocalFrame(env, 8) != 0) return false;
    if (g_push == NULL) {
        jclass found = java_class(env, "org.libsdl.app.KestrelPush");
        if (found != NULL) g_push = (*env)->NewGlobalRef(env, found);
    }
    jmethodID method = g_push != NULL ? (*env)->GetStaticMethodID(env, g_push, name, "()V") : NULL;
    if (method != NULL) (*env)->CallStaticVoidMethod(env, g_push, method);
    bool worked = !java_failed(env) && method != NULL;
    (*env)->PopLocalFrame(env, NULL);
    return worked;
}

bool kui_push_system_open(bool ask) { return call(ask ? "ask" : "open"); }
void kui_push_system_close(void) { call("close"); }
