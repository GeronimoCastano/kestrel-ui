/* Records the microphone into a WAV file. One recording runs at a time. The samples go to disk as they
 * arrive, so a long recording needs no memory, and the file is complete only after kui_record_finish. */
#include "internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* A WAV file counts its bytes in 32 bits. Two hours of 48 kHz mono fit well below this. */
#define MOST_BYTES 0x7fff0000u

static struct {
    KuiApp app;
    char path[4096];
    char error[256];
    int state;
    int rate;
    SDL_IOStream *file;
    SDL_AudioStream *stream;
    SDL_AtomicInt bytes;
    SDL_AtomicInt peak;  /* the loudest sample since the last question, 0 to 32767 */
    SDL_AtomicInt broken; /* the disk took less than it was given */
    bool pretend;        /* a headless run: silence for as long as the app's clock says */
    double started_ms;
} g_record;

static void fail(int state, const char *why) {
    g_record.state = state;
    SDL_strlcpy(g_record.error, why, sizeof(g_record.error));
}

static void put32(unsigned char *out, unsigned int value) {
    for (int i = 0; i < 4; i++) out[i] = (unsigned char)(value >> (8 * i));
}

/* The header goes first, and again at the end with the length. */
static bool write_header(SDL_IOStream *file, unsigned int bytes, int rate) {
    unsigned char h[44] = "RIFF____WAVEfmt ";
    put32(h + 4, bytes + 36);
    put32(h + 16, 16);
    h[20] = 1;  /* PCM */
    h[22] = 1;  /* mono */
    put32(h + 24, (unsigned int)rate);
    put32(h + 28, (unsigned int)rate * 2);
    h[32] = 2;  /* bytes a frame */
    h[34] = 16; /* bits a sample */
    memcpy(h + 36, "data", 4);
    put32(h + 40, bytes);
    return SDL_SeekIO(file, 0, SDL_IO_SEEK_SET) == 0 && SDL_WriteIO(file, h, sizeof(h)) == sizeof(h);
}

/* Moves what the stream holds into the file. SDL holds the stream's lock around the callback. */
static void drain(SDL_AudioStream *stream) {
    Sint16 samples[2048];
    int got;
    while ((got = SDL_GetAudioStreamData(stream, samples, (int)sizeof(samples))) > 0) {
        unsigned int before = (unsigned int)SDL_GetAtomicInt(&g_record.bytes);
        if (before + (unsigned int)got > MOST_BYTES || SDL_GetAtomicInt(&g_record.broken)) return;
        int peak = SDL_GetAtomicInt(&g_record.peak);
        for (int i = 0; i < got / 2; i++) {
            int size = samples[i] < 0 ? -(int)samples[i] : samples[i];
            if (size > peak) peak = size > 32767 ? 32767 : size;
        }
        SDL_SetAtomicInt(&g_record.peak, peak);
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
        for (int i = 0; i < got / 2; i++) samples[i] = SDL_Swap16(samples[i]);
#endif
        if (SDL_WriteIO(g_record.file, samples, (size_t)got) != (size_t)got) {
            SDL_SetAtomicInt(&g_record.broken, 1);
            return;
        }
        SDL_AddAtomicInt(&g_record.bytes, got);
    }
}

static void SDLCALL heard(void *data, SDL_AudioStream *stream, int more, int total) {
    (void)data; (void)more; (void)total;
    drain(stream);
}

static void open_device(void) {
    KuiAppRec *app = kui_internal_app(g_record.app);
    g_record.file = SDL_IOFromFile(g_record.path, "wb");
    if (g_record.file == NULL || !write_header(g_record.file, 0, g_record.rate)) {
        if (g_record.file != NULL) SDL_CloseIO(g_record.file);
        g_record.file = NULL;
        fail(KUI_RECORD_FAILED, "The recording could not be saved there");
        return;
    }
    if (g_record.pretend) {
        g_record.started_ms = app != NULL ? app->time_ms : 0.0;
        g_record.state = KUI_RECORD_RUNNING;
        return;
    }
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 1, g_record.rate};
    if (SDL_InitSubSystem(SDL_INIT_AUDIO))
        g_record.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, heard, NULL);
    if (g_record.stream == NULL || !SDL_ResumeAudioStreamDevice(g_record.stream)) {
        char why[sizeof(g_record.error)];
        SDL_snprintf(why, sizeof(why), "The microphone could not start: %s", SDL_GetError());
        kui_record_cancel();
        fail(KUI_RECORD_FAILED, why);
        return;
    }
    g_record.state = KUI_RECORD_RUNNING;
}

/* The answer to the system's question, on the main thread. The app may have cancelled meanwhile. */
void kui_record_answer(bool allowed) {
    if (g_record.state != KUI_RECORD_ASKING) return;
    if (allowed) open_device();
    else fail(KUI_RECORD_REFUSED, "This app may not use the microphone");
    kui_wake(g_record.app);
}

/* An app may end without destroying its window, and must not leave half a file. */
static void drop_at_exit(void) {
    if (g_record.state == KUI_RECORD_ASKING || g_record.state == KUI_RECORD_RUNNING) kui_record_cancel();
}

