/* The camera, through SDL on every system: a live picture, photos and QR codes. Each picture becomes the
 * texture of the image "camera:<id>", turned upright. A program has one camera open at a time. */
#include "../internal.h"
#include "../../../third_party/quirc/quirc.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SCAN_MS 120.0    /* between two looks for a code */
#define FORGET_MS 1500.0 /* a code that was away for this long counts as a new one */
#define LONGEST (QUIRC_MAX_PAYLOAD * 2 + 1)

enum { FREE, WORK, DONE, QUIT };

/* Reads codes on a thread of its own, because one look takes longer than a frame has. */
typedef struct Reader {
    SDL_Thread *thread;
    SDL_Semaphore *work;
    SDL_AtomicInt state;
    unsigned char *grey;
    int width, height, room;
    bool inverted; /* every second look also finds light codes on a dark ground */
    char text[LONGEST];
} Reader;

typedef struct Camera {
    int id, msg;
    KuiApp app;
    SDL_CameraID which;
    SDL_Camera *device;
    SDL_Surface *held; /* the newest picture, which belongs to SDL */
    int state;
    char problem[256], photo_problem[256];
    bool front, codes;
    int width, height, turn; /* upright, and the degrees to the right that this takes */
    double frame_ms;
    bool fresh; /* the texture is older than `held` */
    SDL_AtomicInt lost; /* unplugged, or taken by another app */
    bool away;  /* another app is in front of this phone app, which gave the camera back */
    KuiLiveTexture picture;
    unsigned long long drawn;
    bool pretend; /* a headless run sees a picture file */
    char sees[512];
    Reader *reader;
    double scanned_ms;
    char code[LONGEST], last[LONGEST];
    double last_ms;
} Camera;

static Camera g;
static int g_next = 1;

static double clock_ms(void) { return (double)SDL_GetTicksNS() / 1e6; }

static void tell(void) {
    kui_wake(g.app);
    if (g.msg != 0) kui_app_post(g.app, g.msg, (void *)(intptr_t)g.id);
}

static void set_state(int state, const char *why) {
    if (g.state == state) return;
    g.state = state;
    SDL_strlcpy(g.problem, why != NULL ? why : "", sizeof(g.problem));
    tell();
}

/* QR codes */

static bool is_utf8(const unsigned char *text, int length) {
    for (int i = 0; i < length;) {
        int more = text[i] < 0x80 ? 0 : text[i] >= 0xC2 && text[i] < 0xE0 ? 1 : (text[i] & 0xF0) == 0xE0 ? 2
                   : text[i] >= 0xF0 && text[i] < 0xF5 ? 3 : -1;
        if (more < 0 || i + more >= length + (more == 0)) return false;
        if ((text[i] == 0xE0 && text[i + 1] < 0xA0) || (text[i] == 0xED && text[i + 1] > 0x9F) ||
            (text[i] == 0xF0 && text[i + 1] < 0x90) || (text[i] == 0xF4 && text[i + 1] > 0x8F)) return false;
        for (int k = 1; k <= more; k++) if ((text[i + k] & 0xC0) != 0x80) return false;
        i += more + 1;
    }
    return true;
}

/* A code says how its letters are written, and many say it wrong. UTF-8 is easy to tell from the rest. */
static void code_text(const struct quirc_data *data, char *out) {
    if (is_utf8(data->payload, data->payload_len)) {
        memcpy(out, data->payload, (size_t)data->payload_len);
        out[data->payload_len] = '\0';
        return;
    }
    if (data->data_type == QUIRC_DATA_TYPE_KANJI || data->eci == QUIRC_ECI_SHIFT_JIS) {
        char *text = SDL_iconv_string("UTF-8", "SHIFT_JIS", (const char *)data->payload, (size_t)data->payload_len);
        if (text != NULL) SDL_strlcpy(out, text, LONGEST);
        SDL_free(text);
        if (text != NULL) return;
    }
    for (int i = 0; i < data->payload_len; i++) {
        unsigned char letter = data->payload[i];
        if (letter >= 0x80) *out++ = (char)(0xC0 | letter >> 6);
        *out++ = (char)(letter < 0x80 ? letter : 0x80 | (letter & 0x3F));
    }
    *out = '\0';
}

