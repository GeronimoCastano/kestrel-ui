/* Video and sound on Android, through KestrelPlayer.java. The decoder gives pictures as a plane of brightness
 * and two of colour, which this turns into RGBA in the size that shows. */
#include "../internal.h"
#include "../net/java.h"
#include "player.h"

#include <math.h>
#include <stdlib.h>

typedef struct AndroidPlayer {
    jobject player;
    jmethodID play, seek, sound, rate, position, waits, picture, done, close;
    jfieldID ready, playing, waiting, seeking, ended, width, height, turn, loaded, duration, frame_ms, problem;
    unsigned char *pixels;
    size_t capacity;
} AndroidPlayer;

JNIEXPORT void JNICALL Java_org_libsdl_app_KestrelPlayer_nativeWoke(JNIEnv *env, jclass type) {
    (void)env; (void)type;
    kui_player_woke();
}

static JNIEnv *java(void) { return (JNIEnv *)SDL_GetAndroidJNIEnv(); }

void *kui_player_system_open(const char *address, bool file, char *problem, size_t size) {
    (void)file;
    JNIEnv *env = java();
    AndroidPlayer *p = calloc(1, sizeof(*p));
    if (env == NULL || p == NULL || (*env)->PushLocalFrame(env, 16) != 0) { free(p); return NULL; }
    jclass type = (*env)->FindClass(env, "org/libsdl/app/KestrelPlayer");
    jmethodID open = type != NULL ? (*env)->GetStaticMethodID(env, type, "open", "(Ljava/lang/String;)Lorg/libsdl/app/KestrelPlayer;") : NULL;
    jobject made = open != NULL ? (*env)->CallStaticObjectMethod(env, type, open, java_text(env, address)) : NULL;
    if (!java_failed(env) && made != NULL) {
#define METHOD(field, name, shape) p->field = (*env)->GetMethodID(env, type, name, shape)
#define FIELD(field, name, shape) p->field = (*env)->GetFieldID(env, type, name, shape)
        METHOD(play, "play", "(Z)V"); METHOD(seek, "seek", "(D)V"); METHOD(sound, "sound", "(F)V"); METHOD(rate, "rate", "(F)V");
        METHOD(position, "position", "()D"); METHOD(waits, "waits", "()Z"); METHOD(picture, "picture", "()[Ljava/lang/Object;");
        METHOD(done, "done", "()V"); METHOD(close, "close", "()V");
        FIELD(ready, "ready", "Z"); FIELD(playing, "playing", "Z"); FIELD(waiting, "waiting", "Z"); FIELD(seeking, "seeking", "Z");
        FIELD(ended, "ended", "Z"); FIELD(width, "width", "I"); FIELD(height, "height", "I"); FIELD(turn, "turn", "I");
        FIELD(loaded, "loaded", "I"); FIELD(duration, "duration", "D"); FIELD(frame_ms, "frameMs", "D");
        FIELD(problem, "problem", "Ljava/lang/String;");
#undef METHOD
#undef FIELD
        if (!java_failed(env)) p->player = (*env)->NewGlobalRef(env, made);
    }
    (*env)->PopLocalFrame(env, NULL);
    if (p->player != NULL) return p;
    free(p);
    SDL_strlcpy(problem, "The system cannot play this", size);
    return NULL;
}

void kui_player_system_close(void *player) {
    AndroidPlayer *p = player;
    JNIEnv *env = java();
    (*env)->CallVoidMethod(env, p->player, p->close);
    java_failed(env);
    (*env)->DeleteGlobalRef(env, p->player);
    free(p->pixels);
    free(p);
}

void kui_player_system_play(void *player, bool playing) {
    AndroidPlayer *p = player;
    (*java())->CallVoidMethod(java(), p->player, p->play, (jboolean)playing);
}
void kui_player_system_seek(void *player, double seconds) {
    AndroidPlayer *p = player;
    (*java())->CallVoidMethod(java(), p->player, p->seek, (jdouble)seconds);
}
/* A float travels to a method with a list of values as a double, and Java reads it back as a float. */
void kui_player_system_volume(void *player, double volume) {
    AndroidPlayer *p = player;
    (*java())->CallVoidMethod(java(), p->player, p->sound, volume);
}
void kui_player_system_rate(void *player, double rate) {
    AndroidPlayer *p = player;
    (*java())->CallVoidMethod(java(), p->player, p->rate, rate);
}

