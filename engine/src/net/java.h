#ifndef KUI_NET_JAVA_H
#define KUI_NET_JAVA_H
#if defined(__ANDROID__)

#include "net/pin.h"

#include <SDL3/SDL_system.h>
#include <jni.h>
#include <stdbool.h>
#include <string.h>

/* The network classes of platform/android/app live in Java. These helpers call them from the
 * engine's own threads; SDL attaches a thread to Java and detaches it when it ends. */

/* An exception from Java means that the network failed. True when there was one. */
static inline bool java_failed(JNIEnv *env) {
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionClear(env);
    return true;
}

/* FindClass on a thread that the engine started sees only the system's classes, so the activity's
 * class loader finds the app's. NULL when that fails. */
static inline jclass java_class(JNIEnv *env, const char *name) {
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (activity == NULL) return NULL;
    jclass type = (*env)->GetObjectClass(env, activity);
    jmethodID loader_of = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, type), "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = (*env)->CallObjectMethod(env, type, loader_of);
    if (java_failed(env) || loader == NULL) return NULL;
    jmethodID load = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, loader), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jobject found = (*env)->CallObjectMethod(env, loader, load, (*env)->NewStringUTF(env, name));
    return java_failed(env) ? NULL : (jclass)found;
}

/* Text goes as bytes, because JNI's strings hold some characters in a way of their own. */
static inline jbyteArray java_bytes(JNIEnv *env, const char *data, size_t length) {
    jbyteArray bytes = (*env)->NewByteArray(env, (jsize)length);
    if (bytes != NULL) (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)length, (const jbyte *)data);
    return bytes;
}

/* The SHA-256 of the one certificate that will do, or NULL. */
static inline jbyteArray java_pin(JNIEnv *env, const KuiPin *pin) {
    return pin->kind == KUI_PIN_SET ? java_bytes(env, (const char *)pin->sha256, KUI_PIN_BYTES) : NULL;
}

/* The same text as a Java string. NewStringUTF wants Java's own encoding, which differs above U+FFFF. */
static inline jstring java_text(JNIEnv *env, const char *text) {
    jbyteArray bytes = java_bytes(env, text, strlen(text));
    if (bytes == NULL) return NULL;
    jclass type = (*env)->FindClass(env, "java/lang/String");
    jmethodID make = (*env)->GetMethodID(env, type, "<init>", "([BLjava/lang/String;)V");
    jstring encoding = (*env)->NewStringUTF(env, "UTF-8");
    jstring made = (*env)->NewObject(env, type, make, bytes, encoding);
    (*env)->DeleteLocalRef(env, encoding);
    (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, bytes);
    return made;
}

#endif
#endif
