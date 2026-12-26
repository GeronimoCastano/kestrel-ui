#include "../internal.h"
#include <windows.h>
#include <SDL3/SDL.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>

#define KUI_MENU_MAX 64
#define KUI_MENU_TOP 8

typedef struct {
    int id;
    int message;
    int hotkey;
    /* The English title of an item that the framework adds, or empty, and its shortcut. */
    char english[64];
    wchar_t shortcut[32];
} KuiWinMenuCommand;

static HWND g_window;
static WNDPROC g_previous_proc;
static KuiApp g_app;
static HMENU g_menu_bar;
static HMENU g_popups[KUI_MENU_TOP];
static wchar_t g_titles[KUI_MENU_TOP][64];
/* The English title of a menu that the framework opened. */
static const char *g_own[KUI_MENU_TOP];
/* The title that the window opened with, for About. */
static char g_name[128];
static int g_popup_count;
static KuiWinMenuCommand g_commands[KUI_MENU_MAX];
static int g_command_count;
static int g_next_id = 100;

static void wide(const char *source, wchar_t *target, int capacity) {
    if (capacity <= 0) return;
    if (source == NULL) { target[0] = L'\0'; return; }
    MultiByteToWideChar(CP_UTF8, 0, source, -1, target, capacity);
    target[capacity - 1] = L'\0';
}

static int virtual_key(int key) {
    if (key >= 'a' && key <= 'z') key = toupper(key);
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return key;
    switch (key) {
        case 8: return VK_BACK;
        case 9: return VK_TAB;
        case 13: return VK_RETURN;
        case 27: return VK_ESCAPE;
        case 32: return VK_SPACE;
        case 44: return VK_OEM_COMMA;
        case 46: return VK_DELETE;
        default: return 0;
    }
}

static UINT hotkey_modifiers(int mods) {
    UINT flags = 0;
    if (mods & (KUI_MOD_GUI | KUI_MOD_CTRL)) flags |= MOD_CONTROL;
    if (mods & KUI_MOD_ALT) flags |= MOD_ALT;
    if (mods & KUI_MOD_SHIFT) flags |= MOD_SHIFT;
    return flags;
}

static void shortcut_label(char *target, size_t capacity, int key, int mods) {
    int vk = virtual_key(key);
    if (vk == 0 || capacity < 8) return;
    char text[32] = "";
    if (mods & (KUI_MOD_GUI | KUI_MOD_CTRL)) strncat(text, "Ctrl+", sizeof(text) - strlen(text) - 1);
    if (mods & KUI_MOD_ALT) strncat(text, "Alt+", sizeof(text) - strlen(text) - 1);
    if (mods & KUI_MOD_SHIFT) strncat(text, "Shift+", sizeof(text) - strlen(text) - 1);
    char name[2] = {(char)(key == 44 ? ',' : vk), 0};
    strncat(text, name, sizeof(text) - strlen(text) - 1);
    snprintf(target, capacity, "\t%s", text);
}

static LRESULT CALLBACK menu_window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_HOTKEY && g_app != 0) {
        int id = (int)wparam;
        for (int i = 0; i < g_command_count; i++) {
            if (g_commands[i].id == id) {
                kui_app_post(g_app, g_commands[i].message, NULL);
                return 0;
            }
        }
    }
    if (message == WM_COMMAND && HIWORD(wparam) == 0) {
        int id = LOWORD(wparam);
        for (int i = 0; i < g_command_count; i++) {
            if (g_commands[i].id == id && g_app != 0) {
                kui_app_post(g_app, g_commands[i].message, NULL);
                return 0;
            }
        }
    }
    return CallWindowProcW(g_previous_proc, window, message, wparam, lparam);
}

static HWND window_for(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || app->window == NULL) return NULL;
    return (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
                                        SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
}

static const char *name_of(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (g_name[0] == '\0' && app != NULL && app->window != NULL)
        snprintf(g_name, sizeof(g_name), "%s", SDL_GetWindowTitle(app->window));
    return g_name;
}