void kui_player_system_now(void *player, KuiPlayerNow *now) {
    AndroidPlayer *p = player;
    JNIEnv *env = java();
    jobject at = p->player;
    jstring why = (*env)->GetObjectField(env, at, p->problem);
    bool failed = why != NULL && (*env)->GetStringLength(env, why) > 0;
    if (failed) {
        const char *text = (*env)->GetStringUTFChars(env, why, NULL);
        SDL_strlcpy(now->problem, text != NULL ? text : "", sizeof(now->problem));
        if (text != NULL) (*env)->ReleaseStringUTFChars(env, why, text);
        now->state = KUI_PLAYER_FAILED;
    }
    (*env)->DeleteLocalRef(env, why);
    if (failed) return;
    now->seeking = (*env)->GetBooleanField(env, at, p->seeking);
    if (!(*env)->GetBooleanField(env, at, p->ready)) { now->state = KUI_PLAYER_LOADING; return; }
    now->position = (*env)->CallDoubleMethod(env, at, p->position);
    now->duration = (*env)->GetDoubleField(env, at, p->duration);
    now->buffered = now->duration * (*env)->GetIntField(env, at, p->loaded) / 100.0;
    now->width = (*env)->GetIntField(env, at, p->width);
    now->height = (*env)->GetIntField(env, at, p->height);
    now->frame_ms = (*env)->GetDoubleField(env, at, p->frame_ms);
    now->state = (*env)->GetBooleanField(env, at, p->ended)     ? KUI_PLAYER_ENDED
               : !(*env)->GetBooleanField(env, at, p->playing) ? KUI_PLAYER_PAUSED
               : (*env)->GetBooleanField(env, at, p->waiting)  ? KUI_PLAYER_WAITING
                                                               : KUI_PLAYER_PLAYING;
}

bool kui_player_system_ready(void *player) {
    AndroidPlayer *p = player;
    return (*java())->CallBooleanMethod(java(), p->player, p->waits);
}

static unsigned char byte_of(int value) { return (unsigned char)(value < 0 ? 0 : value > 255 ? 255 : value); }

/* One picture as RGBA, `turn` degrees clockwise and in `width` by `height` pixels. Films from 720 lines on use
 * the colours of BT.709, and smaller ones those of BT.601. */
static void paint(unsigned char *out, int width, int height, int turn, const int shape[10],
                  const unsigned char *y, const unsigned char *u, const unsigned char *v) {
    int from_w = shape[2], from_h = shape[3];
    bool wide = from_w >= 1280 || from_h >= 720;
    int rv = wide ? 459 : 409, gu = wide ? 55 : 100, gv = wide ? 136 : 208, bu = wide ? 541 : 516;
    bool sideways = turn == 90 || turn == 270;
    for (int row = 0; row < height; row++) {
        for (int column = 0; column < width; column++, out += 4) {
            /* The place in the film as it lies, with the picture on the screen turned back. */
            int across = sideways ? row : column, down = sideways ? column : row;
            int across_all = sideways ? height : width, down_all = sideways ? width : height;
            if (turn == 180 || turn == 270) across = across_all - 1 - across;
            if (turn == 90 || turn == 180) down = down_all - 1 - down;
            int sx = shape[0] + (int)((int64_t)across * from_w / across_all);
            int sy = shape[1] + (int)((int64_t)down * from_h / down_all);
            int light = 298 * (y[(size_t)sy * shape[4] + (size_t)sx * shape[5]] - 16) + 128;
            int cb = u[(size_t)(sy / 2) * shape[6] + (size_t)(sx / 2) * shape[7]] - 128;
            int cr = v[(size_t)(sy / 2) * shape[8] + (size_t)(sx / 2) * shape[9]] - 128;
            out[0] = byte_of((light + rv * cr) >> 8);
            out[1] = byte_of((light - gu * cb - gv * cr) >> 8);
            out[2] = byte_of((light + bu * cb) >> 8);
            out[3] = 255;
        }
    }
}

bool kui_player_system_picture(void *player, int width, int height, KuiPlayerPicture *out) {
    AndroidPlayer *p = player;
    JNIEnv *env = java();
    if ((*env)->PushLocalFrame(env, 16) != 0) return false;
    bool painted = false;
    jobjectArray parts = (*env)->CallObjectMethod(env, p->player, p->picture);
    if (!java_failed(env) && parts != NULL) {
        jint shape[10];
        (*env)->GetIntArrayRegion(env, (jintArray)(*env)->GetObjectArrayElement(env, parts, 0), 0, 10, shape);
        const unsigned char *planes[3];
        for (int i = 0; i < 3; i++) planes[i] = (*env)->GetDirectBufferAddress(env, (*env)->GetObjectArrayElement(env, parts, i + 1));
        int turn = (*env)->GetIntField(env, p->player, p->turn);
        bool sideways = turn == 90 || turn == 270;
        int w = sideways ? shape[3] : shape[2], h = sideways ? shape[2] : shape[3], want_w = 0, want_h = 0;
        kui_player_fit(w, h, width, height, &want_w, &want_h);
        if (want_w > 0) { w = want_w; h = want_h; }
        size_t need = (size_t)w * (size_t)h * 4;
        if (need > p->capacity) {
            unsigned char *more = realloc(p->pixels, need);
            if (more != NULL) { p->pixels = more; p->capacity = need; }
        }
        if (planes[0] != NULL && planes[1] != NULL && planes[2] != NULL && need > 0 && need <= p->capacity) {
            paint(p->pixels, w, h, turn, shape, planes[0], planes[1], planes[2]);
            *out = (KuiPlayerPicture){w, h, (size_t)w * 4, false, p->pixels};
            painted = true;
        }
        (*env)->CallVoidMethod(env, p->player, p->done);
    }
    (*env)->PopLocalFrame(env, NULL);
    return painted;
}

void kui_player_system_done(void *player) { (void)player; }
