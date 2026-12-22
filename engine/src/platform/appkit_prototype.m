/* AppKit window and software surface, an alternative to the SDL video path in sdl3.c.
 *
 * Built only with KUI_APPKIT_PROTOTYPE. SDL video never starts. The engine's software
 * renderer draws into an SDL surface whose pixels live in IOSurface memory, in BGRA, the
 * format Core Animation composites, so the window's layer shows the engine's own pixels.
 * KUI_PROTO_CGIMAGE=1 selects the older path, a CGImage over the surface that Core Animation
 * copies. Events come from NSApplication and become SDL events, so kui_platform_map_event
 * handles them as before.
 *
 * Not in the prototype: the GPU renderer, headless runs, the engine's F11 and fullscreen
 * shortcuts, IME preedit, dropped files, touch, custom cursor images, and modifier state
 * on mouse events (SDL's keyboard state stays empty). */

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <IOSurface/IOSurfaceRef.h>
#include "../internal.h"

/* Mach-O autolinking for direct static-archive consumers, including Kestrel, as in
 * accessibility_macos.m. AppKit does not re-export the layer classes. */
__asm__(".linker_option \"-framework\", \"QuartzCore\"");
__asm__(".linker_option \"-framework\", \"CoreGraphics\"");
__asm__(".linker_option \"-framework\", \"IOSurface\"");
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

@interface KuiAppKitView : NSView
@end

@interface KuiAppKitDelegate : NSObject <NSWindowDelegate>
@end

static NSWindow *g_window;
static KuiAppKitView *g_view;
static KuiAppKitDelegate *g_delegate;
static CGColorSpaceRef g_colorspace;
static NSCursor *g_last_cursor;
static char *g_clipboard;
/* The software target lives in IOSurface memory unless KUI_PROTO_CGIMAGE is set. */
static IOSurfaceRef g_iosurface;
static bool g_iosurface_target;

/* Events wait in this queue and reach kui_platform_map_event one at a time, as SDL events
 * did. Only the main thread touches it. */
#define KUI_PROTO_QUEUE 64
#define KUI_PROTO_TEXT 64

typedef struct {
    SDL_Event event;
    char text[KUI_PROTO_TEXT];
} KuiProtoItem;

static KuiProtoItem g_queue[KUI_PROTO_QUEUE];
static unsigned long long g_queue_head;
static unsigned long long g_queue_tail;

static void queue_push(const SDL_Event *event, const char *text) {
    if (g_queue_tail - g_queue_head >= KUI_PROTO_QUEUE) return;
    KuiProtoItem *item = &g_queue[g_queue_tail % KUI_PROTO_QUEUE];
    g_queue_tail++;
    item->event = *event;
    item->text[0] = '\0';
    if (text != NULL) {
        size_t length = strnlen(text, KUI_PROTO_TEXT - 1);
        memcpy(item->text, text, length);
        item->text[length] = '\0';
    }
}

static void queue_simple(Uint32 type) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = type;
    queue_push(&event, NULL);
}

static SDL_Keycode keycode_for(NSEvent *event) {
    switch (event.keyCode) {
    case 36: /* Return */
    case 76: /* keypad Enter */
        return SDLK_RETURN;
    case 48: return SDLK_TAB;
    case 49: return SDLK_SPACE;
    case 51: return SDLK_BACKSPACE;
    case 53: return SDLK_ESCAPE;
    case 103: return SDLK_F11;
    case 115: return SDLK_HOME;
    case 116: return SDLK_PAGEUP;
    case 117: return SDLK_DELETE;
    case 119: return SDLK_END;
    case 121: return SDLK_PAGEDOWN;
    case 123: return SDLK_LEFT;
    case 124: return SDLK_RIGHT;
    case 125: return SDLK_DOWN;
    case 126: return SDLK_UP;
    default: break;
    }
    NSString *characters = event.charactersIgnoringModifiers;
    if (characters.length == 0) return 0;
    unichar first = [characters characterAtIndex:0];
    if (first >= 'A' && first <= 'Z') first = first - 'A' + 'a';
    return first < 0x80 ? (SDL_Keycode)first : 0;
}

