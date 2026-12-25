/* The web view on Linux: WebKitGTK, opened at run time, so no app gains a dependency and a computer without it
 * gets a message that says what to install. GTK has no way to put its view into a window of SDL, on Wayland
 * least of all. So the page draws into a window that never shows, the app draws its picture, and the pointer
 * and the keys that the app gets go to the page. */
#include "web.h"

#include <dlfcn.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* Values and the public shapes of GTK 3, GDK 3, GLib 2, cairo and WebKitGTK 4.1, which stay as they are. */
enum { MOTION = 3, PRESS = 4, PRESS_TWICE = 5, RELEASE = 7, KEY_PRESS = 8, KEY_RELEASE = 9, FOCUS_CHANGE = 12, SCROLL = 31, SCROLL_SMOOTH = 4 };
enum { HELD_SHIFT = 1 << 0, HELD_CTRL = 1 << 2, HELD_ALT = 1 << 3, HELD_LEFT = 1 << 8 };
enum { DECIDE_PAGE = 0, DECIDE_WINDOW = 1, DECIDE_ANSWER = 2, LINK_CLICKED = 0 };
enum { LOAD_STARTED = 0, LOAD_COMMITTED = 2, LOAD_FINISHED = 3, CAIRO_RGB24 = 1, COOKIES_SQLITE = 1 };
typedef struct { int type; void *window; signed char sent; uint32_t time; double x, y, *axes; unsigned state; short hint; void *device; double root_x, root_y; } Motion;
typedef struct { int type; void *window; signed char sent; uint32_t time; double x, y, *axes; unsigned state, button; void *device; double root_x, root_y; } Button;
typedef struct { int type; void *window; signed char sent; uint32_t time; double x, y; unsigned state; int direction; void *device; double root_x, root_y, dx, dy; unsigned stop : 1; } Wheel;
typedef struct { int type; void *window; signed char sent; uint32_t time; unsigned state, value; int length; char *text; uint16_t code; uint8_t group; unsigned modifier : 1; } Key;
typedef struct { int type; void *window; signed char sent; int16_t in; } Focus;
typedef struct { unsigned code; int group, level; } KeyPlace;
typedef struct { uint32_t domain; int code; char *message; } Problem;