/* Writes the code nearest to the middle of a grey picture into `out`, or an empty text. */
static void look(struct quirc *quirc, const unsigned char *grey, int width, int height, bool inverted, char *out) {
    out[0] = '\0';
#if defined(SDL_PLATFORM_APPLE)
    if (!inverted && kui_codes_system(grey, width, height, out, LONGEST)) return;
    out[0] = '\0';
#endif
    int w, h;
    unsigned char *to = quirc_begin(quirc, &w, &h);
    if (w != width || h != height) {
        if (quirc_resize(quirc, width, height) < 0) return;
        to = quirc_begin(quirc, NULL, NULL);
    }
    size_t size = (size_t)width * (size_t)height;
    if (inverted) for (size_t i = 0; i < size; i++) to[i] = (unsigned char)(255 - grey[i]);
    else memcpy(to, grey, size);
    quirc_end(quirc);
    struct quirc_code *code = malloc(sizeof(*code));
    struct quirc_data *data = malloc(sizeof(*data));
    double nearest = INFINITY;
    for (int i = 0; code != NULL && data != NULL && i < quirc_count(quirc); i++) {
        quirc_extract(quirc, i, code);
        quirc_decode_error_t bad = quirc_decode(code, data);
        if (bad == QUIRC_ERROR_DATA_ECC) { /* seen in a mirror */
            quirc_flip(code);
            bad = quirc_decode(code, data);
        }
        if (bad != QUIRC_SUCCESS || data->payload_len <= 0 || memchr(data->payload, 0, (size_t)data->payload_len)) continue;
        double x = -width / 2.0, y = -height / 2.0;
        for (int k = 0; k < 4; k++) { x += code->corners[k].x / 4.0; y += code->corners[k].y / 4.0; }
        if (x * x + y * y >= nearest) continue;
        nearest = x * x + y * y;
        code_text(data, out);
    }
    free(code);
    free(data);
}

static int SDLCALL reads(void *data) {
    Reader *r = data;
    struct quirc *quirc = quirc_new();
    for (;;) {
        SDL_WaitSemaphore(r->work);
        if (SDL_GetAtomicInt(&r->state) == QUIT) break;
        r->text[0] = '\0';
        if (quirc != NULL) look(quirc, r->grey, r->width, r->height, r->inverted, r->text);
        SDL_CompareAndSwapAtomicInt(&r->state, WORK, DONE);
    }
    if (quirc != NULL) quirc_destroy(quirc);
    return 0;
}

static void reader_stop(void) {
    Reader *r = g.reader;
    g.reader = NULL;
    if (r == NULL) return;
    SDL_SetAtomicInt(&r->state, QUIT);
    SDL_SignalSemaphore(r->work);
    SDL_WaitThread(r->thread, NULL);
    SDL_DestroySemaphore(r->work);
    free(r->grey);
    free(r);
}

static void reader_start(void) {
    Reader *r = calloc(1, sizeof(*r));
    if (r == NULL) return;
    r->work = SDL_CreateSemaphore(0);
    r->thread = r->work != NULL ? SDL_CreateThread(reads, "kui-codes", r) : NULL;
    if (r->thread != NULL) { g.reader = r; return; }
    SDL_DestroySemaphore(r->work);
    free(r);
}

static void make_grey(const SDL_Surface *from, unsigned char *to) {
    for (int y = 0; y < from->h; y++) {
        const unsigned char *restrict row = (const unsigned char *)from->pixels + (size_t)y * (size_t)from->pitch;
        unsigned char *restrict out = to + (size_t)y * (size_t)from->w;
        for (int x = 0; x < from->w; x++) out[x] = (unsigned char)((54 * row[x * 4] + 183 * row[x * 4 + 1] + 19 * row[x * 4 + 2]) >> 8);
    }
}

