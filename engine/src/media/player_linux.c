/* Video and sound on Linux, through GStreamer. It is opened at run time, so no app gains a dependency, and
 * a computer without it gets a message that says what to install. */
#include "../internal.h"
#include "player.h"

#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { MESSAGE_EOS = 1 << 0, MESSAGE_ERROR = 1 << 1, MESSAGE_BUFFERING = 1 << 5, MESSAGE_LATENCY = 1 << 19, MESSAGE_ASYNC_DONE = 1 << 21 };
enum { STATE_NULL = 1, STATE_PAUSED = 3, STATE_PLAYING = 4, NO_PREROLL = 3, FORMAT_TIME = 3, SEEK_FLUSH = 1, SEEK_ACCURATE = 2 };

/* The public start of a GstMessage and a GstMapInfo, which GStreamer 1 keeps as they are. */
typedef struct {
    size_t type;
    int references, lock;
    unsigned flags;
    void *copy, *dispose, *free;
    unsigned priv;
    void *priv_pointer;
    int kind;
} Message;
typedef struct { void *memory; int flags; unsigned char *data; size_t size, most; void *user[4], *reserved[4]; } Mapped;
typedef struct { uint32_t domain; int code; char *message; } Problem;

static struct {
    bool tried, ready;
    int (*init)(int *, char ***, Problem **);
    void *(*make)(const char *, const char *);
    void *(*parse)(const char *, int, Problem **);
    void *(*by_name)(void *, const char *);
    int (*set_state)(void *, int);
    int (*position)(void *, int, int64_t *);
    int (*duration)(void *, int, int64_t *);
    int (*seek)(void *, double, int, int, int, int64_t, int, int64_t);
    void *(*bus)(void *);
    Message *(*pop)(void *);
    void (*watch)(void *, int (*)(void *, void *, void *), void *, void (*)(void *));
    void (*parse_error)(Message *, Problem **, char **);
    void (*parse_buffering)(Message *, int *);
    int (*recalculate)(void *);
    void (*object_unref)(void *);
    void (*mini_unref)(void *);
    char *(*file_uri)(const char *, Problem **);
    void *(*sample_buffer)(void *);
    void *(*sample_caps)(void *);
    void *(*structure)(void *, unsigned);
    int (*get_int)(void *, const char *, int *);
    int (*get_fraction)(void *, const char *, int *, int *);
    void *(*caps_new)(const char *);
    int (*map)(void *, Mapped *, int);
    void (*unmap)(void *, Mapped *);
    void *(*pull)(void *, uint64_t);
    void *(*pull_preroll)(void *, uint64_t);
    void (*set)(void *, const char *, ...);
    unsigned long (*connect)(void *, const char *, void *, void *, void *, int);
    void (*error_free)(Problem *);
    void (*free)(void *);
} gst;

typedef struct LinuxPlayer {
    void *play, *bus, *sink, *want;
    void *fresh; /* a picture that nobody took yet */
    void *held;
    Mapped mapped;
    int width, height, asked_w, asked_h;
    double frame_ms, rate, position;
    bool ready, playing, buffering, seeking, ended, live;
    char problem[256];
} LinuxPlayer;

static bool open_library(void) {
    if (gst.tried) return gst.ready;
    gst.tried = true;
    void *core = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *app = core != NULL ? dlopen("libgstapp-1.0.so.0", RTLD_NOW | RTLD_GLOBAL) : NULL;
    if (app == NULL) return false;
    bool all = true;
#define FIND(field, name) all = (*(void **)&gst.field = dlsym(app, name)) != NULL && all
    FIND(init, "gst_init_check");
    FIND(make, "gst_element_factory_make");
    FIND(parse, "gst_parse_bin_from_description");
    FIND(by_name, "gst_bin_get_by_name");
    FIND(set_state, "gst_element_set_state");
    FIND(position, "gst_element_query_position");
    FIND(duration, "gst_element_query_duration");
    FIND(seek, "gst_element_seek");
    FIND(bus, "gst_element_get_bus");
    FIND(pop, "gst_bus_pop");
    FIND(watch, "gst_bus_set_sync_handler");
    FIND(parse_error, "gst_message_parse_error");
    FIND(parse_buffering, "gst_message_parse_buffering");
    FIND(recalculate, "gst_bin_recalculate_latency");
    FIND(object_unref, "gst_object_unref");
    FIND(mini_unref, "gst_mini_object_unref");
    FIND(file_uri, "gst_filename_to_uri");
    FIND(sample_buffer, "gst_sample_get_buffer");
    FIND(sample_caps, "gst_sample_get_caps");
    FIND(structure, "gst_caps_get_structure");
    FIND(get_int, "gst_structure_get_int");
    FIND(get_fraction, "gst_structure_get_fraction");
    FIND(caps_new, "gst_caps_from_string");
    FIND(map, "gst_buffer_map");
    FIND(unmap, "gst_buffer_unmap");
    FIND(pull, "gst_app_sink_try_pull_sample");
    FIND(pull_preroll, "gst_app_sink_try_pull_preroll");
    FIND(set, "g_object_set");
    FIND(connect, "g_signal_connect_data");
    FIND(error_free, "g_error_free");
    FIND(free, "g_free");
#undef FIND
    gst.ready = all && gst.init(NULL, NULL, NULL);
    return gst.ready;
}