int kui_record_start(KuiApp handle, const char *path, int rate) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || path == NULL || path[0] == '\0' || rate < 8000 || rate > 192000) return KUI_RECORD_FAILED;
    if (g_record.state == KUI_RECORD_ASKING || g_record.state == KUI_RECORD_RUNNING) return g_record.state;
    memset(&g_record, 0, sizeof(g_record));
    static bool watching_exit;
    if (!watching_exit) watching_exit = atexit(drop_at_exit) == 0;
    g_record.app = handle;
    g_record.rate = rate;
    if (SDL_strlcpy(g_record.path, path, sizeof(g_record.path)) >= sizeof(g_record.path)) {
        fail(KUI_RECORD_FAILED, "The path is too long");
        return g_record.state;
    }
    /* A hidden run never opens the microphone. SDL's dummy driver is not one, so a test may ask for it. */
    const char *driver = getenv("SDL_AUDIO_DRIVER");
    bool dummy = driver != NULL && strcmp(driver, "dummy") == 0;
    g_record.pretend = app->headless && !dummy;
    if (g_record.pretend || dummy) { open_device(); return g_record.state; }
    char why[sizeof(g_record.error)] = "";
    switch (kui_microphone_permission(why, sizeof(why))) {
    case KUI_MICROPHONE_ALLOWED: open_device(); break;
    case KUI_MICROPHONE_REFUSED: fail(KUI_RECORD_REFUSED, "This app may not use the microphone"); break;
    case KUI_MICROPHONE_UNDECLARED: fail(KUI_RECORD_FAILED, why); break;
    default:
        g_record.state = KUI_RECORD_ASKING;
        kui_microphone_ask();
    }
    return g_record.state;
}

int kui_record_state(void) {
    if (g_record.state == KUI_RECORD_RUNNING && SDL_GetAtomicInt(&g_record.broken)) {
        kui_record_cancel();
        fail(KUI_RECORD_FAILED, "The disk is full");
    }
    return g_record.state;
}

int kui_record_error_length(void) { return (int)strlen(g_record.error); }

int kui_record_error_byte(int index) {
    return index >= 0 && index < kui_record_error_length() ? (unsigned char)g_record.error[index] : 0;
}

static unsigned int recorded_bytes(void) {
    if (!g_record.pretend) return (unsigned int)SDL_GetAtomicInt(&g_record.bytes);
    KuiAppRec *app = kui_internal_app(g_record.app);
    double ms = app != NULL ? app->time_ms - g_record.started_ms : 0.0;
    return 2u * (unsigned int)(fmax(ms, 0.0) / 1000.0 * g_record.rate);
}

double kui_record_seconds(void) {
    return g_record.state == KUI_RECORD_RUNNING ? recorded_bytes() / 2.0 / g_record.rate : 0.0;
}

double kui_record_level(void) {
    if (g_record.state != KUI_RECORD_RUNNING) return 0.0;
    return SDL_SetAtomicInt(&g_record.peak, 0) / 32767.0;
}

static void close_device(void) {
    if (g_record.stream == NULL) return;
    /* The resampler holds the last few milliseconds until a flush. */
    SDL_PauseAudioStreamDevice(g_record.stream);
    SDL_LockAudioStream(g_record.stream);
    SDL_FlushAudioStream(g_record.stream);
    drain(g_record.stream);
    SDL_UnlockAudioStream(g_record.stream);
    SDL_DestroyAudioStream(g_record.stream);
    g_record.stream = NULL;
}

bool kui_record_finish(void) {
    if (g_record.state != KUI_RECORD_RUNNING) return false;
    close_device();
    unsigned int bytes = recorded_bytes();
    bool ok = !SDL_GetAtomicInt(&g_record.broken);
    if (g_record.pretend) {
        static const char silence[4096];
        for (unsigned int left = bytes; ok && left > 0;) {
            size_t part = left < sizeof(silence) ? left : sizeof(silence);
            ok = SDL_WriteIO(g_record.file, silence, part) == part;
            left -= (unsigned int)part;
        }
    }
    ok = ok && write_header(g_record.file, bytes, g_record.rate);
    ok = SDL_CloseIO(g_record.file) && ok;
    g_record.file = NULL;
    if (ok) { g_record.state = KUI_RECORD_IDLE; return true; }
    SDL_RemovePath(g_record.path);
    fail(KUI_RECORD_FAILED, "The recording could not be saved there");
    return false;
}

void kui_record_cancel(void) {
    close_device();
    if (g_record.file != NULL) {
        SDL_CloseIO(g_record.file);
        g_record.file = NULL;
        SDL_RemovePath(g_record.path);
    }
    g_record.state = KUI_RECORD_IDLE;
}

void kui_record_abandon(KuiApp handle) {
    if (g_record.app == handle && (g_record.state == KUI_RECORD_ASKING || g_record.state == KUI_RECORD_RUNNING)) kui_record_cancel();
}
