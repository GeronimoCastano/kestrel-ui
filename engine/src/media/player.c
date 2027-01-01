/* Plays video and sound with the player of the system: AVPlayer on Apple platforms, MediaPlayer on Android,
 * Media Foundation on Windows and GStreamer on Linux. Each picture becomes the texture of the image
 * "video:<id>", so a video takes corners, clips, transforms and layers like any other image. */
#include "now.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if defined(SDL_PLATFORM_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#endif

#define MOST_PLAYERS 16
/* How often a playing app hears about the position. */
#define NEWS_MS 250.0

typedef struct Player {
    int id;
    KuiApp app;
    int msg;
    void *system;
    KuiPlayerNow now;
    double volume, rate;
    bool wanted; /* the app asked for sound and pictures, whether or not they have started */
    bool loops;
    bool told; /* the app heard about the current state */
    double told_ms;
    double fresh_until; /* a paused player shows a new picture for a moment after a seek */
    KuiLiveTexture picture;
    unsigned long long drawn; /* the frame that last showed the picture */
    int want_w, want_h;
    double sounded_ms; /* when it last played */
    bool broken; /* a call or another app took the sound while it played */
    int skip; /* 1 or -1 when the person asked for the next or the previous sound */
    bool pretend; /* a headless run plays a minute of nothing by the app's clock */
    double pretend_ms;
} Player;

static Player g_players[MOST_PLAYERS];
static KuiApp g_woken; /* the app that opened a player last; a program has one loop for all its windows */
static int g_next = 1;

static Player *find(int id) {
    for (int i = 0; id > 0 && i < MOST_PLAYERS; i++) if (g_players[i].id == id) return &g_players[i];
    return NULL;
}

static double clock_ms(void) { return (double)SDL_GetTicksNS() / 1e6; }

static void fail(Player *p, const char *why) {
    p->now.state = KUI_PLAYER_FAILED;
    SDL_strlcpy(p->now.problem, why, sizeof(p->now.problem));
}

void kui_player_woke(void) { kui_wake(g_woken); }

static SDL_AtomicInt g_behind; /* another app is in front of this phone app, and no sound keeps it awake */
static bool g_away; /* another app is in front of this phone app, which stays awake for its sound */

/* A phone's app is silent while another one is in front, and goes on when it comes back. The sound that the
 * system shows plays on. */
static bool SDLCALL app_moved(void *data, SDL_Event *event) {
    (void)data;
    bool away = event->type == SDL_EVENT_DID_ENTER_BACKGROUND;
    if (!away && event->type != SDL_EVENT_DID_ENTER_FOREGROUND) return true;
    bool stays = kui_now_system_stays();
    g_away = away && stays;
    SDL_SetAtomicInt(&g_behind, away && !stays);
    for (int i = 0; i < MOST_PLAYERS; i++) {
        Player *p = &g_players[i];
        if (stays && p->id != 0 && p->id == kui_now_player()) continue;
        if (p->system != NULL && p->wanted && p->now.state != KUI_PLAYER_ENDED && p->now.state != KUI_PLAYER_FAILED)
            kui_player_system_play(p->system, !away);
    }
    return true;
}

void kui_player_watch_app(void) { SDL_AddEventWatch(app_moved, NULL); }

bool kui_player_away(void) { return g_away; }

/* Any thread may ask. A computer's app is never behind in this sense, since its windows stay visible. */
bool kui_app_behind(void) { return SDL_GetAtomicInt(&g_behind) != 0; }

/* How long an app behind another one may sleep: until something happens, or for a second while it plays. */
double kui_player_away_ms(double timeout_ms) {
    const Player *p = find(kui_now_player());
    if (p == NULL || !p->wanted || p->now.state == KUI_PLAYER_ENDED || p->now.state == KUI_PLAYER_FAILED)
        return kui_now_wait_ms();
    return timeout_ms < 0.0 ? timeout_ms : fmax(timeout_ms, 1000.0);
}

void kui_player_fit(int film_w, int film_h, int width, int height, int *want_w, int *want_h) {
    *want_w = *want_h = 0;
    if (film_w <= 0 || film_h <= 0 || width <= 0 || height <= 0) return;
    double scale = fmax((double)width / film_w, (double)height / film_h), step = 1.0;
    while (step / 2.0 >= scale && step > 0.0625) step /= 2.0;
    if (step == 1.0) return;
    *want_w = (int)lround(film_w * step / 2.0) * 2;
    *want_h = (int)lround(film_h * step / 2.0) * 2;
}

/* https, or http to this computer, as for every other connection of the engine. */
static bool secure(const char *address) {
    if (SDL_strncasecmp(address, "https://", 8) == 0) return true;
    if (SDL_strncasecmp(address, "http://", 7) != 0) return false;
    static const char *const here[] = {"localhost", "127.0.0.1", "[::1]"};
    for (size_t i = 0; i < SDL_arraysize(here); i++) {
        size_t length = strlen(here[i]);
        if (SDL_strncasecmp(address + 7, here[i], length) == 0 && strchr(":/", address[7 + length]) != NULL) return true;
    }
    return false;
}

