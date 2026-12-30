#import <Cocoa/Cocoa.h>
#include "../internal.h"
#include <SDL3/SDL.h>
#import <QuartzCore/CAMetalLayer.h>

__asm__(".linker_option \"-framework\", \"QuartzCore\"");

static NSWindow *chrome_window(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return nil;
    return (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
}

static CAMetalLayer *metal_layer_in(NSView *view) {
    if ([view.layer isKindOfClass:[CAMetalLayer class]]) return (CAMetalLayer *)view.layer;
    for (NSView *child in view.subviews) {
        CAMetalLayer *found = metal_layer_in(child);
        if (found != nil) return found;
    }
    return nil;
}

/* A Retina window's drawable is its largest allocation: 20 MB at 1440x900 points. Core Animation
 * keeps three by default. Two are enough for a frame that is drawn well inside one refresh, which
 * is what this renderer does. KUI_DRAWABLES=3 brings the third back to compare. */
void kui_platform_limit_drawables(KuiAppRec *app) {
    CAMetalLayer *layer = metal_layer_in(chrome_window(app).contentView);
    const char *asked = getenv("KUI_DRAWABLES");
    if (layer != nil) layer.maximumDrawableCount = asked != NULL && atoi(asked) == 3 ? 3 : 2;
}

/* Core Animation makes a spare drawable when the window server still holds the others, which happens
 * while a window first appears or changes size, and never gives it back: 20 MB that the app no longer
 * draws into. A layer starts a fresh pool when its drawable size changes, so this changes it and puts
 * it straight back. The frame on screen stays until the next one replaces it. */
void kui_platform_trim_drawables(KuiAppRec *app) {
    CAMetalLayer *layer = metal_layer_in(chrome_window(app).contentView);
    if (layer == nil || layer.maximumDrawableCount != 2) return;
    CGSize size = layer.drawableSize;
    if (size.height < 2.0) return;
    layer.drawableSize = CGSizeMake(size.width, size.height - 1.0);
    layer.drawableSize = size;
}

/* Moves the window behind every other app's window. It does not activate the
 * app, so a background run never comes forward or takes focus.
 *
 * Ordering alone is not enough. SDL shows a new window again on its first event
 * pump, and that show brings it to the front of its level. A level below the
 * normal windows keeps it behind them through that show. */
void kui_platform_order_window_back(KuiAppRec *app) {
    NSWindow *window = chrome_window(app);
    if (window == nil) return;
    [window setLevel:(NSInteger)CGWindowLevelForKey(kCGDesktopWindowLevelKey) - 1];
    [window orderFront:nil];
    [window orderBack:nil];
}

/* The dot in the close button that marks unsaved changes. */
void kui_native_platform_document_edited(KuiAppRec *app, bool edited) {
    [chrome_window(app) setDocumentEdited:edited];
}

static NSString *chrome_asset(const char *path) {
    if (path == NULL || path[0] == '\0') return nil;
    NSString *relative = [NSString stringWithUTF8String:path];
    if ([[NSFileManager defaultManager] fileExistsAtPath:relative]) return relative;
    NSString *base = [[NSBundle mainBundle] resourcePath];
    if (base != nil) {
        NSString *candidate = [base stringByAppendingPathComponent:relative];
        if ([[NSFileManager defaultManager] fileExistsAtPath:candidate]) return candidate;
    }
    return relative;
}

/* Places the standard window buttons on the same line as the app's own title-bar arrows and a
 * little further from the corner, as a compact window's chrome does. Full-size content puts the buttons in
 * the content view's coordinate space, so the target is expressed from its top-left corner. */
static void chrome_align_traffic_lights(NSWindow *window, KuiAppRec *app) {
    if (window == nil || app == NULL || !app->chrome_buttons_placed) return;
    if (window.contentView == nil) return;
    if (window.styleMask & NSWindowStyleMaskFullScreen) return;
    NSView *content = window.contentView;
    NSWindowButton kinds[3] = {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton};
    CGFloat top = content.bounds.size.height;
    CGFloat spacing = app->chrome_button_gap > 0.0 ? app->chrome_button_gap : 19.0;
    for (int i = 0; i < 3; i++) {
        NSButton *button = [window standardWindowButton:kinds[i]];
        if (button == nil || button.superview == nil) continue;
        NSView *super = button.superview;
        CGFloat x = app->chrome_button_x + spacing * (CGFloat)i;
        NSPoint target = [super convertPoint:NSMakePoint(x, top - app->chrome_button_y) fromView:content];
        NSSize size = button.frame.size;
        [button setFrameOrigin:NSMakePoint(target.x - size.width / 2.0, target.y - size.height / 2.0)];
    }
}

static id g_chrome_observer = nil;

static void chrome_watch_window(NSWindow *window, KuiAppRec *app) {
    if (window == nil || g_chrome_observer != nil) return;
    g_chrome_observer = [[NSNotificationCenter defaultCenter]
        addObserverForName:NSWindowDidResizeNotification
                    object:window
                     queue:[NSOperationQueue mainQueue]
                usingBlock:^(__unused NSNotification *note) {
                    chrome_align_traffic_lights(window, app);
                }];
}

bool kui_native_platform_drag(KuiAppRec *app) {
    NSWindow *window = chrome_window(app);
    NSEvent *event = NSApp.currentEvent;
    if (window == nil || event.type != NSEventTypeLeftMouseDown || event.window != window) return false;
    /* SDL may ask twice about one press. */
    static NSInteger answered;
    if (event.eventNumber == answered) return true;
    answered = event.eventNumber;
    if (event.clickCount == 1) { [window performWindowDragWithEvent:event]; return true; }
    NSString *action = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
    if ([action isEqualToString:@"Minimize"]) [window performMiniaturize:nil];
    else if (![action isEqualToString:@"None"]) [window performZoom:nil];
    return true;
}

static void wheel_install(void);

void kui_platform_apply_chrome(KuiAppRec *app) {
    if (app == NULL || app->headless) return;
    wheel_install();
    NSWindow *window = chrome_window(app);
    if (window == nil) return;
    bool standard = app->titlebar_style == KUI_TITLEBAR_STANDARD;
    if (app->titlebar_visible >= 0) {
        window.titlebarAppearsTransparent = YES;
        /* Standard leaves the title bar outside the app's pixel space. Overlay extends the content
         * view under it for custom chrome, as Kestrel Music and the chat apps draw. */
        if (standard) window.styleMask &= ~NSWindowStyleMaskFullSizeContentView;
        else {
            window.styleMask |= NSWindowStyleMaskFullSizeContentView;
            app->inset_top = 0.0;
        }
        window.titleVisibility = app->titlebar_visible ? NSWindowTitleVisible : NSWindowTitleHidden;
        if (@available(macOS 11.0, *)) window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        uint32_t color, text;
        kui_bar_colors(app, &color, &text);
        window.backgroundColor = [NSColor colorWithSRGBRed:((color >> 24) & 0xFF) / 255.0
                                                     green:((color >> 16) & 0xFF) / 255.0
                                                      blue:((color >> 8) & 0xFF) / 255.0
                                                     alpha:(color & 0xFF) / 255.0];
        window.appearance = [NSAppearance appearanceNamed:
            kui_bar_is_dark(app) ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    }
    chrome_watch_window(window, app);
    if (!standard && app->chrome_buttons_placed) {
        /* The titlebar lays its buttons out after the window is shown, so place them again next turn. */
        dispatch_async(dispatch_get_main_queue(), ^{
            chrome_align_traffic_lights(window, app);
        });
    }
    /* The bar changes with the page, and the icon does not: read its file once. */
    static char shown_icon[sizeof(app->app_icon_path)];
    if (app->app_icon_path[0] != '\0' && strcmp(app->app_icon_path, shown_icon) != 0) {
        SDL_strlcpy(shown_icon, app->app_icon_path, sizeof(shown_icon));
        NSString *path = chrome_asset(app->app_icon_path);
        NSImage *image = path != nil ? [[NSImage alloc] initWithContentsOfFile:path] : nil;
        if (image != nil) [NSApp setApplicationIconImage:image];
    }
}

/* The system's text selection color for the window's appearance and accent color, as
 * NSTextView draws it, and the unemphasized gray while the window is not key. */
uint32_t kui_platform_selection_color(KuiAppRec *app) {
    NSWindow *window = app != NULL && !app->headless ? chrome_window(app) : nil;
    if (window == nil) return 0x3F6BFF66u;
    __block uint32_t rgba = 0x3F6BFF66u;
    @autoreleasepool {
        NSColor *color = window.isKeyWindow ? [NSColor selectedTextBackgroundColor]
                                            : [NSColor unemphasizedSelectedTextBackgroundColor];
        void (^resolve)(void) = ^{
            NSColor *srgb = [color colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
            if (srgb == nil) return;
            rgba = ((uint32_t)lround(srgb.redComponent * 255.0) << 24) |
                   ((uint32_t)lround(srgb.greenComponent * 255.0) << 16) |
                   ((uint32_t)lround(srgb.blueComponent * 255.0) << 8) |
                   (uint32_t)lround(srgb.alphaComponent * 255.0);
        };
        if (@available(macOS 11.0, *)) [window.effectiveAppearance performAsCurrentDrawingAppearance:resolve];
        else resolve();
    }
    return rgba;
}

/* Trackpad scrolling. SDL turns each NSEvent scroll into notches and drops what NSScrollView
 * scrolls by: pixel deltas, whether the device is precise, and the gesture and momentum
 * phases. A local monitor sees every scroll event just before SDL does and queues those
 * details. The wheel event SDL then queues takes them in the same order. Events with no
 * movement (fingers lifted, momentum over) are skipped by SDL, so the monitor posts a wake
 * for them. */
/* screen: the point is in screen coordinates, for an event that names no window (one posted
 * to the process by automation, say); it is converted against the app's window when taken. */
typedef struct WheelRecord { KuiWheel wheel; bool moved; bool screen; double time; } WheelRecord;
static WheelRecord wheel_ring[128];
static int wheel_head, wheel_count;

static int wheel_phase(NSEventPhase phase) {
    if (phase & NSEventPhaseBegan) return 1;
    if (phase & (NSEventPhaseChanged | NSEventPhaseStationary)) return 2;
    if (phase & (NSEventPhaseEnded | NSEventPhaseCancelled)) return 3;
    if (phase & NSEventPhaseMayBegin) return 4;
    return 0;
}

static void wheel_push(WheelRecord record) {
    if (wheel_count == (int)(sizeof(wheel_ring) / sizeof(wheel_ring[0]))) {
        wheel_head = (wheel_head + 1) % wheel_count;
        wheel_count--;
    }
    wheel_ring[(wheel_head + wheel_count) % (int)(sizeof(wheel_ring) / sizeof(wheel_ring[0]))] = record;
    wheel_count++;
}

static WheelRecord wheel_pop(void) {
    WheelRecord record = wheel_ring[wheel_head];
    wheel_head = (wheel_head + 1) % (int)(sizeof(wheel_ring) / sizeof(wheel_ring[0]));
    wheel_count--;
    return record;
}

/* SDL's id of a native window, or 0. */
static SDL_WindowID window_id(NSWindow *native) {
    int count = 0;
    SDL_WindowID found = 0;
    SDL_Window **windows = native != nil ? SDL_GetWindows(&count) : NULL;
    for (int i = 0; windows != NULL && i < count; i++) {
        SDL_PropertiesID props = SDL_GetWindowProperties(windows[i]);
        if (SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL) == (__bridge void *)native)
            found = SDL_GetWindowID(windows[i]);
    }
    SDL_free(windows);
    return found;
}

/* Queues one scroll event's details for the SDL wheel event that follows it. */
void kui_platform_wheel_record(void *event_ptr) {
    NSEvent *event = (__bridge NSEvent *)event_ptr;
    WheelRecord record = {0};
    record.wheel.precise = event.hasPreciseScrollingDeltas;
    /* A wheel without pixel deltas reports lines; browsers on macOS scroll 40 px a line. */
    double scale = record.wheel.precise ? 1.0 : 40.0;
    record.wheel.px = event.scrollingDeltaX * scale;
    record.wheel.py = event.scrollingDeltaY * scale;
    record.wheel.phase = wheel_phase(event.phase);
    record.wheel.momentum = wheel_phase(event.momentumPhase);
    record.moved = event.scrollingDeltaX != 0.0 || event.scrollingDeltaY != 0.0;
    /* When the monitor saw it, not event.timestamp: an event posted to the process by
     * automation can carry a timestamp from another clock, and would be dropped as stale. */
    record.time = [NSProcessInfo processInfo].systemUptime;
    NSView *content = event.window.contentView;
    if (content != nil) {
        NSPoint point = [content convertPoint:event.locationInWindow fromView:nil];
        record.wheel.has_point = true;
        record.wheel.x = point.x;
        record.wheel.y = content.isFlipped ? point.y : content.bounds.size.height - point.y;
    } else if (event.window == nil) {
        record.screen = true;
        record.wheel.has_point = true;
        record.wheel.x = event.locationInWindow.x;
        record.wheel.y = event.locationInWindow.y;
    }
    wheel_push(record);
    if (!record.moved) {
        SDL_Event wake;
        SDL_zero(wake);
        wake.type = SDL_EVENT_USER;
        wake.user.code = KUI_USER_WHEEL_PHASE;
        wake.user.windowID = window_id(event.window);
        SDL_PushEvent(&wake);
    }
}

/* SDL learns of a modifier when its key goes down. Another app that types for its user, such as one for
 * dictation, sends Command-V as one event that carries its modifier, and it arrived as a plain V. */
static void native_mods(NSEvent *native) {
    static const struct { NSEventModifierFlags flag; SDL_Keymod left, both; } keys[] = {
        {NSEventModifierFlagShift, SDL_KMOD_LSHIFT, SDL_KMOD_SHIFT},
        {NSEventModifierFlagControl, SDL_KMOD_LCTRL, SDL_KMOD_CTRL},
        {NSEventModifierFlagOption, SDL_KMOD_LALT, SDL_KMOD_ALT},
        {NSEventModifierFlagCommand, SDL_KMOD_LGUI, SDL_KMOD_GUI},
    };
    SDL_Keymod have = SDL_GetModState(), want = have;
    for (size_t i = 0; i < SDL_arraysize(keys); i++) {
        if (!(native.modifierFlags & keys[i].flag)) want &= ~keys[i].both;
        else if (!(want & keys[i].both)) want |= keys[i].left;
    }
    if (want != have) SDL_SetModState(want);
}

/* SDL gives a press the place where it last saw the pointer move. A press can come without a move before
 * it: into a window that lay behind others, or from assistive technology that clicks for its user. The
 * press then landed somewhere else, or on nothing. The native event knows where it happened. */
static bool SDLCALL press_place(void *unused, SDL_Event *event) {
    (void)unused;
    if (event->type != SDL_EVENT_MOUSE_BUTTON_DOWN && event->type != SDL_EVENT_MOUSE_BUTTON_UP &&
        event->type != SDL_EVENT_KEY_DOWN) return true;
    NSEvent *native = NSThread.isMainThread ? NSApp.currentEvent : nil;
    if (event->type == SDL_EVENT_KEY_DOWN) {
        if (native.type != NSEventTypeKeyDown) return true;
        native_mods(native);
        event->key.mod = SDL_GetModState();
        return true;
    }
    NSEventMask presses = NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp | NSEventMaskRightMouseDown |
                          NSEventMaskRightMouseUp | NSEventMaskOtherMouseDown | NSEventMaskOtherMouseUp;
    if (native == nil || !(NSEventMaskFromType(native.type) & presses) || native.window == nil ||
        (event->button.windowID != 0 && window_id(native.window) != event->button.windowID)) return true;
    native_mods(native);
    NSView *view = native.window.contentView;
    NSPoint at = [view convertPoint:native.locationInWindow fromView:nil];
    event->button.x = (float)at.x;
    event->button.y = (float)(view.isFlipped ? at.y : view.bounds.size.height - at.y);
    return true;
}

void kui_platform_place_presses(void) {
    static bool placing;
    if (!placing) placing = SDL_AddEventWatch(press_place, NULL);
}

static void wheel_install(void) {
    static id monitor;
    if (monitor != nil) return;
    monitor = [[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel handler:^NSEvent *(NSEvent *event) {
        kui_platform_wheel_record((__bridge void *)event);
        return event;
    }] retain];
}

bool kui_platform_wheel_take(KuiAppRec *app, double sdl_x, double sdl_y, KuiWheel *out) {
    if (app == NULL || app->headless) return false;
    wheel_install();
    bool moved = sdl_x != 0.0 || sdl_y != 0.0;
    /* Records SDL never answered (a scroll over a native menu, say) are dropped once stale. */
    double now = [NSProcessInfo processInfo].systemUptime;
    while (wheel_count > 0 && now - wheel_ring[wheel_head].time > 0.5) wheel_pop();
    KuiWheel merged = {0};
    bool found = false;
    /* A moving SDL event takes the next record that moved; the still ones before it lend it
     * their phase ends. A wake takes only the still records at the front. */
    while (wheel_count > 0) {
        WheelRecord head = wheel_ring[wheel_head];
        if (head.moved && !moved) break;
        wheel_pop();
        if (head.wheel.phase == 3 || head.wheel.momentum == 3) {
            if (head.wheel.phase) merged.phase = head.wheel.phase;
            if (head.wheel.momentum) merged.momentum = head.wheel.momentum;
        }
        if (head.moved) {
            if (head.screen && head.wheel.has_point) {
                NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
                    SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
                NSView *content = window.contentView;
                if (content != nil) {
                    NSPoint inWindow = [window convertPointFromScreen:NSMakePoint(head.wheel.x, head.wheel.y)];
                    NSPoint point = [content convertPoint:inWindow fromView:nil];
                    head.wheel.x = point.x;
                    head.wheel.y = content.isFlipped ? point.y : content.bounds.size.height - point.y;
                } else {
                    head.wheel.has_point = false;
                }
            }
            merged.px = head.wheel.px;
            merged.py = head.wheel.py;
            merged.precise = head.wheel.precise;
            merged.pixels = true;
            merged.has_point = head.wheel.has_point;
            merged.x = head.wheel.x;
            merged.y = head.wheel.y;
            if (head.wheel.phase) merged.phase = head.wheel.phase;
            if (head.wheel.momentum) merged.momentum = head.wheel.momentum;
            found = true;
            break;
        }
        merged.precise = head.wheel.precise;
        if (head.wheel.phase) merged.phase = head.wheel.phase;
        if (head.wheel.momentum) merged.momentum = head.wheel.momentum;
        found = true;
        if (!moved) break;
    }
    if (!found && moved) return false;
    *out = merged;
    return true;
}

bool kui_platform_reduced_motion(void) {
    return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
}
