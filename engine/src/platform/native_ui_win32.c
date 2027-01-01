#include "../internal.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <commctrl.h>
#include <dwmapi.h>

typedef HRESULT (WINAPI *KuiTaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

static HRESULT kui_task_dialog(const TASKDIALOGCONFIG *config, int *button,
                               int *radio, BOOL *verification) {
    HMODULE library = GetModuleHandleA("comctl32.dll");
    if (library == NULL) library = LoadLibraryA("comctl32.dll");
    if (library == NULL) return E_FAIL;
    KuiTaskDialogIndirect call = (KuiTaskDialogIndirect)(void *)GetProcAddress(library,
                                                                              "TaskDialogIndirect");
    return call != NULL ? call(config, button, radio, verification) : E_FAIL;
}

/* The title of the app's window, or NULL, which makes Windows show the program's file name. */
static const wchar_t *app_title(void) {
    static wchar_t title[256];
    HWND window = GetActiveWindow();
    return window != NULL && GetWindowTextW(window, title, 256) > 0 ? title : NULL;
}

bool kui_native_platform_available(KuiAppRec *app, int control) {
    (void)app;
    return control == KUI_NATIVE_ALERT || control == KUI_NATIVE_PICKER ||
           control == KUI_NATIVE_LIST || control == KUI_NATIVE_TABS ||
           control == KUI_NATIVE_TOGGLE;
}

static int native_choice(const char *title, const char *items, int initial) {
    wchar_t wide_title[256] = L"";
    MultiByteToWideChar(CP_UTF8, 0, title != NULL ? title : "", -1, wide_title, 256);
    const char *source = items != NULL ? items : "";
    int count = 1;
    for (const char *cursor = source; *cursor != '\0'; cursor++) {
        if (*cursor == '\n') count++;
    }
    if (count > 32) count = 32;
    TASKDIALOG_BUTTON *buttons = calloc((size_t)count, sizeof(*buttons));
    wchar_t **labels = calloc((size_t)count, sizeof(*labels));
    if (buttons == NULL || labels == NULL) { free(buttons); free(labels); return -1; }
    const char *start = source;
    int index = 0;
    for (const char *cursor = source; index < count; cursor++) {
        if (*cursor == '\n' || *cursor == '\0') {
            size_t length = (size_t)(cursor - start);
            if (length > 255) length = 255;
            wchar_t *label = calloc(length + 1, sizeof(wchar_t));
            MultiByteToWideChar(CP_UTF8, 0, start, (int)length, label, (int)length + 1);
            labels[index] = label;
            buttons[index].nButtonID = 100 + index;
            buttons[index].pszButtonText = label;
            index++;
            if (*cursor == '\0') break;
            start = cursor + 1;
        }
    }
    TASKDIALOGCONFIG config = {0};
    config.cbSize = sizeof(config);
    config.pszWindowTitle = app_title();
    config.pszMainInstruction = wide_title;
    config.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
    config.cRadioButtons = (UINT)index;
    config.pRadioButtons = buttons;
    config.nDefaultRadioButton = 100 + (initial >= 0 && initial < index ? initial : 0);
    config.nDefaultButton = IDOK;
    int selected = -1;
    int pressed = 0;
    if (kui_task_dialog(&config, &pressed, &selected, NULL) == S_OK &&
        pressed == IDOK && selected >= 100 && selected < 100 + index) {
        selected -= 100;
    } else {
        selected = -1;
    }
    for (int i = 0; i < count; i++) free(labels[i]);
    free(labels);
    free(buttons);
    return selected;
}

int kui_native_platform_picker(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return native_choice(title, items, initial);
}

int kui_native_platform_list(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return native_choice(title, items, initial);
}

int kui_native_platform_tabs(KuiAppRec *app, const char *title, const char *items, int initial) {
    (void)app;
    return native_choice(title, items, initial);
}

int kui_native_platform_toggle(KuiAppRec *app, const char *title, const char *message, int initial) {
    (void)app;
    wchar_t wide_title[256] = L"";
    wchar_t wide_message[1024] = L"";
    MultiByteToWideChar(CP_UTF8, 0, title != NULL ? title : "", -1, wide_title, 256);
    MultiByteToWideChar(CP_UTF8, 0, message != NULL ? message : "", -1, wide_message, 1024);
    BOOL checked = initial != 0 ? TRUE : FALSE;
    TASKDIALOGCONFIG config = {0};
    config.cbSize = sizeof(config);
    config.pszWindowTitle = app_title();
    config.pszMainInstruction = wide_title;
    config.pszContent = wide_message;
    config.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
    char enabled[64];
    wchar_t wide_enabled[64] = L"";
    kui_say(enabled, sizeof(enabled), "Enabled", NULL);
    MultiByteToWideChar(CP_UTF8, 0, enabled, -1, wide_enabled, 64);
    config.pszVerificationText = wide_enabled;
    if (checked) config.dwFlags |= TDF_VERIFICATION_FLAG_CHECKED;
    int pressed = 0;
    BOOL verification = checked;
    if (kui_task_dialog(&config, &pressed, NULL, &verification) == S_OK && pressed == IDOK) {
        return verification ? 1 : 0;
    }
    return -1;
}

int kui_native_platform_color(KuiAppRec *app, unsigned int initial) {
    if (app == NULL || app->window == NULL) return -1;
    HWND window = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
                                               SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    static COLORREF custom[16];
    CHOOSECOLORW choice = {0};
    choice.lStructSize = sizeof(choice);
    choice.hwndOwner = window;
    choice.rgbResult = RGB((initial >> 16) & 0xFF, (initial >> 8) & 0xFF, initial & 0xFF);
    choice.lpCustColors = custom;
    choice.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&choice)) return -1;
    return (int)(0xFF000000u | (GetRValue(choice.rgbResult) << 16) |
                 (GetGValue(choice.rgbResult) << 8) | GetBValue(choice.rgbResult));
}

