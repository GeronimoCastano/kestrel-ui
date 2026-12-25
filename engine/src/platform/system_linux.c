/* Sharing, location and notifications on Linux and the BSDs. These desktops have no share sheet, so the app offers what
 * they do have: the clipboard and the mail program. The rest goes over the session's message bus through
 * GIO, which is opened at run time, so no app gains a dependency. */
#include "../internal.h"

#include <ctype.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* What the clipboard holds until something else replaces it. */
typedef struct {
    char *text, *files;
} Copied;

static const void *SDLCALL copied(void *data, const char *type, size_t *size) {
    const Copied *copy = data;
    const char *given = strcmp(type, "text/uri-list") == 0 ? copy->files : copy->text;
    *size = given != NULL ? strlen(given) : 0;
    return given;
}

static void SDLCALL forget(void *data) {
    Copied *copy = data;
    SDL_free(copy->text);
    SDL_free(copy->files);
    SDL_free(copy);
}

static char *escaped(const char *text, size_t length, const char *kept) {
    static const char digits[] = "0123456789ABCDEF";
    char *out = SDL_malloc(length * 3 + 1), *to = out;
    if (out == NULL) return NULL;
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)text[i];
        if (isalnum(c) || (c != '\0' && strchr(kept, c) != NULL)) *to++ = (char)c;
        else {
            *to++ = '%';
            *to++ = digits[c >> 4];
            *to++ = digits[c & 15];
        }
    }
    *to = '\0';
    return out;
}

/* One file:// address a line, as file managers and mail programs take them. */
static char *addresses(const char *files) {
    char *out = SDL_strdup("");
    for (const char *line = files; out != NULL && *line != '\0';) {
        size_t length = strcspn(line, "\n");
        if (length > 0) {
            char *path = escaped(line, length, "-_.~/"), *more = NULL;
            if (path != NULL && SDL_asprintf(&more, "%sfile://%s\r\n", out, path) < 0) more = NULL;
            SDL_free(path);
            SDL_free(out);
            out = more;
        }
        line += length + (line[length] == '\n');
    }
    return out;
}

static bool copy(const char *text, const char *files) {
    static const char *types[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "text/uri-list"};
    Copied *copy = SDL_calloc(1, sizeof(*copy));
    if (copy == NULL) return false;
    copy->text = SDL_strdup(text[0] != '\0' ? text : files);
    if (files[0] != '\0') copy->files = addresses(files);
    if (SDL_SetClipboardData(copied, forget, copy, types, copy->files != NULL ? 4 : 3)) return true;
    forget(copy);
    return false;
}

bool kui_system_share(KuiAppRec *app, const char *text, const char *files) {
    /* A mail link carries text only. */
    bool mail = files[0] == '\0';
    int choice = kui_message_box(app, "Share", text[0] != '\0' ? text : files, mail ? "Copy|Email|Cancel" : "Copy|Cancel");
    if (choice == 0) return copy(text, files);
    if (choice == 1 && mail) {
        char *body = escaped(text, strlen(text), "-_.~"), *link = NULL;
        bool opened = body != NULL && SDL_asprintf(&link, "mailto:?body=%s", body) > 0 && SDL_OpenURL(link);
        if (!opened) kui_system_error(app, "no mail program answered");
        SDL_free(link);
        SDL_free(body);
        return opened;
    }
    return true;
}

/* The parts of GIO this file uses. Its types stay opaque, and a boolean is an int. */
typedef struct GBus GBus;
typedef struct GVariant GVariant;
typedef void (*signal_fn)(GBus *, const char *, const char *, const char *, const char *, GVariant *, void *);

static struct {
    bool tried, ready;
    void *(*context_new)(void);
    void (*context_push)(void *);
    void (*context_pop)(void *);
    void (*context_unref)(void *);
    int (*context_iterate)(void *, int);
    void (*context_wakeup)(void *);
    GBus *(*bus)(int, void *, void *);
    GVariant *(*call)(GBus *, const char *, const char *, const char *, const char *, GVariant *, const void *, int, int,
                      void *, void *);
    unsigned (*subscribe)(GBus *, const char *, const char *, const char *, const char *, const char *, int, signal_fn,
                          void *, void (*)(void *));
    void (*unsubscribe)(GBus *, unsigned);
    GVariant *(*parsed)(const void *, const char *, const char *, const char **, void *);
    GVariant *(*make)(const char *, ...);
    void (*get)(GVariant *, const char *, ...);
    int (*lookup)(GVariant *, const char *, const char *, ...);
    void (*unref)(GVariant *);
    void (*object_unref)(void *);
} g;

