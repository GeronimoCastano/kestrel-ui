/* What an app leaves on a desktop besides its window: shortcuts that work in every program, an icon beside
 * the clock, and its place among the programs that open at login. Phones have none of these. */
#include "desktop.h"
#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#elif defined(SDL_PLATFORM_MACOS)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
#define DESKTOP 0
#else
#define DESKTOP 1
#endif

static struct {
    KuiHotkey keys[KUI_HOTKEYS];
    int count;
    char *items; /* the tray's, or NULL while there is none */
    char *icon;
    bool tray; /* the desktop shows it */
    bool login; /* of a headless app */
} g_desktop;

void kui_desktop_command(KuiApp app, int index) { kui_app_post_command(app, index); }

static char typed(int scan) {
    static const char marks[] = "-=[]\\#;'`,./";
    if (scan >= 4 && scan <= 29) return (char)('a' + scan - 4);
    if (scan >= 30 && scan <= 38) return (char)('1' + scan - 30);
    if (scan == 39) return '0';
    return scan >= 45 && scan <= 56 ? marks[scan - 45] : '\0';
}

static void ask_hotkeys(KuiAppRec *app) {
#if DESKTOP
    if (!app->headless) {
        kui_desktop_hotkeys(app, g_desktop.keys, g_desktop.count);
        return;
    }
    for (int i = 0; i < g_desktop.count; i++) g_desktop.keys[i].refused = g_desktop.keys[i].scan == 0;
#else
    (void)app;
    for (int i = 0; i < g_desktop.count; i++) g_desktop.keys[i].refused = true;
#endif
}

void kui_hotkeys_set(KuiApp handle, const char *list) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return;
    g_desktop.count = 0;
    for (const char *line = list != NULL ? list : ""; *line != '\0' && g_desktop.count < KUI_HOTKEYS;) {
        KuiHotkey *key = &g_desktop.keys[g_desktop.count];
        size_t length = strcspn(line, "\n");
        int read = 0;
        *key = (KuiHotkey){0};
        if (sscanf(line, "%d %d %n", &key->scan, &key->mods, &read) == 2 && (size_t)read <= length) {
            SDL_strlcpy(key->name, line + read, SDL_min(length - (size_t)read + 1, sizeof(key->name)));
            /* Only the first of two commands gets a shortcut. */
            for (int i = 0; i < g_desktop.count; i++)
                if (g_desktop.keys[i].scan == key->scan && g_desktop.keys[i].mods == key->mods) key->scan = 0;
            key->typed = typed(key->scan);
            g_desktop.count++;
        }
        line += length + (line[length] == '\n');
    }
    ask_hotkeys(app);
}

bool kui_hotkey_refused(int index) {
    return index < 0 || index >= g_desktop.count || g_desktop.keys[index].refused;
}

/* The letters moved to other keys. */
void kui_desktop_layout_changed(KuiAppRec *app) {
    if (g_desktop.count > 0) ask_hotkeys(app);
}

static bool same(const char *a, const char *b) { return a == b || (a != NULL && b != NULL && strcmp(a, b) == 0); }

static void show_tray(KuiAppRec *app) {
    bool shown = g_desktop.items != NULL;
#if DESKTOP
    if (!app->headless) {
        const char *icon = g_desktop.icon != NULL && g_desktop.icon[0] != '\0' ? kui_image_file(g_desktop.icon) : NULL;
        shown = kui_desktop_tray(app, icon, g_desktop.items) && shown;
    }
#else
    shown = shown && app->headless;
#endif
    g_desktop.tray = shown;
}

bool kui_tray_set(KuiApp handle, bool shown, const char *icon, const char *items) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    if (!shown) items = icon = NULL;
    else if (items == NULL) items = "";
    if (same(items, g_desktop.items) && same(icon, g_desktop.icon)) return g_desktop.tray;
    SDL_free(g_desktop.items);
    SDL_free(g_desktop.icon);
    g_desktop.items = items != NULL ? SDL_strdup(items) : NULL;
    g_desktop.icon = icon != NULL ? SDL_strdup(icon) : NULL;
    show_tray(app);
    return g_desktop.tray;
}

int kui_tray_byte(int index) {
    if (g_desktop.items == NULL) return -1;
    return index >= 0 && (size_t)index < strlen(g_desktop.items) ? (unsigned char)g_desktop.items[index] : 0;
}

void kui_keep_running(KuiApp handle, bool keep) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || app->keeps_running == keep) return;
    app->keeps_running = keep;
#if DESKTOP
    if (!app->headless) {
        /* SDL would end the app with its last window. */
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, keep ? "0" : "1");
        if (keep) kui_desktop_keep(app);
    }
#endif
}

/* A Mac app comes back from the Dock. Elsewhere only the icon brings the window back. */
bool kui_window_close(KuiAppRec *app) {
#if defined(SDL_PLATFORM_MACOS)
    bool back = true;
#else
    /* The panel that holds the icons may have started after an app that opened at login. */
    if (!app->headless && !g_desktop.tray && g_desktop.items != NULL && app->keeps_running) show_tray(app);
    bool back = g_desktop.tray;
#endif
    if (!DESKTOP || !app->keeps_running || !back) return false;
    app->window_hidden = true;
    if (app->window != NULL && !app->headless) SDL_HideWindow(app->window);
    return true;
}