static struct {
    bool tried, ready;
    const char *problem;
#define CALLS(X) \
    X(void, gtk_disable_setlocale, (void)) X(int, gtk_init_check, (int *, char ***)) X(void *, gtk_offscreen_window_new, (void)) \
    X(void *, gtk_offscreen_window_get_surface, (void *)) X(void, gtk_container_add, (void *, void *)) \
    X(void, gtk_widget_set_size_request, (void *, int, int)) X(void, gtk_window_resize, (void *, int, int)) \
    X(void, gtk_widget_show_all, (void *)) X(void, gtk_widget_hide, (void *)) X(void, gtk_widget_destroy, (void *)) \
    X(void, gtk_widget_grab_focus, (void *)) X(void *, gtk_widget_get_window, (void *)) X(int, gtk_widget_event, (void *, void *)) \
    X(int, gtk_widget_send_focus_change, (void *, void *)) X(void, gtk_main_do_event, (void *)) \
    X(int, gtk_widget_get_allocated_width, (void *)) X(int, gtk_widget_get_allocated_height, (void *)) \
    X(void *, gdk_event_new, (int)) X(void, gdk_event_free, (void *)) X(void, gdk_event_set_device, (void *, void *)) \
    X(void *, gdk_display_get_default, (void)) X(void *, gdk_display_get_default_seat, (void *)) X(void *, gdk_seat_get_pointer, (void *)) \
    X(void *, gdk_seat_get_keyboard, (void *)) X(unsigned, gdk_unicode_to_keyval, (uint32_t)) \
    X(void *, gdk_keymap_get_for_display, (void *)) X(int, gdk_keymap_get_entries_for_keyval, (void *, unsigned, KeyPlace **, int *)) \
    X(void, g_free, (void *)) \
    X(void *, cairo_image_surface_create_for_data, (unsigned char *, int, int, int, int)) X(void *, cairo_create, (void *)) \
    X(void, cairo_set_source_surface, (void *, void *, double, double)) X(void, cairo_paint, (void *)) X(void, cairo_destroy, (void *)) \
    X(void, cairo_surface_destroy, (void *)) \
    X(void *, g_object_ref, (void *)) X(void, g_object_unref, (void *)) X(void, g_object_set, (void *, const char *, ...)) \
    X(unsigned long, g_signal_connect_data, (void *, const char *, void *, void *, void *, int)) \
    X(unsigned, g_signal_handlers_disconnect_matched, (void *, int, unsigned, uint32_t, void *, void *, void *)) \
    X(void *, g_main_context_default, (void)) X(int, g_main_context_iteration, (void *, int)) X(void, g_main_context_wakeup, (void *)) \
    X(int, g_main_context_acquire, (void *)) X(void, g_main_context_release, (void *)) X(int, g_main_context_prepare, (void *, int *)) \
    X(int, g_main_context_query, (void *, int, int *, struct pollfd *, int)) \
    X(void *, webkit_web_context_new_ephemeral, (void)) X(void *, webkit_website_data_manager_new, (const char *, ...)) \
    X(void *, webkit_web_context_new_with_website_data_manager, (void *)) X(void *, webkit_web_context_get_cookie_manager, (void *)) \
    X(void, webkit_cookie_manager_set_persistent_storage, (void *, const char *, int)) X(void, webkit_web_context_set_sandbox_enabled, (void *, int)) \
    X(void *, webkit_web_view_new_with_context, (void *)) X(void *, webkit_web_view_get_settings, (void *)) \
    X(void, webkit_web_view_load_uri, (void *, const char *)) X(void, webkit_web_view_load_html, (void *, const char *, const char *)) \
    X(void, webkit_web_view_go_back, (void *)) X(void, webkit_web_view_go_forward, (void *)) X(void, webkit_web_view_reload, (void *)) \
    X(void, webkit_web_view_stop_loading, (void *)) X(int, webkit_web_view_can_go_back, (void *)) X(int, webkit_web_view_can_go_forward, (void *)) \
    X(const char *, webkit_web_view_get_title, (void *)) X(const char *, webkit_web_view_get_uri, (void *)) \
    X(void, webkit_web_view_set_zoom_level, (void *, double)) \
    X(void, webkit_web_view_execute_editing_command_with_argument, (void *, const char *, const char *)) \
    X(void *, webkit_navigation_policy_decision_get_navigation_action, (void *)) X(void *, webkit_navigation_action_get_request, (void *)) \
    X(int, webkit_navigation_action_get_navigation_type, (void *)) X(int, webkit_navigation_action_is_user_gesture, (void *)) \
    X(const char *, webkit_uri_request_get_uri, (void *)) X(void *, webkit_response_policy_decision_get_request, (void *)) \
    X(int, webkit_response_policy_decision_is_mime_type_supported, (void *)) \
    X(int, webkit_response_policy_decision_is_main_frame_main_resource, (void *)) \
    X(void, webkit_policy_decision_ignore, (void *)) X(void, webkit_policy_decision_use, (void *)) X(void, webkit_permission_request_deny, (void *)) \
    X(int, webkit_hit_test_result_context_is_link, (void *)) X(int, webkit_hit_test_result_context_is_editable, (void *)) \
    X(void, webkit_option_menu_close, (void *)) X(uint32_t, webkit_network_error_quark, (void)) X(uint32_t, webkit_policy_error_quark, (void))
#define X(result, name, shape) result (*name) shape;
    CALLS(X)
#undef X
} gtk;

typedef struct LinuxPage {
    KuiAppRec *app;
    int id;
    char *sites;
    void *window, *context, *view;
    KuiWebNow now;
    bool asked, committed, dirty, shown, focused;
    int cursor;
    int width, height; /* pixels */
    float scale;
    unsigned char *pixels;
    size_t capacity;
    struct LinuxPage *next;
} LinuxPage;