int kui_player_open(KuiApp handle, const char *address, int msg) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || address == NULL) return 0;
    Player *p = NULL;
    for (int i = 0; p == NULL && i < MOST_PLAYERS; i++) if (g_players[i].id == 0) p = &g_players[i];
    if (p == NULL) return 0;
    memset(p, 0, sizeof(*p));
    p->id = g_next++;
    g_woken = handle;
    p->app = handle;
    p->msg = msg;
    p->volume = 1.0;
    p->rate = 1.0;
    bool web = strstr(address, "://") != NULL;
    const char *file = web ? NULL : kui_image_file(address);
    if (web && !secure(address)) {
        fail(p, "The address must use https");
    } else if (!web && (file == NULL || !SDL_GetPathInfo(file, NULL))) {
        fail(p, "The file does not exist");
    } else if (app->headless && app->live == NULL && getenv("KUI_PLAYER_LIVE") == NULL) {
        p->pretend = true;
        p->now = (KuiPlayerNow){.state = KUI_PLAYER_PAUSED, .duration = 60.0, .buffered = 60.0,
                                .width = 1280, .height = 720, .frame_ms = 40.0};
        p->pretend_ms = app->time_ms;
    } else {
        p->system = kui_player_system_open(web ? address : file, !web, p->now.problem, sizeof(p->now.problem));
        if (p->system == NULL) p->now.state = KUI_PLAYER_FAILED;
    }
    kui_wake(handle);
    return p->id;
}

static void close_player(Player *p) {
    if (p->system != NULL) kui_player_system_close(p->system);
    kui_live_texture_free(kui_internal_app(p->app), &p->picture);
    memset(p, 0, sizeof(*p));
}

void kui_player_close(int id) {
    Player *p = find(id);
    if (p == NULL) return;
    close_player(p);
    kui_now_closed(id, false);
}

void kui_player_abandon(KuiApp handle) {
    for (int i = 0; i < MOST_PLAYERS; i++) {
        int id = g_players[i].id;
        if (id == 0 || g_players[i].app != handle) continue;
        close_player(&g_players[i]);
        kui_now_closed(id, true);
    }
}

/* The software renderer and the GPU each lose their textures with the window. */
void kui_player_forget_textures(KuiAppRec *app) {
    for (int i = 0; i < MOST_PLAYERS; i++)
        if (g_players[i].id != 0 && kui_internal_app(g_players[i].app) == app) kui_live_texture_free(app, &g_players[i].picture);
}

static void changed(Player *p) {
    p->told = false;
    kui_wake(p->app);
}

void kui_player_seek(int id, double seconds) {
    Player *p = find(id);
    if (p == NULL || !isfinite(seconds) || p->now.state == KUI_PLAYER_FAILED) return;
    seconds = fmax(seconds, 0.0);
    if (p->now.duration > 0.0) seconds = fmin(seconds, p->now.duration);
    if (p->system != NULL) kui_player_system_seek(p->system, seconds);
    p->now.position = seconds;
    kui_now_moved(id);
    p->fresh_until = clock_ms() + 1000.0;
    if (p->pretend && p->now.state == KUI_PLAYER_ENDED) p->now.state = KUI_PLAYER_PAUSED;
    changed(p);
}

void kui_player_play(int id, bool playing) {
    Player *p = find(id);
    if (p == NULL || p->now.state == KUI_PLAYER_FAILED) return;
    if (playing && p->now.state == KUI_PLAYER_ENDED) kui_player_seek(id, 0.0);
    p->wanted = playing;
    p->broken = false;
    if (p->system != NULL) kui_player_system_play(p->system, playing);
    if (p->pretend) {
        KuiAppRec *app = kui_internal_app(p->app);
        p->pretend_ms = app != NULL ? app->time_ms : 0.0;
        if (playing || p->now.state == KUI_PLAYER_PLAYING) p->now.state = playing ? KUI_PLAYER_PLAYING : KUI_PLAYER_PAUSED;
    }
    changed(p);
}

void kui_player_volume(int id, double volume) {
    Player *p = find(id);
    if (p == NULL || !isfinite(volume)) return;
    p->volume = fmin(fmax(volume, 0.0), 1.0);
    if (p->system != NULL) kui_player_system_volume(p->system, p->volume);
}

void kui_player_rate(int id, double rate) {
    Player *p = find(id);
    if (p == NULL || !isfinite(rate)) return;
    p->rate = fmin(fmax(rate, 0.25), 4.0);
    if (p->system != NULL) kui_player_system_rate(p->system, p->rate);
}

