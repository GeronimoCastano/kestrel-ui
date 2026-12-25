/* The media keys, the lock screen and the media controls of Linux desktops. They all speak MPRIS over the session's
 * message bus (https://specifications.freedesktop.org/mpris-spec/latest/): the app offers an object that says what
 * plays, and the desktop calls it. A thread of its own answers, so a busy app never makes the desktop wait. */
#include "now.h"
#include "../platform/gio_linux.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char PLACE[] = "/org/mpris/MediaPlayer2", ROOT[] = "org.mpris.MediaPlayer2",
                  PLAYER[] = "org.mpris.MediaPlayer2.Player", PROPERTIES[] = "org.freedesktop.DBus.Properties";

static const char DESCRIPTION[] =
    "<node>"
    "<interface name='org.mpris.MediaPlayer2'>"
    "<method name='Raise'/><method name='Quit'/>"
    "<property name='CanQuit' type='b' access='read'/><property name='CanRaise' type='b' access='read'/>"
    "<property name='HasTrackList' type='b' access='read'/><property name='Identity' type='s' access='read'/>"
    "<property name='DesktopEntry' type='s' access='read'/>"
    "<property name='SupportedUriSchemes' type='as' access='read'/><property name='SupportedMimeTypes' type='as' access='read'/>"
    "</interface>"
    "<interface name='org.mpris.MediaPlayer2.Player'>"
    "<method name='Next'/><method name='Previous'/><method name='Pause'/><method name='PlayPause'/><method name='Stop'/>"
    "<method name='Play'/><method name='Seek'><arg direction='in' name='Offset' type='x'/></method>"
    "<method name='SetPosition'><arg direction='in' name='TrackId' type='o'/><arg direction='in' name='Position' type='x'/></method>"
    "<method name='OpenUri'><arg direction='in' name='Uri' type='s'/></method>"
    "<signal name='Seeked'><arg name='Position' type='x'/></signal>"
    "<property name='PlaybackStatus' type='s' access='read'/><property name='Rate' type='d' access='readwrite'/>"
    "<property name='Metadata' type='a{sv}' access='read'/><property name='Volume' type='d' access='readwrite'/>"
    "<property name='Position' type='x' access='read'/><property name='MinimumRate' type='d' access='read'/>"
    "<property name='MaximumRate' type='d' access='read'/><property name='CanGoNext' type='b' access='read'/>"
    "<property name='CanGoPrevious' type='b' access='read'/><property name='CanPlay' type='b' access='read'/>"
    "<property name='CanPause' type='b' access='read'/><property name='CanSeek' type='b' access='read'/>"
    "<property name='CanControl' type='b' access='read'/>"
    "</interface>"
    "</node>";

static struct {
    bool tried, works;
    SDL_Mutex *lock; /* guards all below */
    SDL_Semaphore *started;
    void *context;
    bool shown, news, words, sought;
    int track; /* counts the sounds, for their ids */
    char *title, *artist, *album, *cover;
    bool skips, playing;
    double position, duration, rate, at_ms;
} g_media;

static double clock_ms(void) { return (double)SDL_GetTicksNS() / 1e6; }

static long long micro(double seconds) { return (long long)(seconds * 1e6); }

static long long position(void) {
    double at = g_media.position + (clock_ms() - g_media.at_ms) / 1000.0 * g_media.rate;
    return micro(g_media.duration > 0.0 ? SDL_min(at, g_media.duration) : at);
}

/* A file:// address, as the desktop takes a picture. */
static char *address_of(const char *path) {
    static const char digits[] = "0123456789ABCDEF";
    char *out = malloc(strlen(path) * 3 + 8), *to = out;
    if (out == NULL) return NULL;
    memcpy(to, "file://", 7);
    to += 7;
    for (; *path != '\0'; path++) {
        unsigned char c = (unsigned char)*path;
        if (isalnum(c) || strchr("-_.~/", c) != NULL) { *to++ = (char)c; continue; }
        *to++ = '%';
        *to++ = digits[c >> 4];
        *to++ = digits[c & 15];
    }
    *to = '\0';
    return out;
}

/* Each part is optional, and its brackets hold a value of any type. */
static GVariant *metadata(void) {
    char id[48];
    SDL_snprintf(id, sizeof(id), "/org/kestrel/sound/%d", g_media.track);
    char *cover = g_media.cover[0] != '\0' ? address_of(g_media.cover) : NULL;
    GVariant *made = kui_gio.fill("{'mpris:trackid': <%o>, 'mpris:length': <%x>, 'xesam:title': <%s>, 'xesam:artist': <[%s]>,"
                                  " 'xesam:album': <%s>, 'mpris:artUrl': <%s>}",
                                  id, micro(g_media.duration), g_media.title, g_media.artist, g_media.album,
                                  cover != NULL ? cover : "");
    free(cover);
    return made;
}

