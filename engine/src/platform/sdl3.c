#include "../internal.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IOS
#include <CoreFoundation/CoreFoundation.h>
#endif
#endif

#if !KUI_APPKIT_PROTOTYPE
static int g_sdl_users;
#endif

#if defined(_WIN32)
#include <direct.h>
#define kui_chdir _chdir
#elif !defined(__ANDROID__)
#include <unistd.h>
#define kui_chdir chdir
#endif

/* Apps name their assets relative to the working directory ("assets/..."), which is the
 * project folder during development. An installed app starts elsewhere (Finder and the Dock
 * start it in "/"), so when no assets folder is in sight the app moves to the one it ships
 * with: Contents/Resources in a macOS bundle, or the folder of the executable. */
static void adopt_asset_directory(void) {
#if defined(kui_chdir)
    if (SDL_GetPathInfo("assets", NULL)) return;
    const char *base = SDL_GetBasePath();
    if (base == NULL) return;
    char candidate[2048];
    const char *places[] = {"../Resources/", ""};
    for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
        SDL_snprintf(candidate, sizeof(candidate), "%s%sassets", base, places[i]);
        if (SDL_GetPathInfo(candidate, NULL)) {
            SDL_snprintf(candidate, sizeof(candidate), "%s%s", base, places[i]);
            if (kui_chdir(candidate) == 0) return;
        }
    }
#endif
}

/* Labels are separated by '|'. Return presses the first button and Escape the last. */
int kui_message_box(KuiAppRec *app, const char *title, const char *message, const char *buttons) {
    char *labels = SDL_strdup(buttons != NULL && buttons[0] != '\0' ? buttons : "OK");
    if (labels == NULL) return -1;
    int count = 1;
    for (char *c = labels; *c != '\0'; c++) count += *c == '|';
    SDL_MessageBoxButtonData *list = SDL_calloc((size_t)count, sizeof(*list));
    int pressed = -1;
    if (list != NULL) {
        char *rest = labels;
        for (int i = 0; i < count; i++) {
            char *end = strchr(rest, '|');
            if (end != NULL) *end = '\0';
            list[i].buttonID = i;
            list[i].text = rest;
            if (end != NULL) rest = end + 1;
        }
        list[0].flags |= SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
        list[count - 1].flags |= SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
        SDL_MessageBoxData box = {
            .flags = SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT,
            .window = app != NULL ? app->window : NULL,
            .title = title != NULL ? title : "",
            .message = message != NULL ? message : "",
            .numbuttons = count,
            .buttons = list,
        };
        if (!SDL_ShowMessageBox(&box, &pressed)) pressed = -1;
    }
    SDL_free(list);
    SDL_free(labels);
    return pressed;
}

static bool g_keymap_changed;
static bool g_start_hidden;

bool kui_keymap_changed(void) { return g_keymap_changed; }

void kui_keymap_accept(void) { g_keymap_changed = false; }

int kui_key_character_byte(int scancode, int modifiers, int index) {
    if (scancode <= 0 || scancode >= SDL_SCANCODE_COUNT || index < 0) return -1;
    SDL_Keymod state = SDL_KMOD_NONE;
    if (modifiers & 1) state |= SDL_KMOD_LSHIFT;
    if (modifiers & 2) state |= SDL_KMOD_MODE;
    if (modifiers & 4) state |= SDL_KMOD_CAPS;
    SDL_Keycode key = SDL_GetKeyFromScancode((SDL_Scancode)scancode, state, false);
    /* Named keys (arrows, Escape, a bare dead key) are not text. */
    if (key < 0x20 || key == 0x7F || key > 0x10FFFF) return -1;
    char text[5] = {0};
    SDL_UCS4ToUTF8(key, text);
    return index < (int)strlen(text) ? (unsigned char)text[index] : -1;
}

static void set_event_base(KuiAppRec *app, int kind) {
    app->event_kind = kind;
    app->event_press_focus = app->focused;
    app->event_node = -1;
    app->event_msg = 0;
    app->event_activated = false;
    app->event_key = 0;
    app->event_scancode = 0;
    app->event_repeat = false;
    app->event_mods = 0;
    app->event_pointer_id = 0;
    app->event_preedit_caret = 0;
    kui_event_text_set(app, "");
    app->event_wheel = (KuiWheel){0};
    app->event_timer = 0;
    app->event_missed = 0;
}

#if !KUI_APPKIT_PROTOTYPE
/* KUI_WINDOW_BACKGROUND=1 opens the window behind other apps' windows and keeps
 * it from activating; 0 keeps it in front. Unset, runs driven by the test hooks
 * open in the background, so harness runs never come forward. */
static bool window_background_requested(void) {
    const char *value = getenv("KUI_WINDOW_BACKGROUND");
    if (value != NULL) return strcmp(value, "1") == 0;
    return getenv("KUI_READY_FILE") != NULL || getenv("KUI_FRAMES") != NULL ||
           getenv("KUI_SCRIPT") != NULL || getenv("KUI_TREE") != NULL ||
           getenv("KUI_SNAPSHOT") != NULL;
}

static SDL_Rect g_restore; /* width 0 when there is nothing to restore */
static bool g_restore_maximized;

void kui_window_restore(int x, int y, int width, int height, bool maximized) {
    g_restore = (SDL_Rect){x, y, width, height};
    g_restore_maximized = maximized;
}

/* A run that a harness sized, placed or keeps in the background is not the user's window. */
static bool window_is_users(const KuiAppRec *app) {
    return !app->headless && !window_background_requested() && getenv("KUI_WINDOW_WIDTH") == NULL &&
           getenv("KUI_WINDOW_HEIGHT") == NULL && getenv("KUI_WINDOW_X") == NULL;
}

/* The restored size, and the restored corner when a display still shows enough of the window's top
 * edge to drag it by. Displays come and go between runs. */
static void restored_place(int *x, int *y, int *width, int *height, int smallest_width, int smallest_height) {
    SDL_Rect top = {g_restore.x, g_restore.y, g_restore.w, 40}, bounds = {0}, seen;
    int count = 0;
    bool found = false;
    SDL_DisplayID *displays = SDL_GetDisplays(&count);
    for (int i = 0; displays != NULL && i < count && !found; i++)
        found = SDL_GetDisplayUsableBounds(displays[i], &bounds) &&
                SDL_GetRectIntersection(&top, &bounds, &seen) && seen.w >= 100 && seen.h >= 20;
    SDL_free(displays);
    if (found) {
        *x = g_restore.x;
        *y = g_restore.y;
    } else if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &bounds)) {
        return;
    }
    *width = SDL_max(SDL_min(g_restore.w, bounds.w), smallest_width);
    *height = SDL_max(SDL_min(g_restore.h, bounds.h), smallest_height);
}

/* The display's current refresh rate paces the frame loop: 120 Hz on a ProMotion panel, 60 on a
 * plain one, 360 on a fast monitor. SDL reports 0 when it cannot say, and 60 stays the fallback. */
void kui_platform_update_refresh_rate(KuiAppRec *app) {
    if (app == NULL || (app->window == NULL && app->live == NULL)) return;
    SDL_DisplayID display = app->window != NULL ? SDL_GetDisplayForWindow(app->window) : SDL_GetPrimaryDisplay();
    const SDL_DisplayMode *mode = display != 0 ? SDL_GetCurrentDisplayMode(display) : NULL;
    int hz = mode != NULL && mode->refresh_rate > 1.0f ? (int)SDL_lroundf(mode->refresh_rate) : 60;
    if (hz < 24) hz = 24;
    if (hz > 1000) hz = 1000;
    app->refresh_rate = hz;
}


/* On a phone the app lays out in points (Android: density-independent pixels): the window's pixel
 * size over the display scale. Android's SDL reports window sizes in pixels, so a resize must
 * convert as kui_platform_open does. */
static void mobile_logical_size(KuiAppRec *app) {
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    int pixels_w = 0, pixels_h = 0;
    if (app->window != NULL && app->scale > 1.0 && SDL_GetWindowSizeInPixels(app->window, &pixels_w, &pixels_h) &&
        pixels_w > 0 && pixels_h > 0) {
        app->width = (int)SDL_lround((double)pixels_w / app->scale);
        app->height = (int)SDL_lround((double)pixels_h / app->scale);
    }
#else
    (void)app;
#endif
}

/* KUI_SOFTWARE=1 skips the GPU and draws with the software renderer, as a machine without
 * Vulkan, Metal or D3D12 does: the way to check that path on any machine. */
static bool software_forced(void) {
    const char *value = getenv("KUI_SOFTWARE");
    return value != NULL && atoi(value) != 0;
}

static void refresh_safe_area(KuiAppRec *app) {
    if (!app->window || app->safe_area_override) return;
    SDL_Rect safe;
    if (SDL_GetWindowSafeArea(app->window, &safe)) {
        /* The safe rectangle is in window coordinates, which are pixels on Android: scale it to the
         * app's units, or a 1080 px wide rectangle in a 411 pt app left a negative right inset. */
        int window_w = 0, window_h = 0;
        SDL_GetWindowSize(app->window, &window_w, &window_h);
        double sx = window_w > 0 ? (double)app->width / window_w : 1.0;
        double sy = window_h > 0 ? (double)app->height / window_h : 1.0;
        app->inset_left = (double)safe.x * sx;
        app->inset_top = (double)safe.y * sy;
        app->inset_right = (double)(window_w - safe.x - safe.w) * sx;
        app->inset_bottom = (double)(window_h - safe.y - safe.h) * sy;
        if (app->inset_right < 0.0) app->inset_right = 0.0;
        if (app->inset_bottom < 0.0) app->inset_bottom = 0.0;
    }
#if defined(SDL_PLATFORM_IOS)
    /* The keyboard takes from the safe area what it covers, and the layout follows it as it slides. */
    app->keyboard = kui_uikit_keyboard_height(app);
    app->inset_bottom = fmax(app->inset_bottom, app->keyboard);
#endif
}

/* Whether the next frame has to follow the keyboard. It changes nothing, since the run loop asks more than once a frame.
 * A slide can end between two frames, so the height counts too and not only the time. */
bool kui_platform_keyboard_moves(KuiAppRec *app) {
#if defined(SDL_PLATFORM_IOS)
    return !app->headless && app->window != NULL && !app->safe_area_override &&
           (kui_uikit_keyboard_moves() || fabs(kui_uikit_keyboard_height(app) - app->keyboard) > 0.5);
#else
    (void)app;
    return false;
#endif
}

void kui_platform_keyboard_step(KuiAppRec *app) {
    if (kui_platform_keyboard_moves(app)) refresh_safe_area(app);
}

/* SDL turns Ctrl+C and kill into an event, which an app without a window never reads and one that waits
 * for its next event reads late. app.c handles both for a window, and the default ends the others. */
static void keep_stop_signals(void) { SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); }

/* SDL is made for games and would keep the screen on in every app. kui_keep_awake asks for that. */
static void let_screen_sleep(void) { SDL_SetHintWithPriority(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1", SDL_HINT_DEFAULT); }

/* Opens a headless app that draws into a GPU texture and has no window at all. */
static bool open_offscreen(KuiAppRec *app, double trace_start) {
    kui_clipboard_apart = true;
    if (g_sdl_users == 0) {
        keep_stop_signals();
        let_screen_sleep();
        /* Without this, SDL adds a Dock icon and brings the process to the front on macOS. */
        SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
        /* GPU device creation insists that SDL's video subsystem exists, but headless output
         * never opens a window. A Linux server or container has no display for the normal
         * backend, so use SDL's dummy one there; SDL tries it only when asked. */
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
            if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
                SDL_Log("SDL_Init failed: %s", SDL_GetError());
                return false;
            }
        }
    }
    g_sdl_users++;
    app->owns_sdl = true;
    app->window = NULL;
    app->renderer = NULL;
    app->software = false;
    app->scale = 1.0;
    kui_platform_update_refresh_rate(app);
    set_event_base(app, KUI_EVENT_NONE);
    app->press_node = -1;
    /* Keep the GPU command/render path and its offscreen target, but do not claim a window:
     * headless images come from readback below. Fall back to software only if no GPU device
     * exists (for example on a machine without Metal/Vulkan). */
    if (app->pdf != NULL) {
        app->software = true;
    } else if (software_forced() || !kui_gpu_init(app)) {
        kui_gpu_shutdown(app);
        app->software = true;
        if (!kui_software_target(app)) return false;
    }
    if (getenv("KUI_START_TRACE") != NULL) {
        double elapsed = (double)SDL_GetTicksNS() / 1e6 - trace_start;
        fprintf(stderr, "start:   headless %.1f ms (%s offscreen, no video subsystem or window)\n", elapsed,
                app->software ? "software" : "GPU");
    }
    return true;
}

