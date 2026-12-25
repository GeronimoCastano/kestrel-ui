#include "../internal.h"
#include <SDL3/SDL.h>
#include <windows.h>
#include <dwmapi.h>

void kui_platform_apply_chrome(KuiAppRec *app) {
    if (app == NULL || app->headless || app->window == NULL) return;
    HWND hwnd = (HWND)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (hwnd == NULL) return;
    uint32_t color = app->bar_color != 0 ? app->bar_color : 0x0B0D12FF;
    uint32_t text = app->bar_text_color != 0 ? app->bar_text_color : 0xFFFFFFFF;
    /* DWMWA_COLOR_DEFAULT is 0xFFFFFFFF; DWM uses 0x00BBGGRR. */
    COLORREF caption = RGB((color >> 24) & 0xFF, (color >> 16) & 0xFF, (color >> 8) & 0xFF);
    COLORREF caption_text = RGB((text >> 24) & 0xFF, (text >> 16) & 0xFF, (text >> 8) & 0xFF);
    /* Light text means a dark bar, whose buttons Windows draws light. */
    BOOL dark = GetRValue(caption_text) + GetGValue(caption_text) + GetBValue(caption_text) > 382;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36, &caption_text, sizeof(caption_text));
    /* Keep the frame consistent; unsupported values are ignored by older DWM. */
    DwmSetWindowAttribute(hwnd, 34, &caption, sizeof(caption));
}

/* A background run (tests, captures) opens its window behind the others: bottom of the z-order,
 * not activated, so it never takes focus from the user's window. */
void kui_platform_order_window_back(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return;
    HWND hwnd = (HWND)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (hwnd == NULL) return;
    SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

/* The system highlight color (Settings > Personalization > Colors), drawn translucent under
 * the text so dark and light text both stay legible. */
uint32_t kui_platform_selection_color(KuiAppRec *app) {
    (void)app;
    DWORD color = GetSysColor(COLOR_HIGHLIGHT);
    return ((uint32_t)GetRValue(color) << 24) | ((uint32_t)GetGValue(color) << 16) |
           ((uint32_t)GetBValue(color) << 8) | 0x66u;
}

bool kui_platform_wheel_take(KuiAppRec *app, double sdl_x, double sdl_y, KuiWheel *out) {
    (void)app; (void)sdl_x; (void)sdl_y; (void)out;
    return false;
}

bool kui_platform_reduced_motion(void) {
    BOOL animate = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && !animate;
}
