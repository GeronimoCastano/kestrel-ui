/* Pictures from the web. A node may name an address instead of a file: the engine downloads it in the
 * background, keeps the file in the app's cache folder and draws it like any other picture.
 *
 * Only pictures near the visible area are asked for, the ones asked for last come first, and one
 * download serves every node and window that shows the address. Everything here runs on the app's
 * thread except clean_main, which removes old files, and wake_due.
 *
 * The modification time of a cached file is the moment from which the server wants to be asked again,
 * as its Cache-Control says. An older file still shows while the new one is on its way. */
#include "net/http.h"
#include "../internal.h"

#include "monocypher/monocypher-ed25519.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32)
#include <process.h>
#include <sys/utime.h>
#define getpid _getpid
#else
#include <unistd.h>
#include <utime.h>
#endif

/* Two of the six connections stay free for the app's own requests. */
#define REMOTE_AT_ONCE 4
#define REMOTE_KEPT ((Sint64)200 * 1024 * 1024)
#define REMOTE_DAY 86400
/* A server may ask for a check each time. Scrolling back and forth does not ask more often than this. */
#define REMOTE_FRESH_MS 60000
#define REMOTE_RETRY_MS 5000
#define REMOTE_RETRY_MOST_MS 300000

typedef enum { REMOTE_IDLE, REMOTE_WANTED, REMOTE_LOADING } RemoteState;

typedef struct {
    uint64_t hash;
    char *url; /* NULL in a free place */
    char *part, *shared, *own; /* a download, the file for every run, and one that ends with this run */
    const char *file;          /* `shared` or `own` */
    RemoteState state;
    bool have;      /* the file is there and holds a picture */
    bool comes_back; /* the network or the server had trouble, so another try can help */
    bool told;
    KuiApp root; /* the app that shows it: a test runs several in one process */
    KuiApp app;  /* the window of the last ask, and of the request while one runs */
    int request;
    unsigned long long frame;
    Uint64 asked_at, retry_at, fresh_until, checked_at;
    int tries;
    unsigned version; /* counts the pictures it has had, for the layout */
} Remote;

/* What the requests for pictures under an address carry. */
typedef struct {
    KuiApp root;
    char *address, *headers, *certificate;
} Server;

static Server *g_servers;
static int g_server_count;
static Remote *g_remotes;
static int g_count, g_capacity;
static char g_name[128];
static char *g_folder;
static SDL_TimerID g_timer;
static Uint64 g_timer_at;
static SDL_AtomicInt g_timer_fired;

bool kui_web_address(const char *path) {
    return path != NULL && (SDL_strncasecmp(path, "https://", 8) == 0 || SDL_strncasecmp(path, "http://", 7) == 0);
}

void kui_image_cache_name(const char *name) {
    if (name != NULL) SDL_strlcpy(g_name, name, sizeof(g_name));
}

/* The milliseconds of a run without a window are those of its frames. */
static Uint64 clock_of(KuiAppRec *app) {
    return (Uint64)kui_frame_time_ms(kui_window_first(app)->handle);
}

/* Dates a file. The name is UTF-8 on every system. */
static void date_file(const char *path, time_t date) {
#if defined(_WIN32)
    wchar_t *name = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", path, strlen(path) + 1);
    if (name != NULL) _wutime(name, &(struct _utimbuf){.actime = date, .modtime = date});
    SDL_free(name);
#else
    utime(path, &(struct utimbuf){.actime = date, .modtime = date});
#endif
}

/* ---- the folder ---- */

typedef struct { char *path; Sint64 size; SDL_Time until; } Kept;
typedef struct { Kept *items; int count, capacity; Sint64 total; } Shelf;

static SDL_EnumerationResult SDLCALL shelve(void *data, const char *folder, const char *name) {
    Shelf *shelf = data;
    Kept kept = {0};
    SDL_PathInfo info;
    if (SDL_asprintf(&kept.path, "%s%s", folder, name) < 0) return SDL_ENUM_CONTINUE;
    if (!SDL_GetPathInfo(kept.path, &info) || info.type != SDL_PATHTYPE_FILE) {
        SDL_free(kept.path);
        return SDL_ENUM_CONTINUE;
    }
    /* What a crash left behind. Another copy of the app may still write a new one. */
    if (strchr(name, '.') != NULL) {
        SDL_Time now = 0;
        SDL_GetCurrentTime(&now);
        if (info.modify_time < now - (SDL_Time)REMOTE_DAY * SDL_NS_PER_SECOND) SDL_RemovePath(kept.path);
        SDL_free(kept.path);
        return SDL_ENUM_CONTINUE;
    }
    if (shelf->count == shelf->capacity) {
        int capacity = shelf->capacity > 0 ? shelf->capacity * 2 : 256;
        Kept *grown = realloc(shelf->items, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) {
            SDL_free(kept.path);
            return SDL_ENUM_FAILURE;
        }
        shelf->items = grown;
        shelf->capacity = capacity;
    }
    kept.size = (Sint64)info.size;
    kept.until = info.modify_time;
    shelf->items[shelf->count++] = kept;
    shelf->total += kept.size;
    return SDL_ENUM_CONTINUE;
}

