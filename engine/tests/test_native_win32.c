/* Exercise the production adapter against real TaskDialogIndirect. The loader
 * seam adds an automation callback; it does not simulate dialog results. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

static int failures, close_button = IDOK, radio_click = -1, toggle_click = -1;
static int expected_initial, checking_toggle;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static HRESULT CALLBACK drive(HWND window, UINT event, WPARAM wp, LPARAM lp, LONG_PTR data) {
    (void)wp; (void)lp; (void)data;
    if (event == TDN_CREATED) {
        if (radio_click >= 0)
            PostMessageW(window, TDM_CLICK_RADIO_BUTTON, 100 + radio_click, 0);
        if (toggle_click >= 0)
            PostMessageW(window, TDM_CLICK_VERIFICATION, toggle_click, 0);
        PostMessageW(window, TDM_CLICK_BUTTON, close_button, 0);
    }
    return S_OK;
}
static HRESULT WINAPI automated_dialog(const TASKDIALOGCONFIG *input, int *button,
                                       int *radio, BOOL *verification) {
    if (checking_toggle) {
        CHECK(!!(input->dwFlags & TDF_VERIFICATION_FLAG_CHECKED) == expected_initial);
    } else {
        CHECK(input->cRadioButtons == 3);
        CHECK(input->cButtons == 0);
        CHECK(input->nDefaultRadioButton == 100 + expected_initial);
        CHECK(input->pRadioButtons != NULL);
    }
    TASKDIALOGCONFIG config = *input;
    config.pfCallback = drive;
    return TaskDialogIndirect(&config, button, radio, verification);
}
static FARPROC test_resolve(HMODULE module, LPCSTR name) {
    if (!strcmp(name, "TaskDialogIndirect")) return (FARPROC)(void *)automated_dialog;
    return GetProcAddress(module, name);
}
#define GetProcAddress test_resolve
#include "../src/platform/native_ui_win32.c"
#undef GetProcAddress

int main(void) {
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_STANDARD_CLASSES};
    CHECK(InitCommonControlsEx(&controls));
    expected_initial = 1;
    CHECK(kui_native_platform_picker(NULL, "Keep initial", "Alpha\nBeta\nGamma", 1) == 1);
    radio_click = 2;
    CHECK(kui_native_platform_list(NULL, "Change selection", "Alpha\nBeta\nGamma", 1) == 2);
    close_button = IDCANCEL;
    CHECK(kui_native_platform_tabs(NULL, "Cancel", "Alpha\nBeta\nGamma", 1) == -1);
    close_button = IDOK;
    radio_click = -1;
    expected_initial = 0;
    CHECK(kui_native_platform_picker(NULL, "Invalid initial", "Alpha\nBeta\nGamma", 99) == 0);
    checking_toggle = 1;
    expected_initial = 1;
    CHECK(kui_native_platform_toggle(NULL, "Keep enabled", "Toggle", 1) == 1);
    toggle_click = 0;
    CHECK(kui_native_platform_toggle(NULL, "Disable", "Toggle", 1) == 0);
    toggle_click = -1;
    expected_initial = 0;
    CHECK(kui_native_platform_toggle(NULL, "Keep disabled", "Toggle", 0) == 0);
    close_button = IDCANCEL;
    CHECK(kui_native_platform_toggle(NULL, "Cancel toggle", "Toggle", 0) == -1);
    CHECK(!kui_native_platform_window_material(NULL, KUI_WINDOW_MATERIAL_MICA));
    CHECK(!kui_native_platform_window_material(NULL, 99));
    printf("Windows native selection tests: %d failures\n", failures);
    return failures != 0;
}