/* Tells the app about a code once, until it left the picture. */
static void found(const char *text, double now) {
    if (text[0] == '\0') return;
    bool again = strcmp(text, g.last) == 0 && now - g.last_ms < FORGET_MS;
    g.last_ms = now;
    if (again) return;
    SDL_strlcpy(g.last, text, sizeof(g.last));
    SDL_strlcpy(g.code, text, sizeof(g.code));
    tell();
}

static void scan(double now) {
    Reader *r = g.reader;
    if (r == NULL || g.held == NULL) return;
    if (SDL_GetAtomicInt(&r->state) == DONE) {
        found(r->text, now);
        r->inverted = r->text[0] == '\0' ? !r->inverted : r->inverted;
        SDL_SetAtomicInt(&r->state, FREE);
    }
    if (SDL_GetAtomicInt(&r->state) != FREE || now - g.scanned_ms < SCAN_MS) return;
    int size = g.held->w * g.held->h;
    if (size > r->room) {
        free(r->grey);
        r->grey = malloc((size_t)size);
        r->room = r->grey != NULL ? size : 0;
        if (r->grey == NULL) return;
    }
    make_grey(g.held, r->grey);
    r->width = g.held->w;
    r->height = g.held->h;
    g.scanned_ms = now;
    SDL_SetAtomicInt(&r->state, WORK);
    SDL_SignalSemaphore(r->work);
}

/* Pictures */

/* Copies `from` upright. Each pixel is the mean of `by` times `by`, and `mirror` swaps left and right. */
static void copy_upright(unsigned char *to, const SDL_Surface *from, int turn, bool mirror, int by, int channels) {
    bool lies = turn == 90 || turn == 270;
    int width = (lies ? from->h : from->w) / by, height = (lies ? from->w : from->h) / by;
    ptrdiff_t across = 4, down = from->pitch, right, below;
    const unsigned char *start = from->pixels, *last_row = start + (from->h - 1) * down;
    switch (turn) {
    case 90: start = last_row; right = -down; below = across; break;
    case 180: start = last_row + (from->w - 1) * across; right = -across; below = -down; break;
    case 270: start += (from->w - 1) * across; right = down; below = -across; break;
    default: right = across; below = down; break;
    }
    if (mirror) { start += (width * by - 1) * right; right = -right; }
    /* In squares, so a turned picture stays inside the cache. */
    for (int top = 0; top < height; top += 32)
        for (int left = 0; left < width; left += 32)
            for (int y = top; y < SDL_min(top + 32, height); y++) {
                const unsigned char *p = start + (ptrdiff_t)y * by * below + (ptrdiff_t)left * by * right;
                unsigned char *out = to + ((size_t)y * (size_t)width + (size_t)left) * (size_t)channels;
                for (int x = left; x < SDL_min(left + 32, width); x++, p += by * right, out += channels) {
                    unsigned sum[3] = {p[0], p[1], p[2]};
                    if (by > 1) {
                        sum[0] = sum[1] = sum[2] = (unsigned)(by * by) / 2;
                        for (int j = 0; j < by; j++)
                            for (int i = 0; i < by; i++)
                                for (int c = 0; c < 3; c++) sum[c] += p[i * right + j * below + c];
                        for (int c = 0; c < 3; c++) sum[c] /= (unsigned)(by * by);
                    }
                    for (int c = 0; c < 3; c++) out[c] = (unsigned char)sum[c];
                    if (channels == 4) out[3] = 255;
                }
            }
}

static void hold(SDL_Surface *next) {
    if (g.held != NULL && g.device != NULL) SDL_ReleaseCameraFrame(g.device, g.held);
    else SDL_DestroySurface(g.held);
    g.held = next;
    if (next == NULL) return;
    float turn = SDL_GetFloatProperty(SDL_GetSurfaceProperties(next), SDL_PROP_SURFACE_ROTATION_FLOAT, 0.0f);
    g.turn = (((int)lroundf(turn / 90.0f) * 90) % 360 + 360) % 360;
    bool lies = g.turn == 90 || g.turn == 270;
    int width = lies ? next->h : next->w, height = lies ? next->w : next->h;
    bool other = width != g.width || height != g.height;
    g.width = width;
    g.height = height;
    g.fresh = true;
    if (g.state == KUI_CAMERA_OPEN && other) tell();
    set_state(KUI_CAMERA_OPEN, NULL);
}