static int by_time(const void *a, const void *b) {
    SDL_Time x = ((const Kept *)a)->until, y = ((const Kept *)b)->until;
    return x < y ? -1 : x > y;
}

/* Past the limit, the pictures go first that would have to be asked for again soonest. */
static int clean_main(void *data) {
    char *folder = data;
    Shelf shelf = {0};
    SDL_EnumerateDirectory(folder, shelve, &shelf);
    if (shelf.total > REMOTE_KEPT) {
        qsort(shelf.items, (size_t)shelf.count, sizeof(*shelf.items), by_time);
        for (int i = 0; i < shelf.count && shelf.total > REMOTE_KEPT / 4 * 3; i++) {
            if (SDL_RemovePath(shelf.items[i].path)) shelf.total -= shelf.items[i].size;
        }
    }
    for (int i = 0; i < shelf.count; i++) SDL_free(shelf.items[i].path);
    free(shelf.items);
    free(folder);
    return 0;
}

static const char *remote_folder(void) {
    if (g_folder != NULL) return g_folder;
    char *made = NULL;
    if (kui_isolated() && kui_test_folder() == NULL) {
        const char *temp = getenv("TMPDIR");
#if defined(_WIN32)
        if (temp == NULL) temp = getenv("TEMP");
#endif
        if (temp == NULL || temp[0] == '\0') temp = "/tmp";
        if (SDL_asprintf(&made, "%s/kestrel-ui-pictures/", temp) < 0) return NULL;
    } else {
        const char *name = g_name[0] != '\0' ? g_name : "Kestrel App";
        char cache[1024];
        int length = 0;
        for (int byte; length < (int)sizeof(cache) - 1 && (byte = kui_cache_dir_byte(name, length)) >= 0; length++) cache[length] = (char)byte;
        cache[length] = '\0';
        if (length == 0 || SDL_asprintf(&made, "%spictures/", cache) < 0) return NULL;
    }
    if (!SDL_CreateDirectory(made)) {
        SDL_free(made);
        return NULL;
    }
    g_folder = made;
    char *copy = strdup(made);
    SDL_Thread *cleaner = copy != NULL ? SDL_CreateThread(clean_main, "kui-cache", copy) : NULL;
    if (cleaner != NULL) SDL_DetachThread(cleaner);
    else free(copy);
    return g_folder;
}

/* Finds the picture's place in the folder, and a file from an earlier run. */
static bool remote_place(Remote *r, Uint64 ticks) {
    if (r->shared != NULL) return true;
    const char *folder = remote_folder();
    if (folder == NULL) return false;
    uint8_t digest[64];
    char name[41];
    crypto_sha512(digest, (const uint8_t *)r->url, strlen(r->url));
    for (int i = 0; i < 20; i++) SDL_snprintf(name + i * 2, 3, "%02x", digest[i]);
    char *file = NULL, *part = NULL, *own = NULL;
    if (SDL_asprintf(&file, "%s%s", folder, name) < 0 ||
        SDL_asprintf(&part, "%s%s.%d-%d", folder, name, (int)getpid(), (int)r->root) < 0 || SDL_asprintf(&own, "%s.own", part) < 0) {
        SDL_free(file);
        SDL_free(part);
        return false;
    }
    r->file = r->shared = file;
    r->part = part;
    r->own = own;
    SDL_PathInfo info;
    if (SDL_GetPathInfo(file, &info) && info.type == SDL_PATHTYPE_FILE && info.size > 0) {
        SDL_Time now = 0;
        SDL_GetCurrentTime(&now);
        r->have = true;
        if (info.modify_time > now) r->fresh_until = ticks + (Uint64)((info.modify_time - now) / SDL_NS_PER_MS);
    }
    return true;
}

