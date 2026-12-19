#include "kui/kui.h"

#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static void write_tone(const char *path) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return;
    }
    int rate = 48000;
    int samples = rate / 5;
    int data_size = samples * 2;
    unsigned char header[44] = {0};
    memcpy(header, "RIFF", 4);
    memcpy(header + 8, "WAVE", 4);
    memcpy(header + 12, "fmt ", 4);
    memcpy(header + 36, "data", 4);
    header[16] = 16;
    header[20] = 1;
    header[22] = 1;
    unsigned int value = rate;
    header[24] = (unsigned char)(value & 0xFF);
    header[25] = (unsigned char)((value >> 8) & 0xFF);
    header[26] = (unsigned char)((value >> 16) & 0xFF);
    header[27] = (unsigned char)((value >> 24) & 0xFF);
    value = rate * 2;
    header[28] = (unsigned char)(value & 0xFF);
    header[29] = (unsigned char)((value >> 8) & 0xFF);
    header[30] = (unsigned char)((value >> 16) & 0xFF);
    header[31] = (unsigned char)((value >> 24) & 0xFF);
    header[32] = 2;
    header[34] = 16;
    unsigned int size = (unsigned int)data_size;
    header[40] = (unsigned char)(size & 0xFF);
    header[41] = (unsigned char)((size >> 8) & 0xFF);
    header[42] = (unsigned char)((size >> 16) & 0xFF);
    header[43] = (unsigned char)((size >> 24) & 0xFF);
    unsigned int riff = (unsigned int)(data_size + 36);
    header[4] = (unsigned char)(riff & 0xFF);
    header[5] = (unsigned char)((riff >> 8) & 0xFF);
    header[6] = (unsigned char)((riff >> 16) & 0xFF);
    header[7] = (unsigned char)((riff >> 24) & 0xFF);
    fwrite(header, 1, sizeof(header), file);
    for (int i = 0; i < samples; i++) {
        short sample = (short)(sin(2.0 * 3.141592653589793 * 440.0 * i / rate) * 12000.0);
        fwrite(&sample, 2, 1, file);
    }
    fclose(file);
}

int main(void) {
    setenv("SDL_AUDIODRIVER", "dummy", 1);
    const char *path = "/tmp/kui-audio-test.wav";
    write_tone(path);
    CHECK(kui_audio_play_wav(path) == 1);
    CHECK(kui_audio_playing());
    CHECK(kui_audio_queued() > 0);
    for (int i = 0; i < 100 && kui_audio_queued() > 0; i++) {
        usleep(10000);
    }
    kui_audio_stop();
    remove(path);
    if (failures == 0) {
        printf("audio tests passed\n");
        return 0;
    }
    return 1;
}
