#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DR_MP3_IMPLEMENTATION
#include "audio/dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#include "audio/dr_flac.h"
#include "audio/stb_vorbis.c"

static SDL_AudioStream *g_stream;
static SDL_AudioDeviceID g_device;

static bool audio_open(void) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) && !SDL_Init(SDL_INIT_AUDIO)) {
        fprintf(stderr, "audio init: %s\n", SDL_GetError());
        return false;
    }
    return true;
}

static int play_pcm(const void *data, int bytes, int frequency, int channels, SDL_AudioFormat format) {
    if (data == NULL || bytes <= 0) {
        return 0;
    }
    if (!audio_open()) {
        return 0;
    }
    SDL_AudioSpec spec = {0};
    spec.format = format;
    spec.channels = channels;
    spec.freq = frequency;
    g_device = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    g_stream = SDL_OpenAudioDeviceStream(g_device, &spec, NULL, NULL);
    if (g_stream == NULL) {
        fprintf(stderr, "stream: %s\n", SDL_GetError());
        return 0;
    }
    SDL_ResumeAudioStreamDevice(g_stream);
    if (!SDL_PutAudioStreamData(g_stream, data, bytes)) {
        kui_audio_stop();
        return 0;
    }
    return 1;
}

static const char *extension(const char *path) {
    const char *dot = strrchr(path, '.');
    return dot != NULL ? dot + 1 : "";
}

static int play_wav_data(const char *path) {
    SDL_AudioSpec spec;
    Uint8 *data = NULL;
    Uint32 length = 0;
    if (!SDL_LoadWAV(path, &spec, &data, &length)) {
        fprintf(stderr, "wav load: %s\n", SDL_GetError());
        return 0;
    }
    int ok = play_pcm(data, (int)length, spec.freq, spec.channels, spec.format);
    SDL_free(data);
    return ok;
}

static int play_mp3(const char *path) {
    drmp3_config config;
    drmp3_uint64 frames;
    drmp3_int16 *pcm = drmp3_open_file_and_read_pcm_frames_s16(path, &config, &frames, NULL);
    if (pcm == NULL) {
        return 0;
    }
    int ok = play_pcm(pcm, (int)(frames * config.channels * sizeof(drmp3_int16)),
                      (int)config.sampleRate, config.channels, SDL_AUDIO_S16);
    drmp3_free(pcm, NULL);
    return ok;
}

static int play_flac(const char *path) {
    drflac *flac = drflac_open_file(path, NULL);
    if (flac == NULL) {
        return 0;
    }
    drflac_uint64 frames = flac->totalPCMFrameCount;
    drflac_int16 *pcm = malloc((size_t)(frames * flac->channels * sizeof(drflac_int16)));
    int ok = 0;
    if (pcm != NULL) {
        drflac_uint64 read = drflac_read_pcm_frames_s16(flac, frames, pcm);
        ok = play_pcm(pcm, (int)(read * flac->channels * sizeof(drflac_int16)),
                      (int)flac->sampleRate, flac->channels, SDL_AUDIO_S16);
        free(pcm);
    }
    drflac_close(flac);
    return ok;
}

static int play_ogg(const char *path) {
    int channels = 0;
    int sample_rate = 0;
    short *pcm = NULL;
    int frames = stb_vorbis_decode_filename(path, &channels, &sample_rate, &pcm);
    if (frames < 0) {
        fprintf(stderr, "ogg decode failed: %d\n", frames);
        return 0;
    }
    int ok = play_pcm(pcm, frames * channels * (int)sizeof(short), sample_rate, channels, SDL_AUDIO_S16);
    free(pcm);
    return ok;
}

int kui_audio_play(const char *path) {
    if (path == NULL) {
        return 0;
    }
    kui_audio_stop();
    const char *ext = extension(path);
    if (strcmp(ext, "mp3") == 0) {
        return play_mp3(path);
    }
    if (strcmp(ext, "flac") == 0) {
        return play_flac(path);
    }
    if (strcmp(ext, "ogg") == 0 || strcmp(ext, "oga") == 0) {
        return play_ogg(path);
    }
    return play_wav_data(path);
}