bool kui_platform_open(KuiAppRec *app, const char *title, int width, int height, int flags) {
    double trace_start = (double)SDL_GetTicksNS() / 1e6;
    if ((flags & KUI_APP_AGENT) != 0) {
        /* Windowless agents need only an event queue and clock, never video or a GPU device. */
        keep_stop_signals();
        if (g_sdl_users == 0 && !SDL_Init(SDL_INIT_EVENTS)) return false;
        g_sdl_users++;
        app->owns_sdl = true;
        app->window = NULL;
        app->renderer = NULL;
        app->software = false;
        app->scale = 1.0;
        set_event_base(app, KUI_EVENT_NONE);
        app->press_node = -1;
        if (getenv("KUI_START_TRACE") != NULL)
            fprintf(stderr, "start:   agent %.1f ms (no window, renderer or GPU)\n",
                    (double)SDL_GetTicksNS() / 1e6 - trace_start);
        return true;
    }
    /* Opt-in windowless headless runs (KUI_HEADLESS_OFFSCREEN=1) draw only into the GPU
     * offscreen target/readback and never present. Creating a hidden native window for those
     * runs cost ~30–45 ms per launch and retained its window allocations. Default KUI_HEADLESS
     * still creates its hidden window because native AppKit control tests attach views to it. */
    if (app->live != NULL || app->pdf != NULL ||
        (app->headless && getenv("KUI_HEADLESS_OFFSCREEN") != NULL && atoi(getenv("KUI_HEADLESS_OFFSCREEN")) != 0)) {
        return open_offscreen(app, trace_start);
    }
    if (g_sdl_users == 0) {
        keep_stop_signals();
        let_screen_sleep();
        if (window_background_requested()) {
            /* Both hints must be set before SDL_Init and before the window is created. */
            SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
            SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
        }
        /* The click that brings an unfocused window forward also presses the control under the
         * pointer, as it does in a browser. SDL's default drops that click, so the first press
         * after another app had focus did nothing. */
        SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
        /* Closing the window already ends the app. SDL's second event for it, a quit, would ask an app
         * with unsaved work twice. */
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
        adopt_asset_directory();
#if defined(__ANDROID__)
        kui_android_forward_stdio();
        /* SDL marks its queue on every look, and here each mark wakes the wait it belongs to: an idle app kept
         * a whole core busy. */
        SDL_SetHint(SDL_HINT_POLL_SENTINEL, "0");
#endif
#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
        /* Touch is handled as fingers; SDL's mouse emulation would interleave
         * synthetic mouse events and clear the active press target. */
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
        kui_player_watch_app();
#endif
        /* macOS sends the glide after a trackpad flick as momentum-phase scroll events. SDL drops
         * them unless asked, which stopped every scroll dead the moment the fingers lifted. The
         * scroller takes them with their phases (see wheel_details), as NSScrollView does. */
        SDL_SetHint(SDL_HINT_MAC_SCROLL_MOMENTUM, "1");
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            /* A server or container has no display to open a hidden window on. */
            if (app->headless) return open_offscreen(app, trace_start);
            SDL_Log("SDL_Init failed: %s", SDL_GetError());
            return false;
        }
    }
    if (getenv("KUI_START_TRACE") != NULL)
        fprintf(stderr, "start:   sdl_init %.1f ms\n", (double)SDL_GetTicksNS() / 1e6 - trace_start);
    trace_start = (double)SDL_GetTicksNS() / 1e6;
    g_sdl_users++;
    app->owns_sdl = true;

    SDL_WindowFlags window_flags = 0;
    const char *forced_dpr = getenv("KUI_DPR");
    if (forced_dpr == NULL || atof(forced_dpr) > 1.0) {
        window_flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    }
    int create_width = width;
    int create_height = height;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    const SDL_DisplayMode *mode = display != 0 ? SDL_GetDesktopDisplayMode(display) : NULL;
    if (mode != NULL && mode->w > 0 && mode->h > 0) {
        create_width = mode->w;
        create_height = mode->h;
    }
#endif
    if (g_start_hidden && !app->headless) {
        window_flags |= SDL_WINDOW_HIDDEN;
        app->window_hidden = true;
    }
    g_start_hidden = false;
#if defined(SDL_PLATFORM_WIN32)
    /* AccessKit joins a window before it shows. */
    window_flags |= SDL_WINDOW_HIDDEN;
#endif
    if (app->headless) {
        window_flags |= SDL_WINDOW_HIDDEN;
    } else if ((flags & KUI_APP_RESIZABLE) != 0) {
        window_flags |= SDL_WINDOW_RESIZABLE;
    }
#if defined(SDL_PLATFORM_IOS)
    /* A window of a fixed size keeps the side it starts on. APP_ORIENTATION says how far the app turns. */
    window_flags |= SDL_WINDOW_RESIZABLE;
#endif
    if ((flags & KUI_APP_FULLSCREEN) != 0) window_flags |= SDL_WINDOW_FULLSCREEN;
    int x = SDL_WINDOWPOS_UNDEFINED, y = SDL_WINDOWPOS_UNDEFINED;
    KuiAppRec *owner = app->owner != 0 ? kui_internal_app(app->owner) : NULL;
    if (g_restore.w > 0 && (window_flags & SDL_WINDOW_RESIZABLE) != 0 && window_is_users(app)) {
        restored_place(&x, &y, &create_width, &create_height, width, height);
        app->width = create_width;
        app->height = create_height;
        if (g_restore_maximized) {
            window_flags |= SDL_WINDOW_MAXIMIZED;
            /* Quitting while still maximized keeps the size to go back to. */
            app->normal_frame = g_restore;
        }
    } else if (owner != NULL) {
        /* Beside the window that opened it, a step further for each one that is open, where the display has room. */
        SDL_Rect room;
        int left = 0, top = 0, step = 32;
        for (KuiAppRec *w = kui_window_owned(owner, NULL); w != NULL; w = kui_window_owned(owner, w)) step += 32;
        if (owner->window != NULL && SDL_GetWindowPosition(owner->window, &left, &top) &&
            SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(owner->window), &room) &&
            left + step + create_width <= room.x + room.w && top + step + create_height <= room.y + room.h) {
            x = left + step;
            y = top + step;
#if defined(SDL_PLATFORM_MACOS)
            /* A place is that of the content, which the first window extends under its title bar and this one does not. */
            if (owner->titlebar_style == KUI_TITLEBAR_OVERLAY) y += 32;
#endif
        }
    }
    g_restore.w = 0;
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title != NULL ? title : "kestrel-ui");
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, x);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, y);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, create_width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, create_height);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, (Sint64)window_flags);
    app->window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (app->window == NULL) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
#if KUI_ACCESSKIT
    kui_accessibility_open(app);
#if defined(SDL_PLATFORM_WIN32)
    if (!app->window_hidden && !app->headless) SDL_ShowWindow(app->window);
#endif
#endif
#if defined(SDL_PLATFORM_MACOS)
    kui_native_menu_platform_prepare();
#endif
    /* A resizable app keeps at least the size it was designed for; the system zoom
     * control and larger drags are still allowed. */
    if ((flags & KUI_APP_RESIZABLE) != 0 && !app->headless) {
        SDL_SetWindowMinimumSize(app->window, width, height);
    }
    /* KUI_WINDOW_X and KUI_WINDOW_Y place the window's top-left corner, in screen points, so a
     * harness can open it beside another window. */
    if (!app->headless && owner == NULL && getenv("KUI_WINDOW_X") != NULL && getenv("KUI_WINDOW_Y") != NULL)
        SDL_SetWindowPosition(app->window, atoi(getenv("KUI_WINDOW_X")), atoi(getenv("KUI_WINDOW_Y")));
    if (getenv("KUI_START_TRACE") != NULL)
        fprintf(stderr, "start:   window %.1f ms\n", (double)SDL_GetTicksNS() / 1e6 - trace_start);
    trace_start = (double)SDL_GetTicksNS() / 1e6;
    kui_platform_update_refresh_rate(app);
    /* SDL shows a new window at the front, and shows it again on the first event
     * pump. The window level set in kui_platform_order_window_back keeps it behind. */
    if (!app->headless && window_background_requested()) kui_platform_order_window_back(app);
    app->scale = (double)SDL_GetWindowDisplayScale(app->window);
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    {
        int pixels_w = 0, pixels_h = 0;
        if (app->scale > 1.0 && SDL_GetWindowSizeInPixels(app->window, &pixels_w, &pixels_h) &&
            pixels_w > 0 && pixels_h > 0) {
            app->width = (int)SDL_lround((double)pixels_w / app->scale);
            app->height = (int)SDL_lround((double)pixels_h / app->scale);
        }
    }
#endif
    if (software_forced() || !kui_gpu_init(app)) {
        if (!software_forced()) SDL_Log("kui_gpu_init failed: %s", SDL_GetError());
        kui_gpu_shutdown(app);
        if (app->headless) {
            kui_software_target(app);
        } else {
            app->renderer = SDL_CreateRenderer(app->window, NULL);
            if (app->renderer == NULL) {
                app->renderer = SDL_CreateRenderer(app->window, "software");
            }
        }
#if defined(SDL_PLATFORM_IOS)
        kui_uikit_uncover();
#endif
        if (app->renderer == NULL) {
            SDL_Log("kui: software renderer failed: %s", SDL_GetError());
            SDL_DestroyWindow(app->window);
            app->window = NULL;
            return false;
        }
        app->software = true;
    }
#if defined(SDL_PLATFORM_IOS)
    /* Present the Metal drawable in the same CA transaction as the native views. */
    if (!app->software) kui_native_platform_present_with_transaction(app);
#endif
    if (getenv("KUI_START_TRACE") != NULL)
        fprintf(stderr, "start:   gpu %.1f ms\n", (double)SDL_GetTicksNS() / 1e6 - trace_start);
    set_event_base(app, KUI_EVENT_NONE);
    app->press_node = -1;
    refresh_safe_area(app);
    return true;
}

void kui_platform_close(KuiAppRec *app) {
    if (app == NULL) {
        return;
    }
#if defined(SDL_PLATFORM_IOS)
    kui_uikit_detach_chrome(app);
#endif
    if (app->window != NULL) {
        SDL_Cursor *cursor = SDL_GetCursor();
        if (cursor != NULL && (cursor == app->pointer_cursor || cursor == app->text_cursor))
            SDL_SetCursor(SDL_GetDefaultCursor());
        SDL_DestroyCursor(app->pointer_cursor); app->pointer_cursor = NULL;
        SDL_DestroyCursor(app->text_cursor); app->text_cursor = NULL;
    }
    if (app->software) kui_slide_forget(app);
    if (app->soft_frame != NULL) {
        SDL_DestroyTexture(app->soft_frame);
        app->soft_frame = NULL;
    }
    free(app->soft_pixels);
    app->soft_pixels = NULL;
    app->soft_pixels_size = 0;
    if (app->renderer != NULL) {
        SDL_DestroyRenderer(app->renderer);
        app->renderer = NULL;
    }
    if (app->soft_target != NULL) {
        SDL_DestroySurface(app->soft_target);
        app->soft_target = NULL;
    }
    kui_gpu_shutdown(app);
    if (app->window != NULL) {
        SDL_DestroyWindow(app->window);
        app->window = NULL;
    }
    if (g_sdl_users > 0) {
        g_sdl_users--;
        if (g_sdl_users == 0 && SDL_WasInit(0) != 0) {
            SDL_Quit();
        }
    }
}

#endif

static void read_pointer(KuiAppRec *app, float x, float y) {
    app->event_x = (double)x;
    app->event_y = (double)y;
    app->pointer_x = x;
    app->pointer_y = y;
    app->pointer_present = true;
}

/* Modifier presses alone are not keyboard use, so they leave :focus-visible as it was. */
static bool modifier_key(SDL_Keycode key) {
    switch (key) {
    case SDLK_LSHIFT: case SDLK_RSHIFT: case SDLK_LCTRL: case SDLK_RCTRL:
    case SDLK_LALT: case SDLK_RALT: case SDLK_LGUI: case SDLK_RGUI: case SDLK_CAPSLOCK:
        return true;
    default:
        return false;
    }
}

