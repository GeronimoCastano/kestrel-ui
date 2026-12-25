/* Linux: shortcuts for every program, through X11 or the desktop portal, and opening at login. The icon
 * beside the clock is SDL's. */
#include "../desktop.h"
#include "gio_linux.h"

#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* X11 and the portal know keys by these names, from SDL's 40 (Enter) to 82 (up). */
static const char *key_name(const KuiHotkey *key, char letter[2]) {
    static const char *const names[] = {
        "Return", "Escape", "BackSpace", "Tab", "space", "minus", "equal", "bracketleft", "bracketright", "backslash",
        "numbersign", "semicolon", "apostrophe", "grave", "comma", "period", "slash", NULL, "F1", "F2", "F3", "F4", "F5", "F6",
        "F7", "F8", "F9", "F10", "F11", "F12", NULL, NULL, NULL, "Insert", "Home", "Prior", "Delete", "End", "Next", "Right",
        "Left", "Down", "Up"};
    if (key->scan >= 4 && key->scan < 40) {
        letter[0] = key->typed;
        letter[1] = '\0';
        return letter;
    }
    return key->scan >= 40 && key->scan < 40 + (int)SDL_arraysize(names) ? names[key->scan - 40] : NULL;
}

/* X11, whose library is there when a window of it is. Its key event has had this shape since 1987. */
typedef struct {
    int type;
    unsigned long serial;
    int sent;
    void *display;
    unsigned long window, root, below, time;
    int x, y, root_x, root_y;
    unsigned state, code;
} XKey;

enum { X_PRESS = 2, X_RELEASE = 3, X_SHIFT = 1, X_LOCK = 2, X_CONTROL = 4, X_ALT = 8, X_NUMLOCK = 16 };

static struct {
    void *display;
    unsigned long root;
    KuiApp app;
    struct { unsigned code, mods; } key[KUI_HOTKEYS];
    int count;
    unsigned released; /* the key that went up last, and when */
    unsigned long when;
    bool hooked;
    int (*grab)(void *, int, unsigned, unsigned long, int, int, int);
    int (*ungrab)(void *, int, unsigned, unsigned long);
    unsigned long (*symbol)(const char *);
    unsigned char (*code)(void *, unsigned long);
    unsigned long (*root_of)(void *);
    int (*sync)(void *, int);
    int (*(*handler)(int (*)(void *, void *)))(void *, void *);
} x;

static bool g_x_refused;
static int refused(void *display, void *error) {
    (void)display; (void)error;
    g_x_refused = true;
    return 0;
}

static bool SDLCALL on_x_event(void *data, union _XEvent *event) {
    (void)data;
    const XKey *key = (const XKey *)event;
    if ((key->type != X_PRESS && key->type != X_RELEASE) || key->window != x.root) return true;
    /* A held key goes up and down again at one moment. */
    bool again = key->type == X_PRESS && key->code == x.released && key->time == x.when;
    if (key->type == X_RELEASE) {
        x.released = key->code;
        x.when = key->time;
    }
    unsigned mods = key->state & (X_SHIFT | X_CONTROL | X_ALT);
    for (int i = 0; key->type == X_PRESS && !again && i < x.count; i++)
        if (x.key[i].code == key->code && x.key[i].mods == mods) kui_desktop_command(x.app, i);
    return false;
}

static bool x11(KuiAppRec *app) {
    if (x.display != NULL) return true;
    void *display = SDL_GetPointerProperty(SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
    void *library = display != NULL ? dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL) : NULL;
    if (library == NULL) return false;
    struct { void **at; const char *name; } wanted[] = {
        {(void **)&x.grab, "XGrabKey"}, {(void **)&x.ungrab, "XUngrabKey"}, {(void **)&x.symbol, "XStringToKeysym"},
        {(void **)&x.code, "XKeysymToKeycode"}, {(void **)&x.root_of, "XDefaultRootWindow"}, {(void **)&x.sync, "XSync"},
        {(void **)&x.handler, "XSetErrorHandler"}};
    for (size_t i = 0; i < SDL_arraysize(wanted); i++) {
        *wanted[i].at = dlsym(library, wanted[i].name);
        if (*wanted[i].at == NULL) return false;
    }
    x.display = display;
    x.root = x.root_of(display);
    SDL_SetX11EventHook(on_x_event, NULL);
    return true;
}