static int modifiers_for(NSEvent *event) {
    NSEventModifierFlags flags = event.modifierFlags;
    int mods = 0;
    if ((flags & NSEventModifierFlagShift) != 0) mods |= SDL_KMOD_LSHIFT;
    if ((flags & NSEventModifierFlagControl) != 0) mods |= SDL_KMOD_LCTRL;
    if ((flags & NSEventModifierFlagOption) != 0) mods |= SDL_KMOD_LALT;
    if ((flags & NSEventModifierFlagCommand) != 0) mods |= SDL_KMOD_LGUI;
    return mods;
}

static void queue_pointer(NSView *view, NSEvent *event, Uint32 type, Uint8 button) {
    NSPoint point = [view convertPoint:event.locationInWindow fromView:nil];
    SDL_Event sdl;
    memset(&sdl, 0, sizeof(sdl));
    sdl.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) {
        sdl.motion.x = (float)point.x;
        sdl.motion.y = (float)point.y;
    } else {
        sdl.button.button = button;
        sdl.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        sdl.button.x = (float)point.x;
        sdl.button.y = (float)point.y;
    }
    queue_push(&sdl, NULL);
}

@implementation KuiAppKitView

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
    (void)event;
    return YES;
}

- (void)updateTrackingAreas {
    for (NSTrackingArea *area in self.trackingAreas) [self removeTrackingArea:area];
    NSTrackingAreaOptions options = NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
                                    NSTrackingActiveAlways | NSTrackingInVisibleRect;
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:options
                                                         owner:self userInfo:nil]];
    [super updateTrackingAreas];
}

- (void)mouseDown:(NSEvent *)event {
    queue_pointer(self, event, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT);
}

- (void)mouseUp:(NSEvent *)event {
    queue_pointer(self, event, SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
}

- (void)mouseDragged:(NSEvent *)event {
    queue_pointer(self, event, SDL_EVENT_MOUSE_MOTION, 0);
}

- (void)mouseMoved:(NSEvent *)event {
    queue_pointer(self, event, SDL_EVENT_MOUSE_MOTION, 0);
}

- (void)mouseEntered:(NSEvent *)event {
    (void)event;
    queue_simple(SDL_EVENT_WINDOW_MOUSE_ENTER);
}

- (void)mouseExited:(NSEvent *)event {
    (void)event;
    queue_simple(SDL_EVENT_WINDOW_MOUSE_LEAVE);
}

- (void)scrollWheel:(NSEvent *)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    SDL_Event sdl;
    memset(&sdl, 0, sizeof(sdl));
    sdl.type = SDL_EVENT_MOUSE_WHEEL;
    sdl.wheel.mouse_x = (float)point.x;
    sdl.wheel.mouse_y = (float)point.y;
    sdl.wheel.x = (float)event.scrollingDeltaX;
    sdl.wheel.y = (float)event.scrollingDeltaY;
    sdl.wheel.direction = event.isDirectionInvertedFromDevice ? SDL_MOUSEWHEEL_FLIPPED
                                                              : SDL_MOUSEWHEEL_NORMAL;
    queue_push(&sdl, NULL);
}