static void focus_key(KuiAppRec *app, SDL_Keycode key, SDL_Keymod mods) {
    if (key == SDLK_TAB) {
        app->focus_from_pointer = false;
        app->event_node = kui_focus_step(app, (mods & SDL_KMOD_SHIFT) != 0 ? -1 : 1);
        kui_focus_reveal(app, app->event_node);
        return;
    }
    if ((key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN) &&
        app->focused >= 0 && app->focused < app->node_count) {
        KuiNodeRec *node = &app->nodes[app->focused];
        if (strcmp(node->role, "radio") == 0 || strcmp(node->role, "tab") == 0) {
            app->focus_from_pointer = false;
            int direction = (key == SDLK_LEFT || key == SDLK_UP) ? -1 : 1;
            int target = kui_focus_group_step(app, direction);
            if (target >= 0) {
                app->event_node = target;
                app->event_msg = app->nodes[target].msg;
            }
            return;
        }
    }
    if ((key == SDLK_RETURN || key == SDLK_SPACE) && app->focused >= 0 && app->focused < app->node_count) {
        KuiNodeRec *node = &app->nodes[app->focused];
        if (kui_focus_allowed(app, app->focused) && node->kind != KUI_INPUT &&
            (node->msg != 0 || (app->dom != NULL && node->kind == KUI_BUTTON))) {
            app->event_node = app->focused;
            app->event_msg = node->msg;
            app->event_activated = true;
        }
    }
}

static SDL_HitTestResult SDLCALL window_part(SDL_Window *window, const SDL_Point *at, void *data) {
    (void)window;
    KuiAppRec *app = kui_internal_app((KuiApp)(intptr_t)data);
    if (app == NULL || !kui_drags_window(app, at->x, at->y)) return SDL_HITTEST_NORMAL;
#if defined(SDL_PLATFORM_MACOS)
    return kui_native_platform_drag(app) ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
#else
    return SDL_HITTEST_DRAGGABLE;
#endif
}

void kui_platform_window_drags(KuiAppRec *app) {
    if (app->window != NULL && !app->headless) SDL_SetWindowHitTest(app->window, window_part, (void *)(intptr_t)app->handle);
}

int kui_platform_mods(int mods) {
    return (mods & SDL_KMOD_SHIFT ? KUI_MOD_SHIFT : 0) | (mods & SDL_KMOD_CTRL ? KUI_MOD_CTRL : 0) |
           (mods & SDL_KMOD_ALT ? KUI_MOD_ALT : 0) | (mods & SDL_KMOD_GUI ? KUI_MOD_GUI : 0);
}

bool kui_platform_primary_mods(int mods) {
#ifdef __APPLE__
    return (mods & SDL_KMOD_GUI) != 0;
#else
    return (mods & SDL_KMOD_CTRL) != 0;
#endif
}

/* The KUI_CURSOR_ value the pointer's place asks for. `custom` becomes the node whose own image
 * the pointer shows, and the value is then the cursor to use when that image cannot load. */
int kui_requested_cursor(KuiAppRec *app, const KuiNodeRec **custom) {
    *custom = NULL;
    KuiNodeRec *node = app->hovered >= 0 && app->hovered < app->node_count ? &app->nodes[app->hovered] : NULL;
    /* A link run under the pointer shows the pointer, as a link does in a browser. */
    int requested = kui_drag_cursor(app), page = kui_web_cursor(app);
    if (!requested && page >= 0) return page;
    if (!requested && app->hovered_link) requested = KUI_CURSOR_POINTER;
    for (KuiNodeRec *it = node; it != NULL && requested == 0; it = it->parent >= 0 ? &app->nodes[it->parent] : NULL) {
        if (it->style.cursor_image[0] != '\0') { *custom = it; break; }
        int node_index = (int)(it - app->nodes);
        if (it->style.active_cursor != 0 && kui_active_target(app, node_index)) {
            requested = it->style.active_cursor;
            break;
        }
        if (it->style.cursor != 0) { requested = it->style.cursor; break; }
    }
    /* Selectable text shows the I-beam, as text in a browser does, unless a node sets a cursor. */
    if (requested == 0 && *custom == NULL && kui_text_selectable(app, app->hovered)) requested = KUI_CURSOR_TEXT;
    if (requested == 0) {
        while (node != NULL && node->kind != KUI_INPUT && node->kind != KUI_BUTTON && node->msg == 0)
            node = node->parent >= 0 ? &app->nodes[node->parent] : NULL;
        if (node != NULL && node->kind == KUI_INPUT) requested = KUI_CURSOR_TEXT;
        else if (node != NULL && (node->kind == KUI_BUTTON || node->msg != 0)) requested = KUI_CURSOR_POINTER;
    }
    return requested;
}

#if !KUI_APPKIT_PROTOTYPE
void kui_platform_sync_cursor(KuiAppRec *app) {
    if (app->headless || app->window == NULL || !app->pointer_present) return;
    const KuiNodeRec *custom = NULL;
    int requested = kui_requested_cursor(app, &custom);
    if (custom != NULL) {
        static struct {
            char path[256];
            int hotspot_x, hotspot_y;
            SDL_Cursor *cursor;
        } custom_cursors[8];
        static int custom_count;
        int slot = -1;
        for (int i = 0; i < custom_count; i++) {
            if (strcmp(custom_cursors[i].path, custom->style.cursor_image) == 0 &&
                custom_cursors[i].hotspot_x == (int)custom->style.cursor_hotspot_x &&
                custom_cursors[i].hotspot_y == (int)custom->style.cursor_hotspot_y) {
                slot = i;
                break;
            }
        }
        if (slot < 0 && custom_count < 8) {
            SDL_Surface *surface = SDL_LoadSurface(custom->style.cursor_image);
            if (surface != NULL) {
                slot = custom_count++;
                snprintf(custom_cursors[slot].path, sizeof(custom_cursors[slot].path), "%s",
                         custom->style.cursor_image);
                custom_cursors[slot].hotspot_x = (int)custom->style.cursor_hotspot_x;
                custom_cursors[slot].hotspot_y = (int)custom->style.cursor_hotspot_y;
                custom_cursors[slot].cursor = SDL_CreateColorCursor(
                    surface, custom_cursors[slot].hotspot_x, custom_cursors[slot].hotspot_y);
                SDL_DestroySurface(surface);
            }
        }
        if (slot >= 0 && custom_cursors[slot].cursor != NULL) {
            if (SDL_GetCursor() != custom_cursors[slot].cursor)
                SDL_SetCursor(custom_cursors[slot].cursor);
            return;
        }
    }
#if defined(__APPLE__)
    /* SDL's MOVE cursor is the four-way move arrow; CSS grabbing is a closed hand. Build the
     * hand as an SDL colour cursor so SDL's own cursor cache and event loop keep showing it
     * through a long drag, instead of fighting a per-frame AppKit set. */
    if (requested == KUI_CURSOR_GRAB || requested == KUI_CURSOR_OPEN_HAND) {
        static SDL_Cursor *hands[2];
        int hand = requested == KUI_CURSOR_GRAB ? 0 : 1;
        if (hands[hand] == NULL) {
            size_t length = 0;
            int hot_x = 0, hot_y = 0;
            unsigned char *png = kui_platform_apple_cursor_image(requested, &length, &hot_x, &hot_y);
            if (png != NULL) {
                SDL_IOStream *stream = SDL_IOFromConstMem(png, length);
                SDL_Surface *surface = stream != NULL ? SDL_LoadSurface_IO(stream, true) : NULL;
                free(png);
                if (surface != NULL) {
                    hands[hand] = SDL_CreateColorCursor(surface, hot_x, hot_y);
                    SDL_DestroySurface(surface);
                }
            }
        }
        if (hands[hand] != NULL) {
            if (SDL_GetCursor() != hands[hand]) SDL_SetCursor(hands[hand]);
            return;
        }
    }
#endif
    if (requested == KUI_CURSOR_OPEN_HAND) requested = KUI_CURSOR_MOVE;
    static SDL_Cursor *cursors[20];
    SDL_SystemCursor types[20] = {
        SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_POINTER, SDL_SYSTEM_CURSOR_TEXT,
        SDL_SYSTEM_CURSOR_CROSSHAIR, SDL_SYSTEM_CURSOR_MOVE, SDL_SYSTEM_CURSOR_NS_RESIZE,
        SDL_SYSTEM_CURSOR_EW_RESIZE, SDL_SYSTEM_CURSOR_NOT_ALLOWED, SDL_SYSTEM_CURSOR_MOVE,
        SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_WAIT, SDL_SYSTEM_CURSOR_PROGRESS,
        SDL_SYSTEM_CURSOR_NWSE_RESIZE, SDL_SYSTEM_CURSOR_NESW_RESIZE,
        SDL_SYSTEM_CURSOR_N_RESIZE, SDL_SYSTEM_CURSOR_E_RESIZE,
        SDL_SYSTEM_CURSOR_SE_RESIZE, SDL_SYSTEM_CURSOR_S_RESIZE,
        SDL_SYSTEM_CURSOR_SW_RESIZE, SDL_SYSTEM_CURSOR_W_RESIZE,
    };
    SDL_Cursor *cursor = SDL_GetDefaultCursor();
    static SDL_Cursor *hidden_cursor;
    if (requested == 20) {
        if (hidden_cursor == NULL) {
            Uint8 transparent[4] = {0, 0, 0, 0};
            hidden_cursor = SDL_CreateCursor(transparent, transparent, 1, 1, 0, 0);
        }
        if (hidden_cursor != NULL) cursor = hidden_cursor;
    } else if (requested > 0 && requested < 20) {
        if (cursors[requested] == NULL) cursors[requested] = SDL_CreateSystemCursor(types[requested]);
        if (cursors[requested] != NULL) cursor = cursors[requested];
    }
    if (cursor != NULL && cursor != SDL_GetCursor()) SDL_SetCursor(cursor);
}

bool kui_platform_set_fullscreen(KuiAppRec *app, bool fullscreen) {
    if (app == NULL || app->headless || app->window == NULL) return false;
    return SDL_SetWindowFullscreen(app->window, fullscreen ? true : false);
}

/* SDL has no keyboard type for these, so they ask for a text keyboard and turn autocorrect off;
 * Android gets an exact InputType, and the kind still reaches transports that read it. */
int kui_text_input_type(int kind, bool secure) {
    switch (kind) {
    case KUI_INPUT_NAME: return SDL_TEXTINPUT_TYPE_TEXT_NAME;
    case KUI_INPUT_EMAIL: return SDL_TEXTINPUT_TYPE_TEXT_EMAIL;
    case KUI_INPUT_USERNAME: return SDL_TEXTINPUT_TYPE_TEXT_USERNAME;
    case KUI_INPUT_PASSWORD:
    case KUI_INPUT_NEW_PASSWORD:
        return secure ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN : SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE;
    case KUI_INPUT_ONE_TIME_CODE: return SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_VISIBLE; /* iOS offers the code of a message */
    case KUI_INPUT_PIN:
        return secure ? SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_HIDDEN : SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_VISIBLE;
    case KUI_INPUT_NUMBER:
    case KUI_INPUT_CARD_NUMBER:
    case KUI_INPUT_CARD_EXPIRY:
    case KUI_INPUT_CARD_CVC:
        return SDL_TEXTINPUT_TYPE_NUMBER;
    default:
        return secure ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN : SDL_TEXTINPUT_TYPE_TEXT;
    }
}

