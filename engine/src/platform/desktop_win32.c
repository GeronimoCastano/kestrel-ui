/* Windows: shortcuts for every program and opening at login. The icon beside the clock is SDL's. */
#include "../desktop.h"
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static HWND g_window; /* unseen, for the shortcuts */
static KuiApp g_app;
static int g_asked;

static LRESULT CALLBACK heard(HWND window, UINT message, WPARAM id, LPARAM data) {
    if (message != WM_HOTKEY) return DefWindowProcW(window, message, id, data);
    kui_desktop_command(g_app, (int)id);
    return 0;
}

static UINT virtual_key(const KuiHotkey *key) {
    if ((key->typed >= 'a' && key->typed <= 'z') || (key->typed >= '0' && key->typed <= '9'))
        return (UINT)SDL_toupper(key->typed);
    if (key->typed != '\0') {
        SHORT found = VkKeyScanW((WCHAR)key->typed);
        return found == -1 ? 0 : (UINT)(found & 0xff);
    }
    static const BYTE enter[] = {VK_RETURN, VK_ESCAPE, VK_BACK, VK_TAB, VK_SPACE};
    static const BYTE insert[] = {VK_INSERT, VK_HOME, VK_PRIOR, VK_DELETE, VK_END, VK_NEXT, VK_RIGHT, VK_LEFT, VK_DOWN, VK_UP};
    if (key->scan >= 40 && key->scan <= 44) return enter[key->scan - 40];
    if (key->scan >= 58 && key->scan <= 69) return (UINT)(VK_F1 + key->scan - 58);
    return key->scan >= 73 && key->scan <= 82 ? insert[key->scan - 73] : 0;
}

void kui_desktop_hotkeys(KuiAppRec *app, KuiHotkey *keys, int count) {
    if (g_window == NULL && count > 0) {
        WNDCLASSW kind = {.lpfnWndProc = heard, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"kui shortcuts"};
        RegisterClassW(&kind);
        g_window = CreateWindowExW(0, kind.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, kind.hInstance, NULL);
    }
    g_app = app->handle;
    while (g_asked > 0) UnregisterHotKey(g_window, --g_asked);
    for (int i = 0; i < count; i++) {
        UINT code = virtual_key(&keys[i]);
        UINT mods = MOD_CONTROL | MOD_NOREPEAT | ((keys[i].mods & KUI_MOD_SHIFT) != 0 ? MOD_SHIFT : 0u) |
                    ((keys[i].mods & KUI_MOD_ALT) != 0 ? MOD_ALT : 0u);
        keys[i].refused = g_window == NULL || code == 0 || !RegisterHotKey(g_window, i, mods, code);
    }
    g_asked = count;
}

bool kui_desktop_shows_trays(void) {
    /* The icon that packaging put into the program. */
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1");
    return true;
}
SDL_Surface *kui_desktop_icon(void) { return NULL; }
void kui_desktop_keep(KuiAppRec *app) { (void)app; }

#define RUN L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
/* What the person turned off in Task Manager stands here. */
#define APPROVED L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"

static bool entry(const char *program, wchar_t *name, wchar_t *command, int room) {
    wchar_t path[4096];
    if (MultiByteToWideChar(CP_UTF8, 0, kui_instance_id(), -1, name, 256) <= 1 ||
        MultiByteToWideChar(CP_UTF8, 0, program, -1, path, 4096) <= 1) return false;
    return swprintf(command, (size_t)room, L"\"%ls\" --at-login", path) > 0;
}

const char *kui_desktop_login_set(const char *program, bool on) {
    wchar_t name[256], command[4200];
    if (!entry(program, name, command, 4200)) return "the app has no id";
    LSTATUS status = on ? RegSetKeyValueW(HKEY_CURRENT_USER, RUN, name, REG_SZ, command, (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)))
                        : RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, name);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, APPROVED, name);
    return status == ERROR_SUCCESS || (!on && status == ERROR_FILE_NOT_FOUND) ? NULL : "Windows refused";
}

bool kui_desktop_login(const char *program) {
    wchar_t name[256], command[4200], found[4200];
    DWORD size = sizeof(found);
    if (!entry(program, name, command, 4200) ||
        RegGetValueW(HKEY_CURRENT_USER, RUN, name, RRF_RT_REG_SZ, NULL, found, &size) != ERROR_SUCCESS ||
        wcscmp(found, command) != 0) return false;
    BYTE state[12] = {0};
    size = sizeof(state);
    RegGetValueW(HKEY_CURRENT_USER, APPROVED, name, RRF_RT_REG_BINARY, NULL, state, &size);
    return (state[0] & 1) == 0;
}
