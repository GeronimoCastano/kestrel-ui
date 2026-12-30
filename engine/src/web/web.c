/* A page of the web in a box of the app, drawn by the web view of the system: WKWebView on Apple platforms,
 * WebView2 on Windows, WebView on Android and WebKitGTK on Linux. Each is opened at run time by the first
 * page, so an app without one carries nothing.
 *
 * The view of the system lies above everything that the app draws. While a dialog, a menu or anything else
 * of the app covers the page, a picture of the page, the image "web:<id>", takes the place of the view. */
#include "web.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MOST_PAGES 8
/* A page that does not give its picture in this time disappears under a dialog without one. */
#define SHOT_MS 150
/* How long a frame of a headless run waits for a page. */
#define LOAD_MS 8000

typedef struct Page {
    int id;
    KuiApp app;
    int msg;
    void *system;
    KuiWebNow now;
    bool pretend; /* a headless run has no web */
    bool told;
    char key[KUI_KEY_CAP];
    bool shown, covered, focused;
    int waited_load; /* the load that a headless frame has waited for */
    Uint64 covered_at; /* in a headless run, when it last asked for a picture */
    bool shot_wanted;
    bool offered; /* a frame had the chance to draw the picture */
    /* The newest picture, until the next frame uploads it. */
    unsigned char *pixels;
    size_t capacity;
    int width, height;
    bool bgra, fresh;
    KuiLiveTexture picture;
    float box[4];
} Page;

static Page g_pages[MOST_PAGES];
static SDL_Mutex *g_lock; /* guards `now`, `told` and the picture */
static int g_next = 1;

static Page *find(int id) {
    for (int i = 0; id > 0 && i < MOST_PAGES; i++) if (g_pages[i].id == id) return &g_pages[i];
    return NULL;
}

/* The host of an address, in lower case, or false when it has none. */
static bool host_of(const char *address, char *host, size_t size) {
    const char *start = strstr(address, "://");
    if (start == NULL) return false;
    start += 3;
    size_t length = strcspn(start, "/\\?#");
    for (size_t i = length; i > 0; i--) if (start[i - 1] == '@') { start += i; length -= i; break; }
    if (length > 0 && start[0] == '[') { const char *end = memchr(start, ']', length); length = end != NULL ? (size_t)(end - start) + 1 : 0; }
    else { const char *port = memchr(start, ':', length); if (port != NULL) length = (size_t)(port - start); }
    if (length == 0 || length >= size) return false;
    for (size_t i = 0; i < length; i++) host[i] = (char)SDL_tolower((unsigned char)start[i]);
    host[length] = '\0';
    return true;
}

static bool here(const char *host) {
    return strcmp(host, "localhost") == 0 || strcmp(host, "127.0.0.1") == 0 || strcmp(host, "[::1]") == 0;
}

/* https, or http to this computer. */
static bool secure(const char *address) {
    char host[256];
    if (!host_of(address, host, sizeof(host))) return false;
    if (SDL_strncasecmp(address, "https://", 8) == 0) return true;
    return SDL_strncasecmp(address, "http://", 7) == 0 && here(host);
}

bool kui_web_stays(const char *sites, const char *address, bool *opens) {
    char host[256];
    *opens = false;
    if (SDL_strncasecmp(address, "about:", 6) == 0) return true;
    if (SDL_strncasecmp(address, "mailto:", 7) == 0 || SDL_strncasecmp(address, "tel:", 4) == 0) { *opens = true; return false; }
    bool web = SDL_strncasecmp(address, "https://", 8) == 0 || SDL_strncasecmp(address, "http://", 7) == 0;
    if (!web || !host_of(address, host, sizeof(host))) return false;
    *opens = true;
    if (!secure(address)) return false;
    size_t length = strlen(host);
    for (const char *at = sites; at != NULL && *at != '\0';) {
        size_t size = strcspn(at, "\n");
        if (size == 1 && *at == '*') return true;
        /* The site itself, or a name under it. */
        if (size > 0 && length >= size && SDL_strncasecmp(host + length - size, at, size) == 0 &&
            (length == size || (host[length - size - 1] == '.' && host[0] != '['))) return true;
        at += size + (at[size] == '\n');
    }
    return false;
}

void kui_web_leave(const char *address) { SDL_OpenURL(address); }