/* Both run on threads of GStreamer. */
static int new_picture(void *sink, void *data) { (void)sink; (void)data; kui_player_woke(); return 0; }
static int new_message(void *bus, void *message, void *data) { (void)bus; (void)message; (void)data; kui_player_woke(); return 1; }

static void *video_sink(void) {
    /* videoflip turns a phone's film upright. A computer without the good plugins shows it as it lies. */
    static const char *const bins[] = {
        "videoflip video-direction=auto ! videoscale ! videoconvert ! capsfilter name=want caps=video/x-raw,format=RGBA,pixel-aspect-ratio=1/1 "
        "! appsink name=out max-buffers=1 drop=true emit-signals=true",
        "videoscale ! videoconvert ! capsfilter name=want caps=video/x-raw,format=RGBA,pixel-aspect-ratio=1/1 "
        "! appsink name=out max-buffers=1 drop=true emit-signals=true"};
    for (size_t i = 0; i < SDL_arraysize(bins); i++) {
        Problem *why = NULL;
        void *bin = gst.parse(bins[i], 1, &why);
        if (why != NULL) gst.error_free(why);
        if (bin != NULL && why == NULL) return bin;
        if (bin != NULL) gst.object_unref(bin);
    }
    return NULL;
}

void *kui_player_system_open(const char *address, bool file, char *problem, size_t size) {
    void *play = open_library() ? gst.make("playbin", NULL) : NULL;
    void *shows = play != NULL ? video_sink() : NULL;
    LinuxPlayer *p = shows != NULL ? calloc(1, sizeof(*p)) : NULL;
    if (p == NULL) {
        SDL_strlcpy(problem, "Install GStreamer with its base, good and libav plugins to play this", size);
        if (play != NULL) gst.object_unref(play);
        return NULL;
    }
    p->play = play;
    p->rate = 1.0;
    p->sink = gst.by_name(shows, "out");
    p->want = gst.by_name(shows, "want");
    gst.connect(p->sink, "new-sample", (void *)new_picture, NULL, NULL, 0);
    gst.connect(p->sink, "new-preroll", (void *)new_picture, NULL, NULL, 0);
    char *uri = file ? gst.file_uri(address, NULL) : NULL;
    gst.set(play, "uri", uri != NULL ? uri : address, "video-sink", shows, (char *)NULL);
    if (uri != NULL) gst.free(uri);
    /* Keeps the pitch of a voice at another speed. */
    void *tempo = gst.make("scaletempo", NULL);
    if (tempo != NULL) gst.set(play, "audio-filter", tempo, (char *)NULL);
    p->bus = gst.bus(play);
    gst.watch(p->bus, new_message, NULL, NULL);
    if (gst.set_state(play, STATE_PAUSED) == NO_PREROLL) p->live = p->ready = true;
    return p;
}

void kui_player_system_close(void *player) {
    LinuxPlayer *p = player;
    kui_player_system_done(p);
    gst.watch(p->bus, NULL, NULL, NULL);
    gst.set_state(p->play, STATE_NULL);
    if (p->fresh != NULL) gst.mini_unref(p->fresh);
    gst.object_unref(p->sink);
    gst.object_unref(p->want);
    gst.object_unref(p->bus);
    gst.object_unref(p->play);
    free(p);
}

void kui_player_system_play(void *player, bool playing) {
    LinuxPlayer *p = player;
    p->playing = playing;
    if (!p->buffering) gst.set_state(p->play, playing ? STATE_PLAYING : STATE_PAUSED);
}

static void go(LinuxPlayer *p, double seconds) {
    p->position = seconds;
    p->ended = false;
    p->seeking = gst.seek(p->play, p->rate, FORMAT_TIME, SEEK_FLUSH | SEEK_ACCURATE, 1, (int64_t)(seconds * 1e9), 0, 0) != 0;
}

void kui_player_system_seek(void *player, double seconds) { go(player, seconds); }
void kui_player_system_volume(void *player, double volume) { gst.set(((LinuxPlayer *)player)->play, "volume", volume, (char *)NULL); }

void kui_player_system_rate(void *player, double rate) {
    LinuxPlayer *p = player;
    if (rate == p->rate) return;
    p->rate = rate;
    /* GStreamer changes the speed with a seek, which needs a film that is ready. */
    if (p->ready && !p->live) go(p, p->position);
}

