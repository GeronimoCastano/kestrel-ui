/* Sharing, location and notifications on Linux and the BSDs. These desktops have no share sheet, so the app offers what
 * they do have: the clipboard and the mail program. The rest goes over the session's message bus through
 * GIO, which is opened at run time, so no app gains a dependency. */
#include "../internal.h"
#include "gio_linux.h"

#include <ctype.h>
#include <dlfcn.h>
#include <langinfo.h>
#include <locale.h>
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
    /* SDL frees it, also after a failure. */
    return SDL_SetClipboardData(copied, forget, copy, types, copy->files != NULL ? 4 : 3);
}

bool kui_system_share(KuiAppRec *app, const char *text, const char *files) {
    /* A mail link carries text only. */
    bool mail = files[0] == '\0';
    char title[64], copied_as[64], sent[64], cancel[64], buttons[256];
    kui_say(title, sizeof(title), "Share", NULL);
    kui_say(copied_as, sizeof(copied_as), "Copy", NULL);
    kui_say(sent, sizeof(sent), "Email", NULL);
    kui_say(cancel, sizeof(cancel), "Cancel", NULL);
    if (mail) SDL_snprintf(buttons, sizeof(buttons), "%s|%s|%s", copied_as, sent, cancel);
    else SDL_snprintf(buttons, sizeof(buttons), "%s|%s", copied_as, cancel);
    int choice = kui_message_box(app, title, text[0] != '\0' ? text : files, buttons);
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

KuiGio kui_gio;

bool kui_gio_open(void) {
    if (kui_gio.tried) return kui_gio.ready;
    kui_gio.tried = true;
    void *library = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (library == NULL) return false;
    /* Its own dependencies hold the rest, and a lookup in a library searches those too. */
    struct { void **at; const char *name; } wanted[] = {
        {(void **)&kui_gio.context_new, "g_main_context_new"}, {(void **)&kui_gio.context_push, "g_main_context_push_thread_default"},
        {(void **)&kui_gio.context_pop, "g_main_context_pop_thread_default"}, {(void **)&kui_gio.context_unref, "g_main_context_unref"},
        {(void **)&kui_gio.context_iterate, "g_main_context_iteration"},
        {(void **)&kui_gio.context_wakeup, "g_main_context_wakeup"}, {(void **)&kui_gio.make, "g_variant_new"}, {(void **)&kui_gio.fill, "g_variant_new_parsed"},
        {(void **)&kui_gio.bus, "g_bus_get_sync"},
        {(void **)&kui_gio.call, "g_dbus_connection_call_sync"}, {(void **)&kui_gio.subscribe, "g_dbus_connection_signal_subscribe"},
        {(void **)&kui_gio.unsubscribe, "g_dbus_connection_signal_unsubscribe"}, {(void **)&kui_gio.parsed, "g_variant_parse"},
        {(void **)&kui_gio.get, "g_variant_get"}, {(void **)&kui_gio.lookup, "g_variant_lookup"},
        {(void **)&kui_gio.files, "g_unix_fd_list_new_from_array"}, {(void **)&kui_gio.emit, "g_dbus_connection_emit_signal"},
        {(void **)&kui_gio.described, "g_dbus_node_info_new_for_xml"}, {(void **)&kui_gio.interface, "g_dbus_node_info_lookup_interface"},
        {(void **)&kui_gio.offer, "g_dbus_connection_register_object"}, {(void **)&kui_gio.answer, "g_dbus_method_invocation_return_value"},
        {(void **)&kui_gio.refuse, "g_dbus_method_invocation_return_dbus_error"},
        {(void **)&kui_gio.call_with_files, "g_dbus_connection_call_with_unix_fd_list_sync"},
        {(void **)&kui_gio.unref, "g_variant_unref"}, {(void **)&kui_gio.object_unref, "g_object_unref"},
    };
    kui_gio.ready = true;
    for (size_t i = 0; i < SDL_arraysize(wanted); i++) {
        *wanted[i].at = dlsym(library, wanted[i].name);
        if (*wanted[i].at == NULL) kui_gio.ready = false;
    }
    return kui_gio.ready;
}

static const char PORTAL[] = "org.freedesktop.portal.Desktop", DESKTOP[] = "/org/freedesktop/portal/desktop",
                  LOCATION[] = "org.freedesktop.portal.Location";

/* The portal shows the desktop's print dialog. It reads the pages from an open file, so the file needs no name. */
static bool print_portal(const char *title, const void *pdf, size_t size) {
    GBus *bus = kui_gio_open() ? kui_gio.bus(2 /* the session's */, NULL, NULL) : NULL;
    if (bus == NULL) return false;
    FILE *file = tmpfile();
    GVariant *answer = NULL, *options = kui_gio.parsed(NULL, "@a{sv} {}", NULL, NULL, NULL);
    if (file != NULL && options != NULL && fwrite(pdf, 1, size, file) == size && fflush(file) == 0) {
        rewind(file);
        /* The list takes the number it gets, so it gets one of its own. */
        int number = dup(fileno(file));
        void *files = number >= 0 ? kui_gio.files(&number, 1) : NULL;
        if (files != NULL) {
            answer = kui_gio.call_with_files(bus, PORTAL, DESKTOP, "org.freedesktop.portal.Print", "Print",
                                             kui_gio.make("(ssh@a{sv})", "", title, 0, options), NULL, 0, 5000, files, NULL, NULL, NULL);
            kui_gio.object_unref(files);
        }
    }
    if (options != NULL) kui_gio.unref(options);
    if (file != NULL) fclose(file);
    kui_gio.object_unref(bus);
    if (answer == NULL) return false;
    kui_gio.unref(answer);
    return true;
}

bool kui_system_print(KuiAppRec *app, const KuiPrintJob *job) {
    return print_portal(job->title, job->pdf, job->size) || kui_print_open(app, job);
}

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
    kui_gio.get(parameters, "(o@a{sv})", NULL, &found);
    if (found == NULL) return;
    if (kui_gio.lookup(found, "Latitude", "d", &search->latitude) && kui_gio.lookup(found, "Longitude", "d", &search->longitude)) {
        kui_gio.lookup(found, "Accuracy", "d", &search->metres);
        search->found = search->done = true;
    }
    kui_gio.unref(found);
}