static LinuxPage *g_first;

/* GLib's loop runs on the thread of the app, one turn per event. This thread sleeps on what the loop waits for
 * and wakes the app, so an app with a still page uses no processor. */
static struct {
    pthread_mutex_t lock;
    pthread_cond_t armed;
    struct pollfd files[64];
    int count, timeout;
    bool waits, started;
    KuiApp app;
} g_watch = {.lock = PTHREAD_MUTEX_INITIALIZER, .armed = PTHREAD_COND_INITIALIZER};

static void *watch(void *unused) {
    (void)unused;
    struct pollfd files[64];
    for (;;) {
        pthread_mutex_lock(&g_watch.lock);
        while (!g_watch.waits) pthread_cond_wait(&g_watch.armed, &g_watch.lock);
        int count = g_watch.count, timeout = g_watch.timeout;
        memcpy(files, g_watch.files, sizeof(struct pollfd) * (size_t)count);
        pthread_mutex_unlock(&g_watch.lock);
        poll(files, (nfds_t)count, timeout);
        pthread_mutex_lock(&g_watch.lock);
        g_watch.waits = false;
        KuiApp app = g_watch.app;
        pthread_mutex_unlock(&g_watch.lock);
        if (app != 0) kui_wake(app);
    }
    return NULL;
}

static void grab(LinuxPage *p) {
    void *surface = gtk.gtk_offscreen_window_get_surface(p->window);
    int width = gtk.gtk_widget_get_allocated_width(p->window), height = gtk.gtk_widget_get_allocated_height(p->window);
    size_t need = width > 0 && height > 0 ? (size_t)width * (size_t)height * 4 : 0;
    if (surface == NULL || need == 0) return;
    if (need > p->capacity) {
        unsigned char *more = realloc(p->pixels, need);
        if (more == NULL) return;
        p->pixels = more;
        p->capacity = need;
    }
    void *image = gtk.cairo_image_surface_create_for_data(p->pixels, CAIRO_RGB24, width, height, width * 4);
    void *pen = gtk.cairo_create(image);
    gtk.cairo_set_source_surface(pen, surface, 0.0, 0.0);
    gtk.cairo_paint(pen);
    gtk.cairo_destroy(pen);
    gtk.cairo_surface_destroy(image);
    /* The fourth byte of this format holds nothing. */
    for (size_t i = 3; i < need; i += 4) p->pixels[i] = 0xFF;
    kui_web_shot(p->id, width, height, (size_t)width * 4, true, p->pixels);
}

void kui_web_system_step(void) {
    if (g_first == NULL) return;
    pthread_mutex_lock(&g_watch.lock);
    bool waits = g_watch.waits;
    pthread_mutex_unlock(&g_watch.lock);
    if (waits) return;
    void *loop = gtk.g_main_context_default();
    /* A busy page must not hold the app: the rest waits for the next turn. */
    for (int i = 0; i < 64 && gtk.g_main_context_iteration(loop, 0); i++) {}
    for (LinuxPage *p = g_first; p != NULL; p = p->next)
        if (p->dirty && p->shown && p->now.drawn) { p->dirty = false; grab(p); }
    if (!gtk.g_main_context_acquire(loop)) return;
    int priority = 0, timeout = -1;
    bool now = gtk.g_main_context_prepare(loop, &priority) != 0;
    pthread_mutex_lock(&g_watch.lock);
    int count = gtk.g_main_context_query(loop, priority, &timeout, g_watch.files, 64);
    g_watch.count = count < 64 ? count : 64;
    g_watch.timeout = now ? 0 : count > 64 ? 10 : timeout;
    g_watch.app = g_first != NULL ? g_first->app->handle : 0;
    g_watch.waits = true;
    pthread_cond_signal(&g_watch.armed);
    pthread_mutex_unlock(&g_watch.lock);
    gtk.g_main_context_release(loop);
}