/* Takes the newest picture. An older one that waits is of no use to anyone. */
static void pull(void) {
    if (g.device == NULL || g.state == KUI_CAMERA_FAILED || g.state == KUI_CAMERA_REFUSED) return;
    SDL_CameraPermissionState allowed = SDL_GetCameraPermissionState(g.device);
    if (allowed == SDL_CAMERA_PERMISSION_STATE_DENIED) { set_state(KUI_CAMERA_REFUSED, NULL); return; }
    if (allowed != SDL_CAMERA_PERMISSION_STATE_APPROVED) return;
    Uint64 at;
    for (SDL_Surface *next; (next = SDL_AcquireCameraFrame(g.device, &at)) != NULL;) hold(next);
}

/* A headless camera looks at the picture that the test shows it, or at a grey wall. */
static void pretend(KuiAppRec *app) {
    if (g.held != NULL && strcmp(g.sees, app->camera_sees) == 0) return;
    SDL_strlcpy(g.sees, app->camera_sees, sizeof(g.sees));
    if (strcmp(g.sees, "refused") == 0) { hold(NULL); set_state(KUI_CAMERA_REFUSED, NULL); return; }
    if (strncmp(g.sees, "error:", 6) == 0) { hold(NULL); set_state(KUI_CAMERA_FAILED, g.sees + 6); return; }
    SDL_Surface *seen = NULL;
    if (g.sees[0] != '\0') {
        const char *file = kui_image_file(g.sees);
        int width = 0, height = 0;
        unsigned char *pixels = file != NULL ? kui_image_pixels(file, &width, &height) : NULL;
        SDL_Surface *loaded = pixels != NULL ? SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels, width * 4) : NULL;
        seen = loaded != NULL ? SDL_DuplicateSurface(loaded) : NULL;
        SDL_DestroySurface(loaded);
        free(pixels);
        if (seen == NULL) { hold(NULL); set_state(KUI_CAMERA_FAILED, "The test's picture could not be read"); return; }
    } else {
        seen = SDL_CreateSurface(1280, 720, SDL_PIXELFORMAT_RGBA32);
        if (seen == NULL) return;
        SDL_FillSurfaceRect(seen, NULL, SDL_MapSurfaceRGBA(seen, 110, 110, 110, 255));
    }
    hold(seen);
    unsigned char *grey = g.codes ? malloc((size_t)seen->w * (size_t)seen->h) : NULL;
    struct quirc *quirc = g.codes ? quirc_new() : NULL;
    char *text = malloc(LONGEST);
    if (grey != NULL && quirc != NULL && text != NULL) {
        make_grey(seen, grey);
        look(quirc, grey, seen->w, seen->h, false, text);
        if (text[0] == '\0') look(quirc, grey, seen->w, seen->h, true, text);
        g.last[0] = '\0';
        found(text, app->time_ms);
    }
    if (quirc != NULL) quirc_destroy(quirc);
    free(text);
    free(grey);
}

/* Devices */

static void device_close(void) {
    hold(NULL);
    if (g.device != NULL) SDL_CloseCamera(g.device);
    g.device = NULL;
}

/* The largest picture up to full HD that moves smoothly. SDL opens the nearest one otherwise. */
static SDL_CameraSpec best_spec(SDL_CameraID which) {
    SDL_CameraSpec best = {.format = SDL_PIXELFORMAT_RGBA32, .colorspace = SDL_COLORSPACE_SRGB, .width = 1280, .height = 720,
                           .framerate_numerator = 30, .framerate_denominator = 1};
    int count = 0, area = 0;
    SDL_CameraSpec **specs = SDL_GetCameraSupportedFormats(which, &count);
    for (int i = 0; specs != NULL && i < count; i++) {
        const SDL_CameraSpec *s = specs[i];
        double rate = s->framerate_denominator > 0 ? (double)s->framerate_numerator / s->framerate_denominator : 0.0;
        int wide = SDL_max(s->width, s->height), slim = SDL_min(s->width, s->height);
        if (rate < 23.0 || rate > 31.0 || wide > 1920 || slim > 1440 || s->width * s->height <= area) continue;
        area = s->width * s->height;
        best.width = s->width;
        best.height = s->height;
        best.framerate_numerator = s->framerate_numerator;
        best.framerate_denominator = s->framerate_denominator;
    }
    SDL_free(specs);
    return best;
}