static const char *status(void) { return !g_media.shown ? "Stopped" : g_media.playing ? "Playing" : "Paused"; }

static GVariant *read_property(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                               void **error, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)error; (void)data;
#define IS(text) (strcmp(name, text) == 0)
    GVariant *made = NULL;
    SDL_LockMutex(g_media.lock);
    bool seeks = g_media.shown && g_media.duration > 0.0;
    if (IS("Identity")) made = kui_gio.make("s", kui_instance_title()[0] != '\0' ? kui_instance_title() : kui_instance_id());
    else if (IS("DesktopEntry")) made = kui_gio.make("s", kui_instance_id());
    else if (IS("SupportedUriSchemes") || IS("SupportedMimeTypes")) made = kui_gio.parsed(NULL, "@as []", NULL, NULL, NULL);
    else if (IS("PlaybackStatus")) made = kui_gio.make("s", status());
    else if (IS("Metadata")) made = g_media.shown ? metadata() : kui_gio.parsed(NULL, "@a{sv} {}", NULL, NULL, NULL);
    else if (IS("Position")) made = kui_gio.make("x", position());
    else if (IS("Rate")) made = kui_gio.make("d", g_media.rate > 0.0 ? g_media.rate : 1.0);
    else if (IS("Volume") || IS("MinimumRate") || IS("MaximumRate")) made = kui_gio.make("d", 1.0);
    else if (IS("CanGoNext") || IS("CanGoPrevious")) made = kui_gio.make("b", g_media.shown && g_media.skips);
    else if (IS("CanPlay") || IS("CanPause") || IS("CanControl")) made = kui_gio.make("b", g_media.shown || IS("CanControl"));
    else if (IS("CanSeek")) made = kui_gio.make("b", seeks);
    else made = kui_gio.make("b", 0); /* CanQuit, CanRaise and HasTrackList */
    SDL_UnlockMutex(g_media.lock);
#undef IS
    return made;
}

static int write_property(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                          GVariant *value, void **error, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)name; (void)value; (void)error; (void)data;
    return 1; /* The app owns its volume and its speed. */
}

static void on_call(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                    GVariant *given, GInvocation *call, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)data;
    long long time = 0;
    if (strcmp(name, "Play") == 0) kui_now_command(KUI_NOW_PLAY, 0.0);
    else if (strcmp(name, "Pause") == 0 || strcmp(name, "Stop") == 0) kui_now_command(KUI_NOW_PAUSE, 0.0);
    else if (strcmp(name, "PlayPause") == 0) kui_now_command(KUI_NOW_TOGGLE, 0.0);
    else if (strcmp(name, "Next") == 0) kui_now_command(KUI_NOW_NEXT, 0.0);
    else if (strcmp(name, "Previous") == 0) kui_now_command(KUI_NOW_PREVIOUS, 0.0);
    else if (strcmp(name, "Seek") == 0) {
        kui_gio.get(given, "(x)", &time);
        kui_now_command(KUI_NOW_MOVE, (double)time / 1e6);
    } else if (strcmp(name, "SetPosition") == 0) {
        kui_gio.get(given, "(ox)", NULL, &time);
        kui_now_command(KUI_NOW_SEEK, (double)time / 1e6);
    } else if (strcmp(name, "OpenUri") == 0) {
        kui_gio.refuse(call, "org.freedesktop.DBus.Error.NotSupported", "This app opens no addresses");
        return;
    }
    kui_gio.answer(call, NULL);
}

/* GDBusInterfaceVTable, whose last part GIO keeps for itself. */
static const struct {
    void (*call)(GBus *, const char *, const char *, const char *, const char *, GVariant *, GInvocation *, void *);
    GVariant *(*get)(GBus *, const char *, const char *, const char *, const char *, void **, void *);
    int (*set)(GBus *, const char *, const char *, const char *, const char *, GVariant *, void **, void *);
    void *kept[8];
} g_table = {on_call, read_property, write_property, {NULL}};

/* Names of the bus allow letters, digits and lines, and no part may start with a digit. */
static void bus_name(char *out, size_t size) {
    SDL_snprintf(out, size, "%s.app_", ROOT);
    size_t at = strlen(out);
    for (const char *id = kui_instance_id(); *id != '\0' && at + 1 < size; id++) out[at++] = isalnum((unsigned char)*id) ? *id : '_';
    out[at] = '\0';
}

static void ask_bus(GBus *bus, const char *method, GVariant *given) {
    GVariant *answer = kui_gio.call(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", method, given,
                                    NULL, 0, 2000, NULL, NULL);
    if (answer != NULL) kui_gio.unref(answer);
}