/* A call from here may have given the loop something to do. */
static void stir(void) { gtk.g_main_context_wakeup(gtk.g_main_context_default()); }

static void copy_text(char *to, size_t size, const char *from) { SDL_utf8strlcpy(to, from != NULL ? from : "", size); }

static void tell(LinuxPage *p) {
    p->now.back = gtk.webkit_web_view_can_go_back(p->view);
    p->now.forward = gtk.webkit_web_view_can_go_forward(p->view);
    copy_text(p->now.title, sizeof(p->now.title), gtk.webkit_web_view_get_title(p->view));
    const char *address = gtk.webkit_web_view_get_uri(p->view);
    if (address != NULL) copy_text(p->now.address, sizeof(p->now.address), strncmp(address, "about:", 6) == 0 ? "" : address);
    kui_web_tell(p->id, &p->now);
}

static void fail(LinuxPage *p, const char *why) {
    p->now.state = KUI_WEB_FAILED;
    copy_text(p->now.problem, sizeof(p->now.problem), why);
    tell(p);
}

static void strayed(LinuxPage *p, const char *address) {
    char why[256];
    const char *host = strstr(address, "://");
    host = host != NULL ? host + 3 : "another address";
    snprintf(why, sizeof(why), "The page went on to %.*s, which is not among its sites", (int)strcspn(host, "/?#"), host);
    fail(p, why);
}

static int decide(void *view, void *decision, int kind, LinuxPage *p) {
    (void)view;
    bool opens = false;
    if (kind == DECIDE_ANSWER) {
        const char *address = gtk.webkit_uri_request_get_uri(gtk.webkit_response_policy_decision_get_request(decision));
        bool page = gtk.webkit_response_policy_decision_is_main_frame_main_resource(decision);
        if (address == NULL) return 0;
        /* A page may have moved by itself. Its frames follow its own rules. */
        if (page && !kui_web_stays(p->sites, address, &opens)) {
            gtk.webkit_policy_decision_ignore(decision);
            strayed(p, address);
            return 1;
        }
        if (gtk.webkit_response_policy_decision_is_mime_type_supported(decision)) return 0;
        gtk.webkit_policy_decision_ignore(decision);
        /* A file to download is for the person's browser, which has a place for it. */
        if (page && strncmp(address, "https://", 8) == 0) kui_web_leave(address);
        return 1;
    }
    void *action = gtk.webkit_navigation_policy_decision_get_navigation_action(decision);
    const char *address = gtk.webkit_uri_request_get_uri(gtk.webkit_navigation_action_get_request(action));
    bool clicked = gtk.webkit_navigation_action_is_user_gesture(action) &&
                   gtk.webkit_navigation_action_get_navigation_type(action) == LINK_CLICKED;
    if (address == NULL) return 0;
    bool stays = kui_web_stays(p->sites, address, &opens);
    if (kind == DECIDE_WINDOW) {
        gtk.webkit_policy_decision_ignore(decision);
        if (clicked && stays) gtk.webkit_web_view_load_uri(p->view, address);
        else if (clicked && opens) kui_web_leave(address);
        return 1;
    }
    if (stays || !clicked) return 0;
    /* Only a click opens the browser: a page must not do that by itself. */
    gtk.webkit_policy_decision_ignore(decision);
    if (opens) kui_web_leave(address);
    return 1;
}

static void loading(void *view, int event, LinuxPage *p) {
    (void)view;
    if (event == LOAD_STARTED) { p->committed = false; p->now.state = KUI_WEB_LOADING; p->now.problem[0] = '\0'; }
    if (event == LOAD_COMMITTED) { p->now.drawn = p->committed = true; p->asked = false; }
    /* A page that gives way to another one finishes too. */
    if (event == LOAD_FINISHED && p->committed && p->now.state == KUI_WEB_LOADING) p->now.state = KUI_WEB_READY;
    tell(p);
}