static void x11_hotkeys(KuiAppRec *app, KuiHotkey *keys, int count) {
    /* The locks count as modifiers, so each shortcut is asked for with and without them. */
    static const unsigned locks[] = {0, X_LOCK, X_NUMLOCK, X_LOCK | X_NUMLOCK};
    int (*before)(void *, void *) = x.handler(refused);
    x.app = app->handle;
    for (int i = 0; i < x.count; i++)
        for (int l = 0; l < 4 && x.key[i].code != 0; l++) x.ungrab(x.display, (int)x.key[i].code, x.key[i].mods | locks[l], x.root);
    for (int i = 0; i < count; i++) {
        char letter[2];
        const char *name = key_name(&keys[i], letter);
        unsigned code = name != NULL ? x.code(x.display, x.symbol(name)) : 0;
        unsigned mods = X_CONTROL | ((keys[i].mods & KUI_MOD_SHIFT) != 0 ? X_SHIFT : 0u) | ((keys[i].mods & KUI_MOD_ALT) != 0 ? X_ALT : 0u);
        g_x_refused = false;
        for (int l = 0; l < 4 && code != 0; l++) x.grab(x.display, (int)code, mods | locks[l], x.root, 0, 1, 1);
        x.sync(x.display, 0); /* a refusal arrives as an error */
        keys[i].refused = code == 0 || g_x_refused;
        for (int l = 0; l < 4 && g_x_refused; l++) x.ungrab(x.display, (int)code, mods | locks[l], x.root);
        x.key[i].code = keys[i].refused ? 0 : code;
        x.key[i].mods = mods;
    }
    x.count = count;
    x.sync(x.display, 0);
    x.handler(before);
}

/* Wayland: the desktop's portal, which asks the person which keys to give. */
typedef struct {
    KuiApp app;
    KuiHotkey keys[KUI_HOTKEYS]; /* the app's own order */
    KuiHotkey *shown; /* where `refused` goes */
    int count, step; /* 0: no session yet, 1: session, 2: shortcuts given */
    char *session;
    void *context;
    SDL_AtomicInt over;
} Asked;

static Asked *g_asked;
static SDL_Thread *g_thread;
static const char PORTAL[] = "org.freedesktop.portal.Desktop", DESKTOP_PATH[] = "/org/freedesktop/portal/desktop",
                  SHORTCUTS[] = "org.freedesktop.portal.GlobalShortcuts";

static void refuse_all(Asked *asked) {
    for (int i = 0; i < asked->count; i++) asked->shown[i].refused = true;
    kui_app_post(asked->app, 0, NULL); /* the view may tell the person */
}

static GVariant *call(GBus *bus, const char *path, const char *interface, const char *method, GVariant *given) {
    return kui_gio.call(bus, PORTAL, path, interface, method, given, NULL, 0, 5000, NULL, NULL);
}

static char *quoted(const char *text) {
    char *out = SDL_malloc(strlen(text) * 2 + 1), *to = out;
    for (; out != NULL && *text != '\0'; text++) {
        if (*text == '\'' || *text == '\\') *to++ = '\\';
        *to++ = *text;
    }
    if (out != NULL) *to = '\0';
    return out;
}

static bool bind(GBus *bus, Asked *asked) {
    char *list = SDL_strdup("");
    for (int i = 0; i < asked->count && list != NULL; i++) {
        char letter[2], *more = NULL, *name = quoted(asked->keys[i].name);
        const char *key = key_name(&asked->keys[i], letter);
        /* Without a key of its own the person can still choose one. */
        if (name != NULL && SDL_asprintf(&more, "%s%s('%s', {'description': <'%s'>%s%s%s%s%s})", list, i > 0 ? ", " : "", name, name,
                                         key != NULL ? ", 'preferred_trigger': <'CTRL+" : "",
                                         key != NULL && (asked->keys[i].mods & KUI_MOD_SHIFT) != 0 ? "SHIFT+" : "",
                                         key != NULL && (asked->keys[i].mods & KUI_MOD_ALT) != 0 ? "ALT+" : "",
                                         key != NULL ? key : "", key != NULL ? "'>" : "") < 0) more = NULL;
        SDL_free(name);
        SDL_free(list);
        list = more;
    }
    char *words = NULL;
    GVariant *given = NULL, *answer = NULL;
    if (list != NULL && SDL_asprintf(&words, "(objectpath '%s', @a(sa{sv}) [%s], '', @a{sv} {'handle_token': <'kui_bind'>})",
                                     asked->session, list) > 0)
        given = kui_gio.parsed(NULL, words, NULL, NULL, NULL);
    if (given != NULL) {
        answer = call(bus, DESKTOP_PATH, SHORTCUTS, "BindShortcuts", given);
        kui_gio.unref(given);
    }
    if (answer != NULL) kui_gio.unref(answer);
    SDL_free(words);
    SDL_free(list);
    return answer != NULL;
}