void kui_web_tell(int id, const KuiWebNow *now) {
    KuiApp app = 0;
    SDL_LockMutex(g_lock);
    Page *p = find(id);
    if (p != NULL && now->load == p->now.load && memcmp(&p->now, now, sizeof(*now)) != 0) { p->now = *now; p->told = false; app = p->app; }
    SDL_UnlockMutex(g_lock);
    if (app != 0) kui_wake(app);
}

void kui_web_shot(int id, int width, int height, size_t stride, bool bgra, const unsigned char *pixels) {
    KuiApp app = 0;
    SDL_LockMutex(g_lock);
    Page *p = find(id);
    size_t need = width > 0 && height > 0 ? (size_t)width * (size_t)height * 4 : 0;
    if (p != NULL && need > 0) {
        if (need > p->capacity) {
            unsigned char *more = realloc(p->pixels, need);
            if (more != NULL) { p->pixels = more; p->capacity = need; }
        }
        if (need <= p->capacity) {
            for (int y = 0; y < height; y++) memcpy(p->pixels + (size_t)y * (size_t)width * 4, pixels + (size_t)y * stride, (size_t)width * 4);
            p->width = width;
            p->height = height;
            p->bgra = bgra;
            p->fresh = true;
            p->offered = false;
            app = p->app;
        }
    }
    SDL_UnlockMutex(g_lock);
    if (app != 0) kui_wake(app);
}

static void fail(Page *p, const char *why) {
    p->now.state = KUI_WEB_FAILED;
    SDL_strlcpy(p->now.problem, why, sizeof(p->now.problem));
    p->told = false;
}

int kui_web_open(KuiApp handle, const char *key, const char *sites, bool remembers, bool scripts, int msg) {
    KuiAppRec *app = kui_internal_app(handle);
    if (g_lock == NULL) g_lock = SDL_CreateMutex();
    if (app == NULL || key == NULL || g_lock == NULL) return 0;
    Page *p = NULL;
    for (int i = 0; p == NULL && i < MOST_PAGES; i++) if (g_pages[i].id == 0) p = &g_pages[i];
    if (p == NULL) return 0;
    SDL_LockMutex(g_lock);
    memset(p, 0, sizeof(*p));
    p->id = g_next++;
    p->app = handle;
    p->msg = msg;
    SDL_strlcpy(p->key, key, sizeof(p->key));
    p->pretend = app->headless && getenv("KUI_WEB_LIVE") == NULL;
    SDL_UnlockMutex(g_lock);
    if (!p->pretend) {
        KuiWebStart start = {p->id, sites != NULL ? sites : "", remembers, scripts};
        char problem[256] = "";
        p->system = kui_web_system_open(app, &start, problem, sizeof(problem));
        if (p->system == NULL) fail(p, problem);
    }
    kui_wake(handle);
    return p->id;
}

static void close_page(Page *p) {
    if (p->system != NULL) kui_web_system_close(p->system);
    kui_live_texture_free(kui_internal_app(p->app), &p->picture);
    SDL_LockMutex(g_lock);
    free(p->pixels);
    memset(p, 0, sizeof(*p));
    SDL_UnlockMutex(g_lock);
}

void kui_web_close(int id) {
    Page *p = find(id);
    if (p != NULL) close_page(p);
}

void kui_web_abandon(KuiApp handle) {
    for (int i = 0; i < MOST_PAGES; i++) if (g_pages[i].id != 0 && g_pages[i].app == handle) close_page(&g_pages[i]);
}

void kui_web_forget_textures(KuiAppRec *app) {
    for (int i = 0; i < MOST_PAGES; i++)
        if (g_pages[i].id != 0 && kui_internal_app(g_pages[i].app) == app) kui_live_texture_free(app, &g_pages[i].picture);
}

static void begin(Page *p, const char *address) {
    SDL_LockMutex(g_lock);
    kui_web_begins(&p->now);
    if (p->pretend) p->now.state = KUI_WEB_READY;
    SDL_strlcpy(p->now.address, address, sizeof(p->now.address));
    p->told = false;
    SDL_UnlockMutex(g_lock);
    kui_wake(p->app);
}

void kui_web_go(int id, const char *address) {
    Page *p = find(id);
    if (p == NULL || address == NULL || (p->system == NULL && !p->pretend)) return;
    if (!secure(address)) {
        SDL_LockMutex(g_lock);
        fail(p, "The address must use https");
        SDL_UnlockMutex(g_lock);
        kui_wake(p->app);
        return;
    }
    begin(p, address);
    if (p->system != NULL) kui_web_system_go(p->system, address);
}