static int failed(void *view, int event, const char *address, Problem *problem, LinuxPage *p) {
    (void)view; (void)event; (void)address;
    /* Another page took over, or this file refused the address and has said so. */
    if (problem->domain == gtk.webkit_network_error_quark() && problem->code == 302) return 1;
    if (problem->domain == gtk.webkit_policy_error_quark() && problem->code == 102) return 1;
    fail(p, problem->message);
    return 1;
}

static void changed(void *view, void *what, LinuxPage *p) { (void)view; (void)what; tell(p); }
static int damaged(void *window, void *event, LinuxPage *p) { (void)window; (void)event; p->dirty = true; return 0; }
static void stopped(void *view, int why, LinuxPage *p) { (void)view; (void)why; fail(p, "The page stopped working"); }

/* The app has no way to ask on behalf of a page, so a page gets neither camera nor microphone nor location. */
static int permission(void *view, void *request, void *p) { (void)view; (void)p; gtk.webkit_permission_request_deny(request); return 1; }

static void target(void *view, void *hit, unsigned held, LinuxPage *p) {
    (void)view; (void)held;
    p->cursor = gtk.webkit_hit_test_result_context_is_link(hit) ? KUI_CURSOR_POINTER
              : gtk.webkit_hit_test_result_context_is_editable(hit) ? KUI_CURSOR_TEXT : 0;
}

/* A menu, a list or a box of GTK would open beside a window that nobody sees. The arrow keys change a list. */
static int no_menu(void *view, void *menu, void *event, void *hit, void *p) { (void)view; (void)menu; (void)event; (void)hit; (void)p; return 1; }
static int no_list(void *view, void *menu, void *event, void *place, void *p) {
    (void)view; (void)event; (void)place; (void)p;
    gtk.webkit_option_menu_close(menu);
    return 1;
}
static int no_box(void *view, void *box, void *p) { (void)view; (void)box; (void)p; return 1; }

/* Whether this computer lets WebKit put a page into a sandbox. WebKit ends the app when it cannot. */
static bool sandboxes(void) {
    static int known = -1;
    if (known < 0) known = access("/.flatpak-info", F_OK) == 0 ||
        system("command -v xdg-dbus-proxy >/dev/null 2>&1 && bwrap --unshare-all --ro-bind / / --proc /proc true >/dev/null 2>&1") == 0;
    return known == 1;
}

