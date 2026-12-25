/* The web view on Android, through KestrelWeb.java: a WebView above the drawing of the app. */
#include "web.h"
#include "../net/java.h"

#include <math.h>
#include <stdlib.h>

typedef struct AndroidPage {
    KuiAppRec *app;
    jobject page;
    jmethodID go, show, move, place, shoot, blur, close;
    jfieldID focused;
    KuiWebPlace last;
    float scale;
    bool placed;
} AndroidPage;

static JNIEnv *java(void) { return (JNIEnv *)SDL_GetAndroidJNIEnv(); }

/* Copies a byte array of Java into a text of fixed size. */
static void copy_bytes(JNIEnv *env, jbyteArray from, char *to, size_t size) {
    jsize length = (*env)->GetArrayLength(env, from);
    bool whole = (size_t)length < size;
    if (!whole) length = (jsize)size - 1;
    (*env)->GetByteArrayRegion(env, from, 0, length, (jbyte *)to);
    /* A cut must not split a character. */
    while (!whole && length > 0 && ((unsigned char)to[length - 1] & 0xC0) == 0x80) length--;
    if (!whole && length > 0) length--;
    to[length] = '\0';
}

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelWeb_nativeTell(JNIEnv *env, jclass type, jint id, jint load, jint state, jboolean drawn,
    jboolean back, jboolean forward, jbyteArray title, jbyteArray address, jbyteArray problem) {
    (void)type;
    KuiWebNow now;
    memset(&now, 0, sizeof(now));
    now.load = load;
    now.state = state;
    now.drawn = drawn;
    now.back = back;
    now.forward = forward;
    copy_bytes(env, title, now.title, sizeof(now.title));
    copy_bytes(env, address, now.address, sizeof(now.address));
    copy_bytes(env, problem, now.problem, sizeof(now.problem));
    kui_web_tell(id, &now);
}

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelWeb_nativeShot(JNIEnv *env, jclass type, jint id, jint width, jint height, jobject pixels) {
    (void)type;
    const unsigned char *from = (*env)->GetDirectBufferAddress(env, pixels);
    if (from != NULL) kui_web_shot(id, width, height, (size_t)width * 4, false, from);
}

JNIEXPORT jint JNICALL Java_org_libsdl_app_KestrelWeb_nativeStays(JNIEnv *env, jclass type, jbyteArray sites, jbyteArray address) {
    (void)type;
    jsize sites_length = (*env)->GetArrayLength(env, sites), length = (*env)->GetArrayLength(env, address);
    char *names = calloc(1, (size_t)sites_length + 1), *to = calloc(1, (size_t)length + 1);
    int answer = 0;
    if (names != NULL && to != NULL) {
        (*env)->GetByteArrayRegion(env, sites, 0, sites_length, (jbyte *)names);
        (*env)->GetByteArrayRegion(env, address, 0, length, (jbyte *)to);
        bool opens = false;
        answer = kui_web_stays(names, to, &opens) ? 1 : opens ? 2 : 0;
    }
    free(names);
    free(to);
    return answer;
}

void *kui_web_system_open(KuiAppRec *app, const KuiWebStart *start, char *problem, size_t size) {
    JNIEnv *env = java();
    AndroidPage *p = calloc(1, sizeof(*p));
    if (env == NULL || p == NULL || (*env)->PushLocalFrame(env, 16) != 0) { free(p); return NULL; }
    p->app = app;
    jclass type = java_class(env, "org.libsdl.app.KestrelWeb");
    jmethodID open = type != NULL ? (*env)->GetStaticMethodID(env, type, "open", "(I[BZZ)Lorg/libsdl/app/KestrelWeb;") : NULL;
    jobject made = open != NULL ? (*env)->CallStaticObjectMethod(env, type, open, (jint)start->id,
        java_bytes(env, start->sites, strlen(start->sites)), (jboolean)start->remembers, (jboolean)start->scripts) : NULL;
    if (!java_failed(env) && made != NULL) {
#define METHOD(field, name, shape) p->field = (*env)->GetMethodID(env, type, name, shape)
        METHOD(go, "go", "([B)V"); METHOD(show, "show", "([B)V"); METHOD(move, "move", "(I)V");
        METHOD(place, "place", "(Z[I[IF)V"); METHOD(shoot, "shoot", "()V"); METHOD(blur, "blur", "()V"); METHOD(close, "close", "()V");
#undef METHOD
        p->focused = (*env)->GetFieldID(env, type, "focused", "Z");
        if (!java_failed(env)) p->page = (*env)->NewGlobalRef(env, made);
    }
    (*env)->PopLocalFrame(env, NULL);
    if (p->page != NULL) return p;
    free(p);
    SDL_strlcpy(problem, "This device has no web view", size);
    return NULL;
}