bool kui_native_menu_platform_add(KuiApp app, const char *menu, const char *item,
                                  int key, int mods, int msg) {
    (void)key; (void)mods;
    /* "App" is the macOS application menu; Windows apps keep Settings and Quit under File, and
     * the items around About under Help. */
    const char *own = menu == NULL ? NULL : strcmp(menu, "App") == 0 ? "File" : strcmp(menu, "About") == 0 ? "Help" : NULL;
    const char *english = item;
    char said_menu[64], said_item[192];
    if (own != NULL && item != NULL) {
        kui_say(said_menu, sizeof(said_menu), own, NULL);
        kui_say(said_item, sizeof(said_item), item, name_of(app));
        menu = said_menu;
        item = said_item;
    }
    HWND window = window_for(app);
    if (window == NULL || menu == NULL || item == NULL || g_command_count >= KUI_MENU_MAX) {
        return false;
    }
    if (g_window != window) {
        if (g_window != NULL) {
            for (int i = 0; i < g_command_count; i++)
                if (g_commands[i].hotkey) UnregisterHotKey(g_window, g_commands[i].id);
        }
        g_window = window;
        g_app = app;
        g_menu_bar = GetMenu(window);
        if (g_menu_bar == NULL) g_menu_bar = CreateMenu();
        g_previous_proc = (WNDPROC)SetWindowLongPtrW(window, GWLP_WNDPROC,
                                                     (LONG_PTR)menu_window_proc);
        g_popup_count = 0;
        g_command_count = 0;
    }
    wchar_t wide_menu[64];
    wide(menu, wide_menu, 64);
    HMENU popup = NULL;
    for (int i = 0; i < g_popup_count; i++) {
        if (wcscmp(g_titles[i], wide_menu) == 0) { popup = g_popups[i]; break; }
    }
    if (popup == NULL) {
        if (g_popup_count >= KUI_MENU_TOP) return false;
        popup = CreatePopupMenu();
        if (popup == NULL) return false;
        g_popups[g_popup_count] = popup;
        wcscpy(g_titles[g_popup_count], wide_menu);
        g_own[g_popup_count] = own;
        g_popup_count++;
        AppendMenuW(g_menu_bar, MF_POPUP, (UINT_PTR)popup, wide_menu);
    }
    wchar_t wide_item[192];
    wide(item, wide_item, 192);
    int id = g_next_id++;
    int vk = virtual_key(key);
    UINT hotkey_flags = hotkey_modifiers(mods);
    KuiWinMenuCommand *command = &g_commands[g_command_count];
    snprintf(command->english, sizeof(command->english), "%s", own != NULL ? english : "");
    command->shortcut[0] = L'\0';
    if (vk != 0 && hotkey_flags != 0) {
        char label[32];
        shortcut_label(label, sizeof(label), key, mods);
        wchar_t wide_label[32];
        wide(label, wide_label, 32);
        wcscpy(command->shortcut, wide_label);
        wcscat(wide_item, wide_label);
    }
    if (!AppendMenuW(popup, MF_STRING, (UINT_PTR)id, wide_item)) return false;
    g_commands[g_command_count].id = id;
    g_commands[g_command_count].message = msg;
    g_commands[g_command_count].hotkey = vk != 0 && hotkey_flags != 0 &&
        RegisterHotKey(window, id, hotkey_flags | MOD_NOREPEAT, (UINT)vk);
    g_command_count++;
    SetMenu(window, g_menu_bar);
    DrawMenuBar(window);
    return true;
}

/* Gives an entry of a menu a new title, and leaves the rest of it alone. */
static void rename_entry(HMENU menu, UINT entry, BOOL by_position, wchar_t *title) {
    MENUITEMINFOW info = {.cbSize = sizeof(info), .fMask = MIIM_STRING, .dwTypeData = title};
    SetMenuItemInfoW(menu, entry, by_position, &info);
}

void kui_native_menu_platform_words(void) {
    if (g_window == NULL) return;
    char said[192];
    wchar_t title[224];
    for (int i = 0; i < g_popup_count; i++) {
        if (g_own[i] == NULL) continue;
        kui_say(said, sizeof(said), g_own[i], NULL);
        wide(said, g_titles[i], 64);
        for (int at = 0; at < GetMenuItemCount(g_menu_bar); at++)
            if (GetSubMenu(g_menu_bar, at) == g_popups[i]) rename_entry(g_menu_bar, (UINT)at, TRUE, g_titles[i]);
    }
    for (int i = 0; i < g_command_count; i++) {
        if (g_commands[i].english[0] == '\0') continue;
        kui_say(said, sizeof(said), g_commands[i].english, g_name);
        wide(said, title, 192);
        wcscat(title, g_commands[i].shortcut);
        rename_entry(g_menu_bar, (UINT)g_commands[i].id, FALSE, title);
    }
    DrawMenuBar(g_window);
}

void kui_native_menu_platform_clear(KuiApp app) {
    (void)app;
    if (g_window == NULL) return;
    for (int i = 0; i < g_command_count; i++)
        if (g_commands[i].hotkey) UnregisterHotKey(g_window, g_commands[i].id);
    if (g_previous_proc != NULL) {
        SetWindowLongPtrW(g_window, GWLP_WNDPROC, (LONG_PTR)g_previous_proc);
    }
    SetMenu(g_window, NULL);
    if (g_menu_bar != NULL) DestroyMenu(g_menu_bar);
    g_menu_bar = NULL;
    g_window = NULL;
    g_previous_proc = NULL;
    g_app = 0;
    g_popup_count = 0;
    g_command_count = 0;
}
