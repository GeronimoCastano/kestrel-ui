/* What the system shows as playing. The player says what it does on every step, and this tells the system only
 * when something changed that it cannot work out: a system counts the seconds by itself. */
#include "now.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The next sound of a list opens right after the last one closes. A gap would take the app off the lock
 * screen, and a phone would stop it. */
#define GAP_MS 3000.0
#define MOST_COMMANDS 16

static struct {
    int player; /* 0 when nothing shows */
    char *title, *artist, *album, *cover;
    bool skips, timed, words; /* the words changed */
    bool moved;        /* the app or the person took it to another place */
    bool shown;        /* a step has seen it */
    bool told;         /* the system knows about it, which a test keeps from happening */
    bool playing;
    double position, duration, rate, told_ms;
    double leap;
    double hide_ms; /* when to take it away, or 0 */
} g_now;

static struct { int command; double seconds; } g_commands[MOST_COMMANDS];
static int g_command_count;
static SDL_SpinLock g_command_lock;

static double clock_ms(void) { return (double)SDL_GetTicksNS() / 1e6; }

void kui_now_command(int command, double seconds) {
    SDL_LockSpinlock(&g_command_lock);
    if (g_command_count < MOST_COMMANDS) {
        g_commands[g_command_count].command = command;
        g_commands[g_command_count++].seconds = seconds;
    }
    SDL_UnlockSpinlock(&g_command_lock);
    kui_player_woke();
}

bool kui_now_take(int *command, double *seconds) {
    SDL_LockSpinlock(&g_command_lock);
    bool some = g_command_count > 0;
    if (some) {
        *command = g_commands[0].command;
        *seconds = g_commands[0].seconds;
        memmove(g_commands, g_commands + 1, (size_t)--g_command_count * sizeof(g_commands[0]));
    }
    SDL_UnlockSpinlock(&g_command_lock);
    return some;
}

static bool set(char **at, const char *text) {
    if (text == NULL) text = "";
    if (*at != NULL && strcmp(*at, text) == 0) return false;
    free(*at);
    *at = strdup(text);
    return true;
}

static void hide(void) {
    if (g_now.told) kui_now_system_hide();
    g_now.shown = g_now.told = false;
    g_now.player = 0;
    g_now.hide_ms = 0.0;
}

int kui_now_player(void) { return g_now.player; }
double kui_now_leap(void) { return g_now.leap; }

/* Another program reads the cover, and it runs in another folder. */
static char *whole_path(const char *file) {
#if defined(_WIN32)
    return _fullpath(NULL, file, 0);
#else
    return realpath(file, NULL);
#endif
}

void kui_player_show(int id, const char *title, const char *artist, const char *album, const char *cover, bool skips,
                     double leap) {
    if (kui_player_state(id) == KUI_PLAYER_FAILED) return;
    if (title == NULL || title[0] == '\0') {
        if (id == g_now.player) hide();
        return;
    }
    const char *asset = cover != NULL && cover[0] != '\0' ? kui_image_file(cover) : NULL;
    char *file = asset != NULL ? whole_path(asset) : NULL;
    bool words = set(&g_now.title, title);
    words = set(&g_now.artist, artist) || words;
    words = set(&g_now.album, album) || words;
    words = set(&g_now.cover, file) || words;
    free(file);
    bool timed = isfinite(leap) && leap >= 1.0;
    if (!timed) leap = 15.0;
    g_now.words = g_now.words || words || g_now.skips != skips || g_now.leap != leap || g_now.timed != timed || g_now.player != id;
    g_now.skips = skips;
    g_now.timed = timed;
    g_now.leap = leap;
    g_now.player = id;
    g_now.hide_ms = 0.0;
    kui_player_woke();
}

void kui_now_closed(int id, bool at_once) {
    if (id != g_now.player) return;
    if (at_once) hide();
    else g_now.hide_ms = clock_ms() + GAP_MS;
}

void kui_now_moved(int id) { if (id == g_now.player) g_now.moved = true; }

/* How long until the lock screen lets go, or -1. */
double kui_now_wait_ms(void) { return g_now.hide_ms > 0.0 ? fmax(g_now.hide_ms - clock_ms(), 0.0) : -1.0; }

void kui_now_step(KuiAppRec *app, int id, const KuiPlayerNow *now, bool wanted, double rate, double now_ms) {
    if (g_now.hide_ms > 0.0 && clock_ms() >= g_now.hide_ms) hide();
    if (id == 0 || id != g_now.player || g_now.hide_ms > 0.0 || now->state == KUI_PLAYER_LOADING) return;
    if (now->state == KUI_PLAYER_FAILED) { hide(); return; }
    bool playing = wanted && now->state != KUI_PLAYER_ENDED && now->state != KUI_PLAYER_PAUSED;
    double moves = now->state == KUI_PLAYER_PLAYING ? rate : 0.0;
    double expected = g_now.position + (now_ms - g_now.told_ms) / 1000.0 * g_now.rate;
    if (g_now.shown && !g_now.words && !g_now.moved && playing == g_now.playing && moves == g_now.rate &&
        now->duration == g_now.duration && fabs(expected - now->position) < 1.5) return;
    KuiNowShown shown = {g_now.title, g_now.artist, g_now.album, g_now.cover, g_now.skips, g_now.timed, g_now.leap, playing,
                         now->position, now->duration, moves};
    if (!app->headless || app->live != NULL || getenv("KUI_PLAYER_LIVE") != NULL) {
        kui_now_system_show(app, &shown, g_now.words || !g_now.shown);
        g_now.told = true;
    }
    g_now.shown = true;
    g_now.words = g_now.moved = false;
    g_now.playing = playing;
    g_now.rate = moves;
    g_now.position = now->position;
    g_now.duration = now->duration;
    g_now.told_ms = now_ms;
}