/* The person's yes or no to the portal's question. */
static void on_response(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                        GVariant *parameters, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)name;
    unsigned answer = 0;
    Search *search = data;
    kui_gio.get(parameters, "(u@a{sv})", &answer, NULL);
    if (answer != 0) search->refused = search->done = true;
}

static GVariant *ask(GBus *bus, const char *method, const char *arguments) {
    GVariant *given = kui_gio.parsed(NULL, arguments, NULL, NULL, NULL);
    if (given == NULL) return NULL;
    GVariant *answer = kui_gio.call(bus, PORTAL, DESKTOP, LOCATION, method, given, NULL, 0, 5000, NULL, NULL);
    kui_gio.unref(given);
    return answer;
}

static bool started(GBus *bus) {
    GVariant *made = ask(bus, "CreateSession", "(@a{sv} {'session_handle_token': <'kui'>, 'accuracy': <uint32 5>},)");
    if (made == NULL) return false;
    char *session = NULL, *start = NULL;
    kui_gio.get(made, "(o)", &session);
    GVariant *going = NULL;
    /* The path goes into a quoted text. A path has no quotes, so one that does is not a path. */
    if (session != NULL && strpbrk(session, "'\\") == NULL &&
        SDL_asprintf(&start, "(objectpath '%s', '', @a{sv} {'handle_token': <'kui'>})", session) > 0)
        going = ask(bus, "Start", start);
    SDL_free(start);
    free(session);
    kui_gio.unref(made);
    if (going == NULL) return false;
    kui_gio.unref(going);
    return true;
}