static bool gio(void) {
    if (g.tried) return g.ready;
    g.tried = true;
    void *library = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (library == NULL) return false;
    /* Its own dependencies hold the rest, and a lookup in a library searches those too. */
    struct { void **at; const char *name; } wanted[] = {
        {(void **)&g.context_new, "g_main_context_new"}, {(void **)&g.context_push, "g_main_context_push_thread_default"},
        {(void **)&g.context_pop, "g_main_context_pop_thread_default"}, {(void **)&g.context_unref, "g_main_context_unref"},
        {(void **)&g.context_iterate, "g_main_context_iteration"},
        {(void **)&g.context_wakeup, "g_main_context_wakeup"}, {(void **)&g.make, "g_variant_new"},
        {(void **)&g.bus, "g_bus_get_sync"},
        {(void **)&g.call, "g_dbus_connection_call_sync"}, {(void **)&g.subscribe, "g_dbus_connection_signal_subscribe"},
        {(void **)&g.unsubscribe, "g_dbus_connection_signal_unsubscribe"}, {(void **)&g.parsed, "g_variant_parse"},
        {(void **)&g.get, "g_variant_get"}, {(void **)&g.lookup, "g_variant_lookup"},
        {(void **)&g.unref, "g_variant_unref"}, {(void **)&g.object_unref, "g_object_unref"},
    };
    g.ready = true;
    for (size_t i = 0; i < SDL_arraysize(wanted); i++) {
        *wanted[i].at = dlsym(library, wanted[i].name);
        if (*wanted[i].at == NULL) g.ready = false;
    }
    return g.ready;
}

static const char PORTAL[] = "org.freedesktop.portal.Desktop", DESKTOP[] = "/org/freedesktop/portal/desktop",
                  LOCATION[] = "org.freedesktop.portal.Location";

typedef struct {
    KuiApp app;
    int id;
    bool done, found, refused;
    double latitude, longitude, metres;
} Search;

static void on_place(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                     GVariant *parameters, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)name;
    Search *search = data;
    GVariant *found = NULL;
    g.get(parameters, "(o@a{sv})", NULL, &found);
    if (found == NULL) return;
    if (g.lookup(found, "Latitude", "d", &search->latitude) && g.lookup(found, "Longitude", "d", &search->longitude)) {
        g.lookup(found, "Accuracy", "d", &search->metres);
        search->found = search->done = true;
    }
    g.unref(found);
}

/* The person's yes or no to the portal's question. */
static void on_response(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                        GVariant *parameters, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)name;
    unsigned answer = 0;
    Search *search = data;
    g.get(parameters, "(u@a{sv})", &answer, NULL);
    if (answer != 0) search->refused = search->done = true;
}

static GVariant *ask(GBus *bus, const char *method, const char *arguments) {
    GVariant *given = g.parsed(NULL, arguments, NULL, NULL, NULL);
    if (given == NULL) return NULL;
    GVariant *answer = g.call(bus, PORTAL, DESKTOP, LOCATION, method, given, NULL, 0, 5000, NULL, NULL);
    g.unref(given);
    return answer;
}

static bool started(GBus *bus) {
    GVariant *made = ask(bus, "CreateSession", "(@a{sv} {'session_handle_token': <'kui'>, 'accuracy': <uint32 5>},)");
    if (made == NULL) return false;
    char *session = NULL, *start = NULL;
    g.get(made, "(o)", &session);
    GVariant *going = NULL;
    /* The path goes into a quoted text. A path has no quotes, so one that does is not a path. */
    if (session != NULL && strpbrk(session, "'\\") == NULL &&
        SDL_asprintf(&start, "(objectpath '%s', '', @a{sv} {'handle_token': <'kui'>})", session) > 0)
        going = ask(bus, "Start", start);
    SDL_free(start);
    free(session);
    g.unref(made);
    if (going == NULL) return false;
    g.unref(going);
    return true;
}

static int SDLCALL locate(void *data) {
    Search *search = data;
    void *context = g.context_new();
    g.context_push(context);
    GBus *bus = g.bus(2 /* the session's */, NULL, NULL);
    bool asked = false;
    if (bus != NULL) {
        /* Listening first, because the answer may come before the call returns. */
        unsigned place = g.subscribe(bus, PORTAL, LOCATION, "LocationUpdated", DESKTOP, NULL, 0, on_place, search, NULL);
        unsigned answer = g.subscribe(bus, PORTAL, "org.freedesktop.portal.Request", "Response", NULL, NULL, 0,
                                      on_response, search, NULL);
        asked = started(bus);
        for (Uint64 until = SDL_GetTicks() + 60000; asked && !search->done && SDL_GetTicks() < until;) {
            g.context_iterate(context, 0);
            SDL_Delay(20);
        }
        g.unsubscribe(bus, place);
        g.unsubscribe(bus, answer);
        while (g.context_iterate(context, 0)) {}
        g.object_unref(bus);
    }
    g.context_pop(context);
    g.context_unref(context);
    if (search->found) kui_answer_place(search->app, search->id, search->latitude, search->longitude, search->metres);
    else
        kui_answer_push(search->app, search->id, KUI_ANSWER_FAILED,
                        search->refused ? "Location is turned off for this app."
                                        : "This desktop has no location service. It needs a desktop portal and GeoClue.");
    SDL_free(search);
    return 0;
}