static void on_answer(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                      GVariant *parameters, void *data) {
    (void)sender; (void)interface; (void)name;
    Asked *asked = data;
    /* The same connection carries the answers to other questions of this app. */
    if (strstr(path, asked->step == 0 ? "/kui_keys" : "/kui_bind") == NULL) return;
    unsigned code = 2;
    GVariant *given = NULL;
    kui_gio.get(parameters, "(u@a{sv})", &code, &given);
    if (code == 0 && asked->step == 0 && given != NULL && kui_gio.lookup(given, "session_handle", "s", &asked->session) &&
        strpbrk(asked->session, "'\\") == NULL) {
        asked->step = 1;
        if (!bind(bus, asked)) refuse_all(asked);
    } else if (code == 0 && asked->step == 1) asked->step = 2;
    else refuse_all(asked);
    if (given != NULL) kui_gio.unref(given);
}

static void on_shortcut(GBus *bus, const char *sender, const char *path, const char *interface, const char *name,
                        GVariant *parameters, void *data) {
    (void)bus; (void)sender; (void)path; (void)interface; (void)name;
    Asked *asked = data;
    char *session = NULL, *pressed = NULL;
    kui_gio.get(parameters, "(ost@a{sv})", &session, &pressed, NULL, NULL);
    for (int i = 0; i < asked->count && pressed != NULL && asked->session != NULL && strcmp(session, asked->session) == 0; i++)
        if (strcmp(asked->keys[i].name, pressed) == 0) kui_desktop_command(asked->app, i);
    free(session);
    free(pressed);
}

static int SDLCALL keep_shortcuts(void *data) {
    Asked *asked = data;
    kui_gio.context_push(asked->context);
    GBus *bus = kui_gio.bus(2 /* the session's */, NULL, NULL);
    unsigned answers = 0, presses = 0;
    GVariant *made = NULL;
    if (bus != NULL) {
        answers = kui_gio.subscribe(bus, PORTAL, "org.freedesktop.portal.Request", "Response", NULL, NULL, 0, on_answer, asked, NULL);
        presses = kui_gio.subscribe(bus, PORTAL, SHORTCUTS, "Activated", DESKTOP_PATH, NULL, 0, on_shortcut, asked, NULL);
        GVariant *given = kui_gio.parsed(NULL, "(@a{sv} {'handle_token': <'kui_keys'>, 'session_handle_token': <'kui_keys'>},)", NULL, NULL, NULL);
        made = given != NULL ? call(bus, DESKTOP_PATH, SHORTCUTS, "CreateSession", given) : NULL;
        if (given != NULL) kui_gio.unref(given);
    }
    if (made != NULL) kui_gio.unref(made);
    else refuse_all(asked);
    while (made != NULL && SDL_GetAtomicInt(&asked->over) == 0) kui_gio.context_iterate(asked->context, 1);
    if (bus != NULL) {
        GVariant *closed = asked->session != NULL ? call(bus, asked->session, "org.freedesktop.portal.Session", "Close", NULL) : NULL;
        if (closed != NULL) kui_gio.unref(closed);
        kui_gio.unsubscribe(bus, answers);
        kui_gio.unsubscribe(bus, presses);
        while (kui_gio.context_iterate(asked->context, 0)) {}
        kui_gio.object_unref(bus);
    }
    kui_gio.context_pop(asked->context);
    return 0;
}

static void portal_hotkeys(KuiAppRec *app, KuiHotkey *keys, int count) {
    if (g_asked != NULL) {
        SDL_SetAtomicInt(&g_asked->over, 1);
        kui_gio.context_wakeup(g_asked->context);
        SDL_WaitThread(g_thread, NULL);
        kui_gio.context_unref(g_asked->context);
        free(g_asked->session);
        SDL_free(g_asked);
        g_asked = NULL;
    }
    if (count == 0) return;
    Asked *asked = kui_gio_open() ? SDL_calloc(1, sizeof(*asked)) : NULL;
    if (asked != NULL) {
        asked->app = app->handle;
        asked->shown = keys;
        asked->count = count;
        memcpy(asked->keys, keys, (size_t)count * sizeof(*keys));
        asked->context = kui_gio.context_new();
        g_thread = SDL_CreateThread(keep_shortcuts, "kui-shortcuts", asked);
        if (g_thread != NULL) {
            g_asked = asked;
            return;
        }
        kui_gio.context_unref(asked->context);
        SDL_free(asked);
    }
    for (int i = 0; i < count; i++) keys[i].refused = true;
}

