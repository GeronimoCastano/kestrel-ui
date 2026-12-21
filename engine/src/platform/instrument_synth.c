/* The shared MIDI instrument outside macOS: the Windows synthesizer where there is one, and a
 * small additive synthesizer everywhere else. */
#include "../internal.h"

#include <math.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
static HMIDIOUT g_midi;

static void midi_send(int status, int first, int second) {
    midiOutShortMsg(g_midi, (DWORD)(status | (first << 8) | (second << 16)));
}
#endif

#define SYNTH_RATE 48000
#define SYNTH_VOICES 16
#define SYNTH_PARTIALS 4
#define SYNTH_TAU 6.283185307179586f

/* A struck bar, plate or string: partials at fixed ratios, each with its own decay in seconds. */
typedef struct {
    float ratio[SYNTH_PARTIALS];
    float level[SYNTH_PARTIALS];
    float decay[SYNTH_PARTIALS];
} Timbre;

typedef struct {
    int pitch;
    bool active;
    float attack;  /* ramps to 1 so that a note starts without a click */
    float release; /* multiplier per sample, below 1 once the note is let go */
    float gain;
    float phase[SYNTH_PARTIALS];
    float step[SYNTH_PARTIALS];
    float level[SYNTH_PARTIALS];
    float fall[SYNTH_PARTIALS];
} Voice;

static SDL_AudioStream *g_synth;
static Voice g_voices[SYNTH_VOICES];
static Timbre g_timbre;
static float g_volume = 1.0f;

static Timbre timbre_for(int program) {
    switch (program) {
        case 11: /* vibraphone */
            return (Timbre){{1, 4, 10, 0}, {0.80f, 0.16f, 0.04f, 0}, {1.6f, 0.6f, 0.12f, 1}};
        case 12: /* marimba */
        case 13: /* xylophone */
            return (Timbre){{1, 3.93f, 9.2f, 0}, {0.80f, 0.16f, 0.04f, 0}, {0.30f, 0.09f, 0.03f, 1}};
        case 108: /* kalimba */
            return (Timbre){{1, 2, 5.4f, 0}, {0.78f, 0.10f, 0.12f, 0}, {0.60f, 0.25f, 0.05f, 1}};
        case 114: /* steel drum */
            return (Timbre){{1, 2, 3.01f, 4.1f}, {0.50f, 0.28f, 0.14f, 0.08f}, {0.55f, 0.45f, 0.25f, 0.12f}};
        case 115: /* woodblock */
            return (Timbre){{2, 4.9f, 8.6f, 0}, {0.70f, 0.22f, 0.08f, 0}, {0.030f, 0.014f, 0.007f, 1}};
        default: /* a plucked string stands in for the other programs */
            return (Timbre){{1, 2, 3, 4}, {0.60f, 0.22f, 0.12f, 0.06f}, {0.80f, 0.50f, 0.30f, 0.20f}};
    }
}

/* The caller holds the stream lock. */
static void synth_render(float *out, int frames) {
    memset(out, 0, (size_t)frames * sizeof(*out));
    for (int v = 0; v < SYNTH_VOICES; v++) {
        Voice *voice = &g_voices[v];
        for (int i = 0; i < frames && voice->active; i++) {
            float sum = 0, left = 0;
            for (int p = 0; p < SYNTH_PARTIALS; p++) {
                sum += sinf(voice->phase[p]) * voice->level[p];
                left += voice->level[p];
                voice->phase[p] += voice->step[p];
                if (voice->phase[p] >= SYNTH_TAU) voice->phase[p] -= SYNTH_TAU;
                voice->level[p] *= voice->fall[p];
            }
            out[i] += sum * voice->gain * voice->attack;
            voice->attack = SDL_min(voice->attack + 1.0f / 48.0f, 1.0f);
            voice->gain *= voice->release;
            if (left * voice->gain < 0.0001f) voice->active = false;
        }
    }
    /* Chords stay inside the output range without a hard edge. */
    for (int i = 0; i < frames; i++) out[i] = tanhf(out[i] * g_volume);
}

static void SDLCALL synth_feed(void *data, SDL_AudioStream *stream, int needed, int total) {
    (void)data;
    (void)total;
    float block[256];
    while (needed > 0) {
        int frames = SDL_min(needed / (int)sizeof(float) + 1, 256);
        synth_render(block, frames);
        if (!SDL_PutAudioStreamData(stream, block, frames * (int)sizeof(float))) return;
        needed -= frames * (int)sizeof(float);
    }
}