/* ---- the addresses ---- */

bool kui_remote_key(KuiAppRec *app, const char *url, char *out, size_t size) {
    KuiApp root = kui_window_first(app)->handle;
    uint64_t hash = 14695981039346656037u;
    for (const char *c = url; *c != '\0'; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211u;
    int at = 0, place = -1;
    for (; at < g_count; at++) {
        const Remote *r = &g_remotes[at];
        if (r->url == NULL) place = at;
        else if (r->hash == hash && r->root == root && strcmp(r->url, url) == 0) break;
    }
    if (at == g_count) {
        if (place < 0 && g_count == g_capacity) {
            int capacity = g_capacity > 0 ? g_capacity * 2 : 32;
            Remote *grown = realloc(g_remotes, (size_t)capacity * sizeof(*grown));
            if (grown == NULL) return false;
            g_remotes = grown;
            g_capacity = capacity;
        }
        char *copy = strdup(url);
        if (copy == NULL) return false;
        at = place >= 0 ? place : g_count++;
        g_remotes[at] = (Remote){.hash = hash, .url = copy, .root = root};
    }
    SDL_snprintf(out, size, "net:%d", at);
    return true;
}

static Remote *remote_at(const char *path) {
    if (path == NULL || strncmp(path, "net:", 4) != 0) return NULL;
    int at = atoi(path + 4);
    return at >= 0 && at < g_count && g_remotes[at].url != NULL ? &g_remotes[at] : NULL;
}

/* "https://a.example" covers its own addresses, and not those of "https://a.example.org". */
static bool covers(const char *address, const char *url) {
    size_t length = strlen(address);
    if (strncmp(address, url, length) != 0) return false;
    return address[length - 1] == '/' || url[length] == '\0' || strchr("/?#", url[length]) != NULL;
}

/* The longest address wins. */
static const Server *server_of(KuiApp root, const char *url) {
    const Server *best = NULL;
    for (int i = 0; i < g_server_count; i++) {
        const Server *s = &g_servers[i];
        if (s->root == root && covers(s->address, url) && (best == NULL || strlen(s->address) > strlen(best->address))) best = s;
    }
    return best;
}

static void server_drop(int at) {
    free(g_servers[at].address);
    free(g_servers[at].headers);
    free(g_servers[at].certificate);
    g_servers[at] = g_servers[--g_server_count];
}

void kui_image_server(KuiApp handle, const char *address, const char *headers, const char *certificate) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || !kui_web_address(address)) return;
    KuiApp root = kui_window_first(app)->handle;
    if (headers == NULL) headers = "";
    if (certificate == NULL) certificate = "";
    for (int i = 0; i < g_server_count; i++) {
        if (g_servers[i].root != root || strcmp(g_servers[i].address, address) != 0) continue;
        if (strcmp(g_servers[i].headers, headers) == 0 && strcmp(g_servers[i].certificate, certificate) == 0) return;
        server_drop(i);
        break;
    }
    if (headers[0] != '\0' || certificate[0] != '\0') {
        Server *grown = realloc(g_servers, (size_t)(g_server_count + 1) * sizeof(*grown));
        if (grown == NULL) return;
        g_servers = grown;
        Server made = {root, strdup(address), strdup(headers), strdup(certificate)};
        if (made.address == NULL || made.headers == NULL || made.certificate == NULL) {
            free(made.address);
            free(made.headers);
            free(made.certificate);
            return;
        }
        g_servers[g_server_count++] = made;
    }
    /* What the server refused before may come now. */
    for (int i = 0; i < g_count; i++) {
        if (g_remotes[i].url == NULL || g_remotes[i].root != root || !covers(address, g_remotes[i].url)) continue;
        g_remotes[i].retry_at = 0;
        g_remotes[i].told = false;
    }
    kui_wake(handle);
}

unsigned kui_remote_version(const char *path) {
    const Remote *r = remote_at(path);
    return r != NULL ? r->version : 0;
}