int kui_text_input_android_type(int kind, bool secure) {
    /* android.text.InputType constants. */
    const int TYPE_CLASS_TEXT = 0x00000001, TYPE_CLASS_NUMBER = 0x00000002,
              TYPE_CLASS_PHONE = 0x00000003, TYPE_TEXT_VARIATION_EMAIL_ADDRESS = 0x00000020,
              TYPE_TEXT_VARIATION_PERSON_NAME = 0x00000060, TYPE_TEXT_VARIATION_URI = 0x00000010,
              TYPE_TEXT_VARIATION_PASSWORD = 0x00000080, TYPE_TEXT_VARIATION_VISIBLE_PASSWORD = 0x00000090,
              TYPE_NUMBER_VARIATION_PASSWORD = 0x00000010, TYPE_TEXT_FLAG_NO_SUGGESTIONS = 0x00080000,
              TYPE_NUMBER_FLAG_SIGNED = 0x00001000, TYPE_NUMBER_FLAG_DECIMAL = 0x00002000;
    switch (kind) {
    case KUI_INPUT_EMAIL: return TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_EMAIL_ADDRESS;
    case KUI_INPUT_USERNAME: return TYPE_CLASS_TEXT | TYPE_TEXT_FLAG_NO_SUGGESTIONS;
    case KUI_INPUT_NAME: return TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_PERSON_NAME;
    case KUI_INPUT_PASSWORD:
    case KUI_INPUT_NEW_PASSWORD:
        return TYPE_CLASS_TEXT | (secure ? TYPE_TEXT_VARIATION_PASSWORD : TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
    case KUI_INPUT_PIN:
        return TYPE_CLASS_NUMBER | (secure ? TYPE_NUMBER_VARIATION_PASSWORD : 0);
    case KUI_INPUT_NUMBER: return TYPE_CLASS_NUMBER | TYPE_NUMBER_FLAG_SIGNED | TYPE_NUMBER_FLAG_DECIMAL;
    case KUI_INPUT_CARD_CVC: return TYPE_CLASS_NUMBER;
    case KUI_INPUT_PHONE: return TYPE_CLASS_PHONE;
    case KUI_INPUT_URL: return TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_URI;
    case KUI_INPUT_SEARCH: return TYPE_CLASS_TEXT;
    case KUI_INPUT_CARD_NUMBER:
    case KUI_INPUT_CARD_EXPIRY:
    case KUI_INPUT_ONE_TIME_CODE: return TYPE_CLASS_NUMBER;
    default: return 0;
    }
}

void kui_platform_sync_text_input(KuiAppRec *app) {
    if (app->window == NULL || app->headless) return;
    KuiNodeRec *node = app->focused >= 0 && app->focused < app->node_count
                           ? &app->nodes[app->focused] : NULL;
    bool custom = node == NULL || node->kind != KUI_INPUT || node->disabled || node->hidden;
    bool page = custom && kui_web_types(app);
#if defined(__ANDROID__)
    /* The page types by itself there. Ending the app's own input would hide the keyboard of the page, so that
     * waits until the page gives the keyboard back. */
    if (page) { app->text_input_lent = SDL_TextInputActive(app->window); return; }
    if (app->text_input_lent) { app->text_input_lent = false; app->text_input_begun = false; SDL_StopTextInput(app->window); }
    uint64_t field = custom ? (app->custom_text_input ? 1 : 0) : app->focus_identity;
    if (app->text_input_begun && !SDL_TextInputActive(app->window)) {
        app->text_input_begun = false;
        app->text_input_closed = app->text_input_field;
    }
    if (field != app->text_input_closed) app->text_input_closed = 0;
    if (field != 0 && field == app->text_input_closed) return;
    app->text_input_field = field;
#elif !defined(__linux__)
    page = false;
#endif
#if defined(SDL_PLATFORM_IOS)
    if (kui_uikit_text_sync(app, app->text_drawn)) {
        if (SDL_TextInputActive(app->window)) SDL_StopTextInput(app->window);
        app->text_input_begun = false;
        if (app->keyboard <= 0.0 || kui_uikit_keyboard_moves()) app->keyboard_field = 0;
        else if (app->keyboard_field != app->focused + 1) {
            app->keyboard_field = app->focused + 1;
            kui_focus_reveal(app, app->focused);
            kui_wake(app->handle);
        }
        return;
    }
#endif
    if (custom && !app->custom_text_input && !page) {
        if (SDL_TextInputActive(app->window)) SDL_StopTextInput(app->window);
        app->text_input_begun = false;
        return;
    }
    /* The kind decides the keyboard, autocorrect and autofill the platform shows, so a focus
     * change that alters it restarts the input session, exactly as switching fields in a browser
     * does. */
    int type = custom ? SDL_TEXTINPUT_TYPE_TEXT : kui_text_input_type(node->style.input_type, node->secure);
    int kind = custom ? KUI_INPUT_TEXT : node->style.input_type;
    bool multiline = !custom && node->multiline;
    int capitalization = custom ? SDL_CAPITALIZE_NONE : node->style.input_capitalization;
    if (!custom && capitalization == 0 && !node->secure) {
        if (kind == KUI_INPUT_NAME) capitalization = SDL_CAPITALIZE_WORDS;
        else if (kind == KUI_INPUT_TEXT && multiline) capitalization = SDL_CAPITALIZE_SENTENCES;
    }
    /* Correcting an address, a user name or a code only breaks it. */
    int autocorrect = !custom && kind == KUI_INPUT_TEXT && !node->secure && node->style.input_autocorrect;
    double rect[4];
    if (custom) {
        memcpy(rect, app->custom_caret, sizeof(rect));
    } else {
        if (node->preedit[0] != '\0') kui_text_node_preedit_geometry(app, node, &rect[0], &rect[1], &rect[3]);
        else kui_text_node_caret(app, node, node->caret_index, &rect[0], &rect[1], &rect[3]);
        rect[2] = 2.0;
#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
        /* The whole field of one line stays above the keyboard, with its border. */
        if (!node->multiline) { rect[1] = node->y; rect[3] = node->h; }
#endif
        kui_transform_rect(node->transform, rect);
    }
#if defined(__ANDROID__)
    for (int i = 0; i < 4; i++) rect[i] *= app->scale; /* its windows count pixels */
    SDL_Rect before = {0};
    SDL_GetTextInputArea(app->window, &before, NULL);
#endif
    double right = ceil(rect[0] + rect[2]), bottom = ceil(rect[1] + rect[3]);
    double left = floor(rect[0]), top = floor(rect[1]);
    if (isfinite(left) && isfinite(top) && isfinite(right) && isfinite(bottom) &&
        fabs(left) <= INT_MAX / 2 && fabs(top) <= INT_MAX / 2 &&
        fabs(right) <= INT_MAX / 2 && fabs(bottom) <= INT_MAX / 2) {
        /* Before the start, because Android moves the window for the place that the keyboard starts with. */
        SDL_Rect area = {(int)left, (int)top, (int)(right - left), (int)(bottom - top)};
#if defined(SDL_PLATFORM_IOS)
        /* SDL moves the whole window for a field that the keyboard covers. That is left for a page that has
         * no way to show its field above the keyboard, once the keyboard rests. An empty area stops it. */
        if (app->keyboard <= 0.0 || kui_uikit_keyboard_moves()) { area.h = 0; app->keyboard_field = 0; }
        else if (app->keyboard_field != app->focused + 1) {
            app->keyboard_field = app->focused + 1;
            if (!custom) kui_focus_reveal(app, app->focused);
            area.h = 0;
            kui_wake(app->handle);
        }
#endif
        SDL_SetTextInputArea(app->window, &area, 0);
    }
    int android = custom ? kui_text_input_android_type(KUI_INPUT_TEXT, false) :
                  node->style.input_android_type != 0
                      ? node->style.input_android_type
                      : kui_text_input_android_type(node->style.input_type, node->secure);
#if defined(__ANDROID__)
    if (android == 0) {
        /* android.text.InputType: text, as a password, with the capitals, the corrections and the lines of the field. */
        const int capitals[] = {0, 0x4000, 0x2000, 0x1000}; /* in SDL's order: none, sentences, words, letters */
        android = 0x1 | (!custom && node->secure ? 0x80 : 0) | (autocorrect ? 0x18000 : 0) | (multiline ? 0x20000 : 0) |
                  (capitalization > 0 && capitalization < 4 ? capitals[capitalization] : 0);
    }
#endif
    bool changed = SDL_TextInputActive(app->window) &&
                   (app->text_input_custom_active != custom || app->text_input_multiline != multiline || app->text_input_type != type ||
                    app->text_input_kind != kind ||
                    app->text_input_capitalization != capitalization ||
                    app->text_input_autocorrect != autocorrect);
    if (changed) SDL_StopTextInput(app->window);
    if (!SDL_TextInputActive(app->window)) {
        SDL_PropertiesID properties = SDL_CreateProperties();
        SDL_SetBooleanProperty(properties, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, multiline);
        SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_TYPE_NUMBER, type);
        SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, capitalization);
        SDL_SetBooleanProperty(properties, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, autocorrect != 0);
        if (android != 0) SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, android);
#if defined(__ANDROID__)
        bool shown = SDL_ScreenKeyboardShown(app->window);
        SDL_StartTextInputWithProperties(app->window, properties);
        if (shown) kui_android_keyboard(app->window, android);
#else
        SDL_StartTextInputWithProperties(app->window, properties);
#if defined(SDL_PLATFORM_IOS)
        kui_uikit_keyboard(app->window, kind);
#endif
#endif
        SDL_DestroyProperties(properties);
        app->text_input_begun = true;
        app->text_input_multiline = multiline;
        app->text_input_custom_active = custom;
        app->text_input_type = type;
        app->text_input_kind = kind;
        app->text_input_capitalization = capitalization;
        app->text_input_autocorrect = autocorrect;
    }
#if defined(__ANDROID__)
    else if (before.y != (int)top && SDL_ScreenKeyboardShown(app->window)) kui_android_keyboard(app->window, android);
#endif
}

#endif

/* Pixels one notch of a wheel scrolls where the platform gives only notches: Windows scrolls
 * three lines of about 33 px (as browsers do), other systems about 53 px. */
#if defined(_WIN32)
#define KUI_WHEEL_NOTCH_PX 100.0
#else
#define KUI_WHEEL_NOTCH_PX 53.0
#endif

static void wheel_details(KuiAppRec *app, double x, double y) {
    KuiWheel wheel = {0};
    if (!kui_platform_wheel_take(app, x, y, &wheel)) {
        /* SDL's notches: positive x scrolls right and positive y up. A fraction comes from a
         * precision touchpad, which reports small steps as it moves. */
        wheel.px = -x * KUI_WHEEL_NOTCH_PX;
        wheel.py = y * KUI_WHEEL_NOTCH_PX;
        wheel.precise = x != SDL_floor(x) || y != SDL_floor(y);
    }
    app->event_wheel = wheel;
}

/* Window commands and app shortcuts, which take a key press before the focused control does. */
static bool key_command(KuiAppRec *app, SDL_Keycode key, SDL_Keymod mod) {
    /* A key press is keyboard use, so the focused control shows its :focus-visible style. */
    if (!modifier_key(key)) app->focus_keyboard = true;
    bool toggle = key == SDLK_F11 ||
                  (key == SDLK_F &&
                   (mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_GUI));
    if (toggle && app->window != NULL) {
        bool fullscreen = (SDL_GetWindowFlags(app->window) & SDL_WINDOW_FULLSCREEN) == 0;
        SDL_SetWindowFullscreen(app->window, fullscreen);
        return true;
    }
    if (key == SDLK_L && (mod & SDL_KMOD_CTRL) &&
        (mod & SDL_KMOD_ALT)) {
        app->light_theme = !app->light_theme;
        return true;
    }
    return kui_shortcut_key(app, (int)key, kui_platform_mods((int)mod));
}

static void key_default(KuiAppRec *app, SDL_Keycode key, SDL_Keymod mod) {
    kui_text_selection_key(app, (int)key, kui_platform_primary_mods(mod));
    if (!kui_shortcut_key(app, key, mod)) {
        focus_key(app, key, mod);
        kui_dispatch_key_handler(app, key, mod);
    }
}

static void script_key_default(KuiAppRec *app, int key, int raw) {
    int mods = kui_platform_mods(raw);
    if (key == SDLK_L && (mods & KUI_MOD_CTRL) && (mods & KUI_MOD_ALT)) {
        app->light_theme = !app->light_theme;
        return;
    }
    kui_text_selection_key(app, key, kui_platform_primary_mods(raw));
    if (kui_shortcut_key(app, key, mods)) {
        return;
    }
    /* As in the platform's key path, a key press is keyboard use, so focus shows its ring. */
    if (!modifier_key((SDL_Keycode)key)) app->focus_keyboard = true;
    focus_key(app, (SDL_Keycode)key, (SDL_Keymod)raw);
    kui_dispatch_key_handler(app, key, raw);
}