static void device_open(void) {
    SDL_CameraSpec spec = best_spec(g.which);
    g.front = SDL_GetCameraPosition(g.which) != SDL_CAMERA_POSITION_BACK_FACING;
    g.frame_ms = 1000.0 * spec.framerate_denominator / SDL_max(spec.framerate_numerator, 1);
    g.device = SDL_OpenCamera(g.which, &spec);
    if (g.device == NULL) set_state(KUI_CAMERA_FAILED, SDL_GetError());
#if defined(SDL_PLATFORM_APPLE)
    else kui_camera_focus(SDL_GetCameraName(g.which), g.codes);
#endif
}

/* A phone lends the camera only to the app in front, and a light shows that it is on. */
static bool SDLCALL watch(void *data, SDL_Event *event) {
    (void)data;
    if (g.id == 0 || g.pretend) return true;
    if (event->type == SDL_EVENT_CAMERA_DEVICE_REMOVED && event->cdevice.which == g.which && !g.away) {
        SDL_SetAtomicInt(&g.lost, 1);
        kui_wake(g.app);
    }
    if (event->type == SDL_EVENT_DID_ENTER_BACKGROUND && g.device != NULL) {
        g.away = true;
        device_close();
    } else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND && g.away) {
        g.away = false;
        if (g.state != KUI_CAMERA_FAILED && g.state != KUI_CAMERA_REFUSED) device_open();
    }
    return true;
}

/* The camera of a side, or the first one. A phone lists its long and its widest lens beside the usual one, and a Mac
 * the phones around it, so the usual lens and the Mac's own camera come first. */
static SDL_CameraID find_camera(bool front) {
    int count = 0;
    SDL_CameraID *ids = SDL_GetCameras(&count), found = 0, built_in = 0;
    for (int i = 0; ids != NULL && i < count; i++) {
        SDL_CameraPosition side = SDL_GetCameraPosition(ids[i]);
        const char *name = SDL_GetCameraName(ids[i]);
#if defined(SDL_PLATFORM_IOS)
        if (built_in == 0 && side == (front ? SDL_CAMERA_POSITION_FRONT_FACING : SDL_CAMERA_POSITION_BACK_FACING) &&
            kui_camera_is_main(name)) built_in = ids[i];
#endif
        if (found == 0 && side == (front ? SDL_CAMERA_POSITION_FRONT_FACING : SDL_CAMERA_POSITION_BACK_FACING)) found = ids[i];
        if (built_in == 0 && name != NULL && SDL_strstr(name, "FaceTime") != NULL) built_in = ids[i];
    }
#if defined(SDL_PLATFORM_IOS)
    if (built_in != 0) found = built_in;
#endif
    if (found == 0) found = built_in != 0 ? built_in : ids != NULL && count > 0 ? ids[0] : 0;
    SDL_free(ids);
    return found;
}

int kui_camera_open(KuiApp handle, bool front, bool codes, int msg) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return 0;
    kui_camera_close(g.id);
    g.id = g_next++;
    g.app = handle;
    g.msg = msg;
    g.front = front;
    g.codes = codes;
    g.scanned_ms = -SCAN_MS;
    kui_wake(handle);
    if (app->headless && app->live == NULL) {
        g.pretend = true;
        return g.id;
    }
    static bool watches;
    if (!watches) watches = SDL_AddEventWatch(watch, NULL);
#if defined(SDL_PLATFORM_APPLE)
    if (!kui_camera_declared(g.problem, sizeof(g.problem))) { g.state = KUI_CAMERA_FAILED; tell(); return g.id; }