static bool open_library(void) {
    if (gtk.tried) return gtk.ready;
    gtk.tried = true;
    gtk.problem = "Install WebKitGTK 4.1 to show this page here";
    void *library = dlopen("libwebkit2gtk-4.1.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (library == NULL) return false;
    bool all = true;
#define X(result, name, shape) all = (*(void **)&gtk.name = dlsym(library, #name)) != NULL && all;
    CALLS(X)
#undef X
    if (!all) { gtk.problem = "Update WebKitGTK to show this page here"; return false; }
    /* GTK would change how the whole app writes numbers. */
    gtk.gtk_disable_setlocale();
    if (!gtk.gtk_init_check(NULL, NULL)) { gtk.problem = "A page needs a display"; return false; }
    pthread_t thread;
    if (pthread_create(&thread, NULL, watch, NULL) != 0) return false;
    pthread_detach(thread);
    return gtk.ready = true;
}

void *kui_web_system_open(KuiAppRec *app, const KuiWebStart *start, char *problem, size_t size) {
    if (!open_library()) { SDL_strlcpy(problem, gtk.problem, size); return NULL; }
    LinuxPage *p = calloc(1, sizeof(*p));
    if (p == NULL || (p->sites = strdup(start->sites)) == NULL) { free(p); return NULL; }
    p->app = app;
    p->id = start->id;
    p->now.state = KUI_WEB_LOADING;
    char name[256], *folder = NULL;
    if (start->remembers && program_name(name, sizeof(name))) folder = SDL_GetPrefPath("KestrelUI", name);
    if (folder != NULL) {
        char data[1200], cookies[1300];
        snprintf(data, sizeof(data), "%sweb", folder);
        mkdir(data, 0700);
        snprintf(cookies, sizeof(cookies), "%s/cookies.sqlite", data);
        void *store = gtk.webkit_website_data_manager_new("base-data-directory", data, "base-cache-directory", data, (void *)NULL);
        p->context = gtk.webkit_web_context_new_with_website_data_manager(store);
        gtk.g_object_unref(store);
        gtk.webkit_cookie_manager_set_persistent_storage(gtk.webkit_web_context_get_cookie_manager(p->context), cookies, COOKIES_SQLITE);
        SDL_free(folder);
    } else {
        p->context = gtk.webkit_web_context_new_ephemeral();
    }
    if (sandboxes()) gtk.webkit_web_context_set_sandbox_enabled(p->context, 1);
    p->view = gtk.webkit_web_view_new_with_context(p->context);
    gtk.g_object_set(gtk.webkit_web_view_get_settings(p->view), "enable-javascript", (int)start->scripts, (void *)NULL);
    p->window = gtk.gtk_offscreen_window_new();
    gtk.gtk_container_add(p->window, p->view);
#define ON(object, name, call) gtk.g_signal_connect_data(object, name, (void *)call, p, NULL, 0)
    ON(p->window, "damage-event", damaged);
    ON(p->view, "decide-policy", decide);
    ON(p->view, "load-changed", loading);
    ON(p->view, "load-failed", failed);
    ON(p->view, "notify::title", changed);
    ON(p->view, "notify::uri", changed);
    ON(p->view, "permission-request", permission);
    ON(p->view, "web-process-terminated", stopped);
    ON(p->view, "mouse-target-changed", target);
    ON(p->view, "context-menu", no_menu);
    ON(p->view, "show-option-menu", no_list);
    ON(p->view, "script-dialog", no_box);
#undef ON
    p->next = g_first;
    g_first = p;
    return p;
}

void kui_web_system_close(void *web) {
    LinuxPage *p = web;
    for (LinuxPage **at = &g_first; *at != NULL; at = &(*at)->next) if (*at == p) { *at = p->next; break; }
    /* The view may outlive this call for a moment, and must not call back. 16 matches the data of a handler. */
    gtk.g_signal_handlers_disconnect_matched(p->view, 16, 0, 0, NULL, NULL, p);
    gtk.g_signal_handlers_disconnect_matched(p->window, 16, 0, 0, NULL, NULL, p);
    gtk.webkit_web_view_stop_loading(p->view);
    gtk.gtk_widget_destroy(p->window);
    gtk.g_object_unref(p->context);
    if (g_first == NULL) {
        pthread_mutex_lock(&g_watch.lock);
        g_watch.app = 0;
        pthread_mutex_unlock(&g_watch.lock);
        for (int i = 0; i < 64 && gtk.g_main_context_iteration(gtk.g_main_context_default(), 0); i++) {}
    }
    stir();
    free(p->pixels);
    free(p->sites);
    free(p);
}

void kui_web_system_go(void *web, const char *address) {
    LinuxPage *p = web;
    kui_web_begins(&p->now);
    p->committed = false;
    p->asked = true;
    gtk.webkit_web_view_load_uri(p->view, address);
    stir();
}

void kui_web_system_show(void *web, const char *html) {
    LinuxPage *p = web;
    kui_web_begins(&p->now);
    p->committed = false;
    p->asked = true;
    gtk.webkit_web_view_load_html(p->view, html, NULL);
    stir();
}

void kui_web_system_move(void *web, int step) {
    LinuxPage *p = web;
    if (step < 0) gtk.webkit_web_view_go_back(p->view);
    else if (step > 0) gtk.webkit_web_view_go_forward(p->view);
    else gtk.webkit_web_view_reload(p->view);
    stir();
}

void kui_web_system_place(void *web, const KuiWebPlace *place) {
    LinuxPage *p = web;
    if (place->shown) {
        int wide = p->app->width;
        if (p->app->window != NULL) SDL_GetWindowSizeInPixels(p->app->window, &wide, NULL);
        float scale = p->app->width > 0 ? (float)wide / (float)p->app->width : 1.0f;
        int width = (int)lroundf(place->box[2] * scale), height = (int)lroundf(place->box[3] * scale);
        if (scale != p->scale) { p->scale = scale; gtk.webkit_web_view_set_zoom_level(p->view, scale); stir(); }
        if (width != p->width || height != p->height) {
            p->width = width;
            p->height = height;
            gtk.gtk_widget_set_size_request(p->view, width, height);
            gtk.gtk_window_resize(p->window, width, height);
            stir();
        }
    }
    if (place->shown == p->shown) return;
    p->shown = place->shown;
    /* A page that nobody sees rests. */
    if (p->shown) { gtk.gtk_widget_show_all(p->window); p->dirty = true; }
    else { kui_web_system_blur(p); gtk.gtk_widget_hide(p->window); }
    stir();
}

static void *seat(void) { return gtk.gdk_display_get_default_seat(gtk.gdk_display_get_default()); }

static void set_focus(LinuxPage *p, bool in) {
    if (p->focused == in) return;
    p->focused = in;
    void *window = gtk.gtk_widget_get_window(p->view);
    if (window == NULL) return;
    if (in) gtk.gtk_widget_grab_focus(p->view);
    Focus *event = gtk.gdk_event_new(FOCUS_CHANGE);
    event->window = gtk.g_object_ref(window);
    event->in = in;
    gtk.gtk_widget_send_focus_change(p->view, event);
    gtk.gdk_event_free(event);
    stir();
}

/* The keys may have come up since the event, so an event of the keyboard brings its own. */
static unsigned held(SDL_Keymod now) {
    return ((now & SDL_KMOD_SHIFT) ? HELD_SHIFT : 0u) | ((now & SDL_KMOD_CTRL) ? HELD_CTRL : 0u) | ((now & SDL_KMOD_ALT) ? HELD_ALT : 0u) |
           ((SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) ? HELD_LEFT : 0u);
}

/* The name that GDK gives a key without a character, or 0. */
static unsigned named_key(SDL_Keycode key) {
    if (key >= SDLK_F1 && key <= SDLK_F12) return 0xFFBE + (key - SDLK_F1);
    switch (key) {
    case SDLK_BACKSPACE: return 0xFF08;
    case SDLK_TAB: return 0xFF09;
    case SDLK_RETURN: case SDLK_KP_ENTER: return 0xFF0D;
    case SDLK_ESCAPE: return 0xFF1B;
    case SDLK_HOME: return 0xFF50;
    case SDLK_LEFT: return 0xFF51;
    case SDLK_UP: return 0xFF52;
    case SDLK_RIGHT: return 0xFF53;
    case SDLK_DOWN: return 0xFF54;
    case SDLK_PAGEUP: return 0xFF55;
    case SDLK_PAGEDOWN: return 0xFF56;
    case SDLK_END: return 0xFF57;
    case SDLK_INSERT: return 0xFF63;
    case SDLK_DELETE: return 0xFFFF;
    default: return 0;
    }
}

static void send_key(LinuxPage *p, bool down, unsigned value, SDL_Keymod mod) {
    void *window = gtk.gtk_widget_get_window(p->view);
    if (window == NULL) return;
    Key *event = gtk.gdk_event_new(down ? KEY_PRESS : KEY_RELEASE);
    event->window = gtk.g_object_ref(window);
    event->sent = 1;
    event->state = held(mod);
    event->value = value;
    /* SDL counts keys in its own way on each display system, so GDK says where this one is. */
    KeyPlace *places = NULL;
    int count = 0;
    if (gtk.gdk_keymap_get_entries_for_keyval(gtk.gdk_keymap_get_for_display(gtk.gdk_display_get_default()), value, &places, &count) && count > 0) {
        event->code = (uint16_t)places[0].code;
        event->group = (uint8_t)places[0].group;
    }
    gtk.g_free(places);
    gtk.gdk_event_set_device(event, gtk.gdk_seat_get_keyboard(seat()));
    gtk.gtk_widget_event(p->view, event);
    gtk.gdk_event_free(event);
}

void kui_web_system_input(void *web, const SDL_Event *event, float x, float y) {
    LinuxPage *p = web;
    void *window = gtk.gtk_widget_get_window(p->view);
    if (window == NULL || !p->shown) return;
    double px = x * p->scale, py = y * p->scale;
    switch (event->type) {
    case SDL_EVENT_MOUSE_MOTION: {
        Motion *made = gtk.gdk_event_new(MOTION);
        made->window = gtk.g_object_ref(window);
        made->x = px;
        made->y = py;
        made->state = held(SDL_GetModState());
        gtk.gdk_event_set_device(made, gtk.gdk_seat_get_pointer(seat()));
        gtk.gtk_main_do_event(made);
        gtk.gdk_event_free(made);
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (event->button.button > SDL_BUTTON_RIGHT) return;
        if (down) set_focus(p, true);
        /* GDK sends a double click as a press and one more event. */
        for (int twice = 0; twice < (down && event->button.clicks == 2 ? 2 : 1); twice++) {
            Button *made = gtk.gdk_event_new(twice ? PRESS_TWICE : down ? PRESS : RELEASE);
            made->window = gtk.g_object_ref(window);
            made->time = (uint32_t)(event->button.timestamp / 1000000u);
            made->x = px;
            made->y = py;
            made->button = event->button.button;
            made->state = down ? held(SDL_GetModState()) & ~(unsigned)HELD_LEFT : held(SDL_GetModState()) | HELD_LEFT;
            gtk.gdk_event_set_device(made, gtk.gdk_seat_get_pointer(seat()));
            gtk.gtk_main_do_event(made);
            gtk.gdk_event_free(made);
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        Wheel *made = gtk.gdk_event_new(SCROLL);
        made->window = gtk.g_object_ref(window);
        made->x = px;
        made->y = py;
        made->state = held(SDL_GetModState());
        made->direction = SCROLL_SMOOTH;
        made->dx = event->wheel.x;
        made->dy = -event->wheel.y;
        gtk.gdk_event_set_device(made, gtk.gdk_seat_get_pointer(seat()));
        gtk.gtk_main_do_event(made);
        gtk.gdk_event_free(made);
        break;
    }
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        bool down = event->type == SDL_EVENT_KEY_DOWN;
        unsigned value = named_key(event->key.key);
        bool character = value == 0 && event->key.key >= 32 && (event->key.key & SDLK_SCANCODE_MASK) == 0;
        if (character) {
            /* The character itself comes as text, after the input method has had its say. */
            if (down && (event->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT)) == 0) return;
            value = gtk.gdk_unicode_to_keyval(event->key.key);
        }
        if (value != 0) send_key(p, down, value, event->key.mod);
        break;
    }
    case SDL_EVENT_TEXT_INPUT: {
        const char *rest = event->text.text;
        uint32_t letter = SDL_StepUTF8(&rest, NULL);
        if (letter >= 32 && *rest == '\0') send_key(p, true, gtk.gdk_unicode_to_keyval(letter), SDL_KMOD_NONE);
        else gtk.webkit_web_view_execute_editing_command_with_argument(p->view, "InsertText", event->text.text);
        break;
    }
    default: return;
    }
    stir();
}

int kui_web_system_cursor(void *web) { return ((LinuxPage *)web)->cursor; }
bool kui_web_system_focused(void *web) { return ((LinuxPage *)web)->focused; }
void kui_web_system_blur(void *web) { set_focus(web, false); }
/* It paints all the time. */
void kui_web_system_shoot(void *web) { (void)web; }