bool kui_system_locate(KuiAppRec *app, int id) {
    if (!gio()) {
        kui_system_error(app, "this desktop has no location service");
        return false;
    }
    Search *search = SDL_calloc(1, sizeof(*search));
    if (search == NULL) return false;
    search->app = app->handle;
    search->id = id;
    SDL_Thread *thread = SDL_CreateThread(locate, "kui-location", search);
    if (thread == NULL) {
        SDL_free(search);
        return false;
    }
    SDL_DetachThread(thread);
    return true;
}

/* The desktop shows a message at once or not at all, and tells taps to whoever listens. So a thread keeps
 * the messages: the ones for later until their time, and the shown ones until the person closes them. */
typedef struct Kept {
    struct Kept *next;
    KuiApp app;
    char *title, *body, *link, *key;
    double at;
    unsigned id; /* the desktop's number for it, 0 before it shows */
    bool waiting, closing;
} Kept;

static struct {
    SDL_Mutex *lock;
    Kept *first;
    void *context;
    SDL_Semaphore *started;
    bool tried, works, markup;
} g_notices;

static const char NOTICES[] = "org.freedesktop.Notifications", NOTICES_PATH[] = "/org/freedesktop/Notifications";

static void drop(Kept **at) {
    Kept *kept = *at;
    *at = kept->next;
    SDL_free(kept->title);
    SDL_free(kept->body);
    SDL_free(kept->link);
    SDL_free(kept->key);
    SDL_free(kept);
}

static void on_notice(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                      GVariant *parameters, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)data;
    unsigned id = 0;
    bool tapped = strcmp(name, "ActionInvoked") == 0;
    if (tapped) g.get(parameters, "(us)", &id, NULL);
    else g.get(parameters, "(uu)", &id, NULL);
    SDL_LockMutex(g_notices.lock);
    for (Kept **at = &g_notices.first; id != 0 && *at != NULL; at = &(*at)->next) {
        if ((*at)->id != id) continue;
        if (tapped) kui_open_push((*at)->app, (*at)->link);
        else if ((*at)->waiting) (*at)->id = 0; /* the same key has a later message */
        else drop(at);
        break;
    }
    SDL_UnlockMutex(g_notices.lock);
}

/* Desktops read the text as markup, so a "<" in it needs another spelling. */
static char *plain(const char *text) {
    char *out = SDL_malloc(strlen(text) * 5 + 1), *to = out;
    for (; out != NULL && *text != '\0'; text++) {
        const char *as = *text == '&' ? "&amp;" : *text == '<' ? "&lt;" : *text == '>' ? "&gt;" : NULL;
        if (as == NULL) *to++ = *text;
        else to += SDL_strlcpy(to, as, 6);
    }
    if (out != NULL) *to = '\0';
    return out;
}

static GVariant *tell(GBus *bus, const char *method, GVariant *given) {
    return g.call(bus, NOTICES, NOTICES_PATH, NOTICES, method, given, NULL, 0, 2000, NULL, NULL);
}

static void show(GBus *bus, Kept *kept) {
    char *title = NULL, *body = g_notices.markup ? plain(kept->body) : SDL_strdup(kept->body);
    /* Packages name the desktop entry after the program, and the desktop takes the icon from there. */
    char program[1024] = "", *hints = NULL;
    ssize_t length = readlink("/proc/self/exe", program, sizeof(program) - 1);
    const char *name = length > 0 ? SDL_strrchr(program, '/') + 1 : "";
    if (strpbrk(name, "'\\") != NULL) name = "";
    SDL_asprintf(&hints, "@a{sv} {'desktop-entry': <'%s'>}", name);
    title = SDL_strdup(kept->title[0] != '\0' ? kept->title : name);
    GVariant *actions = g.parsed(NULL, "@as ['default', '']", NULL, NULL, NULL);
    GVariant *facts = hints != NULL ? g.parsed(NULL, hints, NULL, NULL, NULL) : NULL;
    if (title != NULL && body != NULL && actions != NULL && facts != NULL) {
        GVariant *answer = tell(bus, "Notify", g.make("(susss@as@a{sv}i)", name, kept->id, "", title, body, actions, facts, -1));
        if (answer != NULL) {
            g.get(answer, "(u)", &kept->id);
            g.unref(answer);
        }
    }
    if (actions != NULL) g.unref(actions);
    if (facts != NULL) g.unref(facts);
    SDL_free(hints);
    SDL_free(title);
    SDL_free(body);
    kept->waiting = false;
}