#if DESKTOP
/* The program to start at login. An AppImage unpacks itself into a new place each time, so its own file counts. */
static bool program_path(char *program, size_t room) {
#if defined(_WIN32)
    wchar_t wide[4096];
    DWORD length = GetModuleFileNameW(NULL, wide, 4096);
    return length > 0 && length < 4096 && WideCharToMultiByte(CP_UTF8, 0, wide, -1, program, (int)room, NULL, NULL) > 0;
#elif defined(SDL_PLATFORM_MACOS)
    uint32_t size = (uint32_t)room;
    return _NSGetExecutablePath(program, &size) == 0;
#else
    const char *image = getenv("APPIMAGE");
    if (image != NULL && image[0] == '/') return SDL_strlcpy(program, image, room) < room;
    ssize_t length = readlink("/proc/self/exe", program, room - 1);
    if (length <= 0) return false;
    program[length] = '\0';
    return true;
#endif
}
#endif

bool kui_login_set(KuiApp handle, bool on) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    app->native_error[0] = '\0';
    if (app->headless) {
        g_desktop.login = on;
        return true;
    }
#if DESKTOP
    char program[4096];
    const char *why = program_path(program, sizeof(program)) ? kui_desktop_login_set(program, on) : "the program's file was not found";
#else
    const char *why = "a phone opens no app when it starts";
#endif
    if (why != NULL) kui_system_error(app, why);
    return why == NULL;
}

bool kui_login_get(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return false;
    if (app->headless) return g_desktop.login;
#if DESKTOP
    char program[4096];
    return program_path(program, sizeof(program)) && kui_desktop_login(program);
#else
    return false;
#endif
}

#if DESKTOP && !defined(__APPLE__)
/* Windows and Linux: SDL's icon with a menu. */
static SDL_Tray *g_tray;
static KuiApp g_tray_app;

static void SDLCALL chosen(void *data, SDL_TrayEntry *entry) {
    (void)entry;
    int index = (int)(intptr_t)data;
    if (index == -1) kui_open_push(g_tray_app, "");
    else if (index == -2) SDL_PushEvent(&(SDL_Event){.type = SDL_EVENT_QUIT});
    else kui_desktop_command(g_tray_app, KUI_TRAY_FIRST + index);
}

static void item(SDL_TrayMenu *menu, const char *name, int index) {
    /* A single "&" underlines the next letter on Windows. */
    char label[300], *to = label;
    for (; *name != '\0' && to < label + sizeof(label) - 3; name++) {
        if (*name == '&') *to++ = '&';
        *to++ = *name;
    }
    *to = '\0';
    SDL_TrayEntry *entry = SDL_InsertTrayEntryAt(menu, -1, label, SDL_TRAYENTRY_BUTTON);
    if (entry != NULL) SDL_SetTrayEntryCallback(entry, chosen, (void *)(intptr_t)index);
}

bool kui_desktop_tray(KuiAppRec *app, const char *icon, const char *items) {
    if (items == NULL) {
        SDL_DestroyTray(g_tray);
        g_tray = NULL;
        return true;
    }
    if (!kui_desktop_shows_trays()) return false;
    const char *title = SDL_GetWindowTitle(app->window);
    int width = 0, height = 0;
    unsigned char *pixels = icon != NULL ? kui_image_pixels(icon, &width, &height) : NULL;
    SDL_Surface *surface = pixels != NULL ? SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels, width * 4)
                                          : kui_desktop_icon();
    if (g_tray == NULL) g_tray = SDL_CreateTray(surface, title);
    else if (surface != NULL) SDL_SetTrayIcon(g_tray, surface);
    SDL_DestroySurface(surface);
    free(pixels);
    if (g_tray == NULL) return false;
    g_tray_app = app->handle;
    SDL_TrayMenu *menu = SDL_GetTrayMenu(g_tray);
    if (menu == NULL) menu = SDL_CreateTrayMenu(g_tray);
    int count = 0;
    const SDL_TrayEntry **old = menu != NULL ? SDL_GetTrayEntries(menu, &count) : NULL;
    for (int i = count - 1; i >= 0; i--) SDL_RemoveTrayEntry((SDL_TrayEntry *)old[i]);
    char name[256];
    kui_say(name, sizeof(name), "Open {app}", title);
    item(menu, name, -1);
    if (items[0] != '\0') SDL_InsertTrayEntryAt(menu, -1, NULL, 0);
    for (int index = 0; *items != '\0'; index++) {
        size_t length = strcspn(items, "\n");
        SDL_strlcpy(name, items, SDL_min(length + 1, sizeof(name)));
        item(menu, name, index);
        items += length + (items[length] == '\n');
    }
    SDL_InsertTrayEntryAt(menu, -1, NULL, 0);
    kui_say(name, sizeof(name), "Quit {app}", title);
    item(menu, name, -2);
    return true;
}
#endif