static void tell(GBus *bus, const char *name) {
    static bool named;
    SDL_LockMutex(g_media.lock);
    bool shown = g_media.shown, words = g_media.words, sought = g_media.sought;
    long long place = position();
    GVariant *changes = !shown ? NULL : words
        ? kui_gio.fill("{'PlaybackStatus': <%s>, 'CanGoNext': <%b>, 'CanGoPrevious': <%b>, 'CanSeek': <%b>, 'CanPlay': <true>,"
                       " 'CanPause': <true>, 'Rate': <%d>, 'Metadata': <%@a{sv}>}",
                       status(), g_media.skips, g_media.skips, g_media.duration > 0.0, g_media.rate > 0.0 ? g_media.rate : 1.0, metadata())
        : kui_gio.fill("{'PlaybackStatus': <%s>, 'Rate': <%d>}", status(), g_media.rate > 0.0 ? g_media.rate : 1.0);
    g_media.news = g_media.words = g_media.sought = false;
    SDL_UnlockMutex(g_media.lock);
    /* A desktop shows a player for as long as its name is on the bus. */
    if (shown && !named) ask_bus(bus, "RequestName", kui_gio.make("(su)", name, 4u /* do not wait for it */));
    if (!shown && named) ask_bus(bus, "ReleaseName", kui_gio.make("(s)", name));
    named = shown;
    if (changes != NULL)
        kui_gio.emit(bus, NULL, PLACE, PROPERTIES, "PropertiesChanged", kui_gio.make("(s@a{sv}@as)", PLAYER, changes,
                     kui_gio.parsed(NULL, "@as []", NULL, NULL, NULL)), NULL);
    if (shown && sought) kui_gio.emit(bus, NULL, PLACE, PLAYER, "Seeked", kui_gio.make("(x)", place), NULL);
}

static int SDLCALL keep_media(void *data) {
    (void)data;
    char name[256];
    bus_name(name, sizeof(name));
    kui_gio.context_push(g_media.context);
    GBus *bus = kui_gio.bus(2 /* the session's */, NULL, NULL);
    void *node = bus != NULL ? kui_gio.described(DESCRIPTION, NULL) : NULL;
    g_media.works = node != NULL && kui_gio.offer(bus, PLACE, kui_gio.interface(node, ROOT), &g_table, NULL, NULL, NULL) != 0 &&
                    kui_gio.offer(bus, PLACE, kui_gio.interface(node, PLAYER), &g_table, NULL, NULL, NULL) != 0;
    bool works = g_media.works;
    SDL_SignalSemaphore(g_media.started);
    while (works) {
        SDL_LockMutex(g_media.lock);
        bool news = g_media.news;
        SDL_UnlockMutex(g_media.lock);
        if (news) tell(bus, name);
        else kui_gio.context_iterate(g_media.context, 1);
    }
    kui_gio.context_pop(g_media.context);
    return 0;
}

static bool ready(void) {
    if (g_media.tried) return g_media.works;
    g_media.tried = true;
    if (!kui_gio_open()) return false;
    g_media.lock = SDL_CreateMutex();
    g_media.started = SDL_CreateSemaphore(0);
    g_media.context = kui_gio.context_new();
    SDL_Thread *thread = SDL_CreateThread(keep_media, "kui-media", NULL);
    if (thread == NULL) return false;
    SDL_WaitSemaphore(g_media.started);
    SDL_DetachThread(thread);
    return g_media.works;
}

static void keep(char **at, const char *text) {
    free(*at);
    *at = strdup(text);
}

void kui_now_system_show(KuiAppRec *app, const KuiNowShown *now, bool words) {
    (void)app;
    if (!ready()) return;
    SDL_LockMutex(g_media.lock);
    double due = (double)position() / 1e6;
    if (words) {
        keep(&g_media.title, now->title);
        keep(&g_media.artist, now->artist);
        keep(&g_media.album, now->album);
        keep(&g_media.cover, now->cover);
        g_media.track++;
    }
    bool longer = g_media.duration != now->duration;
    g_media.sought = g_media.shown && !words && SDL_fabs(due - now->position) > 0.5;
    g_media.words = g_media.words || words || longer;
    g_media.skips = now->skips;
    g_media.playing = now->playing;
    g_media.position = now->position;
    g_media.duration = now->duration;
    g_media.rate = now->rate;
    g_media.at_ms = clock_ms();
    g_media.shown = g_media.news = true;
    SDL_UnlockMutex(g_media.lock);
    kui_gio.context_wakeup(g_media.context);
}

void kui_now_system_hide(void) {
    if (!g_media.works) return;
    SDL_LockMutex(g_media.lock);
    g_media.shown = false;
    g_media.news = true;
    SDL_UnlockMutex(g_media.lock);
    kui_gio.context_wakeup(g_media.context);
}

bool kui_now_system_stays(void) { return false; }