static Uint32 SDLCALL wake(void *data, SDL_TimerID timer, Uint32 interval) {
    (void)timer; (void)interval;
    g.context_wakeup(data);
    return 0;
}

static int SDLCALL keep_notices(void *data) {
    (void)data;
    g.context_push(g_notices.context);
    GBus *bus = g.bus(2 /* the session's */, NULL, NULL);
    GVariant *can = bus != NULL ? tell(bus, "GetCapabilities", NULL) : NULL;
    if (can != NULL) {
        char **words = NULL;
        g.get(can, "(^as)", &words);
        for (int i = 0; words != NULL && words[i] != NULL; i++) {
            if (strcmp(words[i], "body-markup") == 0) g_notices.markup = true;
            free(words[i]);
        }
        free(words);
        g.unref(can);
        g.subscribe(bus, NOTICES, NOTICES, "ActionInvoked", NOTICES_PATH, NULL, 0, on_notice, NULL, NULL);
        g.subscribe(bus, NOTICES, NOTICES, "NotificationClosed", NOTICES_PATH, NULL, 0, on_notice, NULL, NULL);
        g_notices.works = true;
    }
    SDL_SignalSemaphore(g_notices.started);
    SDL_TimerID timer = 0;
    while (g_notices.works) {
        double next = 0, now = (double)time(NULL);
        SDL_LockMutex(g_notices.lock);
        for (Kept **at = &g_notices.first; *at != NULL;) {
            Kept *kept = *at;
            if (kept->closing) {
                GVariant *closed = kept->id != 0 ? tell(bus, "CloseNotification", g.make("(u)", kept->id)) : NULL;
                if (closed != NULL) g.unref(closed);
                drop(at);
                continue;
            }
            if (kept->waiting && kept->at <= now) show(bus, kept);
            else if (kept->waiting && (next == 0 || kept->at < next)) next = kept->at;
            /* The desktop refused it, so nothing will ever close it. */
            if (!kept->waiting && kept->id == 0) drop(at);
            else at = &kept->next;
        }
        SDL_UnlockMutex(g_notices.lock);
        /* A timer stands still while the computer sleeps, so a long wait looks at the clock on its way. */
        if (timer != 0) SDL_RemoveTimer(timer);
        timer = next == 0 ? 0 : SDL_AddTimer((Uint32)SDL_clamp((next - now) * 1000, 100, 60000), wake, g_notices.context);
        g.context_iterate(g_notices.context, 1);
    }
    g.context_pop(g_notices.context);
    return 0;
}

static bool notices(KuiAppRec *app) {
    if (!g_notices.tried) {
        g_notices.tried = true;
        if (gio()) {
            g_notices.lock = SDL_CreateMutex();
            g_notices.started = SDL_CreateSemaphore(0);
            g_notices.context = g.context_new();
            SDL_Thread *thread = SDL_CreateThread(keep_notices, "kui-notices", NULL);
            if (thread != NULL) {
                SDL_WaitSemaphore(g_notices.started);
                SDL_DetachThread(thread);
            }
        }
    }
    if (!g_notices.works) kui_system_error(app, "this desktop shows no notifications");
    return g_notices.works;
}

static Kept *of_key(const char *key) {
    Kept *kept = g_notices.first;
    while (kept != NULL && (kept->closing || strcmp(kept->key, key) != 0)) kept = kept->next;
    return kept;
}

bool kui_system_notify(KuiAppRec *app, const KuiNotice *notice) {
    if (!notices(app)) return false;
    char *title = SDL_strdup(notice->title), *body = SDL_strdup(notice->body), *link = SDL_strdup(notice->link);
    SDL_LockMutex(g_notices.lock);
    Kept *kept = of_key(notice->key);
    if (kept == NULL && (kept = SDL_calloc(1, sizeof(*kept))) != NULL) {
        kept->key = SDL_strdup(notice->key);
        kept->next = g_notices.first;
        g_notices.first = kept;
    }
    if (kept != NULL) {
        SDL_free(kept->title);
        SDL_free(kept->body);
        SDL_free(kept->link);
        kept->app = app->handle;
        kept->title = title;
        kept->body = body;
        kept->link = link;
        kept->at = notice->at;
        kept->waiting = true;
    }
    SDL_UnlockMutex(g_notices.lock);
    g.context_wakeup(g_notices.context);
    return kept != NULL;
}

bool kui_system_notify_cancel(KuiAppRec *app, const char *key) {
    if (!notices(app)) return false;
    SDL_LockMutex(g_notices.lock);
    Kept *kept = of_key(key);
    if (kept != NULL) kept->closing = true;
    SDL_UnlockMutex(g_notices.lock);
    g.context_wakeup(g_notices.context);
    return true;
}
