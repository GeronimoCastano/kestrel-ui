/* What each system's player gives the shared code in player.c. All calls come from the main thread. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct KuiPlayerNow {
    int state; /* KUI_PLAYER_ from kui.h */
    bool seeking;
    double position; /* in seconds, like the two below */
    double duration; /* 0 while it is unknown, and for a live stream */
    double buffered;
    int width, height; /* of the picture as it should show, or 0 for sound alone */
    double frame_ms;   /* between two pictures, or 0 while it is unknown */
    char problem[256];
} KuiPlayerNow;

typedef struct KuiPlayerPicture {
    int width, height;
    size_t stride;
    bool bgra; /* the order of the bytes, else RGBA */
    const unsigned char *pixels;
} KuiPlayerPicture;

/* Opens a file by its full path, or an http address. The player loads and stays paused. NULL when the
 * system cannot play at all, with the reason in `problem`. */
void *kui_player_system_open(const char *address, bool file, char *problem, size_t size);
void kui_player_system_close(void *player);
void kui_player_system_play(void *player, bool playing);
void kui_player_system_seek(void *player, double seconds);
void kui_player_system_volume(void *player, double volume);
void kui_player_system_rate(void *player, double rate);
void kui_player_system_now(void *player, KuiPlayerNow *now);
/* Whether a picture waits that kui_player_system_picture has not given yet. */
bool kui_player_system_ready(void *player);
/* The newest picture, no larger than it needs to be for this many pixels on the screen. It stays valid
 * until kui_player_system_done. */
bool kui_player_system_picture(void *player, int width, int height, KuiPlayerPicture *out);
void kui_player_system_done(void *player);

/* A smaller size for the pictures of a film that shows at `width` by `height` pixels, or 0 for its own size.
 * It moves in halves, so a window in motion does not ask for a new size with every pixel. */
void kui_player_fit(int film_w, int film_h, int width, int height, int *want_w, int *want_h);

/* A system player calls this from any thread when something changed. */
void kui_player_woke(void);