void kui_player_loop(int id, bool loops) {
    Player *p = find(id);
    if (p != NULL) p->loops = loops;
}

int kui_player_skip(int id) {
    Player *p = find(id);
    int skip = p != NULL ? p->skip : 0;
    if (p != NULL) p->skip = 0;
    return skip;
}

int kui_player_state(int id) { Player *p = find(id); return p != NULL ? p->now.state : KUI_PLAYER_FAILED; }
double kui_player_position(int id) { Player *p = find(id); return p != NULL ? p->now.position : 0.0; }
double kui_player_duration(int id) { Player *p = find(id); return p != NULL ? p->now.duration : 0.0; }
double kui_player_buffered(int id) { Player *p = find(id); return p != NULL ? p->now.buffered : 0.0; }
int kui_player_width(int id) { Player *p = find(id); return p != NULL ? p->now.width : 0; }
int kui_player_height(int id) { Player *p = find(id); return p != NULL ? p->now.height : 0; }
int kui_player_problem_length(int id) { Player *p = find(id); return p != NULL ? (int)strlen(p->now.problem) : 0; }
int kui_player_problem_byte(int id, int index) {
    Player *p = find(id);
    return p != NULL && index >= 0 && index < (int)strlen(p->now.problem) ? (unsigned char)p->now.problem[index] : 0;
}

static void pretend(Player *p, KuiAppRec *app) {
    if (p->now.state == KUI_PLAYER_PLAYING) {
        p->now.position += (app->time_ms - p->pretend_ms) / 1000.0 * p->rate;
        if (p->now.position >= p->now.duration) { p->now.position = p->now.duration; p->now.state = KUI_PLAYER_ENDED; }
    }
    p->pretend_ms = app->time_ms;
}

static bool on_screen(const Player *p, const KuiAppRec *app) {
    return p->drawn != 0 && p->drawn + 1 >= app->frame && !kui_window_unseen(app);
}

/* Does what the person pressed on the lock screen or on a keyboard. */
static void obey(Player *p, int command, double seconds) {
    switch (command) {
    case KUI_NOW_PLAY: kui_player_play(p->id, true); break;
    case KUI_NOW_PAUSE: kui_player_play(p->id, false); break;
    case KUI_NOW_TOGGLE: kui_player_play(p->id, !p->wanted || p->now.state == KUI_PLAYER_ENDED); break;
    case KUI_NOW_SEEK: kui_player_seek(p->id, seconds); break;
    case KUI_NOW_MOVE: kui_player_seek(p->id, p->now.position + seconds); break;
    case KUI_NOW_LEAP: kui_player_seek(p->id, p->now.position + seconds * kui_now_leap()); break;
    case KUI_NOW_BREAK:
        /* The player of the system may have stopped a moment before the system says why. */
        p->broken = p->wanted && (p->now.state == KUI_PLAYER_PLAYING || p->now.state == KUI_PLAYER_WAITING ||
                                  (p->sounded_ms > 0.0 && clock_ms() - p->sounded_ms < 1000.0));
        break;
    case KUI_NOW_RESUME:
        if (p->broken) kui_player_play(p->id, true);
        break;
    case KUI_NOW_PREVIOUS:
        /* As in every player: the start of this one first, then the one before it. */
        if (p->now.position > 3.0) { kui_player_seek(p->id, 0.0); break; }
        SDL_FALLTHROUGH;
    case KUI_NOW_NEXT:
        p->skip = command == KUI_NOW_NEXT ? 1 : -1;
        changed(p);
        break;
    default: break;
    }
}

/* Reads what the players do and posts the app's message about a change. The app's loop calls it before it
 * waits. */
void kui_player_step(KuiAppRec *app) {
    Player *shown = find(kui_now_player());
    int command;
    double seconds;
    while ((shown == NULL || shown->app == app->handle) && kui_now_take(&command, &seconds))
        if (shown != NULL && shown->now.state != KUI_PLAYER_FAILED) obey(shown, command, seconds);
    kui_now_step(app, 0, NULL, false, 0.0, 0.0);
    for (int i = 0; i < MOST_PLAYERS; i++) {
        Player *p = &g_players[i];
        if (p->id == 0 || p->app != app->handle) continue;
        KuiPlayerNow before = p->now;
        if (p->pretend) pretend(p, app);
        else if (p->system != NULL && p->now.state != KUI_PLAYER_FAILED) {
#if defined(SDL_PLATFORM_MACOS)
            /* AVPlayer reports on the main run loop, which nothing runs in an app without a window. */
            if (app->headless) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
#endif
            kui_player_system_now(p->system, &p->now);
            /* A slider that follows the position would jump back for a moment during a seek. */
            if (p->now.seeking) p->now.position = before.position;
        }
        if (p->now.state == KUI_PLAYER_ENDED && !p->now.seeking && p->loops && p->wanted) {
            kui_player_play(p->id, true);
            p->now.state = KUI_PLAYER_PLAYING;
        }
        double now = p->pretend ? app->time_ms : clock_ms();
        if (p->now.state == KUI_PLAYER_PLAYING) p->sounded_ms = clock_ms();
        kui_now_step(app, p->id, &p->now, p->wanted, p->rate, now);
        bool news = !p->told || before.state != p->now.state || before.duration != p->now.duration ||
                    before.width != p->now.width || before.height != p->now.height ||
                    (before.position != p->now.position && now - p->told_ms >= NEWS_MS) ||
                    (before.seeking && !p->now.seeking);
        if (!news) continue;
        p->told = true;
        p->told_ms = now;
        kui_app_post(p->app, p->msg, (void *)(intptr_t)p->id);
    }
}

