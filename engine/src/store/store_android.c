/* Google Play on Android, through KestrelStore.java. The packager adds that class to an app that uses kui.store. */
#include "store.h"
#include "../net/java.h"

#include <stdlib.h>

static jclass g_store;

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelStore_nativeTell(JNIEnv *env, jclass type, jbyteArray json) {
    (void)type;
    jsize length = (*env)->GetArrayLength(env, json);
    char *text = calloc(1, (size_t)length + 1);
    if (text == NULL) return;
    (*env)->GetByteArrayRegion(env, json, 0, length, (jbyte *)text);
    kui_store_tell(text);
    free(text);
}

static bool call(const char *name, const char *text) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (g_store == NULL || (*env)->PushLocalFrame(env, 8) != 0) return false;
    jmethodID method = (*env)->GetStaticMethodID(env, g_store, name, text != NULL ? "([B)V" : "()V");
    if (method != NULL && text != NULL) (*env)->CallStaticVoidMethod(env, g_store, method, java_bytes(env, text, strlen(text)));
    else if (method != NULL) (*env)->CallStaticVoidMethod(env, g_store, method);
    bool worked = !java_failed(env) && method != NULL;
    (*env)->PopLocalFrame(env, NULL);
    return worked;
}

bool kui_store_system_open(const char *products) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    if (g_store == NULL) {
        jclass found = java_class(env, "org.libsdl.app.KestrelStore");
        if (found == NULL) return false;
        g_store = (*env)->NewGlobalRef(env, found);
        (*env)->DeleteLocalRef(env, found);
    }
    return call("open", products);
}

void kui_store_system_buy(const char *product) { call("buy", product); }
void kui_store_system_finish(const char *purchase) { call("finish", purchase); }
void kui_store_system_restore(void) { call("restore", NULL); }