static void read_messages(LinuxPlayer *p) {
    Message *message;
    while ((message = gst.pop(p->bus)) != NULL) {
        switch (message->kind) {
        case MESSAGE_EOS: p->ended = true; break;
        case MESSAGE_LATENCY: gst.recalculate(p->play); break;
        case MESSAGE_ASYNC_DONE:
            if (!p->ready && p->rate != 1.0 && !p->live) { p->ready = true; go(p, 0.0); break; }
            p->ready = true;
            p->seeking = false;
            break;
        case MESSAGE_BUFFERING: {
            int percent = 100;
            gst.parse_buffering(message, &percent);
            bool waits = percent < 100 && !p->live;
            if (waits != p->buffering) {
                p->buffering = waits;
                gst.set_state(p->play, p->playing && !waits ? STATE_PLAYING : STATE_PAUSED);
            }
            break;
        }
        case MESSAGE_ERROR: {
            Problem *why = NULL;
            char *detail = NULL;
            gst.parse_error(message, &why, &detail);
            if (p->problem[0] == '\0') SDL_strlcpy(p->problem, why != NULL ? why->message : "The system cannot play this", sizeof(p->problem));
            if (why != NULL) gst.error_free(why);
            gst.free(detail);
            break;
        }
        default: break;
        }
        gst.mini_unref(message);
    }
}

bool kui_player_system_ready(void *player) {
    LinuxPlayer *p = player;
    /* The still of a paused film comes first, because asking for a picture throws it away. */
    void *still = gst.pull_preroll(p->sink, 0), *next = gst.pull(p->sink, 0);
    if (next == NULL) next = still;
    else if (still != NULL) gst.mini_unref(still);
    if (next != NULL) {
        if (p->fresh != NULL) gst.mini_unref(p->fresh);
        p->fresh = next;
        void *shape = gst.structure(gst.sample_caps(next), 0);
        int width = 0, height = 0, over = 0, under = 0;
        gst.get_int(shape, "width", &width);
        gst.get_int(shape, "height", &height);
        /* The first picture comes in the film's own size, before anything asks for another. */
        if (p->width == 0) { p->width = width; p->height = height; }
        if (gst.get_fraction(shape, "framerate", &over, &under) && over > 0) p->frame_ms = 1000.0 * under / over;
    }
    return p->fresh != NULL;
}

void kui_player_system_now(void *player, KuiPlayerNow *now) {
    LinuxPlayer *p = player;
    read_messages(p);
    if (p->problem[0] != '\0') {
        now->state = KUI_PLAYER_FAILED;
        SDL_strlcpy(now->problem, p->problem, sizeof(now->problem));
        return;
    }
    now->seeking = p->seeking;
    if (!p->ready) { now->state = KUI_PLAYER_LOADING; return; }
    (void)kui_player_system_ready(p);
    int64_t at = 0, all = 0;
    if (!p->seeking && gst.position(p->play, FORMAT_TIME, &at) && at >= 0) p->position = (double)at / 1e9;
    now->duration = gst.duration(p->play, FORMAT_TIME, &all) && all > 0 ? (double)all / 1e9 : 0.0;
    if (p->ended && now->duration > 0.0) p->position = now->duration;
    now->position = p->position;
    now->buffered = p->buffering ? p->position : now->duration;
    now->width = p->width;
    now->height = p->height;
    now->frame_ms = p->frame_ms;
    now->state = p->ended ? KUI_PLAYER_ENDED : !p->playing ? KUI_PLAYER_PAUSED : p->buffering ? KUI_PLAYER_WAITING : KUI_PLAYER_PLAYING;
}

bool kui_player_system_picture(void *player, int width, int height, KuiPlayerPicture *out) {
    LinuxPlayer *p = player;
    kui_player_system_done(p);
    if (!kui_player_system_ready(p)) return false;
    p->held = p->fresh;
    p->fresh = NULL;
    void *shape = gst.structure(gst.sample_caps(p->held), 0);
    int w = 0, h = 0;
    gst.get_int(shape, "width", &w);
    gst.get_int(shape, "height", &h);
    if (w <= 0 || h <= 0 || !gst.map(gst.sample_buffer(p->held), &p->mapped, 1)) {
        gst.mini_unref(p->held);
        p->held = NULL;
        return false;
    }
    if (p->mapped.size < (size_t)w * (size_t)h * 4) { kui_player_system_done(p); return false; }
    *out = (KuiPlayerPicture){w, h, (size_t)w * 4, false, p->mapped.data};
    int want_w = 0, want_h = 0;
    kui_player_fit(p->width, p->height, width, height, &want_w, &want_h);
    if (want_w != p->asked_w || want_h != p->asked_h) {
        p->asked_w = want_w;
        p->asked_h = want_h;
        char text[160];
        if (want_w > 0) SDL_snprintf(text, sizeof(text), "video/x-raw,format=RGBA,pixel-aspect-ratio=1/1,width=%d,height=%d", want_w, want_h);
        else SDL_strlcpy(text, "video/x-raw,format=RGBA,pixel-aspect-ratio=1/1", sizeof(text));
        void *caps = gst.caps_new(text);
        if (caps != NULL) { gst.set(p->want, "caps", caps, (char *)NULL); gst.mini_unref(caps); }
    }
    return true;
}

void kui_player_system_done(void *player) {
    LinuxPlayer *p = player;
    if (p->held == NULL) return;
    gst.unmap(gst.sample_buffer(p->held), &p->mapped);
    gst.mini_unref(p->held);
    p->held = NULL;
}