- (void)keyDown:(NSEvent *)event {
    SDL_Event sdl;
    memset(&sdl, 0, sizeof(sdl));
    sdl.type = SDL_EVENT_KEY_DOWN;
    sdl.key.key = keycode_for(event);
    sdl.key.mod = (SDL_Keymod)modifiers_for(event);
    sdl.key.down = true;
    sdl.key.repeat = event.isARepeat ? true : false;
    queue_push(&sdl, NULL);

    NSString *characters = event.characters;
    if (characters.length == 0 ||
        (event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0) {
        return;
    }
    unichar first = [characters characterAtIndex:0];
    if (first < 0x20 || first == 0x7F || (first >= 0xF700 && first <= 0xF8FF)) return;
    memset(&sdl, 0, sizeof(sdl));
    sdl.type = SDL_EVENT_TEXT_INPUT;
    queue_push(&sdl, [characters UTF8String]);
}

- (void)keyUp:(NSEvent *)event {
    SDL_Event sdl;
    memset(&sdl, 0, sizeof(sdl));
    sdl.type = SDL_EVENT_KEY_UP;
    sdl.key.key = keycode_for(event);
    sdl.key.mod = (SDL_Keymod)modifiers_for(event);
    queue_push(&sdl, NULL);
}

@end

@implementation KuiAppKitDelegate

- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    queue_simple(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    return NO;
}

- (void)windowDidResize:(NSNotification *)notification {
    (void)notification;
    NSSize size = g_view.bounds.size;
    SDL_Event sdl;
    memset(&sdl, 0, sizeof(sdl));
    sdl.type = SDL_EVENT_WINDOW_RESIZED;
    sdl.window.data1 = (Sint32)size.width;
    sdl.window.data2 = (Sint32)size.height;
    queue_push(&sdl, NULL);
}

- (void)windowDidBecomeKey:(NSNotification *)notification {
    (void)notification;
    queue_simple(SDL_EVENT_WINDOW_FOCUS_GAINED);
}

- (void)windowDidResignKey:(NSNotification *)notification {
    (void)notification;
    queue_simple(SDL_EVENT_WINDOW_FOCUS_LOST);
}

@end

/* KUI_WINDOW_BACKGROUND=1 opens the window behind other apps' windows and keeps it from
 * activating; 0 keeps it in front. Unset, runs driven by the test hooks open in the
 * background, as in sdl3.c. */
static bool window_background_requested(void) {
    const char *value = getenv("KUI_WINDOW_BACKGROUND");
    if (value != NULL) return strcmp(value, "1") == 0;
    return getenv("KUI_READY_FILE") != NULL || getenv("KUI_FRAMES") != NULL ||
           getenv("KUI_SCRIPT") != NULL || getenv("KUI_TREE") != NULL ||
           getenv("KUI_SNAPSHOT") != NULL;
}

static void prototype_event_base(KuiAppRec *app, int kind) {
    app->event_kind = kind;
    app->event_press_focus = app->focused;
    app->event_node = -1;
    app->event_msg = 0;
    app->event_activated = false;
    app->event_key = 0;
    app->event_scancode = 0;
    app->event_repeat = false;
    app->event_mods = 0;
    app->event_preedit_caret = 0;
    kui_event_text_set(app, "");
}

static double now_ms(void) {
    return (double)SDL_GetTicksNS() / 1000000.0;
}

/* Software target over IOSurface memory. The engine draws into the surface, and the layer
 * shows the same memory. */
static bool iosurface_target(KuiAppRec *app) {
    int width = (int)(app->width * app->render_scale);
    int height = (int)(app->height * app->render_scale);
    if (app->soft_target != NULL && app->soft_target->w == width && app->soft_target->h == height)
        return true;
    NSDictionary *properties = @{
        (__bridge NSString *)kIOSurfaceWidth : @(width),
        (__bridge NSString *)kIOSurfaceHeight : @(height),
        (__bridge NSString *)kIOSurfaceBytesPerElement : @4,
        (__bridge NSString *)kIOSurfacePixelFormat : @(0x42475241u),
    };
    IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
    if (surface == NULL) return false;
    IOSurfaceLock(surface, 0, NULL);
    void *pixels = IOSurfaceGetBaseAddress(surface);
    size_t pitch = IOSurfaceGetBytesPerRow(surface);
    IOSurfaceUnlock(surface, 0, NULL);
    SDL_Surface *target = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_ARGB8888, pixels, (int)pitch);
    SDL_Renderer *renderer = target != NULL ? SDL_CreateSoftwareRenderer(target) : NULL;
    if (renderer == NULL) {
        if (target != NULL) SDL_DestroySurface(target);
        CFRelease(surface);
        return false;
    }
    if (app->soft_frame != NULL) SDL_DestroyTexture(app->soft_frame);
    if (app->renderer != NULL) SDL_DestroyRenderer(app->renderer);
    if (app->soft_target != NULL) SDL_DestroySurface(app->soft_target);
    if (g_iosurface != NULL) CFRelease(g_iosurface);
    g_iosurface = surface;
    app->renderer = renderer;
    app->soft_target = target;
    app->soft_frame = NULL;
    return true;
}

static bool prototype_software_target(KuiAppRec *app) {
    return g_iosurface_target ? iosurface_target(app) : kui_software_target(app);
}

