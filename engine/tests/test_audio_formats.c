#include "kui/kui.h"
#include <SDL3/SDL.h>
#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    for (int i = 1; i < argc; i++) {
        if (!kui_audio_play(argv[i])) {
            fprintf(stderr, "failed to play %s\n", argv[i]);
            return 1;
        }
        if (!kui_audio_playing()) {
            fprintf(stderr, "no audio queued for %s\n", argv[i]);
            return 1;
        }
        SDL_Delay(30);
    }
    printf("audio formats passed\n");
    return 0;
}