int kui_native_platform_popup(KuiAppRec *app, const char *items, int x, int y) {
    if (app == NULL || app->window == NULL || items == NULL) return -1;
    HWND window = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
                                               SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (window == NULL) return -1;
    HMENU menu = CreatePopupMenu();
    if (menu == NULL) return -1;
    /* The answer is the line of the item, and a separator is a line too. */
    const char *cursor = items;
    for (int line = 0; *cursor != '\0'; line++) {
        const char *end = strchr(cursor, '\n');
        size_t length = end != NULL ? (size_t)(end - cursor) : strlen(cursor);
        if (length == 0 || (length == 1 && cursor[0] == '-')) {
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
        } else {
            wchar_t label[256];
            int written = MultiByteToWideChar(CP_UTF8, 0, cursor, (int)length, label, 255);
            label[written > 0 ? written : 0] = L'\0';
            AppendMenuW(menu, MF_STRING, (UINT_PTR)(line + 1), label);
        }
        if (end == NULL) break;
        cursor = end + 1;
    }
    POINT point = {(LONG)SDL_lround(x * app->scale), (LONG)SDL_lround(y * app->scale)};
    ClientToScreen(window, &point);
    int selected = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY |
                                       (app->mirrored ? TPM_LAYOUTRTL | TPM_RIGHTALIGN : 0),
                                       point.x, point.y, 0, window, NULL);
    DestroyMenu(menu);
    return selected > 0 ? selected - 1 : -1;
}

int kui_native_platform_alert(KuiAppRec *app, const char *title, const char *message,
                              const char *buttons) {
    return kui_message_box(app, title, message, buttons);
}

bool kui_native_platform_tabbar_show(KuiAppRec *app, const char *items, int selected) {
    (void)app; (void)items; (void)selected;
    return false;
}

void kui_native_platform_tabbar_hide(KuiAppRec *app) { (void)app; }

int kui_native_platform_tabbar_height(KuiAppRec *app) { (void)app; return 0; }

bool kui_native_platform_button(KuiAppRec *app, const char *key, const char *symbol, const char *label,
                                int style, uint32_t tint, int msg) {
    (void)app; (void)key; (void)symbol; (void)label; (void)style; (void)tint; (void)msg;
    return false;
}

void kui_native_platform_sync_buttons(KuiAppRec *app) { (void)app; }

void kui_native_platform_buttons_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_date_picker(KuiAppRec *app, const char *key, int mode, int date, int time, int msg) {
    (void)app; (void)key; (void)mode; (void)date; (void)time; (void)msg;
    return false;
}

int kui_native_platform_date_value(KuiAppRec *app, const char *key) { (void)app; (void)key; return -1; }

int kui_native_platform_time_value(KuiAppRec *app, const char *key) { (void)app; (void)key; return -1; }

void kui_native_platform_sync_date_pickers(KuiAppRec *app) { (void)app; }

void kui_native_platform_date_pickers_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_switch(KuiAppRec *app, const char *key, bool on, uint32_t tint, int msg) {
    (void)app; (void)key; (void)on; (void)tint; (void)msg;
    return false;
}

void kui_native_platform_sync_switches(KuiAppRec *app) { (void)app; }
void kui_native_platform_commit(KuiAppRec *app) { (void)app; }

void kui_native_platform_switches_clear(KuiAppRec *app) { (void)app; }

bool kui_native_platform_glass_cluster(KuiAppRec *app, const char *first, const char *second,
                                       int style, uint32_t tint, double corner_radius, double spacing) {
    (void)app; (void)first; (void)second; (void)style; (void)tint;
    (void)corner_radius; (void)spacing; return false;
}

bool kui_native_platform_glass_styled(KuiAppRec *app, const char *title, const char *body,
                                      int style, uint32_t tint, double corner_radius, bool interactive) {
    (void)app; (void)title; (void)body; (void)style; (void)tint;
    (void)corner_radius; (void)interactive; return false;
}

bool kui_native_platform_glass(KuiAppRec *app, const char *title, const char *body) {
    (void)app; (void)title; (void)body; return false;
}

bool kui_native_platform_sheet(KuiAppRec *app, const char *title, const char *body) {
    (void)app; (void)title; (void)body; return false;
}

bool kui_native_platform_haptic(KuiAppRec *app, int style) {
    (void)app; (void)style;
    return false;
}

bool kui_native_platform_window_material(KuiAppRec *app, int material) {
    if (app == NULL || app->window == NULL) return false;
    HWND window = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
                                               SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (window == NULL) return false;
    int backdrop;
    switch (material) {
        case KUI_WINDOW_MATERIAL_MICA: backdrop = 2; break;
        case KUI_WINDOW_MATERIAL_ACRYLIC: backdrop = 3; break;
        case KUI_WINDOW_MATERIAL_TABBED: backdrop = 4; break;
        case KUI_WINDOW_MATERIAL_NONE: backdrop = 1; break;
        default: return false;
    }
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof dark);
    HRESULT result = DwmSetWindowAttribute(window, 38, &backdrop, sizeof backdrop);
    if (SUCCEEDED(result)) {
        MARGINS margins = {-1, -1, -1, -1};
        DwmExtendFrameIntoClientArea(window, &margins);
    }
    return SUCCEEDED(result);
}