bool kui_remote_file(KuiAppRec *app, const char *path, bool wanted, const char **file, bool *loading) {
    if (path == NULL || strncmp(path, "net:", 4) != 0) return false;
    *file = NULL;
    *loading = false;
    Remote *r = remote_at(path);
    Uint64 now = clock_of(app);
    if (r == NULL || !remote_place(r, now)) return true;
    /* Someone may have emptied the folder, and the cleaner may have needed the space. */
    if (r->have && now >= r->checked_at + 1000) {
        r->checked_at = now;
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(r->file, &info)) {
            r->have = false;
            r->retry_at = 0;
        }
    }
    if (r->have) *file = r->file;
    if (!wanted) return true;
    bool appears = r->app != app->handle || r->frame + 1 < app->frame;
    if (r->state != REMOTE_LOADING) r->app = app->handle;
    r->frame = app->frame;
    r->asked_at = now;
    if (r->state == REMOTE_IDLE && now >= r->retry_at && (!r->have || (appears && now >= r->fresh_until))) r->state = REMOTE_WANTED;
    *loading = !r->have && r->state != REMOTE_IDLE;
    return true;
}

const char *kui_remote_ready(const char *url) {
    for (int i = 0; i < g_count; i++)
        if (g_remotes[i].url != NULL && g_remotes[i].have && strcmp(g_remotes[i].url, url) == 0) return g_remotes[i].file;
    return NULL;
}

bool kui_image_ready(KuiApp handle, const char *path) {
    KuiAppRec *app = kui_internal_app(handle);
    char key[32];
    if (app == NULL || !kui_web_address(path)) return true;
    const Remote *r = kui_remote_key(app, path, key, sizeof(key)) ? remote_at(key) : NULL;
    return r != NULL && r->have;
}

/* ---- answers ---- */

static Uint32 SDLCALL wake_due(void *data, SDL_TimerID timer, Uint32 interval) {
    (void)timer, (void)interval;
    SDL_SetAtomicInt(&g_timer_fired, 1);
    kui_wake((KuiApp)(uintptr_t)data);
    return 0;
}

static void wake_at(KuiApp app, Uint64 at) {
    if (SDL_SetAtomicInt(&g_timer_fired, 0) != 0) g_timer = 0;
    if (g_timer != 0) {
        if (g_timer_at <= at) return;
        SDL_RemoveTimer(g_timer);
    }
    Uint64 now = SDL_GetTicks();
    g_timer_at = at;
    g_timer = SDL_AddTimer(at > now ? (Uint32)(at - now) : 1, wake_due, (void *)(uintptr_t)app);
}

static void window_changed(KuiAppRec *app, const char *file) {
    kui_image_invalidate(app, file);
    app->texture_epoch++;
    kui_wake(app->handle);
}

/* How long the server lets the picture be kept, in seconds; -1 when this run may not leave it behind. */
static int allowed_age(const Remote *r) {
    char rule[256];
    int length = 0;
    for (int byte; length < (int)sizeof(rule) - 1 && (byte = kui_http_header_byte(r->app, r->request, "Cache-Control", length)) >= 0; length++) rule[length] = (char)byte;
    rule[length] = '\0';
    if (SDL_strcasestr(rule, "no-store") != NULL) return -1;
    if (SDL_strcasestr(rule, "no-cache") != NULL) return 0;
    const char *age = SDL_strcasestr(rule, "max-age=");
    if (age == NULL) return REMOTE_DAY;
    long seconds = strtol(age + 8, NULL, 10);
    return (int)SDL_clamp(seconds, 0, 365 * REMOTE_DAY);
}

static void remote_answered(KuiAppRec *app, Remote *r, int status) {
    r->state = REMOTE_IDLE;
    int width = 0, height = 0;
    bool came = status >= 200 && status < 300;
    bool good = came && (kui_picture_size(r->part, &width, &height) || kui_platform_image_size(r->part, &width, &height));
    if (good) {
        int age = allowed_age(r);
        date_file(r->part, time(NULL) + SDL_max(age, 0));
        SDL_RemovePath(age < 0 ? r->shared : r->own);
        r->file = age < 0 ? r->own : r->shared;
        good = SDL_RenamePath(r->part, r->file);
        r->fresh_until = clock_of(app) + SDL_max((Uint64)SDL_max(age, 0) * 1000, REMOTE_FRESH_MS);
    }
    kui_http_free(r->app, r->request);
    r->request = 0;
    if (good) {
        r->have = true;
        r->version++;
        r->tries = 0;
        r->told = false;
        KuiAppRec *first = kui_window_first(app);
        window_changed(first, r->file);
        for (KuiAppRec *w = kui_window_owned(first, NULL); w != NULL; w = kui_window_owned(first, w)) window_changed(w, r->file);
        return;
    }
    SDL_RemovePath(r->part);
    r->comes_back = status == 0 || status == 408 || status == 425 || status == 429 || status >= 500;
    Uint64 pause = r->comes_back ? (Uint64)REMOTE_RETRY_MS << SDL_min(r->tries, 6) : REMOTE_RETRY_MOST_MS;
    r->retry_at = clock_of(app) + SDL_min(pause, REMOTE_RETRY_MOST_MS);
    r->tries++;
    if (r->told) return;
    r->told = true;
    /* What follows a question mark can be a password. */
    int shown = (int)strcspn(r->url, "?#");
    if (came) fprintf(stderr, "kui: %.*s is not a picture that the engine reads (a drawing in SVG belongs in svg)\n", shown, r->url);
    else if (status == 413) fprintf(stderr, "kui: %.*s is larger than %.0f MB\n", shown, r->url, KUI_PICTURE_LARGEST / 1024 / 1024);
    else if (status == 0) fprintf(stderr, "kui: %.*s did not answer\n", shown, r->url);
    else fprintf(stderr, "kui: %.*s answered %d\n", shown, r->url, status);
}