#endif
    if (!SDL_InitSubSystem(SDL_INIT_CAMERA)) { set_state(KUI_CAMERA_FAILED, SDL_GetError()); return g.id; }
    g.which = find_camera(front);
    if (g.which == 0) { set_state(KUI_CAMERA_FAILED, "This device has no camera"); return g.id; }
    device_open();
    if (codes && g.device != NULL) reader_start();
    return g.id;
}

void kui_camera_close(int id) {
    if (id == 0 || g.id != id) return;
    reader_stop();
    device_close();
    kui_live_texture_free(kui_internal_app(g.app), &g.picture);
    if (!g.pretend && SDL_WasInit(SDL_INIT_CAMERA)) SDL_QuitSubSystem(SDL_INIT_CAMERA);
    memset(&g, 0, sizeof(g));
}

void kui_camera_flip(int id) {
    if (id == 0 || g.id != id) return;
    if (g.pretend) { g.front = !g.front; tell(); return; }
    int count = 0, at = 0;
    SDL_CameraID *ids = SDL_GetCameras(&count), next = 0;
    SDL_CameraPosition side = SDL_GetCameraPosition(g.which);
    for (int i = 0; ids != NULL && i < count; i++) if (ids[i] == g.which) at = i;
    for (int i = 1; ids != NULL && i < count && next == 0; i++) {
        SDL_CameraID other = ids[(at + i) % count];
        /* A phone has several lenses on its back, and a flip goes to the other side. */
        if (side == SDL_CAMERA_POSITION_UNKNOWN || SDL_GetCameraPosition(other) != side) next = other;
    }
    SDL_free(ids);
    if (next == 0) return;
    device_close();
    g.which = next;
    g.state = KUI_CAMERA_OPENING;
    device_open();
    tell();
}

bool kui_camera_flips(int id) {
    if (id == 0 || g.id != id) return false;
    if (g.pretend) return true;
    int count = 0;
    SDL_CameraID *ids = SDL_GetCameras(&count);
    SDL_free(ids);
    return count > 1;
}

void kui_camera_abandon(KuiApp handle) { if (g.app == handle) kui_camera_close(g.id); }

void kui_camera_forget_textures(KuiAppRec *app) {
    if (g.id != 0 && kui_internal_app(g.app) == app) {
        kui_live_texture_free(app, &g.picture);
        g.fresh = true;
    }
}

/* Every frame */

static bool on_screen(const KuiAppRec *app) { return g.drawn != 0 && g.drawn + 1 >= app->frame && !kui_window_unseen(app); }

void kui_camera_step(KuiAppRec *app) {
    if (g.id == 0 || g.app != app->handle) return;
    if (g.pretend) { pretend(app); return; }
    /* A lost camera sends black pictures instead of an error. */
    if (SDL_GetAtomicInt(&g.lost) != 0) set_state(KUI_CAMERA_FAILED, "The camera was disconnected");
    pull();
    if (g.state == KUI_CAMERA_OPEN) scan(clock_ms());
}

bool kui_camera_due(KuiAppRec *app) {
    if (g.id == 0 || g.app != app->handle || !on_screen(app)) return false;
    if (!g.pretend) pull();
    return g.fresh;
}

double kui_camera_wait_ms(KuiAppRec *app) {
    if (g.device == NULL || g.app != app->handle) return -1.0;
    if (g.state == KUI_CAMERA_OPENING) return 30.0;
    if (g.state != KUI_CAMERA_OPEN) return -1.0;
    if (on_screen(app)) return fmin(fmax(g.frame_ms / 2.0, 4.0), 20.0);
    return g.codes ? SCAN_MS : -1.0;
}

bool kui_camera_image_size(const char *name, int *width, int *height) {
    if (strncmp(name, "camera:", 7) != 0) return false;
    bool now = g.id != 0 && atoi(name + 7) == g.id;
    *width = now ? g.width : 0;
    *height = now ? g.height : 0;
    return true;
}