static void synth_note(int pitch, int velocity) {
    Voice *slot = &g_voices[0];
    for (int v = 0; v < SYNTH_VOICES; v++) {
        Voice *voice = &g_voices[v];
        if (velocity == 0) {
            if (voice->active && voice->pitch == pitch) voice->release = 0.9985f;
        } else if (!voice->active) {
            slot = voice;
            break;
        } else if (voice->gain * voice->level[0] < slot->gain * slot->level[0]) {
            slot = voice;
        }
    }
    if (velocity == 0) return;
    float base = 440.0f * exp2f((float)(pitch - 69) / 12.0f);
    *slot = (Voice){.pitch = pitch, .active = true, .release = 1, .gain = 0.5f * (float)velocity / 127.0f};
    for (int p = 0; p < SYNTH_PARTIALS; p++) {
        float hertz = base * g_timbre.ratio[p];
        bool audible = hertz > 0 && hertz < SYNTH_RATE * 0.45f;
        slot->step[p] = audible ? SYNTH_TAU * hertz / SYNTH_RATE : 0;
        slot->level[p] = audible ? g_timbre.level[p] : 0;
        slot->fall[p] = expf(-1.0f / (g_timbre.decay[p] * SYNTH_RATE));
    }
}

static void synth_silence(void) {
    /* Fade over a few milliseconds: cutting a wave short is heard as a click. */
    for (int v = 0; v < SYNTH_VOICES; v++) g_voices[v].release = 0.98f;
}

static bool synth_open(int program) {
    if (g_synth == NULL) {
        SDL_AudioSpec spec = {.format = SDL_AUDIO_F32, .channels = 1, .freq = SYNTH_RATE};
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
        /* A key press has to be heard at once, so ask for about 5 ms of buffering. */
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");
        g_synth = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, synth_feed, NULL);
        SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES);
        if (g_synth == NULL) {
            fprintf(stderr, "MIDI instrument unavailable: %s\n", SDL_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return false;
        }
        SDL_ResumeAudioStreamDevice(g_synth);
    }
    SDL_LockAudioStream(g_synth);
    g_timbre = timbre_for(program);
    SDL_UnlockAudioStream(g_synth);
    return true;
}

bool kui_midi_open(int program) {
    if (program < 0 || program > 127) return false;
#if defined(_WIN32)
    if (g_midi == NULL && g_synth == NULL &&
        midiOutOpen(&g_midi, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) g_midi = NULL;
    if (g_midi != NULL) {
        midi_send(0xC0, program, 0);
        return true;
    }
#endif
    return synth_open(program);
}

void kui_midi_note(int pitch, int velocity) {
    if (pitch < 0 || pitch > 127 || velocity < 0 || velocity > 127) return;
#if defined(_WIN32)
    if (g_midi != NULL) {
        midi_send(0x90, pitch, velocity);
        return;
    }
#endif
    if (g_synth == NULL) return;
    SDL_LockAudioStream(g_synth);
    synth_note(pitch, velocity);
    SDL_UnlockAudioStream(g_synth);
}

void kui_midi_silence(void) {
#if defined(_WIN32)
    if (g_midi != NULL) {
        midi_send(0xB0, 120, 0);
        midi_send(0xB0, 123, 0);
        return;
    }
#endif
    if (g_synth == NULL) return;
    SDL_LockAudioStream(g_synth);
    synth_silence();
    SDL_UnlockAudioStream(g_synth);
}

void kui_midi_mix(int volume, int reverb) {
    volume = SDL_clamp(volume, 0, 100);
    reverb = SDL_clamp(reverb, 0, 100);
#if defined(_WIN32)
    if (g_midi != NULL) {
        midi_send(0xB0, 7, volume * 127 / 100);
        midi_send(0xB0, 91, reverb * 127 / 100);
        return;
    }
#endif
    if (g_synth != NULL) SDL_LockAudioStream(g_synth);
    g_volume = (float)volume / 100.0f;
    if (g_synth != NULL) SDL_UnlockAudioStream(g_synth);
}

void kui_midi_close(void) {
#if defined(_WIN32)
    if (g_midi != NULL) {
        midiOutReset(g_midi);
        midiOutClose(g_midi);
        g_midi = NULL;
    }
#endif
    if (g_synth != NULL) {
        SDL_DestroyAudioStream(g_synth);
        g_synth = NULL;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    memset(g_voices, 0, sizeof(g_voices));
}