void kui_web_show(int id, const char *html) {
    Page *p = find(id);
    if (p == NULL || html == NULL || (p->system == NULL && !p->pretend)) return;
    begin(p, "");
    if (p->system != NULL) kui_web_system_show(p->system, html);
}

void kui_web_move(int id, int step) {
    Page *p = find(id);
    if (p != NULL && p->system != NULL) kui_web_system_move(p->system, step);
}

int kui_web_state(int id) { Page *p = find(id); return p != NULL ? p->now.state : KUI_WEB_FAILED; }
bool kui_web_can_move(int id, int step) { Page *p = find(id); return p != NULL && (step < 0 ? p->now.back : step > 0 && p->now.forward); }

static const char *text_of(int id, int what) {
    Page *p = find(id);
    return p == NULL ? "" : what == 0 ? p->now.title : what == 1 ? p->now.address : p->now.problem;
}

int kui_web_text_length(int id, int what) {
    if (g_lock != NULL) SDL_LockMutex(g_lock);
    int length = (int)strlen(text_of(id, what));
    if (g_lock != NULL) SDL_UnlockMutex(g_lock);
    return length;
}

int kui_web_text_byte(int id, int what, int index) {
    if (g_lock != NULL) SDL_LockMutex(g_lock);
    const char *text = text_of(id, what);
    int byte = index >= 0 && index < (int)strlen(text) ? (unsigned char)text[index] : 0;
    if (g_lock != NULL) SDL_UnlockMutex(g_lock);
    return byte;
}

/* Posts the app's message about a change. */
void kui_web_step(KuiAppRec *app) {
    kui_web_system_step();
    for (int i = 0; i < MOST_PAGES; i++) {
        Page *p = &g_pages[i];
        if (p->id == 0 || p->app != app->handle) continue;
        SDL_LockMutex(g_lock);
        bool told = p->told;
        p->told = true;
        SDL_UnlockMutex(g_lock);
        if (!told) kui_app_post(p->app, p->msg, (void *)(intptr_t)p->id);
    }
}

static void cross(float into[4], const float with[4]) {
    float right = fminf(into[0] + into[2], with[0] + with[2]), low = fminf(into[1] + into[3], with[1] + with[3]);
    into[0] = fmaxf(into[0], with[0]);
    into[1] = fmaxf(into[1], with[1]);
    into[2] = fmaxf(right - into[0], 0.0f);
    into[3] = fmaxf(low - into[1], 0.0f);
}

static bool under(KuiAppRec *app, int index, int ancestor) {
    while (index >= 0 && index != ancestor) index = app->nodes[index].parent;
    return index >= 0;
}

/* Whether the app draws something above the page. Nothing smaller than a finger's width covers one. */
static bool covered(KuiAppRec *app, int index, const KuiWebPlace *place) {
    const float *part = place->part, *box = place->box;
    int columns = (int)ceilf(part[2] / 28.0f), rows = (int)ceilf(part[3] / 28.0f);
    for (int row = 0; row <= rows; row++)
        for (int column = 0; column <= columns; column++) {
            float x = part[0] + 1.0f + (part[2] - 2.0f) * (float)column / (float)columns;
            float y = part[1] + 1.0f + (part[3] - 2.0f) * (float)row / (float)rows;
            /* Outside a round corner the pointer meets what lies behind the page. */
            float dx = fmaxf(place->radius - fminf(x - box[0], box[0] + box[2] - x), 0.0f);
            float dy = fmaxf(place->radius - fminf(y - box[1], box[1] + box[3] - y), 0.0f);
            if (dx * dx + dy * dy >= place->radius * place->radius && place->radius > 0.0f) continue;
            int top = kui_hover_test(app, x, y);
            if (top >= 0 && !under(app, top, index) && !under(app, index, top)) return true;
        }
    return false;
}