void kui_web_system_close(void *web) {
    AndroidPage *p = web;
    JNIEnv *env = java();
    (*env)->CallVoidMethod(env, p->page, p->close);
    java_failed(env);
    (*env)->DeleteGlobalRef(env, p->page);
    free(p);
}

static void send(AndroidPage *p, jmethodID method, const char *text) {
    JNIEnv *env = java();
    jbyteArray bytes = java_bytes(env, text, strlen(text));
    if (bytes != NULL) (*env)->CallVoidMethod(env, p->page, method, bytes);
    java_failed(env);
    (*env)->DeleteLocalRef(env, bytes);
}

void kui_web_system_go(void *web, const char *address) { send(web, ((AndroidPage *)web)->go, address); }
void kui_web_system_show(void *web, const char *html) { send(web, ((AndroidPage *)web)->show, html); }

void kui_web_system_move(void *web, int step) {
    AndroidPage *p = web;
    JNIEnv *env = java();
    (*env)->CallVoidMethod(env, p->page, p->move, (jint)step);
    java_failed(env);
}

void kui_web_system_place(void *web, const KuiWebPlace *place) {
    AndroidPage *p = web;
    int wide = 0;
    SDL_GetWindowSizeInPixels(p->app->window, &wide, NULL);
    float scale = p->app->width > 0 ? (float)wide / (float)p->app->width : 1.0f;
    if (p->placed && scale == p->scale && memcmp(place, &p->last, sizeof(*place)) == 0) return;
    p->last = *place;
    p->scale = scale;
    p->placed = true;
    jint box[4], part[4];
    for (int i = 0; i < 2; i++) {
        box[i] = (jint)lroundf(place->box[i] * scale);
        box[i + 2] = (jint)lroundf((place->box[i] + place->box[i + 2]) * scale) - box[i];
        part[i] = (jint)lroundf(place->part[i] * scale);
        part[i + 2] = (jint)lroundf((place->part[i] + place->part[i + 2]) * scale) - part[i];
    }
    /* A page cut by a scroll container keeps square corners there. */
    bool whole = box[2] == part[2] && box[3] == part[3];
    JNIEnv *env = java();
    if ((*env)->PushLocalFrame(env, 4) != 0) return;
    jintArray boxes = (*env)->NewIntArray(env, 4), parts = (*env)->NewIntArray(env, 4);
    if (boxes != NULL && parts != NULL) {
        (*env)->SetIntArrayRegion(env, boxes, 0, 4, box);
        (*env)->SetIntArrayRegion(env, parts, 0, 4, part);
        (*env)->CallVoidMethod(env, p->page, p->place, (jboolean)place->shown, boxes, parts, (jfloat)(whole ? place->radius * scale : 0.0f));
    }
    java_failed(env);
    (*env)->PopLocalFrame(env, NULL);
}

void kui_web_system_shoot(void *web) {
    AndroidPage *p = web;
    JNIEnv *env = java();
    (*env)->CallVoidMethod(env, p->page, p->shoot);
    java_failed(env);
}

bool kui_web_system_focused(void *web) {
    AndroidPage *p = web;
    JNIEnv *env = java();
    return (*env)->GetBooleanField(env, p->page, p->focused);
}

void kui_web_system_blur(void *web) {
    AndroidPage *p = web;
    JNIEnv *env = java();
    (*env)->CallVoidMethod(env, p->page, p->blur);
    java_failed(env);
}