SDL_GPUTexture *kui_camera_image(KuiAppRec *app, const char *name, int target_width, int target_height, int *width, int *height) {
    if (g.id == 0 || atoi(name + 7) != g.id) return NULL;
    g.drawn = app->frame;
    if (g.fresh && g.held != NULL) {
        int by = 1;
        double scale = fmax((double)target_width / g.width, (double)target_height / g.height);
        while (by < 4 && scale > 0.0 && scale * by * 2 <= 1.0) by *= 2;
        unsigned char *pixels = kui_live_texture_begin(app, &g.picture, SDL_max(g.width / by, 1), SDL_max(g.height / by, 1), false);
        if (pixels != NULL && g.width >= by && g.height >= by) copy_upright(pixels, g.held, g.turn, g.front, by, 4);
        if (pixels != NULL) kui_live_texture_end(app, &g.picture);
        g.fresh = false;
    }
    *width = g.picture.width;
    *height = g.picture.height;
    return g.picture.texture;
}

bool kui_camera_photo(int id, const char *path) {
    if (id == 0 || g.id != id) return false;
    if (g.pretend) pretend(kui_internal_app(g.app)); else pull();
    const char *end = path != NULL ? strrchr(path, '.') : NULL, *why = NULL;
    bool jpeg = end != NULL && (SDL_strcasecmp(end, ".jpg") == 0 || SDL_strcasecmp(end, ".jpeg") == 0);
    bool png = end != NULL && SDL_strcasecmp(end, ".png") == 0;
    unsigned char *pixels = g.held != NULL ? malloc((size_t)g.width * (size_t)g.height * 3) : NULL;
    bool saved = false;
    if (pixels == NULL) {
        why = "The camera shows no picture yet";
    } else if (!jpeg && !png) {
        why = "The photo's name must end in .jpg or .png";
    } else {
        copy_upright(pixels, g.held, g.turn, false, 1, 3);
        if (jpeg) saved = kui_write_jpeg(path, pixels, g.width, g.height);
        else {
            SDL_Surface *photo = SDL_CreateSurfaceFrom(g.width, g.height, SDL_PIXELFORMAT_RGB24, pixels, g.width * 3);
            saved = photo != NULL && SDL_SavePNG(photo, path);
            SDL_DestroySurface(photo);
        }
        if (!saved) why = SDL_GetError();
    }
    free(pixels);
    SDL_strlcpy(g.photo_problem, why != NULL ? why : "", sizeof(g.photo_problem));
    return saved;
}

/* What the app reads */

int kui_camera_state(int id) { return id != 0 && g.id == id ? g.state : KUI_CAMERA_FAILED; }
int kui_camera_width(int id) { return id != 0 && g.id == id ? g.width : 0; }
int kui_camera_height(int id) { return id != 0 && g.id == id ? g.height : 0; }
bool kui_camera_front(int id) { return id != 0 && g.id == id && g.front; }

static const char *words(int id, int field) {
    if (id == 0 || g.id != id) return field == 2 ? "The camera is off" : "";
    return field == 0 ? g.problem : field == 1 ? g.code : g.photo_problem;
}
int kui_camera_text_length(int id, int field) { return (int)strlen(words(id, field)); }
int kui_camera_text_byte(int id, int field, int index) {
    const char *text = words(id, field);
    return index >= 0 && index < (int)strlen(text) ? (unsigned char)text[index] : 0;
}
void kui_camera_code_done(int id) { if (id != 0 && g.id == id) g.code[0] = '\0'; }

/* The older calls, which write each picture to a file. */

bool kui_camera_start(KuiApp handle, int width, int height) {
    (void)width; (void)height;
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || app->headless) return false;
    if (!kui_camera_active()) kui_camera_open(handle, true, false, 0);
    return kui_camera_active();
}

bool kui_camera_active(void) { return g.id != 0 && g.state != KUI_CAMERA_FAILED && g.state != KUI_CAMERA_REFUSED; }

bool kui_camera_update(KuiApp handle, const char *path) {
    (void)handle;
    if (path == NULL || g.device == NULL) return false;
    pull();
    if (g.held == NULL) return false;
    return SDL_SaveBMP(g.held, path);
}

void kui_camera_stop(KuiApp handle) { (void)handle; kui_camera_close(g.id); }