/* Puts each page where its box is. The frame calls it after it has drawn. */
void kui_web_place(KuiAppRec *app) {
    for (int i = 0; i < MOST_PAGES; i++) {
        Page *p = &g_pages[i];
        if (p->id == 0 || p->app != app->handle || p->system == NULL) continue;
        int index = kui_node_index(app, p->key);
        /* The keyboard belongs to a field of the app or to the page, whichever got it last. */
        bool focused = kui_web_system_focused(p->system);
        if (focused && app->focused >= 0) {
            if (p->focused) { kui_web_system_blur(p->system); focused = false; }
            else kui_press_focus(app, -1);
        }
        p->focused = focused;
        KuiWebPlace place = {0};
        bool there = index >= 0 && !app->nodes[index].hidden && p->now.state != KUI_WEB_FAILED;
        if (there) {
            const KuiNodeRec *node = &app->nodes[index];
            double frame[4] = {node->x, node->y, node->w, node->h};
            if (!kui_transform_is_identity(node->transform)) kui_transform_rect(node->transform, frame);
            for (int k = 0; k < 4; k++) place.box[k] = place.part[k] = (float)frame[k];
            cross(place.part, (float[4]){0.0f, 0.0f, (float)app->width, (float)app->height});
            for (int up = node->parent; up >= 0; up = app->nodes[up].parent) {
                const KuiNodeRec *over = &app->nodes[up];
                if (over->clip) cross(place.part, (float[4]){(float)over->x, (float)over->y, (float)over->w, (float)over->h});
            }
            place.radius = (float)node->style.radius[0];
            memcpy(p->box, place.box, sizeof(p->box));
            there = place.part[2] >= 1.0f && place.part[3] >= 1.0f;
        }
        if (KUI_WEB_PAINTS) {
            place.shown = there;
            p->offered = true;
            p->shown = false;
            kui_web_system_place(p->system, &place);
            continue;
        }
        if (app->headless) {
            /* Nobody sees the window, and a snapshot reads what the app draws: the picture stands for the page. */
            Uint64 now = SDL_GetTicks();
            place.shown = there;
            p->shown = false;
            p->offered = true;
            kui_web_system_place(p->system, &place);
            /* As with other pictures, the frame waits for a page that is new. */
            bool fresh_load = there && p->now.load != p->waited_load;
            while (fresh_load && p->now.state == KUI_WEB_LOADING && SDL_GetTicks() - now < LOAD_MS) {
                SDL_PumpEvents();
                SDL_Delay(4);
            }
            if (there && p->now.drawn && (fresh_load || now - p->covered_at >= SHOT_MS)) {
                p->covered_at = now;
                kui_web_system_shoot(p->system);
                while (fresh_load && !p->fresh && SDL_GetTicks() - now < LOAD_MS + 1000) {
                    SDL_PumpEvents();
                    SDL_Delay(4);
                }
            }
            if (there) p->waited_load = p->now.load;
            continue;
        }
        p->offered = true;
        bool hides = there && covered(app, index, &place);
        if (hides && !p->covered) {
            p->covered_at = SDL_GetTicks();
            p->shot_wanted = p->shown;
            if (p->shown) kui_web_system_shoot(p->system);
        }
        p->covered = hides;
        bool waits = hides && p->shot_wanted && !p->fresh && SDL_GetTicks() - p->covered_at < SHOT_MS;
        place.shown = there && p->now.drawn && (!hides || waits);
        p->shown = place.shown;
        kui_web_system_place(p->system, &place);
    }
}

/* The time until a covered page disappears without its picture, or -1. */
double kui_web_wait_ms(KuiAppRec *app) {
    double least = -1.0;
    for (int i = 0; i < MOST_PAGES; i++) {
        const Page *p = &g_pages[i];
        if (p->id == 0 || p->app != app->handle || !p->covered || !p->shown) continue;
        double left = fmax(SHOT_MS - (double)(SDL_GetTicks() - p->covered_at), 0.0);
        if (least < 0.0 || left < least) least = left;
    }
    return least;
}

/* Whether a frame has something of a page to change: a new picture, or the end of that wait. */
bool kui_web_due(KuiAppRec *app) {
    for (int i = 0; i < MOST_PAGES; i++)
        if (g_pages[i].id != 0 && g_pages[i].app == app->handle && g_pages[i].fresh && !g_pages[i].offered) return true;
    return kui_web_wait_ms(app) == 0.0;
}

/* The size of the image "web:<id>" is that of its box, so it never changes the layout. */
bool kui_web_image_name(const char *name) { return strncmp(name, "web:", 4) == 0; }