static void pointer_down(KuiAppRec *app, double x, double y, int mods) {
    app->focus_from_pointer = true;
    app->edit_handles = false;
    set_event_base(app, KUI_EVENT_POINTER_DOWN);
    read_pointer(app, (float)x, (float)y);
    app->event_x = x; app->event_y = y; app->event_mods = mods;
    if (app->route_events) {
        app->event_node = kui_hit_test(app, x, y);
        app->event_clicks = app->pointer_clicks > 0 ? app->pointer_clicks : 1;
        app->pending_default = KUI_EVENT_POINTER_DOWN;
        return;
    }
    if (kui_scrollbar_press(app, x, y)) {
        /* A scrollbar took the press, so the content under it is not pressed. A thumb drag keeps the
         * pointer while the button is held, even outside the window. */
        if (app->scroll_drag != 0 && app->window != NULL && !app->headless) SDL_CaptureMouse(true);
        app->press_node = -1;
        app->event_node = -1;
        app->event_msg = 0;
        return;
    }
    int hit = kui_hit_test(app, x, y);
    app->press_node = hit;
    app->press_x = x; app->press_y = y;
    app->event_node = hit;
    app->event_msg = 0;
    int clicks = app->pointer_clicks > 0 ? app->pointer_clicks : 1;
    app->pointer_clicks = 0;
    app->event_clicks = clicks;
    if (kui_text_selection_pointer_down(app, x, y, clicks, mods) && app->window != NULL && !app->headless)
        SDL_CaptureMouse(true);
    kui_press_focus(app, hit);
    if (hit >= 0 && app->window != NULL && !app->headless) SDL_CaptureMouse(true);
}

/* A secondary click asks for a context menu. It does not press or focus anything, as in a
 * browser, and carries the message of the nearest ancestor that has one, so a right-click on a
 * row's label reaches the row. */
static void context_menu(KuiAppRec *app, double x, double y, int mods) {
    set_event_base(app, KUI_EVENT_CONTEXT_MENU);
    read_pointer(app, (float)x, (float)y);
    app->event_x = x; app->event_y = y; app->event_mods = mods;
    int hit = kui_hit_test(app, x, y);
    app->event_node = hit;
    app->event_msg = 0;
    for (int i = hit; i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        if (app->nodes[i].msg != 0 && kui_pointer_allowed(app, i)) {
            app->event_msg = app->nodes[i].msg;
            break;
        }
    }
}

static void pointer_move(KuiAppRec *app, double x, double y, int mods) {
    set_event_base(app, KUI_EVENT_POINTER_MOVE);
    read_pointer(app, (float)x, (float)y);
    app->event_x = x; app->event_y = y; app->event_mods = mods;
    if (kui_scrollbar_drag(app, y)) {
        app->event_node = -1;
        return;
    }
    kui_text_selection_pointer_move(app, x, y);
    int captured = app->press_node;
    if (captured >= 0 && captured < app->node_count && kui_focus_allowed(app, captured))
        app->event_node = captured;
    else app->event_node = kui_hit_test(app, x, y);
}

/* A drag that selects the words of a link does not open it, and neither does a press that began on other
 * words. */
static int released_message(KuiAppRec *app, int index, double x, double y) {
    const KuiNodeRec *node = &app->nodes[index];
    int message = kui_click_message(app, index, x, y), from = 0, to = 0;
    if (message == node->msg) return message;
    bool dragged = kui_text_selection_range(app, node, &from, &to) && from != to;
    return !dragged && kui_click_message(app, index, app->press_x, app->press_y) == message ? message : 0;
}

static void pointer_up(KuiAppRec *app, double x, double y, int mods) {
    set_event_base(app, KUI_EVENT_POINTER_UP);
    read_pointer(app, (float)x, (float)y);
    app->event_x = x; app->event_y = y; app->event_mods = mods;
    if (app->scroll_drag != 0) {
        kui_scrollbar_release(app);
        if (app->window != NULL && !app->headless) SDL_CaptureMouse(false);
        app->press_node = -1;
        app->event_node = -1;
        app->event_msg = 0;
        return;
    }
    kui_text_selection_pointer_up(app, x, y);
    int captured = app->press_node;
    int hit = kui_hit_test(app, x, y);
    if (hit >= 0 && hit == captured) {
        if (app->route_events) app->pending_default = KUI_EVENT_POINTER_UP;
        else kui_click_focus(app, hit);
    }
    if (captured >= 0 && captured < app->node_count) {
        /* A release on the pressed node activates it, as a finger lift does. Focus only decides
         * which nodes keyboard focus reaches, so a container with a message is a tap target too. */
        bool activates = hit == captured && kui_pointer_allowed(app, captured);
        if (activates || kui_focus_allowed(app, captured)) {
            app->event_node = captured;
            if (hit == captured) {
                app->event_msg = released_message(app, captured, x, y);
                app->event_activated = true;
            }
        }
    }
    app->press_node = -1;
    if (app->window != NULL && !app->headless) SDL_CaptureMouse(false);
}

/* The platform may finish a file dialog on a worker thread, even after
 * the originating window closed. Only carry its ID across that boundary. */
#define KUI_FILE_CHOSEN 0x4b46
#define KUI_CHOSEN_PATH "kui.file-picker.path"
typedef struct { SDL_WindowID window; char *path; } FileChoice;

static void SDLCALL publish_file(void *data) {
    FileChoice *choice = data;
    SDL_Window *window = SDL_GetWindowFromID(choice->window);
    if (window && SDL_SetStringProperty(SDL_GetWindowProperties(window), KUI_CHOSEN_PATH, choice->path)) {
        SDL_Event event = {0};
        event.type = SDL_EVENT_USER;
        event.user.code = KUI_FILE_CHOSEN;
        event.user.windowID = choice->window;
        SDL_PushEvent(&event);
    }
    SDL_free(choice->path);
    SDL_free(choice);
}

static void SDLCALL file_chosen(void *data, const char *const *paths, int filter) {
    (void)filter;
    FileChoice *choice = data;
    if (paths && paths[0]) choice->path = SDL_strdup(paths[0]);
    if (choice->path && SDL_RunOnMainThread(publish_file, choice, false)) return;
    SDL_free(choice->path);
    SDL_free(choice);
}

typedef struct { SDL_AtomicInt done; char *path; } ChosenFile;

static void SDLCALL chosen(void *data, const char *const *paths, int filter) {
    (void)filter;
    ChosenFile *choice = data;
    if (paths != NULL && paths[0] != NULL) choice->path = SDL_strdup(paths[0]);
    SDL_SetAtomicInt(&choice->done, 1);
}

char *kui_platform_choose_file(KuiAppRec *app, const char *name, const char *extensions, bool save) {
    /* Android answers with a content address that file functions cannot open, and iOS has no dialog. */
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    (void)app, (void)name, (void)extensions, (void)save, (void)chosen;
    return NULL;
#else
    ChosenFile choice = {0};
    SDL_DialogFileFilter filter = {extensions, extensions};
    int filters = extensions[0] != '\0' ? 1 : 0;
    if (save) SDL_ShowSaveFileDialog(chosen, &choice, app->window, &filter, filters, name[0] != '\0' ? name : NULL);
    else SDL_ShowOpenFileDialog(chosen, &choice, app->window, &filter, filters, NULL, false);
    /* Some systems answer from a thread and others from the event loop. Input stays queued. */
    while (SDL_GetAtomicInt(&choice.done) == 0) {
        SDL_PumpEvents();
        SDL_Delay(8);
    }
    return choice.path;
#endif
}

static void remember_frame(KuiAppRec *app) {
    if (app->window == NULL || !window_is_users(app) ||
        (SDL_GetWindowFlags(app->window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED)) != 0) return;
    SDL_Rect frame;
    if (SDL_GetWindowPosition(app->window, &frame.x, &frame.y) && SDL_GetWindowSize(app->window, &frame.w, &frame.h))
        app->normal_frame = frame;
}

int kui_window_frame(KuiApp handle, int field) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return 0;
    if (app->normal_frame.w == 0) remember_frame(app);
    switch (field) {
    case 0: return app->normal_frame.x;
    case 1: return app->normal_frame.y;
    case 2: return app->normal_frame.w;
    case 3: return app->normal_frame.h;
    default: return app->window != NULL && (SDL_GetWindowFlags(app->window) & SDL_WINDOW_MAXIMIZED) != 0;
    }
}

bool kui_window_visible(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    return app != NULL && !app->window_hidden;
}

bool kui_window_unseen(const KuiAppRec *app) {
    return app->window != NULL && !app->headless &&
           (app->window_hidden || (SDL_GetWindowFlags(app->window) & SDL_WINDOW_MINIMIZED) != 0);
}

void kui_window_start_hidden(void) { g_start_hidden = true; }

void kui_window_raise(KuiApp handle) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return;
    bool hidden = app->window_hidden;
    app->window_hidden = false;
    if (app->window == NULL || app->headless) return;
    if (hidden) {
        app->shown_frame = 0;
        SDL_ShowWindow(app->window);
    }
    if ((SDL_GetWindowFlags(app->window) & SDL_WINDOW_MINIMIZED) != 0) SDL_RestoreWindow(app->window);
    SDL_RaiseWindow(app->window);
}

/* Whether a finger did something before `ms` that the app has not read yet. */
bool kui_platform_finger_waits(double ms) {
    SDL_PumpEvents();
    SDL_Event next[64];
    int count = SDL_PeepEvents(next, SDL_arraysize(next), SDL_PEEKEVENT, SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_CANCELED);
    for (int i = 0; i < count; i++) if ((double)next[i].tfinger.timestamp / 1e6 < ms) return true;
    return false;
}