/* Maps queued events until one returns true. A resize rebuilds the software target at the
 * new size before the frame that follows draws into it. */
static bool queue_drain(KuiAppRec *app) {
    while (g_queue_head != g_queue_tail) {
        KuiProtoItem *item = &g_queue[g_queue_head % KUI_PROTO_QUEUE];
        g_queue_head++;
        SDL_Event event = item->event;
        if (event.type == SDL_EVENT_TEXT_INPUT) event.text.text = item->text;
        bool mapped = kui_platform_map_event(app, &event);
        if (event.type == SDL_EVENT_WINDOW_RESIZED) prototype_software_target(app);
        if (mapped) return true;
    }
    return false;
}

static NSCursor *cursor_for(int requested) {
    /* Indices match the system cursor table in sdl3.c. */
    switch (requested) {
    case 1:
        return [NSCursor pointingHandCursor];
    case 21:
        return [NSCursor openHandCursor];
    case 8:
        return [NSCursor closedHandCursor];
    case 2:
        return [NSCursor IBeamCursor];
    case 3:
        return [NSCursor crosshairCursor];
    case 4:
        return [NSCursor openHandCursor];
    case 5:
    case 14:
    case 17:
        return [NSCursor resizeUpDownCursor];
    case 6:
    case 15:
    case 19:
        return [NSCursor resizeLeftRightCursor];
    case 7:
        return [NSCursor operationNotAllowedCursor];
    default:
        return [NSCursor arrowCursor];
    }
}

/* The cursor the hovered node asks for, without custom cursor images. */
static int requested_cursor(KuiAppRec *app) {
    int captured = kui_drag_cursor(app);
    if (captured) return captured;
    /* A link run under the pointer shows the pointer, as a link does in a browser. */
    if (app->hovered_link) return KUI_CURSOR_POINTER;
    KuiNodeRec *node = app->hovered >= 0 && app->hovered < app->node_count ? &app->nodes[app->hovered] : NULL;
    int requested = 0;
    for (KuiNodeRec *it = node; it != NULL; it = it->parent >= 0 ? &app->nodes[it->parent] : NULL) {
        if (it->style.cursor_image[0] != '\0') break;
        int node_index = (int)(it - app->nodes);
        if (it->style.active_cursor != 0 && kui_active_target(app, node_index)) {
            requested = it->style.active_cursor;
            break;
        }
        if (it->style.cursor != 0) {
            requested = it->style.cursor;
            break;
        }
    }
    if (requested == 0) {
        while (node != NULL && node->kind != KUI_INPUT && node->kind != KUI_BUTTON && node->msg == 0)
            node = node->parent >= 0 ? &app->nodes[node->parent] : NULL;
        if (node != NULL && node->kind == KUI_INPUT) requested = KUI_CURSOR_TEXT;
        else if (node != NULL && (node->kind == KUI_BUTTON || node->msg != 0)) requested = KUI_CURSOR_POINTER;
    }
    return requested;
}

