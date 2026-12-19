#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    if (!SDL_CreateWindowAndRenderer("kestrel-ui smoke", 390, 844, 0, &window, &renderer)) {
        fprintf(stderr, "window failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    printf("kestrel-ui mobile smoke: window %dx%d\n", width, height);
    fflush(stdout);

    SDL_SetRenderDrawColor(renderer, 17, 21, 29, 255);
    SDL_RenderClear(renderer);
    SDL_FRect rect = {40.0f, 80.0f, 220.0f, 96.0f};
    SDL_SetRenderDrawColor(renderer, 47, 107, 255, 255);
    SDL_RenderFillRect(renderer, &rect);
    SDL_RenderPresent(renderer);

    const char *hold = getenv("KUI_SMOKE_MS");
    Uint64 hold_ms = hold != NULL ? (Uint64)strtoull(hold, NULL, 10) : 15000;
    Uint64 start = SDL_GetTicks();
    bool running = true;
    while (running && SDL_GetTicks() - start < hold_ms) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            }
        }
        SDL_Delay(16);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    printf("kestrel-ui mobile smoke: clean exit\n");
    return 0;
}