void kui_desktop_hotkeys(KuiAppRec *app, KuiHotkey *keys, int count) {
    if (x11(app)) x11_hotkeys(app, keys, count);
    else portal_hotkeys(app, keys, count);
}

/* GNOME shows icons only with an extension, which then answers to this name as other desktops do. */
bool kui_desktop_shows_trays(void) {
    if (!kui_gio_open()) return false;
    GBus *bus = kui_gio.bus(2 /* the session's */, NULL, NULL);
    if (bus == NULL) return false;
    int here = 0;
    GVariant *answer = kui_gio.call(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
                                    kui_gio.make("(s)", "org.kde.StatusNotifierWatcher"), NULL, 0, 2000, NULL, NULL);
    if (answer != NULL) {
        kui_gio.get(answer, "(b)", &here);
        kui_gio.unref(answer);
    }
    kui_gio.object_unref(bus);
    return here != 0;
}

/* Packaging puts the icon beside the program, under the program's name. */
SDL_Surface *kui_desktop_icon(void) {
    char path[4100];
    ssize_t length = readlink("/proc/self/exe", path, 4095);
    if (length <= 0) return NULL;
    memcpy(path + length, ".png", 5);
    return access(path, R_OK) == 0 ? SDL_LoadPNG(path) : NULL;
}

void kui_desktop_keep(KuiAppRec *app) { (void)app; }

/* Desktops start what these files name. */
static bool login_file(char *path, size_t room, bool folder) {
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME"), *id = kui_instance_id();
    if (id[0] == '\0' || strchr(id, '/') != NULL) return false;
    int length = config != NULL && config[0] == '/' ? snprintf(path, room, "%s/autostart", config)
                 : home != NULL && home[0] == '/'   ? snprintf(path, room, "%s/.config/autostart", home)
                                                    : -1;
    if (length < 0 || (size_t)length >= room || (folder && !SDL_CreateDirectory(path))) return false;
    return (size_t)snprintf(path + length, room - (size_t)length, "/%s.desktop", id) < room - (size_t)length;
}

/* One word of an Exec line. Its rules quote twice: as a string of the file, and as a word of the command. */
static char *exec_word(const char *word) {
    char *out = SDL_malloc(strlen(word) * 4 + 3), *to = out;
    if (out == NULL) return NULL;
    *to++ = '"';
    for (; *word != '\0'; word++) {
        if (*word == '%') *to++ = '%';
        else if (*word == '\\') { *to++ = '\\'; *to++ = '\\'; *to++ = '\\'; }
        else if (strchr("\"`$", *word) != NULL) { *to++ = '\\'; *to++ = '\\'; }
        *to++ = *word;
    }
    *to++ = '"';
    *to = '\0';
    return out;
}

static char *login_entry(const char *program) {
    char *word = exec_word(program), *text = NULL;
    const char *title = kui_instance_title()[0] != '\0' ? kui_instance_title() : kui_instance_id();
    /* TryExec: an app that was removed leaves nothing to start. */
    if (word != NULL && strchr(program, '\n') == NULL && strchr(title, '\n') == NULL &&
        SDL_asprintf(&text, "[Desktop Entry]\nType=Application\nName=%s\nTryExec=%s\nExec=%s --at-login\n", title, program, word) < 0)
        text = NULL;
    SDL_free(word);
    return text;
}

const char *kui_desktop_login_set(const char *program, bool on) {
    char path[4200];
    if (!login_file(path, sizeof(path), on)) return "this desktop has no folder for programs that open at login";
    if (!on) return unlink(path) == 0 || errno == ENOENT ? NULL : "the system refused";
    char *text = login_entry(program);
    bool saved = text != NULL && SDL_SaveFile(path, text, strlen(text));
    SDL_free(text);
    return saved ? NULL : "the system refused";
}

bool kui_desktop_login(const char *program) {
    char path[4200], *wanted = login_entry(program);
    size_t size = 0;
    char *found = login_file(path, sizeof(path), false) ? SDL_LoadFile(path, &size) : NULL;
    /* A desktop's settings turn an entry off by adding a line. */
    bool on = found != NULL && wanted != NULL && strncmp(found, wanted, strlen(wanted)) == 0 && strstr(found, "Hidden=true") == NULL &&
              strstr(found, "X-GNOME-Autostart-enabled=false") == NULL;
    SDL_free(found);
    SDL_free(wanted);
    return on;
}