/* A finger on the glass, in window points. `ms` is when it was there, and `late` how long a slow frame kept it. */
static bool finger_event(KuiAppRec *app, Uint32 type, SDL_FingerID id, double fx, double fy, double ms, double late) {
    if (app->raw_fingers) {
        uint32_t pid = (uint32_t)id + 1u;
        if (pid == 0u) pid = 1u;
        int index = -1;
        for (int i = 0; i < app->raw_count; i++) if (app->raw_ids[i] == id) index = i;
        if (type == SDL_EVENT_FINGER_DOWN) {
            if (index >= 0 || app->raw_count >= 10) return true;
            index = app->raw_count++;
            app->raw_ids[index] = id;
            app->raw_sx[index] = fx; app->raw_sy[index] = fy;
            app->raw_moved[index] = false;
            set_event_base(app, KUI_EVENT_POINTER_DOWN);
            app->focus_from_pointer = true;
            app->event_pointer_id = pid;
            app->event_x = fx; app->event_y = fy;
            int hit = kui_hit_test(app, fx, fy);
            app->raw_down[index] = hit;
            app->press_node = hit; app->press_x = fx; app->press_y = fy;
            app->event_node = hit; app->event_msg = 0;
            kui_press_focus(app, hit);
            return true;
        }
        if (index < 0) return true;
        if (type == SDL_EVENT_FINGER_MOTION) {
            double dx = fx - app->raw_sx[index], dy = fy - app->raw_sy[index];
            if (dx * dx + dy * dy > 64.0) app->raw_moved[index] = true;
            set_event_base(app, KUI_EVENT_POINTER_MOVE);
            app->event_pointer_id = pid;
            app->event_x = fx; app->event_y = fy;
            int captured = app->raw_down[index];
            app->event_node = captured >= 0 ? captured : kui_hit_test(app, fx, fy);
            return true;
        }
        int down = app->raw_down[index];
        bool moved = app->raw_moved[index];
        app->raw_count--;
        if (index != app->raw_count) {
            app->raw_ids[index] = app->raw_ids[app->raw_count];
            app->raw_sx[index] = app->raw_sx[app->raw_count];
            app->raw_sy[index] = app->raw_sy[app->raw_count];
            app->raw_down[index] = app->raw_down[app->raw_count];
            app->raw_moved[index] = app->raw_moved[app->raw_count];
        }
        bool canceled = type == SDL_EVENT_FINGER_CANCELED;
        set_event_base(app, canceled ? KUI_EVENT_POINTER_CANCEL : KUI_EVENT_POINTER_UP);
        app->event_pointer_id = pid;
        app->event_x = fx; app->event_y = fy;
        int hit = kui_hit_test(app, fx, fy);
        app->event_node = down;
        if (!canceled && !moved && down >= 0 && hit == down && down < app->node_count && kui_pointer_allowed(app, down)) {
            kui_click_focus(app, down);
            app->event_activated = true;
            app->event_msg = kui_click_message(app, down, fx, fy);
        }
        if (app->press_node == down) app->press_node = -1;
        return true;
    }
    if (type == SDL_EVENT_FINGER_DOWN) {
        app->focus_from_pointer = true;
        if (app->finger_primary == 0) {
            app->finger_primary = id;
            app->primary_x = fx;
            app->primary_y = fy;
            if (kui_edit_grab(app, &fx, &fy)) {
                app->tap_count = 0;
                app->touch_active = true;
                app->touch_long_sent = true;
                app->press_node = -1;
                app->touch_start_x = fx;
                app->touch_start_y = fy;
                kui_edit_event(app, KUI_EVENT_POINTER_DOWN, fx, fy);
                return true;
            }
            if (kui_finger_down(app, fx, fy, ms)) {
                /* It stops a list that was gliding, and presses nothing. */
                app->tap_count = 0;
                set_event_base(app, KUI_EVENT_NONE);
                return true;
            }
            app->touch_active = true;
            app->touch_long_sent = false;
            app->touch_start_x = fx;
            app->touch_start_y = fy;
            app->touch_start_ms = kui_touch_clock(app) - late;
            app->touch_grace_ms = 0.0;
            set_event_base(app, KUI_EVENT_POINTER_DOWN);
            app->event_x = fx;
            app->event_y = fy;
            int hit = kui_hit_test(app, fx, fy);
            app->press_node = hit;
            app->press_x = fx;
            app->press_y = fy;
            app->event_node = hit;
            app->event_msg = 0;
            bool again = app->tap_count > 0 && app->touch_start_ms - app->tap_ms <= 300.0 &&
                         hypot(fx - app->tap_x, fy - app->tap_y) <= 32.0;
            app->tap_count = again ? app->tap_count + 1 : 1;
            app->event_clicks = app->tap_count;
            app->event_pointer_id = 1;
        } else if (app->finger_secondary == 0 && app->finger.state != KUI_FINGER_SCROLLS) {
            app->finger_secondary = id;
            app->touch2_active = true;
            app->touch2_x = fx;
            app->touch2_y = fy;
            double dx = fx - app->primary_x;
            double dy = fy - app->primary_y;
            app->pinch_start_distance = sqrt(dx * dx + dy * dy);
            if (app->pinch_start_distance < 1.0) {
                app->pinch_start_distance = 1.0;
            }
            app->pinch_active = true;
            app->finger.state = KUI_FINGER_LEAVES;
            app->tap_count = 0;
            app->touch_long_sent = true; /* Two fingers never make a long press. */
            /* The app learns where the pinch starts, before a finger has moved. */
            set_event_base(app, KUI_EVENT_PINCH);
            app->event_scale = 1.0;
            app->event_x = fx;
            app->event_y = fy;
            app->event_dx = dx;
            app->event_dy = dy;
        } else {
            return false;
        }
        return true;
    }
    if (app->edit_drag != 0 && id == app->finger_primary && type != SDL_EVENT_FINGER_DOWN) {
        fx -= app->edit_grab_x;
        fy -= app->edit_grab_y;
        bool moves = type == SDL_EVENT_FINGER_MOTION;
        if (moves) kui_text_selection_pointer_move(app, fx, fy);
        else kui_text_selection_pointer_up(app, fx, fy);
        kui_edit_event(app, moves ? KUI_EVENT_PAN : KUI_EVENT_POINTER_UP, fx, fy);
        if (!moves) {
            app->edit_drag = 0;
            app->finger_primary = 0;
            app->touch_active = false;
        }
        return true;
    }
    if (type == SDL_EVENT_FINGER_MOTION) {
        if (id != app->finger_primary && id != app->finger_secondary) return false;
        if (id == app->finger_primary) {
            app->primary_x = fx;
            app->primary_y = fy;
        } else {
            app->touch2_x = fx;
            app->touch2_y = fy;
        }
        if (!app->pinch_active) {
            if (id != app->finger_primary) return false;
            set_event_base(app, KUI_EVENT_PAN);
            switch (kui_finger_move(app, fx, fy, ms)) {
            case KUI_FINGER_TAKEN:
                /* A list takes the drag, so what was pressed lets go. */
                app->touch_active = false;
                app->press_node = -1;
                app->press_text_identity = 0;
                app->tap_count = 0;
                set_event_base(app, KUI_EVENT_POINTER_CANCEL);
                app->event_pointer_id = 1;
                app->event_x = fx;
                app->event_y = fy;
                return true;
            case KUI_FINGER_MOVES:
                return true;
            case KUI_FINGER_SILENT:
                return false;
            case KUI_FINGER_APPS:
                break;
            }
            app->event_node = kui_hit_test(app, fx, fy);
            app->event_pointer_id = 1;
            app->event_x = fx;
            app->event_y = fy;
            app->event_dx = fx - app->touch_start_x;
            app->event_dy = fy - app->touch_start_y;
            return true;
        }
        /* Either finger may be the one that moves. */
        double dx = app->touch2_x - app->primary_x;
        double dy = app->touch2_y - app->primary_y;
        app->event_scale = sqrt(dx * dx + dy * dy) / app->pinch_start_distance;
        app->event_kind = KUI_EVENT_PINCH;
        app->event_x = app->touch2_x;
        app->event_y = app->touch2_y;
        app->event_dx = dx;
        app->event_dy = dy;
        return true;
    }
    if (id == app->finger_secondary) {
        app->finger_secondary = 0;
        app->touch2_active = false;
        app->pinch_active = false;
        app->event_kind = KUI_EVENT_PINCH_END;
        return true;
    }
    if (id == app->finger_primary && app->pinch_active) {
        /* The other finger is still down and goes on as a touch of its own. */
        app->finger_primary = app->finger_secondary;
        app->primary_x = app->touch_start_x = app->touch2_x;
        app->primary_y = app->touch_start_y = app->touch2_y;
        app->finger_secondary = 0;
        app->touch2_active = false;
        app->pinch_active = false;
        app->event_kind = KUI_EVENT_PINCH_END;
        return true;
    }
    if (id == app->finger_primary) {
        double dx = fx - app->touch_start_x;
        double dy = fy - app->touch_start_y;
        bool canceled = type == SDL_EVENT_FINGER_CANCELED;
        bool swipe = dx * dx + dy * dy >= 48.0 * 48.0;
        app->finger_primary = 0;
        app->touch_active = false;
        if (app->finger.state == KUI_FINGER_BACK) {
            double speed = 0.0;
            bool goes = kui_finger_back(app, ms, &speed) && !canceled;
            kui_finger_up(app, ms, canceled);
            kui_slide_release(app, goes, canceled ? 0.0 : speed);
            set_event_base(app, KUI_EVENT_BACK);
            return goes;
        }
        if (app->finger.state == KUI_FINGER_SCROLLS || app->finger.state == KUI_FINGER_PULLS) {
            set_event_base(app, KUI_EVENT_SCROLL);
            return kui_finger_up(app, ms, canceled);
        }
        kui_finger_up(app, ms, canceled);
        set_event_base(app, canceled ? KUI_EVENT_POINTER_CANCEL :
                       swipe ? KUI_EVENT_SWIPE : KUI_EVENT_POINTER_UP);
        app->event_pointer_id = 1;
        app->event_x = fx;
        app->event_y = fy;
        app->event_dx = dx;
        app->event_dy = dy;
        if (canceled || swipe || app->touch_long_sent) app->tap_count = 0;
        app->event_clicks = app->tap_count;
        app->tap_ms = kui_touch_clock(app) - late;
        app->tap_x = fx;
        app->tap_y = fy;
        int hit = kui_hit_test(app, fx, fy);
        /* A long press already consumed this touch, so its release does not activate the node. */
        if (!canceled && !swipe && !app->touch_long_sent && hit == app->press_node) {
            kui_text_selection_clear(app);
            app->edit_handles = false;
            kui_press_focus(app, hit);
            kui_click_focus(app, hit);
        }
        if (!canceled && !swipe && !app->touch_long_sent && hit >= 0 && hit == app->press_node) {
            app->event_node = hit;
            app->event_msg = kui_click_message(app, hit, fx, fy);
            app->event_activated = true;
        }
        app->press_node = -1;
        return true;
    }
    return false;
}