/* Whether a video on the screen has a new picture. */
bool kui_player_due(KuiAppRec *app) {
    for (int i = 0; i < MOST_PLAYERS; i++) {
        const Player *p = &g_players[i];
        if (p->system != NULL && p->app == app->handle && on_screen(p, app) && kui_player_system_ready(p->system)) return true;
    }
    return false;
}

/* How long the loop may sleep before it looks at the players again, or -1. */
double kui_player_wait_ms(KuiAppRec *app) {
    double least = kui_now_wait_ms();
    for (int i = 0; i < MOST_PLAYERS; i++) {
        const Player *p = &g_players[i];
        if (p->system == NULL || p->app != app->handle || p->now.state == KUI_PLAYER_FAILED) continue;
        bool moves = p->now.state == KUI_PLAYER_PLAYING;
        bool shows = p->now.width > 0 && on_screen(p, app) && (moves || p->now.seeking || clock_ms() < p->fresh_until);
        double wait = -1.0;
        /* Half a picture's time, so none shows more than that too late. */
        if (shows) wait = p->now.frame_ms > 0.0 ? fmin(fmax(p->now.frame_ms / 2.0 / p->rate, 4.0), 20.0) : 8.0;
        else if (moves || p->wanted || p->now.seeking || p->now.state == KUI_PLAYER_LOADING) wait = NEWS_MS / 2.0;
        if (wait >= 0.0 && (least < 0.0 || wait < least)) least = wait;
    }
    return least;
}

static void copy_picture(unsigned char *to, const KuiPlayerPicture *from, bool swap) {
    for (int y = 0; y < from->height; y++) {
        const unsigned char *row = from->pixels + (size_t)y * from->stride;
        unsigned char *out = to + (size_t)y * (size_t)from->width * 4;
        if (!swap) { memcpy(out, row, (size_t)from->width * 4); continue; }
        for (int x = 0; x < from->width; x++, row += 4, out += 4) {
            out[0] = row[2]; out[1] = row[1]; out[2] = row[0]; out[3] = 255;
        }
    }
}

/* The size of the image "video:<id>", or false for any other name. */
bool kui_player_image_size(const char *name, int *width, int *height) {
    if (strncmp(name, "video:", 6) != 0) return false;
    const Player *p = find(atoi(name + 6));
    *width = p != NULL ? p->now.width : 0;
    *height = p != NULL ? p->now.height : 0;
    return true;
}

/* The texture that holds the newest picture, which this uploads first when it is new. */
SDL_GPUTexture *kui_player_image(KuiAppRec *app, const char *name, int target_width, int target_height,
                                 int *width, int *height) {
    Player *p = find(atoi(name + 6));
    if (p == NULL) return NULL;
    p->drawn = app->frame;
    p->want_w = target_width;
    p->want_h = target_height;
    if (p->pretend && p->picture.texture == NULL) {
        unsigned char *pixels = kui_live_texture_begin(app, &p->picture, 16, 9, false);
        if (pixels != NULL) {
            for (int i = 0; i < 16 * 9; i++) {
                unsigned char grey = (unsigned char)(40 + 4 * (i % 16));
                memcpy(pixels + i * 4, (unsigned char[]){grey, grey, grey, 255}, 4);
            }
            kui_live_texture_end(app, &p->picture);
        }
    }
    if (p->system != NULL && kui_player_system_ready(p->system)) {
        KuiPlayerPicture shot;
        if (kui_player_system_picture(p->system, target_width, target_height, &shot)) {
            bool swap = shot.bgra && kui_live_texture_soft(app);
            unsigned char *pixels = kui_live_texture_begin(app, &p->picture, shot.width, shot.height, shot.bgra);
            if (pixels != NULL) {
                copy_picture(pixels, &shot, swap);
                kui_live_texture_end(app, &p->picture);
            }
            kui_player_system_done(p->system);
        }
    }
    *width = p->picture.width;
    *height = p->picture.height;
    return p->picture.texture;
}