SDL_GPUTexture *kui_web_image(KuiAppRec *app, const char *name, int *width, int *height) {
    Page *p = find(atoi(name + 4));
    if (p == NULL) return NULL;
    if (p->fresh) {
        SDL_LockMutex(g_lock);
        bool swap = p->bgra && kui_live_texture_soft(app);
        unsigned char *to = kui_live_texture_begin(app, &p->picture, p->width, p->height, p->bgra);
        if (to != NULL) {
            memcpy(to, p->pixels, (size_t)p->width * (size_t)p->height * 4);
            if (swap) for (size_t k = 0; k < (size_t)p->width * (size_t)p->height; k++) {
                unsigned char blue = to[k * 4];
                to[k * 4] = to[k * 4 + 2];
                to[k * 4 + 2] = blue;
            }
            kui_live_texture_end(app, &p->picture);
        }
        p->fresh = false;
        p->shot_wanted = false;
        SDL_UnlockMutex(g_lock);
    }
    *width = p->picture.width;
    *height = p->picture.height;
    return p->picture.texture;
}

static Page *painted_under(KuiAppRec *app, double x, double y) {
    int top = KUI_WEB_PAINTS ? kui_hover_test(app, x, y) : -1;
    for (int i = 0; top >= 0 && i < MOST_PAGES; i++) {
        Page *p = &g_pages[i];
        if (p->id == 0 || p->system == NULL || p->app != app->handle) continue;
        int index = kui_node_index(app, p->key);
        if (index >= 0 && under(app, top, index)) return p;
    }
    return NULL;
}

/* The cursor for a page that the app draws itself, or -1. */
int kui_web_cursor(KuiAppRec *app) {
    Page *p = painted_under(app, app->pointer_x, app->pointer_y);
    return p != NULL ? kui_web_system_cursor(p->system) : -1;
}

/* Whether a page has the keyboard. */
bool kui_web_types(KuiAppRec *app) {
    for (int i = 0; i < MOST_PAGES; i++)
        if (g_pages[i].system != NULL && g_pages[i].app == app->handle && kui_web_system_focused(g_pages[i].system)) return true;
    return false;
}

/* Keys belong to a page that has the keyboard, and a press beside it gives them back to the app. */
bool kui_web_takes(KuiAppRec *app, const SDL_Event *event) {
    /* Back is for the app, also while the person types in a page: the app knows what lies behind the page. */
    if ((event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) && event->key.key == SDLK_AC_BACK) return false;
    if ((event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_MOUSE_BUTTON_UP) &&
        event->button.button == SDL_BUTTON_X1) return false;
    bool keys = event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP || event->type == SDL_EVENT_TEXT_INPUT ||
                event->type == SDL_EVENT_TEXT_EDITING;
    /* A finger on a page goes to the page, so one that comes here is beside it. */
    if (event->type == SDL_EVENT_FINGER_DOWN)
        for (int i = 0; i < MOST_PAGES; i++) if (g_pages[i].system != NULL) kui_web_system_blur(g_pages[i].system);
    bool press = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    bool pointer = press || event->type == SDL_EVENT_MOUSE_BUTTON_UP || event->type == SDL_EVENT_MOUSE_MOTION ||
                   event->type == SDL_EVENT_MOUSE_WHEEL;
    if (!keys && !pointer) return false;
    for (int i = 0; i < MOST_PAGES; i++) {
        Page *p = &g_pages[i];
        if (p->id == 0 || p->system == NULL || p->app != app->handle) continue;
        if (keys) {
            if (!kui_web_system_focused(p->system)) continue;
            if (KUI_WEB_PAINTS) kui_web_system_input(p->system, event, 0.0f, 0.0f);
            return true;
        }
        float x = event->type == SDL_EVENT_MOUSE_MOTION ? event->motion.x : event->type == SDL_EVENT_MOUSE_WHEEL ? event->wheel.mouse_x : event->button.x;
        float y = event->type == SDL_EVENT_MOUSE_MOTION ? event->motion.y : event->type == SDL_EVENT_MOUSE_WHEEL ? event->wheel.mouse_y : event->button.y;
        bool on = painted_under(app, x, y) == p;
        if (press && !on && kui_web_system_focused(p->system)) kui_web_system_blur(p->system);
        if (!KUI_WEB_PAINTS) continue;
        if (on || event->type == SDL_EVENT_MOUSE_BUTTON_UP || event->type == SDL_EVENT_MOUSE_MOTION)
            kui_web_system_input(p->system, event, x - p->box[0], y - p->box[1]);
        /* The app still hears of the pointer's moves, for its own hover. */
        if (on && event->type != SDL_EVENT_MOUSE_MOTION) return true;
    }
    return false;
}
