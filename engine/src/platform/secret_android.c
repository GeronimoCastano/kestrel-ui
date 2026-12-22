/* Secure storage on Android. KestrelSecrets.java (platform/android/app) seals each value with AES-GCM under a
 * key that stays in the Android Keystore, and keeps the sealed bytes in the app's private preferences. The
 * preference key holds the encoded app and name, so two names never share one. */
#include "../internal.h"

#include <jni.h>
#include <SDL3/SDL_system.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The preference key: the encoded app, a slash, and the encoded name. Encoded text is plain ASCII, so JNI
 * takes it without a conversion. The caller frees it. */
static char *preference_key(const char *app, const char *name) {
    char *encoded_app = kui_secret_encode(app);
    char *encoded_name = encoded_app != NULL ? kui_secret_encode(name) : NULL;
    char *key = NULL;
    if (encoded_name != NULL) {
        size_t size = strlen(encoded_app) + strlen(encoded_name) + 2;
        key = malloc(size);
        if (key != NULL) snprintf(key, size, "%s/%s", encoded_app, encoded_name);
    }
    free(encoded_app);
    free(encoded_name);
    return key;
}

/* Finds a static method of KestrelSecrets. Returns NULL with a pending exception when the class or method is
 * missing, which the caller clears through clear_failure. */
static jmethodID secrets_method(JNIEnv *env, jclass *cls, const char *name, const char *signature) {
    *cls = (*env)->FindClass(env, "org/libsdl/app/KestrelSecrets");
    return *cls != NULL ? (*env)->GetStaticMethodID(env, *cls, name, signature) : NULL;
}

/* An exception from Java means the store is unavailable. It is cleared here and its text is never shown. */
static bool clear_failure(JNIEnv *env) {
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionClear(env);
    return true;
}

int kui_platform_secret_read(const char *app, const char *name, unsigned char **value, size_t *length) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    char *key = env != NULL ? preference_key(app, name) : NULL;
    if (key == NULL) return -1;
    int result = -1;
    if ((*env)->PushLocalFrame(env, 16) == 0) {
        jclass cls = NULL;
        jmethodID read_method = secrets_method(env, &cls, "read", "(Landroid/content/Context;Ljava/lang/String;)[B");
        jstring text = read_method != NULL ? (*env)->NewStringUTF(env, key) : NULL;
        jobject context = read_method != NULL ? (jobject)SDL_GetAndroidActivity() : NULL;
        jbyteArray bytes = text != NULL
            ? (jbyteArray)(*env)->CallStaticObjectMethod(env, cls, read_method, context, text)
            : NULL;
        bool failed = clear_failure(env);
        if (failed || text == NULL) {
            result = -1;
        } else if (bytes == NULL) {
            result = 0;
        } else {
            jsize count = (*env)->GetArrayLength(env, bytes);
            unsigned char *copy = malloc((size_t)count + 1);
            if (copy != NULL) {
                (*env)->GetByteArrayRegion(env, bytes, 0, count, (jbyte *)copy);
                copy[count] = 0;
                *value = copy;
                *length = (size_t)count;
                result = 1;
            }
            /* The plaintext also sits in the Java array, so zero that copy through JNI before it is released. */
            static const jbyte zeros[256];
            for (jsize offset = 0; offset < count; offset += 256) {
                jsize chunk = count - offset < 256 ? count - offset : 256;
                (*env)->SetByteArrayRegion(env, bytes, offset, chunk, zeros);
            }
        }
        (*env)->PopLocalFrame(env, NULL);
    }
    free(key);
    return result;
}

bool kui_platform_secret_write(const char *app, const char *name, const unsigned char *value, size_t length) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    char *key = env != NULL && length <= INT_MAX ? preference_key(app, name) : NULL;
    if (key == NULL) return false;
    bool ok = false;
    if ((*env)->PushLocalFrame(env, 16) == 0) {
        jclass cls = NULL;
        jmethodID write_method = secrets_method(env, &cls, "write",
            "(Landroid/content/Context;Ljava/lang/String;[B)Z");
        jstring text = write_method != NULL ? (*env)->NewStringUTF(env, key) : NULL;
        jbyteArray bytes = text != NULL ? (*env)->NewByteArray(env, (jsize)length) : NULL;
        if (bytes != NULL && length > 0) {
            (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)length, (const jbyte *)value);
        }
        if (bytes != NULL && !clear_failure(env)) {
            jobject context = (jobject)SDL_GetAndroidActivity();
            jboolean stored = (*env)->CallStaticBooleanMethod(env, cls, write_method, context, text, bytes);
            ok = !clear_failure(env) && stored == JNI_TRUE;
        }
        clear_failure(env);
        (*env)->PopLocalFrame(env, NULL);
    }
    free(key);
    return ok;
}

bool kui_platform_secret_remove(const char *app, const char *name) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    char *key = env != NULL ? preference_key(app, name) : NULL;
    if (key == NULL) return false;
    bool ok = false;
    if ((*env)->PushLocalFrame(env, 16) == 0) {
        jclass cls = NULL;
        jmethodID remove_method = secrets_method(env, &cls, "remove",
            "(Landroid/content/Context;Ljava/lang/String;)Z");
        jstring text = remove_method != NULL ? (*env)->NewStringUTF(env, key) : NULL;
        if (text != NULL) {
            jobject context = (jobject)SDL_GetAndroidActivity();
            jboolean removed = (*env)->CallStaticBooleanMethod(env, cls, remove_method, context, text);
            ok = !clear_failure(env) && removed == JNI_TRUE;
        }
        clear_failure(env);
        (*env)->PopLocalFrame(env, NULL);
    }
    free(key);
    return ok;
}