static bool map_platform_event(KuiAppRec *app, const SDL_Event *event) {
    app->event_ticks_ns = event->common.timestamp;
    /* The window or its display changed, so what it still shows is not certain. */
    if ((event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST) ||
        (event->type >= SDL_EVENT_DISPLAY_FIRST && event->type <= SDL_EVENT_DISPLAY_LAST) ||
        event->type == SDL_EVENT_DID_ENTER_FOREGROUND || event->type == SDL_EVENT_RENDER_TARGETS_RESET ||
        event->type == SDL_EVENT_RENDER_DEVICE_RESET)
        app->shown_frame = 0;
    switch (event->type) {
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        kui_focus_window(app, true);
        kui_reduced_motion_refresh(app);
        set_event_base(app, KUI_EVENT_FOCUS);
        return true;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
        /* Hover styling is computed when a frame renders, so entering the window wakes an idle
         * loop to draw it. Regaining focus above does the same for the field and its caret. */
        set_event_base(app, KUI_EVENT_NONE);
        return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        app->pointer_present = false;
        set_event_base(app, KUI_EVENT_NONE);
        return true;
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
    case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
    case SDL_EVENT_USER:
        if (event->type == SDL_EVENT_USER && event->user.code == KUI_FILE_CHOSEN) {
            if (!app->window || SDL_GetWindowID(app->window) != event->user.windowID) return false;
            SDL_PropertiesID props = SDL_GetWindowProperties(app->window);
            set_event_base(app, KUI_EVENT_DROP_FILES);
            kui_event_text_set(app, SDL_GetStringProperty(props, KUI_CHOSEN_PATH, ""));
            SDL_ClearProperty(props, KUI_CHOSEN_PATH);
            return true;
        }
        if (event->type == SDL_EVENT_USER && event->user.code == KUI_USER_WHEEL_PHASE) {
            /* A trackpad phase with no movement (fingers lifted, momentum over): a scroll event
             * with zero deltas, so a scroller can spring back from its edge. */
            set_event_base(app, KUI_EVENT_SCROLL);
            wheel_details(app, 0.0, 0.0);
            app->event_node = kui_hit_test(app, app->pointer_x, app->pointer_y);
            app->event_x = app->event_y = app->event_dx = app->event_dy = 0.0;
            return true;
        }
        if (event->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
            event->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED ||
            event->type == SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED) {
            kui_platform_update_refresh_rate(app);
        }
        set_event_base(app, KUI_EVENT_NONE);
        return true;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (kui_window_close(app)) {
            set_event_base(app, KUI_EVENT_NONE);
            return true;
        }
        SDL_FALLTHROUGH;
    case SDL_EVENT_QUIT:
        set_event_base(app, KUI_EVENT_CLOSE);
        if (!app->close_guarded) app->running = false;
        return true;
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        refresh_safe_area(app);
        set_event_base(app, KUI_EVENT_RESIZE);
        app->event_x = app->width;
        app->event_y = app->height;
        return true;
#endif
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        set_event_base(app, KUI_EVENT_NONE);
        return true;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        /* The person changed between light and dark, so the app draws its colors again. */
        set_event_base(app, KUI_EVENT_RESIZE);
        app->event_x = app->width;
        app->event_y = app->height;
        return true;
    case SDL_EVENT_LOCALE_CHANGED:
        /* The person changed the system's language or region, so the app draws its texts again. */
        if (!app->languages_given) app->languages_known = false;
        if (!app->region_given) app->region_known = false;
        set_event_base(app, KUI_EVENT_RESIZE);
        app->event_x = app->width;
        app->event_y = app->height;
        return true;
    case SDL_EVENT_WINDOW_MOVED:
        remember_frame(app);
        return false;
    case SDL_EVENT_WINDOW_RESIZED:
        remember_frame(app);
        app->width = event->window.data1;
        app->height = event->window.data2;
        mobile_logical_size(app);
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
        refresh_safe_area(app);
#endif
        set_event_base(app, KUI_EVENT_RESIZE);
        app->event_x = (double)app->width;
        app->event_y = (double)app->height;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        set_event_base(app, KUI_EVENT_BLUR);
        /* A touch gesture can briefly move focus on Android; the matching
         * FINGER_UP owns cancellation, so keep its press target. */
        if (app->raw_fingers) app->raw_count = 0;
        if (!app->touch_active) {
            app->press_node = -1;
            kui_focus_window(app, false);
        }
        if (app->window != NULL && !app->headless) SDL_CaptureMouse(false);
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        pointer_move(app, event->motion.x, event->motion.y, (int)SDL_GetModState());
        return true;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        return finger_event(app, event->type, event->tfinger.fingerID, (double)event->tfinger.x * (double)app->width,
                            (double)event->tfinger.y * (double)app->height, (double)event->tfinger.timestamp / 1e6,
                            kui_simulated_time ? 0.0 : fmax((double)SDL_GetTicksNS() - (double)event->tfinger.timestamp, 0.0) / 1e6);
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (app->touch_active) return false;
        if (event->button.button == SDL_BUTTON_RIGHT
#if defined(__APPLE__)
            || (event->button.button == SDL_BUTTON_LEFT && (SDL_GetModState() & SDL_KMOD_CTRL) != 0)
#endif
        ) {
            app->context_click = true;
            context_menu(app, event->button.x, event->button.y, (int)SDL_GetModState());
            return true;
        }
        if (event->button.button == SDL_BUTTON_X1) {
            set_event_base(app, KUI_EVENT_BACK);
            return true;
        }
        if (event->button.button != SDL_BUTTON_LEFT) return false;
        /* A touch that is down owns the press. A tap can also arrive as a pointer press, and
         * that press's release would otherwise clear the touch's target before the touch lifts. */
        if (app->touch_active) return false;
        app->pointer_clicks = event->button.clicks;
        pointer_down(app, event->button.x, event->button.y, (int)SDL_GetModState());
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        /* The release of a secondary (or Control-) click ends nothing: it pressed nothing. */
        if (app->context_click && (event->button.button == SDL_BUTTON_RIGHT || event->button.button == SDL_BUTTON_LEFT)) {
            app->context_click = false;
            return false;
        }
        if (event->button.button != SDL_BUTTON_LEFT) return false;
        if (app->touch_active) {
            if (app->window != NULL && !app->headless) SDL_CaptureMouse(false);
            return false;
        }
        pointer_up(app, event->button.x, event->button.y, (int)SDL_GetModState());
        return true;
#if SDL_VERSION_ATLEAST(3, 4, 0) && !defined(SDL_PLATFORM_IOS) && !defined(SDL_PLATFORM_ANDROID)
    /* A pinch on a trackpad. A phone's fingers make their own above. */
    case SDL_EVENT_PINCH_BEGIN:
    case SDL_EVENT_PINCH_UPDATE:
        if (event->type == SDL_EVENT_PINCH_BEGIN) app->event_scale = 1.0;
        set_event_base(app, KUI_EVENT_PINCH);
        if (event->pinch.scale > 0.0f) app->event_scale *= event->pinch.scale;
        app->event_x = app->pointer_x;
        app->event_y = app->pointer_y;
        app->event_dx = app->event_dy = 0.0;
        app->event_node = kui_hit_test(app, app->pointer_x, app->pointer_y);
        return true;
    case SDL_EVENT_PINCH_END:
        set_event_base(app, KUI_EVENT_PINCH_END);
        return true;
#endif
    case SDL_EVENT_MOUSE_WHEEL:
        set_event_base(app, KUI_EVENT_SCROLL);
        wheel_details(app, event->wheel.x, event->wheel.y);
        if (app->event_wheel.has_point)
            read_pointer(app, (float)app->event_wheel.x, (float)app->event_wheel.y);
        else
            read_pointer(app, event->wheel.mouse_x, event->wheel.mouse_y);
        app->event_node = kui_hit_test(app, app->event_x, app->event_y);
        if (getenv("KUI_WHEEL_TRACE") != NULL)
            fprintf(stderr, "wheel %.1f,%.1f py=%.1f precise=%d phase=%d momentum=%d node=%d\n", app->event_x,
                    app->event_y, app->event_wheel.py, app->event_wheel.precise, app->event_wheel.phase,
                    app->event_wheel.momentum, app->event_node);
        app->event_x = (double)event->wheel.x;
        app->event_y = (double)event->wheel.y;
        /* The deltas already follow the user's scroll direction setting. SDL marks natural
         * scrolling as FLIPPED; undoing it would scroll against that setting, which no
         * native app or browser does. */
        app->event_dx = app->event_x;
        app->event_dy = app->event_y;
        return true;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (event->key.key == SDLK_AC_BACK) {
            set_event_base(app, KUI_EVENT_BACK);
            return event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat;
        }
        if (event->type == SDL_EVENT_KEY_DOWN && !app->route_events &&
            key_command(app, event->key.key, event->key.mod)) return true;
        set_event_base(app, event->type == SDL_EVENT_KEY_DOWN ? KUI_EVENT_KEY_DOWN
                                                              : KUI_EVENT_KEY_UP);
        app->event_key = (int)event->key.key;
        app->event_scancode = (int)event->key.scancode;
        app->event_repeat = event->key.repeat;
        app->event_mods = (int)event->key.mod;
        app->event_node = app->focused;
        if (event->type == SDL_EVENT_KEY_DOWN) {
            if (app->route_events) app->pending_default = KUI_EVENT_KEY_DOWN;
            else key_default(app, event->key.key, event->key.mod);
        }
        return true;
    case SDL_EVENT_KEYMAP_CHANGED:
        g_keymap_changed = true;
        kui_desktop_layout_changed(app);
        return false;
    case SDL_EVENT_TEXT_INPUT: {
        set_event_base(app, KUI_EVENT_TEXT);
        kui_event_text_set(app, event->text.text);
        app->event_node = app->focused;
        return true;
    }
    case SDL_EVENT_TEXT_EDITING: {
        set_event_base(app, KUI_EVENT_IME_PREEDIT);
        kui_event_text_set(app, event->edit.text);
        int characters = 0;
        int offset = 0;
        while (offset < app->event_text_len && characters < event->edit.start) {
            offset++;
            while (offset < app->event_text_len &&
                   ((unsigned char)app->event_text[offset] & 0xC0) == 0x80) offset++;
            characters++;
        }
        app->event_preedit_caret = offset;
        app->event_node = app->focused;
        return true;
    }
    case SDL_EVENT_DROP_FILE:
        /* macOS and iOS deliver links and files to open as drops on no window. */
        if (event->drop.windowID == 0) {
            kui_open_push(app->handle, event->drop.data);
            return false;
        }
        set_event_base(app, KUI_EVENT_DROP_FILES);
        if (event->drop.data != NULL) kui_event_text_set(app, event->drop.data);
        return true;
    default:
        return false;
    }
}

static void choose_file(KuiAppRec *app) {
    if (!app->headless && app->window && app->event_activated && app->event_node >= 0 &&
        app->event_node < app->node_count && app->nodes[app->event_node].style.file_picker) {
        FileChoice *choice = SDL_calloc(1, sizeof(*choice));
        if (choice) {
            choice->window = SDL_GetWindowID(app->window);
            SDL_ShowOpenFileDialog(file_chosen, choice, app->window, NULL, 0, NULL, false);
        }
    }
}

bool kui_platform_map_event(KuiAppRec *app, const SDL_Event *event) {
    if (!map_platform_event(app, event)) return false;
    if (!app->route_events) choose_file(app);
    return true;
}

int kui_platform_modifiers(KuiAppRec *app) {
    return kui_platform_mods(app->event_mods);
}

void kui_platform_resolve(KuiAppRec *app, int action, bool prevent) {
    if (prevent) {
        if (app->event_kind == KUI_EVENT_POINTER_DOWN) {
            app->pointer_clicks = 0;
            app->press_node = -1;
            for (int i = 0; i < app->raw_count; i++)
                if ((uint32_t)app->raw_ids[i] + 1u == app->event_pointer_id) app->raw_down[i] = -1;
        }
        return;
    }
    switch (action) {
    case KUI_EVENT_KEY_DOWN:
        if (!key_command(app, app->event_key, app->event_mods)) key_default(app, app->event_key, app->event_mods);
        break;
    case -KUI_EVENT_KEY_DOWN: script_key_default(app, app->event_key, app->event_mods); break;
    case KUI_EVENT_POINTER_DOWN: {
        uint32_t pointer = app->event_pointer_id;
        bool routing = app->route_events;
        app->route_events = false;
        pointer_down(app, app->event_x, app->event_y, app->event_mods);
        app->event_pointer_id = pointer;
        app->route_events = routing;
        break;
    }
    case KUI_EVENT_POINTER_UP:
        if (app->event_node >= 0) kui_click_focus(app, app->event_node);
        break;
    }
    choose_file(app);
}

bool kui_platform_script(KuiAppRec *app) {
    if (app->frame < app->script_wait_frame) return false;
    if (app->frame == 0 || app->script_pos >= app->script_count) {
        return false;
    }
    KuiScriptEvent *scripted = &app->script[app->script_pos++];
    double x = scripted->x, y = scripted->y;
    if ((scripted->kind == KUI_EVENT_POINTER_DOWN || scripted->kind == KUI_EVENT_POINTER_UP ||
         scripted->kind == KUI_EVENT_CONTEXT_MENU) && scripted->text[0]) {
        int found = -1;
        char shortened[KUI_KEY_CAP];
        const char *target = kui_stored_key(scripted->text, shortened);
        for (int i = 0; i < app->node_count; i++) {
            if (strcmp(app->nodes[i].key, target) == 0) {
                if (found >= 0) return false;
                found = i;
            }
        }
        if (found < 0) {
            if (getenv("KUI_SCRIPT_TRACE")) fprintf(stderr, "script target missing: %s\n", scripted->text);
            return false;
        }
        KuiNodeRec *node = &app->nodes[found];
        x = node->x + node->w * 0.5; y = node->y + node->h * 0.5;
        kui_transform_point(node->transform, &x, &y);
    }
    if (scripted->finger) {
        Uint32 type = scripted->kind == KUI_EVENT_POINTER_DOWN ? SDL_EVENT_FINGER_DOWN
                    : scripted->kind == KUI_EVENT_POINTER_MOVE ? SDL_EVENT_FINGER_MOTION : SDL_EVENT_FINGER_UP;
        return finger_event(app, type, (SDL_FingerID)scripted->finger, x, y, app->time_ms, 0.0);
    }
    set_event_base(app, scripted->kind);
    switch (scripted->kind) {
    case KUI_EVENT_BLUR:
    case KUI_EVENT_POINTER_CANCEL:
        app->press_node = -1;
        if (scripted->precise) app->pointer_present = false; /* "pointer_leave" */
        if (scripted->kind == KUI_EVENT_BLUR) kui_press_focus(app, -1);
        else app->event_pointer_id = (uint32_t)scripted->pointer;
        return true;
    case KUI_EVENT_POINTER_DOWN:
        app->pointer_clicks = scripted->key;
        pointer_down(app, x, y, scripted->mods);
        app->event_pointer_id = (uint32_t)scripted->pointer;
        if (getenv("KUI_SCRIPT_TRACE")) fprintf(stderr, "script down %s %.1f,%.1f hit=%d\n", scripted->text, x, y, app->event_node);
        return true;
    case KUI_EVENT_POINTER_MOVE:
        pointer_move(app, scripted->x, scripted->y, scripted->mods);
        app->event_pointer_id = (uint32_t)scripted->pointer;
        return true;
    case KUI_EVENT_CONTEXT_MENU:
        context_menu(app, x, y, scripted->mods);
        return true;
    case KUI_EVENT_POINTER_UP:
        pointer_up(app, x, y, scripted->mods);
        app->event_pointer_id = (uint32_t)scripted->pointer;
        if (getenv("KUI_SCRIPT_TRACE")) fprintf(stderr, "script up %s %.1f,%.1f hit=%d msg=%d\n", scripted->text, x, y, app->event_node, app->event_msg);
        return true;
    case KUI_EVENT_TEXT:
        if (app->route_events) app->event_node = app->focused;
        kui_event_text_set(app, scripted->text);
        return true;
    case KUI_EVENT_IME_PREEDIT:
    case KUI_EVENT_IME_COMMIT:
        kui_event_text_set(app, scripted->text);
        app->event_preedit_caret = scripted->key;
        app->event_node = app->focused;
        return true;
    case KUI_EVENT_KEY_UP:
        app->event_key = scripted->key;
        app->event_scancode = scripted->scancode;
        app->event_repeat = scripted->repeat;
        app->event_mods = scripted->mods;
        app->event_node = app->focused;
        return true;
    case KUI_EVENT_KEY_DOWN: {
        app->event_key = scripted->key;
        app->event_scancode = scripted->scancode;
        app->event_repeat = scripted->repeat;
        app->event_mods = scripted->mods;
        if (app->route_events) {
            app->event_node = app->focused;
            app->pending_default = -KUI_EVENT_KEY_DOWN;
        }
        else script_key_default(app, scripted->key, scripted->mods);
        return true;
    }
    case KUI_EVENT_SCROLL:
        /* Mirror the wheel path: read the pointer, hit-test it, then leave the deltas in event_x and
         * event_y, with the same values in event_dx and event_dy. A script without pixels scrolls
         * 48 px a notch, as a precise device, so the result does not wait on an animation. */
        app->event_wheel = (KuiWheel){
            .px = scripted->px != 0.0 || scripted->py != 0.0 || scripted->phase || scripted->momentum ? scripted->px : -scripted->dx * 48.0,
            .py = scripted->px != 0.0 || scripted->py != 0.0 || scripted->phase || scripted->momentum ? scripted->py : scripted->dy * 48.0,
            .precise = scripted->precise || (scripted->px == 0.0 && scripted->py == 0.0 && !scripted->phase && !scripted->momentum),
            .pixels = scripted->px != 0.0 || scripted->py != 0.0,
            .phase = scripted->phase, .momentum = scripted->momentum};
        read_pointer(app, (float)scripted->x, (float)scripted->y);
        app->event_node = kui_hit_test(app, app->event_x, app->event_y);
        app->event_x = scripted->dx;
        app->event_y = scripted->dy;
        app->event_dx = scripted->dx;
        app->event_dy = scripted->dy;
        return true;
    case KUI_EVENT_RESIZE:
        app->width = (int)scripted->x; app->height = (int)scripted->y;
        app->event_x = scripted->x; app->event_y = scripted->y;
        if (app->window != NULL && !app->headless) SDL_SetWindowSize(app->window, app->width, app->height);
        return true;
    case KUI_EVENT_CLOSE:
        if (!app->close_guarded) app->running = false;
        return true;
    case KUI_EVENT_OPEN:
        kui_open_argument(scripted->text);
        return true;
    case KUI_EVENT_NONE:
        app->script_wait_frame = app->frame + (unsigned long long)(scripted->key > 0 ? scripted->key : 1);
        return false;
    default:
        return true;
    }
}