int kui_audio_play_wav(const char *path) {
    if (path == NULL) {
        return 0;
    }
    kui_audio_stop();
    return play_wav_data(path);
}

void kui_audio_stop(void) {
    if (g_stream != NULL) {
        SDL_DestroyAudioStream(g_stream);
        g_stream = NULL;
    }
    g_device = 0;
}

int kui_audio_queued(void) {
    return g_stream != NULL ? SDL_GetAudioStreamQueued(g_stream) : 0;
}

bool kui_audio_playing(void) {
    return g_stream != NULL && kui_audio_queued() > 0;
}

static char g_import[4][128];

static unsigned int le32(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static void import_tag(const unsigned char *data, unsigned int size, char *out) {
    unsigned int n = size < 127 ? size : 127;
    while (n > 0 && data[n - 1] == 0) n--;
    memcpy(out, data, n);
    out[n] = '\0';
}

int kui_audio_import(const char *path) {
    if (path == NULL) return 0;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return 0;
    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (length < 12 || length > 4 * 1024 * 1024) { fclose(file); return 0; }
    unsigned char *bytes = malloc((size_t)length);
    if (bytes == NULL || fread(bytes, 1, (size_t)length, file) != (size_t)length) {
        free(bytes); fclose(file); return 0;
    }
    fclose(file);
    if (memcmp(bytes, "RIFF", 4) != 0 || memcmp(bytes + 8, "WAVE", 4) != 0) {
        free(bytes); return 0;
    }
    snprintf(g_import[0], sizeof(g_import[0]), "Imported WAV");
    g_import[1][0] = '\0';
    g_import[2][0] = '\0';
    snprintf(g_import[3], sizeof(g_import[3]), "0:00");
    unsigned int data_size = 0, byte_rate = 0;
    unsigned int offset = 12;
    while (offset + 8 <= (unsigned int)length) {
        const unsigned char *chunk = bytes + offset;
        unsigned int size = le32(chunk + 4);
        if (offset + 8 + (size_t)size > (size_t)length) break;
        if (memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
            byte_rate = le32(chunk + 8 + 8);
        } else if (memcmp(chunk, "data", 4) == 0) {
            data_size = size;
        } else if (memcmp(chunk, "LIST", 4) == 0 && size >= 4 && memcmp(chunk + 8, "INFO", 4) == 0) {
            unsigned int p = 4;
            while (p + 8 <= size) {
                const unsigned char *tag = chunk + 8 + p;
                unsigned int tag_size = le32(tag + 4);
                if (p + 8 + (size_t)tag_size > size) break;
                if (memcmp(tag, "INAM", 4) == 0) import_tag(tag + 8, tag_size, g_import[0]);
                else if (memcmp(tag, "IART", 4) == 0) import_tag(tag + 8, tag_size, g_import[1]);
                else if (memcmp(tag, "IPRD", 4) == 0) import_tag(tag + 8, tag_size, g_import[2]);
                p += 8 + tag_size + (tag_size & 1);
            }
        }
        offset += 8 + size + (size & 1);
    }
    if (byte_rate > 0 && data_size > 0) {
        unsigned int seconds = data_size / byte_rate;
        snprintf(g_import[3], sizeof(g_import[3]), "%u:%02u", seconds / 60, seconds % 60);
    }
    free(bytes);
    return 1;
}

int kui_audio_import_length(int field) {
    return field >= 0 && field < 4 ? (int)strlen(g_import[field]) : 0;
}

int kui_audio_import_byte(int field, int index) {
    if (field < 0 || field >= 4 || index < 0 || index >= (int)strlen(g_import[field])) return 0;
    return (unsigned char)g_import[field][index];
}
