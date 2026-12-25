/* Plays a real film with the player of this system, without a window: its size, its pictures, a seek, the
 * end and a file that is no film. */
#include "kui/kui.h"
#include "../src/media/player.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#if defined(SDL_PLATFORM_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#endif

static int failures;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); failures++; } } while (0)

static KuiPlayerNow g_now;

/* Lets the player work until it reaches a state, for at most 20 seconds. */
static bool reach(void *player, int state) {
    for (int i = 0; i < 2000; i++) {
#if defined(SDL_PLATFORM_MACOS)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
#endif
        kui_player_system_now(player, &g_now);
        if (g_now.state == state && !g_now.seeking) return true;
        if (g_now.state == KUI_PLAYER_FAILED) break;
        SDL_Delay(10);
    }
    fprintf(stderr, "state %d%s instead of %d at %.2f: %s\n", g_now.state, g_now.seeking ? " in a seek" : "", state, g_now.position,
            g_now.problem);
    return false;
}

/* Takes the next picture and gives how many different shades of green it has. */
static int look(void *player, int width, int height, int *got_w, int *got_h) {
    KuiPlayerPicture picture;
    bool seen[256] = {false};
    int shades = 0;
    *got_w = *got_h = 0;
    for (int i = 0; i < 500 && !kui_player_system_ready(player); i++) (void)reach(player, g_now.state), SDL_Delay(10);
    if (!kui_player_system_picture(player, width, height, &picture)) return 0;
    *got_w = picture.width;
    *got_h = picture.height;
    for (int y = 0; y < picture.height; y++)
        for (int x = 0; x < picture.width; x++) {
            unsigned char green = picture.pixels[(size_t)y * picture.stride + (size_t)x * 4 + 1];
            if (!seen[green]) { seen[green] = true; shades++; }
        }
    kui_player_system_done(player);
    if (shades <= 8) fprintf(stderr, "a picture of %d by %d with %d shades at %.2f\n", *got_w, *got_h, shades, g_now.position);
    return shades;
}

int main(void) {
    char why[256] = "";
    int width, height;
    SDL_Init(SDL_INIT_EVENTS);
    void *film = kui_player_system_open(KUI_SOURCE_DIR "/docs/site/assets/clips/ui-input-type.mp4", true, why, sizeof(why));
    if (film == NULL) { fprintf(stderr, "FAIL no player: %s\n", why); return 1; }
    kui_player_system_volume(film, 0.0);
    if (!reach(film, KUI_PLAYER_PAUSED)) return 1;
    CHECK(fabs(g_now.duration - 4.0) < 0.1);
    CHECK(look(film, 960, 600, &width, &height) > 8); /* a paused film shows its first picture */
    kui_player_system_now(film, &g_now);
    CHECK(g_now.width == 960 && g_now.height == 600);
    CHECK(width == 960 && height == 600);

    /* A small box gets small pictures, from the next one on. */
    kui_player_system_seek(film, 1.0);
    CHECK(reach(film, KUI_PLAYER_PAUSED));
    CHECK(fabs(g_now.position - 1.0) < 0.1);
    look(film, 200, 125, &width, &height);
    kui_player_system_seek(film, 2.0);
    CHECK(reach(film, KUI_PLAYER_PAUSED));
    CHECK(look(film, 200, 125, &width, &height) > 8);
    CHECK(width == 240 && height == 150);

    kui_player_system_play(film, true);
    CHECK(reach(film, KUI_PLAYER_PLAYING));
    CHECK(reach(film, KUI_PLAYER_ENDED));
    CHECK(fabs(g_now.position - g_now.duration) < 0.1);
    kui_player_system_rate(film, 2.0);
    kui_player_system_seek(film, 0.0);
    kui_player_system_play(film, true);
    CHECK(reach(film, KUI_PLAYER_PLAYING));
    Uint64 start = SDL_GetTicks();
    CHECK(reach(film, KUI_PLAYER_ENDED));
    CHECK(SDL_GetTicks() - start < 3500);
    kui_player_system_close(film);

    void *none = kui_player_system_open(KUI_SOURCE_DIR "/engine/tests/test_player.c", true, why, sizeof(why));
    if (none != NULL) {
        for (int i = 0; i < 1000 && g_now.state != KUI_PLAYER_FAILED; i++) (void)reach(none, KUI_PLAYER_FAILED);
        CHECK(g_now.state == KUI_PLAYER_FAILED && g_now.problem[0] != '\0');
        kui_player_system_close(none);
    }
    if (failures == 0) puts("player tests passed");
    return failures != 0;
}