bool kui_platform_open(KuiAppRec *app, const char *title, int width, int height, int flags) {
    if (app->headless) {
        SDL_Log("kui: the AppKit prototype does not run headless");
        return false;
    }
    g_iosurface_target = getenv("KUI_PROTO_CGIMAGE") == NULL;
    if (!SDL_Init(SDL_INIT_EVENTS)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    NSApplication *application = [NSApplication sharedApplication];
    [application setActivationPolicy:NSApplicationActivationPolicyAccessory];
    /* Background runs skip the launch step, so the process is not brought to the front at launch.
     * SDL_MAC_BACKGROUND_APP does the same for the SDL path in sdl3.c. */
    if (!window_background_requested()) [application finishLaunching];

    /* The scale rules match sdl3.c: KUI_DPR of 1 or lower keeps one device pixel per point,
     * and KUI_SCALE overrides the render scale. */
    double display_scale = [NSScreen mainScreen] != nil ? [NSScreen mainScreen].backingScaleFactor : 1.0;
    app->scale = display_scale;
    const char *forced_dpr = getenv("KUI_DPR");
    bool high_density = forced_dpr == NULL || atof(forced_dpr) > 1.0;
    if (getenv("KUI_SCALE") == NULL) app->render_scale = high_density ? display_scale : 1.0;

    NSUInteger style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
    if ((flags & KUI_APP_RESIZABLE) != 0) style |= NSWindowStyleMaskResizable;
    NSRect frame = NSMakeRect(0.0, 0.0, width, height);
    g_window = [[NSWindow alloc] initWithContentRect:frame styleMask:style
                                             backing:NSBackingStoreBuffered defer:NO];
    [g_window setReleasedWhenClosed:NO];
    [g_window setTitle:[NSString stringWithUTF8String:title != NULL ? title : "kestrel-ui"]];
    [g_window setAcceptsMouseMovedEvents:YES];
    g_delegate = [[KuiAppKitDelegate alloc] init];
    [g_window setDelegate:g_delegate];

    g_view = [[KuiAppKitView alloc] initWithFrame:frame];
    g_view.wantsLayer = YES;
    CALayer *layer = [CALayer layer];
    layer.contentsGravity = kCAGravityResize;
    layer.contentsScale = app->render_scale;
    g_view.layer = layer;
    [g_window setContentView:g_view];
    [g_window makeFirstResponder:g_view];
    [g_window center];
    g_colorspace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);

    if (!prototype_software_target(app)) {
        SDL_Log("kui: software surface failed: %s", SDL_GetError());
        kui_platform_close(app);
        return false;
    }
    app->software = true;
    prototype_event_base(app, KUI_EVENT_NONE);
    app->press_node = -1;

    if (window_background_requested()) {
        /* One level below the desktop: behind every other app's window, even after the
         * first event pump. Not activated, so focus stays where it was. */
        [g_window setLevel:(NSInteger)CGWindowLevelForKey(kCGDesktopWindowLevelKey) - 1];
        [g_window orderFront:nil];
        [g_window orderBack:nil];
    } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [application activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
        [g_window makeKeyAndOrderFront:nil];
    }
    return true;
}

void kui_platform_close(KuiAppRec *app) {
    if (app == NULL) return;
    /* Layer contents point into the surface, so detach them before the surface is freed. */
    if (g_view != nil) g_view.layer.contents = nil;
    if (app->soft_frame != NULL) {
        SDL_DestroyTexture(app->soft_frame);
        app->soft_frame = NULL;
    }
    if (app->renderer != NULL) {
        SDL_DestroyRenderer(app->renderer);
        app->renderer = NULL;
    }
    if (app->soft_target != NULL) {
        SDL_DestroySurface(app->soft_target);
        app->soft_target = NULL;
    }
    if (g_iosurface != NULL) {
        CFRelease(g_iosurface);
        g_iosurface = NULL;
    }
    kui_gpu_shutdown(app);
    if (g_window != nil) {
        [g_window setDelegate:nil];
        [g_window orderOut:nil];
        g_window = nil;
    }
    g_view = nil;
    g_delegate = nil;
    g_last_cursor = nil;
    if (g_colorspace != NULL) {
        CGColorSpaceRelease(g_colorspace);
        g_colorspace = NULL;
    }
    SDL_Quit();
}

bool kui_platform_poll(KuiAppRec *app, double timeout_ms) {
    if (kui_platform_script(app)) return true;
    if (app->frame < app->script_wait_frame && app->script_wait_wake_frame != app->frame) {
        app->script_wait_wake_frame = app->frame;
        prototype_event_base(app, KUI_EVENT_NONE);
        return true;
    }
    if (queue_drain(app)) return true;
    if (isnan(timeout_ms)) return false;
    double deadline = timeout_ms < 0.0 ? INFINITY : now_ms() + fmin(timeout_ms, 2147483647.0);
    for (;;) {
        NSDate *until = isinf(deadline) ? [NSDate distantFuture]
                                       : [NSDate dateWithTimeIntervalSinceNow:fmax(0.0, deadline - now_ms()) / 1000.0];
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until
                                               inMode:NSDefaultRunLoopMode dequeue:YES];
        if (event == nil) return false;
        if (event.type == NSEventTypeApplicationDefined) queue_simple(SDL_EVENT_USER);
        [NSApp sendEvent:event];
        if (queue_drain(app)) return true;
        if (!isinf(deadline) && now_ms() >= deadline) return false;
    }
}