#if !KUI_APPKIT_PROTOTYPE
static SDL_Mutex *g_headless_wait_lock;
static SDL_Condition *g_headless_wait_cond;
static bool g_headless_event_pending;
static bool g_headless_watch_registered;

static bool SDLCALL headless_event_watch(void *userdata, SDL_Event *event) {
    (void)userdata;
    (void)event;
    if (g_headless_wait_lock != NULL && g_headless_wait_cond != NULL) {
        SDL_LockMutex(g_headless_wait_lock);
        g_headless_event_pending = true;
        SDL_BroadcastCondition(g_headless_wait_cond);
        SDL_UnlockMutex(g_headless_wait_lock);
    }
    return true;
}

static bool headless_wait_initialized(void) {
    if (g_headless_wait_lock == NULL) g_headless_wait_lock = SDL_CreateMutex();
    if (g_headless_wait_cond == NULL) g_headless_wait_cond = SDL_CreateCondition();
    if (g_headless_wait_lock == NULL || g_headless_wait_cond == NULL) return false;
    if (!g_headless_watch_registered) {
        if (!SDL_AddEventWatch(headless_event_watch, NULL)) return false;
        g_headless_watch_registered = true;
    }
    return true;
}

/* Hands an event to the window that it happened in: this one or one that it opened. */
static bool deliver(KuiAppRec *app, const SDL_Event *event) {
    KuiAppRec *to = app;
    SDL_Window *window = SDL_GetWindowFromEvent(event);
    if (window != NULL && window != app->window) {
        for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w))
            if (w->window == window) to = w;
    } else if (window == NULL && event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST) {
        /* The last events of a window that has closed. */
        return false;
    } else if (event->type >= SDL_EVENT_DISPLAY_FIRST && event->type <= SDL_EVENT_DISPLAY_LAST) {
        for (KuiAppRec *w = kui_window_owned(app, NULL); w != NULL; w = kui_window_owned(app, w))
            kui_platform_update_refresh_rate(w);
    }
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.key != SDLK_AC_BACK) to->text_input_closed = 0;
    if (kui_web_takes(to, event)) { kui_platform_sync_text_input(to); return false; }
    if (!kui_platform_map_event(to, event)) return false;
    kui_platform_sync_text_input(to);
    app->event_window = to->handle;
    return true;
}

#if defined(SDL_PLATFORM_IOS)
/* Events reach SDL from other threads too, which do not wake the run loop by themselves. */
static bool SDLCALL wake_run_loop(void *data, SDL_Event *event) {
    (void)data; (void)event;
    kui_uikit_wake_loop();
    return true;
}

/* SDL's own pump runs the run loop for as long as iOS has something to do. iOS always has while the keyboard
 * slides or a menu opens, and SDL did not come back before the end: the app stood still for half a second.
 * It also looked for events a thousand times a second while it waited. This one hands each turn of the run
 * loop back, and sleeps in between. */
static bool poll_ios(KuiAppRec *app, double timeout_ms) {
    static bool taken;
    if (!taken) {
        taken = true;
        SDL_SetiOSEventPump(false);
        SDL_AddEventWatch(wake_run_loop, NULL);
    }
    double deadline = (double)SDL_GetTicksNS() / 1000000.0 + timeout_ms;
    SDL_Event event;
    kui_uikit_pump(0.0);
    for (;;) {
        /* What was typed comes before the key that sends it. */
        for (KuiAppRec *w = app; w != NULL; w = kui_window_owned(app, w == app ? NULL : w)) {
            if (!kui_uikit_text_take(w)) continue;
            app->event_window = w->handle;
            return true;
        }
        while (SDL_PollEvent(&event)) {
            if (deliver(app, &event)) return true;
            /* A worker's wake has no input in it. The caller draws what it brought. */
            if (event.type == SDL_EVENT_USER && timeout_ms != 0.0) return false;
        }
        /* An app behind another one has read what happened until then. It rests until it is in front
         * again, so no timer and no message of a server makes it work in the seconds before iOS stops it. */
        if (kui_app_behind()) {
            while (kui_app_behind()) kui_uikit_pump(1000.0);
            continue;
        }
        double left = timeout_ms < 0.0 ? 1000.0 : deadline - (double)SDL_GetTicksNS() / 1000000.0;
        if (left <= 0.0) return false;
        kui_uikit_pump(left);
    }
}
#endif

bool kui_platform_poll(KuiAppRec *app, double timeout_ms) {
    if (app->live != NULL) return kui_live_poll(app, timeout_ms);
    if (kui_platform_script(app)) {
        return true;
    }
    if (app->frame < app->script_wait_frame && app->script_wait_wake_frame != app->frame) {
        app->script_wait_wake_frame = app->frame;
        set_event_base(app, KUI_EVENT_NONE);
        return true;
    }
    /* A headless script waits in frames, not time, so a pending wait returns at once. Sleeping the poll
     * timeout here made every waited frame take 250 ms. */
    if (app->headless && app->frame < app->script_wait_frame) return false;
    /* Once a headless script has run out, or when a KUI_FRAMES run has none, nothing else wakes the
     * frame loop: an app that draws only on input spun without drawing and never reached its limit.
     * One empty event per frame lets the loop render on to its frame limit. */
    if (app->headless && app->script_pos >= app->script_count &&
        app->headless_frames > 0 && app->frame < (unsigned long long)app->headless_frames &&
        app->script_wait_wake_frame != app->frame) {
        app->script_wait_wake_frame = app->frame;
        set_event_base(app, KUI_EVENT_NONE);
        return true;
    }
    /* A harness run (KUI_FRAMES or KUI_SCRIPT) has no window events, and its frame loop must never block past
     * one frame. A poll with a long timeout used to wait for an event that never came, so the run stopped short
     * of its frame limit. Other headless apps poll and wait for their events as a window does. */
    if (app->headless && (getenv("KUI_FRAMES") != NULL || app->script_count > 0)) {
        /* Frames, not wall time, drive a harness run: the poll only drains what is queued so the
         * run draws its frame limit as fast as the machine allows. */
        return false;
    }
    SDL_Event event;
#if defined(SDL_PLATFORM_IOS)
    if (!app->headless) return poll_ios(app, timeout_ms);
#endif
    while (SDL_PollEvent(&event)) {
        if (app->agent && event.type == SDL_EVENT_USER && event.user.code == 0) return false;
        if (deliver(app, &event)) return true;
    }
    if (app->headless && isfinite(timeout_ms) && timeout_ms > 0.0) {
        if (headless_wait_initialized()) {
            SDL_LockMutex(g_headless_wait_lock);
            g_headless_event_pending = false;
            SDL_UnlockMutex(g_headless_wait_lock);
            /* SDL runs event watches before it queues the event, so a wake can come just before
             * the event is pollable. After a wake that found nothing, look again in 1 ms rather
             * than sleeping out the whole timeout. */
            bool woken = false;
            for (;;) {
                while (SDL_PollEvent(&event)) {
                    if (app->agent && event.type == SDL_EVENT_USER && event.user.code == 0) return false;
                    if (deliver(app, &event)) return true;
                    if (event.type == SDL_EVENT_USER) return false;
                }
                double deadline = (double)SDL_GetTicksNS() / 1000000.0 + fmin(timeout_ms, 2147483647.0);
                /* The event watch signals this condition from SDL_PushEvent callers. Wait in OS sleep until
                 * either a wake or the deadline instead of repeatedly entering AppKit's timed run loop. */
                SDL_LockMutex(g_headless_wait_lock);
                if (!g_headless_event_pending) {
                    double remaining = deadline - (double)SDL_GetTicksNS() / 1000000.0;
                    Sint32 wait_ms = remaining > 0.0 ? (Sint32)fmin(ceil(remaining), 2147483647.0) : 0;
                    if (woken && wait_ms > 1) wait_ms = 1;
                    if (wait_ms > 0) SDL_WaitConditionTimeout(g_headless_wait_cond, g_headless_wait_lock, wait_ms);
                }
                woken = g_headless_event_pending;
                g_headless_event_pending = false;
                SDL_UnlockMutex(g_headless_wait_lock);
                if ((double)SDL_GetTicksNS() / 1000000.0 >= deadline) {
                    while (SDL_PollEvent(&event)) {
                        if (app->agent && event.type == SDL_EVENT_USER && event.user.code == 0) return false;
                        if (deliver(app, &event)) return true;
                        if (event.type == SDL_EVENT_USER) return false;
                    }
                    return false;
                }
            }
        }
    }
    if (isfinite(timeout_ms) && timeout_ms > 0.0) {
        double deadline = (double)SDL_GetTicksNS() / 1000000.0 + fmin(timeout_ms, 2147483647.0);
        for (;;) {
            double remaining = deadline - (double)SDL_GetTicksNS() / 1000000.0;
            if (remaining <= 0.0 || !SDL_WaitEventTimeout(&event, (Sint32)fmin(ceil(remaining), 2147483647.0))) break;
            if (app->agent && event.type == SDL_EVENT_USER && event.user.code == 0) return false;
            if (deliver(app, &event)) return true;
            /* A worker wake carries no UI input; return to drain its posted message. */
            if (event.type == SDL_EVENT_USER) return false;
        }
    }
    if (timeout_ms < 0.0 && !app->headless) {
        /* A negative timeout waits for the next event with no deadline. The
         * caller passes it only when no timer is pending. */
        while (SDL_WaitEvent(&event)) {
            if (app->agent && event.type == SDL_EVENT_USER && event.user.code == 0) return false;
            if (deliver(app, &event)) return true;
            if (event.type == SDL_EVENT_USER) return false;
        }
    }
    return false;
}

void kui_platform_present(KuiAppRec *app) {
    (void)app;
}

void kui_platform_wake(KuiAppRec *app) {
    if (app->live != NULL) {
        kui_live_wake(app);
        return;
    }
    if (app->window == NULL && !app->agent) return;
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = SDL_EVENT_USER;
    SDL_PushEvent(&event);
}
#endif


#if !KUI_APPKIT_PROTOTYPE
/* What was last copied or read, for a caller that keeps the pointer until the next call. */
static char *clipboard_fallback;

static void keep_clipboard(const char *text) {
    char *kept = SDL_strdup(text);
    SDL_free(clipboard_fallback);
    clipboard_fallback = kept;
}

bool kui_clipboard_set(const char *text) {
    keep_clipboard(text != NULL ? text : "");
    if (SDL_WasInit(SDL_INIT_VIDEO) && !kui_clipboard_apart) SDL_SetClipboardText(text != NULL ? text : "");
    return true;
}

const char *kui_clipboard_get(void) {
    if (SDL_WasInit(SDL_INIT_VIDEO) && !kui_clipboard_apart) {
        char *text = SDL_GetClipboardText();
        if (text != NULL) {
            SDL_free(clipboard_fallback);
            clipboard_fallback = text;
        }
    }
    return clipboard_fallback != NULL ? clipboard_fallback : "";
}
#endif