/* Before a frame: takes the pictures that have arrived. */
void kui_remote_take(KuiAppRec *app) {
    KuiApp root = g_count > 0 ? kui_window_first(app)->handle : 0;
    for (int i = 0; i < g_count; i++) {
        Remote *r = &g_remotes[i];
        if (r->state != REMOTE_LOADING || r->root != root) continue;
        if (kui_internal_app(r->app) == NULL) {
            /* Its window closed, and the request with it. Another window may still show the picture. */
            SDL_RemovePath(r->part);
            r->state = REMOTE_IDLE;
            r->app = 0;
            r->request = 0;
            continue;
        }
        int status = kui_http_status(r->app, r->request);
        if (status >= 0) remote_answered(app, r, status);
    }
}

/* After a frame: starts what it asked for. */
void kui_remote_start(KuiAppRec *app) {
    int loading = 0;
    for (int i = 0; i < g_count; i++) loading += g_remotes[i].state == REMOTE_LOADING;
    while (loading < REMOTE_AT_ONCE) {
        Remote *next = NULL;
        for (int i = 0; i < g_count; i++) {
            Remote *r = &g_remotes[i];
            if (r->state == REMOTE_WANTED && r->app == app->handle && (next == NULL || r->asked_at > next->asked_at)) next = r;
        }
        if (next == NULL) break;
        const Server *server = server_of(next->root, next->url);
        next->request = kui_http_picture(next->app, next->url, server != NULL ? server->headers : NULL, server != NULL ? server->certificate : NULL,
                                         next->part);
        next->state = next->request != 0 ? REMOTE_LOADING : REMOTE_IDLE;
        if (next->request == 0) next->retry_at = clock_of(app) + REMOTE_RETRY_MS;
        loading++;
    }
    /* The rest waits for the next frame, which asks again for what it still shows. */
    Uint64 now = clock_of(app), due = 0;
    for (int i = 0; i < g_count; i++) {
        Remote *r = &g_remotes[i];
        if (r->state == REMOTE_WANTED && r->app == app->handle) r->state = REMOTE_IDLE;
        if (r->state == REMOTE_IDLE && !r->have && r->comes_back && r->app == app->handle && r->frame == app->frame &&
            r->retry_at > now && (due == 0 || r->retry_at < due)) due = r->retry_at;
    }
    if (due != 0 && !app->headless) wake_at(app->handle, due);
}

void kui_remote_shutdown(KuiAppRec *app) {
    bool rest = false;
    for (int i = 0; i < g_count; i++) {
        Remote *r = &g_remotes[i];
        if (r->url != NULL && r->root != app->handle) rest = true;
        if (r->url == NULL || r->root != app->handle) continue;
        if (r->own != NULL) SDL_RemovePath(r->own);
        SDL_free(r->part);
        SDL_free(r->shared);
        SDL_free(r->own);
        free(r->url);
        *r = (Remote){0};
    }
    for (int i = g_server_count - 1; i >= 0; i--)
        if (g_servers[i].root == app->handle) server_drop(i);
    if (rest) return;
    free(g_servers);
    g_servers = NULL;
    g_server_count = 0;
    if (g_timer != 0) SDL_RemoveTimer(g_timer);
    g_timer = 0;
    SDL_SetAtomicInt(&g_timer_fired, 0);
    free(g_remotes);
    g_remotes = NULL;
    g_count = g_capacity = 0;
    SDL_free(g_folder);
    g_folder = NULL;
}