/* KUI_APPKIT_DUMP=<path.png> writes the first frame as AppKit draws the view, so the
 * window can be checked without screen recording permission. */
static void dump_first_frame(void) {
    static bool dumped;
    const char *path = getenv("KUI_APPKIT_DUMP");
    if (dumped || path == NULL || path[0] == '\0' || g_view == nil) return;
    dumped = true;
    [CATransaction flush];
    NSBitmapImageRep *rep = [g_view bitmapImageRepForCachingDisplayInRect:g_view.bounds];
    [g_view cacheDisplayInRect:g_view.bounds toBitmapImageRep:rep];
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    [png writeToFile:[NSString stringWithUTF8String:path] atomically:NO];
}

void kui_platform_present(KuiAppRec *app) {
    if (g_iosurface_target) {
        /* Set again each frame so the layer commits this frame's pixels. */
        if (g_iosurface == NULL || g_view == nil) return;
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        g_view.layer.contents = (__bridge id)g_iosurface;
        [g_view.layer setNeedsDisplay];
        [CATransaction commit];
        dump_first_frame();
        return;
    }
    SDL_Surface *target = app->soft_target;
    if (target == NULL || g_view == nil || g_colorspace == NULL) return;
    /* The layer shows the surface's own pixels. Each frame is a new image over the same
     * memory, so the layer redraws without a copy. */
    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, target->pixels,
                                                              (size_t)target->pitch * (size_t)target->h, NULL);
    CGImageRef image = CGImageCreate((size_t)target->w, (size_t)target->h, 8, 32, (size_t)target->pitch,
                                     g_colorspace, kCGImageAlphaPremultipliedLast | kCGBitmapByteOrderDefault,
                                     provider, NULL, false, kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    if (image == NULL) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    g_view.layer.contents = (__bridge id)image;
    [CATransaction commit];
    CGImageRelease(image);
    dump_first_frame();
}

void kui_platform_wake(KuiAppRec *app) {
    (void)app;
    if (g_window == nil) return;
    /* Posting is safe from any thread, and the application-defined event wakes the poll. */
    NSEvent *event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                        location:NSZeroPoint
                                   modifierFlags:0
                                       timestamp:0
                                    windowNumber:0
                                         context:nil
                                         subtype:0
                                           data1:0
                                           data2:0];
    [NSApp postEvent:event atStart:NO];
}

bool kui_platform_set_fullscreen(KuiAppRec *app, bool fullscreen) {
    if (app == NULL || app->headless || g_window == nil) return false;
    bool current = ([g_window styleMask] & NSWindowStyleMaskFullScreen) != 0;
    if (current != fullscreen) [g_window toggleFullScreen:nil];
    return true;
}

void kui_platform_sync_text_input(KuiAppRec *app) {
    /* Text arrives as TEXT_INPUT events from keyDown:. Preedit and caret placement need
     * the text input session that sdl3.c starts, and the prototype has none. */
    (void)app;
}

void kui_platform_sync_cursor(KuiAppRec *app) {
    /* A cursor set by a window whose app is not active would show over other apps. */
    if (g_window == nil || app->headless || !app->pointer_present || ![NSApp isActive]) return;
    NSCursor *cursor = cursor_for(requested_cursor(app));
    if (cursor != g_last_cursor) {
        [cursor set];
        g_last_cursor = cursor;
    }
}

static void clipboard_copy(const char *text) {
    char *copy = strdup(text != NULL ? text : "");
    if (copy == NULL) return;
    free(g_clipboard);
    g_clipboard = copy;
}

bool kui_clipboard_set(const char *text) {
    clipboard_copy(text);
    NSString *value = g_clipboard != NULL ? [NSString stringWithUTF8String:g_clipboard] : nil;
    if (value == nil) return false;
    NSPasteboard *board = [NSPasteboard generalPasteboard];
    [board clearContents];
    return [board setString:value forType:NSPasteboardTypeString];
}

const char *kui_clipboard_get(void) {
    NSString *value = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    if (value != nil) clipboard_copy([value UTF8String]);
    return g_clipboard != NULL ? g_clipboard : "";
}