static int SDLCALL locate(void *data) {
    Search *search = data;
    void *context = kui_gio.context_new();
    kui_gio.context_push(context);
    GBus *bus = kui_gio.bus(2 /* the session's */, NULL, NULL);
    bool asked = false;
    if (bus != NULL) {
        /* Listening first, because the answer may come before the call returns. */
        unsigned place = kui_gio.subscribe(bus, PORTAL, LOCATION, "LocationUpdated", DESKTOP, NULL, 0, on_place, search, NULL);
        unsigned answer = kui_gio.subscribe(bus, PORTAL, "org.freedesktop.portal.Request", "Response", NULL, NULL, 0,
                                      on_response, search, NULL);
        asked = started(bus);
        for (Uint64 until = SDL_GetTicks() + 60000; asked && !search->done && SDL_GetTicks() < until;) {
            kui_gio.context_iterate(context, 0);
            SDL_Delay(20);
        }
        kui_gio.unsubscribe(bus, place);
        kui_gio.unsubscribe(bus, answer);
        while (kui_gio.context_iterate(context, 0)) {}
        kui_gio.object_unref(bus);
    }
    kui_gio.context_pop(context);
    kui_gio.context_unref(context);
    if (search->found) kui_answer_place(search->app, search->id, search->latitude, search->longitude, search->metres);
    else
        kui_answer_push(search->app, search->id, KUI_ANSWER_FAILED,
                        search->refused ? "Location is turned off for this app."
                                        : "This desktop has no location service. It needs a desktop portal and GeoClue.");
    SDL_free(search);
    return 0;
}

bool kui_system_locate(KuiAppRec *app, int id) {
    if (!kui_gio_open()) {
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

/* No service of the Linux desktops asks this for an app. */
bool kui_system_unlock(KuiAppRec *app, int id, const char *reason) {
    (void)id; (void)reason;
    kui_system_error(app, "Linux desktops cannot check who is using the computer.");
    return false;
}

/* The desktop shows a message at once or not at all, and tells taps to whoever listens. So a thread keeps
 * the messages: the ones for later until their time, and the shown ones until the person closes them. */
typedef struct Kept {
    struct Kept *next;
    KuiApp app;
    char *title, *body, *link, *key;
    double at, due; /* the time it was asked for, and the next one */
    int days;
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
    if (tapped) kui_gio.get(parameters, "(us)", &id, NULL);
    else kui_gio.get(parameters, "(uu)", &id, NULL);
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
    return kui_gio.call(bus, NOTICES, NOTICES_PATH, NOTICES, method, given, NULL, 0, 2000, NULL, NULL);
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
    GVariant *actions = kui_gio.parsed(NULL, "@as ['default', '']", NULL, NULL, NULL);
    GVariant *facts = hints != NULL ? kui_gio.parsed(NULL, hints, NULL, NULL, NULL) : NULL;
    if (title != NULL && body != NULL && actions != NULL && facts != NULL) {
        GVariant *answer = tell(bus, "Notify", kui_gio.make("(susss@as@a{sv}i)", name, kept->id, "", title, body, actions, facts, -1));
        if (answer != NULL) {
            kui_gio.get(answer, "(u)", &kept->id);
            kui_gio.unref(answer);
        }
    }
    if (actions != NULL) kui_gio.unref(actions);
    if (facts != NULL) kui_gio.unref(facts);
    SDL_free(hints);
    SDL_free(title);
    SDL_free(body);
    kept->waiting = kept->days != 0 && kept->id != 0;
    if (kept->waiting) kept->due = kui_notice_next(kept->at, kept->days, (double)time(NULL));
}

static Uint32 SDLCALL wake(void *data, SDL_TimerID timer, Uint32 interval) {
    (void)timer; (void)interval;
    kui_gio.context_wakeup(data);
    return 0;
}

static int SDLCALL keep_notices(void *data) {
    (void)data;
    kui_gio.context_push(g_notices.context);
    GBus *bus = kui_gio.bus(2 /* the session's */, NULL, NULL);
    GVariant *can = bus != NULL ? tell(bus, "GetCapabilities", NULL) : NULL;
    if (can != NULL) {
        char **words = NULL;
        kui_gio.get(can, "(^as)", &words);
        for (int i = 0; words != NULL && words[i] != NULL; i++) {
            if (strcmp(words[i], "body-markup") == 0) g_notices.markup = true;
            free(words[i]);
        }
        free(words);
        kui_gio.unref(can);
        kui_gio.subscribe(bus, NOTICES, NOTICES, "ActionInvoked", NOTICES_PATH, NULL, 0, on_notice, NULL, NULL);
        kui_gio.subscribe(bus, NOTICES, NOTICES, "NotificationClosed", NOTICES_PATH, NULL, 0, on_notice, NULL, NULL);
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
                GVariant *closed = kept->id != 0 ? tell(bus, "CloseNotification", kui_gio.make("(u)", kept->id)) : NULL;
                if (closed != NULL) kui_gio.unref(closed);
                drop(at);
                continue;
            }
            if (kept->waiting && kept->due <= now) show(bus, kept);
            if (kept->waiting && (next == 0 || kept->due < next)) next = kept->due;
            /* The desktop refused it, so nothing will ever close it. */
            if (!kept->waiting && kept->id == 0) drop(at);
            else at = &kept->next;
        }
        SDL_UnlockMutex(g_notices.lock);
        /* A timer stands still while the computer sleeps, so a long wait looks at the clock on its way. */
        if (timer != 0) SDL_RemoveTimer(timer);
        timer = next == 0 ? 0 : SDL_AddTimer((Uint32)SDL_clamp((next - now) * 1000, 100, 60000), wake, g_notices.context);
        kui_gio.context_iterate(g_notices.context, 1);
    }
    kui_gio.context_pop(g_notices.context);
    return 0;
}

static bool notices(KuiAppRec *app) {
    if (!g_notices.tried) {
        g_notices.tried = true;
        if (kui_gio_open()) {
            g_notices.lock = SDL_CreateMutex();
            g_notices.started = SDL_CreateSemaphore(0);
            g_notices.context = kui_gio.context_new();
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
        kept->at = kept->due = notice->at;
        kept->days = notice->days;
        kept->waiting = true;
    }
    SDL_UnlockMutex(g_notices.lock);
    kui_gio.context_wakeup(g_notices.context);
    return kept != NULL;
}

bool kui_system_notify_allowed(KuiAppRec *app, int id, bool ask) {
    (void)ask;
    if (!notices(app)) return false;
    kui_answer_push(app->handle, id, KUI_ANSWER_GIVEN, "yes");
    return true;
}

bool kui_system_skip_backup(const char *path) {
    (void)path;
    return true;
}

bool kui_system_notify_cancel(KuiAppRec *app, const char *key) {
    if (!notices(app)) return false;
    SDL_LockMutex(g_notices.lock);
    Kept *kept = of_key(key);
    if (kept != NULL) kept->closing = true;
    SDL_UnlockMutex(g_notices.lock);
    kui_gio.context_wakeup(g_notices.context);
    return true;
}

bool kui_system_region(char *text, size_t size) {
    const char *name = getenv("LC_ALL");
    if (name == NULL || name[0] == '\0') name = getenv("LC_TIME");
    if (name == NULL || name[0] == '\0') name = getenv("LANG");
    const char *country = name != NULL ? strchr(name, '_') : NULL;
    bool known = country != NULL && isupper((unsigned char)country[1]) && isupper((unsigned char)country[2]);
    int first = 0, hours = 24;
    locale_t locale = newlocale(LC_TIME_MASK, "", (locale_t)0);
    if (locale != (locale_t)0) {
        const char *format = nl_langinfo_l(T_FMT, locale);
        if (strstr(format, "%r") != NULL || strstr(format, "%I") != NULL || strstr(format, "%l") != NULL) hours = 12;
#if defined(__GLIBC__)
        /* The first day counts from the weekday of a date, which is a Sunday or a Monday. */
        union { const char *text; unsigned number; } day = {.text = nl_langinfo_l(_NL_TIME_WEEK_1STDAY, locale)};
        first = ((day.number == 19971130 ? 6 : 0) + nl_langinfo_l(_NL_TIME_FIRST_WEEKDAY, locale)[0] + 6) % 7;
#endif
        freelocale(locale);
    }
    SDL_snprintf(text, size, "%.2s %d %d", known ? country + 1 : "", first, hours);
    return true;
}
