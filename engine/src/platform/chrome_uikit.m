#import <UIKit/UIKit.h>
#import <QuartzCore/CAMetalDisplayLink.h>
#import <objc/runtime.h>
#include "../internal.h"
#if TARGET_OS_SIMULATOR
#import <Metal/Metal.h>

/* The simulator draws with the Mac's GPU and says that it is of an older family than SDL asks for. SDL would
 * refuse it, and every frame would be drawn in software at a few frames a second. */
static BOOL simulator_family(id device, SEL name, MTLGPUFamily family) {
    (void)device; (void)name;
    return family <= MTLGPUFamilyApple3 || family == MTLGPUFamilyCommon1;
}

void kui_uikit_allow_simulator_gpu(void) {
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    Method method = device != nil ? class_getInstanceMethod([(NSObject *)device class], @selector(supportsFamily:)) : NULL;
    if (method != NULL) method_setImplementation(method, (IMP)simulator_family);
}
#endif

static UIColor *chrome_color(uint32_t color) {
    return [UIColor colorWithRed:((color >> 24) & 0xFF) / 255.0
                           green:((color >> 16) & 0xFF) / 255.0
                            blue:((color >> 8) & 0xFF) / 255.0
                           alpha:(color & 0xFF) / 255.0];
}

/* The app whose chrome applies. There is one app per process. */
static KuiAppRec *chrome_app;

/* iOS keeps the last scene session with the name of its delegate's class. After an update from an app that was
 * written with another framework, that class is gone: SDL's delegate is never made, main never runs and the screen
 * stays black. UIKit reads the session when it starts, so it goes before main. Kestrel UI restores no scenes. */
__attribute__((constructor)) static void forget_scene_sessions(void) {
    @autoreleasepool {
        NSString *bundle = NSBundle.mainBundle.bundleIdentifier;
        NSString *library = NSSearchPathForDirectoriesInDomains(NSLibraryDirectory, NSUserDomainMask, YES).firstObject;
        if (bundle.length == 0 || library == nil) return;
        NSString *state = [NSString stringWithFormat:@"%@/Saved Application State/%@.savedState", library, bundle];
        [NSFileManager.defaultManager removeItemAtPath:state error:nil];
    }
}

/* iOS takes its launch screen away as soon as the app has started, which is before the first frame. Nothing stands
 * below it then, and the screen fades to black. This window goes on with the same colour until the frame is there. */
static UIWindow *launch_cover;
static id launch_watch;

__attribute__((constructor)) static void cover_start(void) {
    launch_watch = [NSNotificationCenter.defaultCenter
        addObserverForName:UISceneWillConnectNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
            UIWindowScene *scene = note.object;
            if (launch_watch == nil || launch_cover != nil || ![scene isKindOfClass:UIWindowScene.class] ||
                ![scene.session.role isEqualToString:UIWindowSceneSessionRoleApplication]) return;
            NSString *name = [[NSBundle.mainBundle objectForInfoDictionaryKey:@"UILaunchScreen"] objectForKey:@"UIColorName"];
            UIColor *color = name != nil ? [UIColor colorNamed:name] : nil;
            launch_cover = [[UIWindow alloc] initWithWindowScene:scene];
            launch_cover.windowLevel = UIWindowLevelNormal + 1.0;
            launch_cover.userInteractionEnabled = NO;
            launch_cover.rootViewController = [UIViewController new];
            launch_cover.rootViewController.view.backgroundColor = color != nil ? color : UIColor.systemBackgroundColor;
            launch_cover.hidden = NO;
        }];
}

void kui_uikit_uncover(void) {
    if (launch_watch != nil) [NSNotificationCenter.defaultCenter removeObserver:launch_watch];
    launch_watch = nil;
    UIWindow *cover = launch_cover;
    launch_cover = nil;
    [UIView animateWithDuration:0.2 animations:^{ cover.alpha = 0.0; } completion:^(BOOL done) {
        (void)done;
        cover.hidden = YES;
    }];
    if (getenv("KUI_START_TRACE") != NULL) fprintf(stderr, "start:   first frame at %.1f ms\n", (double)SDL_GetTicksNS() / 1e6);
}

void kui_platform_order_window_back(KuiAppRec *app) {
    (void)app;
}

/* Before iOS 17: a display link whose only job is the frame-rate request. It runs while frames
 * are presented and pauses itself a quarter second after the last one, so an idle app does not
 * wake 120 times a second. */
@interface KuiFrameRateLink : NSObject
@property(nonatomic, strong) CADisplayLink *link;
@property(nonatomic) CFTimeInterval lastPresent;
@end

@implementation KuiFrameRateLink
- (void)tick:(CADisplayLink *)link {
    if (CACurrentMediaTime() - self.lastPresent > 0.25) link.paused = YES;
}
@end

static KuiFrameRateLink *frame_rate_link;

/* Display-paced drawables (iOS 17 and later). With plain -nextDrawable a frame reached the panel
 * three refreshes after it was presented and held its drawable for a fourth, so a layer's three
 * drawables could not sustain 120 Hz: an iPhone 17 Pro alternated 8 and 17 ms frames, 80 fps,
 * however little the GPU did. A CAMetalDisplayLink hands out drawables timed to the display, at
 * one frame of latency, and the same screen then held a steady 120 Hz (present to panel 15 ms
 * instead of 25). SDL asks the layer for its drawables itself, so the layer's class is swapped
 * for a subclass whose -nextDrawable returns the link's. The link pauses itself a quarter second
 * after the last drawable it handed out. KUI_PACE_LEGACY=1 turns it off, for comparison. */
static NSString *const kui_paced_mode = @"kui.paced";

API_AVAILABLE(ios(17.0))
@interface KuiPacedLink : NSObject <CAMetalDisplayLinkDelegate>
@property(nonatomic, strong) CAMetalDisplayLink *link;
@property(nonatomic, strong) id<CAMetalDrawable> pending;
@property(nonatomic) CFTimeInterval pendingDeadline;
@property(nonatomic) CFTimeInterval lastUse;
@property(nonatomic) int hz;
@end

@implementation KuiPacedLink
- (void)metalDisplayLink:(CAMetalDisplayLink *)link needsUpdate:(CAMetalDisplayLinkUpdate *)update {
    static int log = -1;
    if (log < 0) log = getenv("KUI_FRAME_LOG") != NULL;
    if (log)
        fprintf(stderr, "link now %.4f target %.4f present %.4f unused %d\n", CACurrentMediaTime(),
                update.targetTimestamp, update.targetPresentationTimestamp, self.pending != nil);
    self.pending = update.drawable;
    self.pendingDeadline = update.targetPresentationTimestamp;
    if (CACurrentMediaTime() - self.lastUse > 0.25) link.paused = YES;
}
@end

static id paced_link; /* a KuiPacedLink */

/* Runs `mode` on the main run loop until the link delivers a drawable or the timeout passes. A
 * drawable whose presentation time has gone by, held over from before a pause, is dropped. */
static BOOL paced_wait(NSString *mode, CFTimeInterval timeout) API_AVAILABLE(ios(17.0)) {
    KuiPacedLink *paced = paced_link;
    paced.lastUse = CACurrentMediaTime();
    if (paced.pending != nil && paced.pendingDeadline < paced.lastUse) paced.pending = nil;
    if (paced.link.paused) paced.link.paused = NO;
    CFTimeInterval give_up = paced.lastUse + timeout;
    while (paced.pending == nil && CACurrentMediaTime() < give_up)
        CFRunLoopRunInMode((__bridge CFStringRef)mode, give_up - CACurrentMediaTime(), true);
    return paced.pending != nil;
}

@interface KuiPacedMetalLayer : CAMetalLayer
@end

@implementation KuiPacedMetalLayer
- (id<CAMetalDrawable>)nextDrawable {
    if (@available(iOS 17.0, *)) {
        /* kui_uikit_drawable_ready has waited for it. iOS ends an app that asks the layer itself for a
         * drawable while the link is there, so the answer then is never super's. */
        if (paced_link != nil) {
            KuiPacedLink *paced = paced_link;
            id<CAMetalDrawable> drawable = paced.pending;
            paced.pending = nil;
            return drawable;
        }
    }
    return [super nextDrawable];
}
@end

/* Waits for the next display-paced drawable. False when none came, as while another app covers this
 * one: SDL cannot do without a drawable, so the caller leaves the frame out. Only the link's own mode
 * runs here, so no other callback re-enters the frame. */
bool kui_uikit_drawable_ready(void) {
    if (@available(iOS 17.0, *)) return paced_link == nil || paced_wait(kui_paced_mode, 0.1);
    return true;
}

static CAMetalLayer *find_metal_layer(UIView *view) {
    if ([view.layer isKindOfClass:[CAMetalLayer class]]) return (CAMetalLayer *)view.layer;
    for (UIView *child in view.subviews) {
        CAMetalLayer *found = find_metal_layer(child);
        if (found != nil) return found;
    }
    return nil;
}

static void install_paced_link(int hz) API_AVAILABLE(ios(17.0)) {
    CAMetalLayer *layer = nil;
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:[UIWindowScene class]]) continue;
        for (UIWindow *window in ((UIWindowScene *)scene).windows) {
            layer = find_metal_layer(window);
            if (layer != nil) break;
        }
        if (layer != nil) break;
    }
    if (layer == nil) return;
    object_setClass(layer, [KuiPacedMetalLayer class]);
    KuiPacedLink *paced = [KuiPacedLink new];
    paced.link = [[CAMetalDisplayLink alloc] initWithMetalLayer:layer];
    paced.link.delegate = paced;
    paced.link.preferredFrameRateRange = CAFrameRateRangeMake((float)hz, (float)hz, (float)hz);
    paced.link.preferredFrameLatency = 1.0f;
    paced.hz = hz;
    [paced.link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    [paced.link addToRunLoop:NSRunLoop.mainRunLoop forMode:kui_paced_mode];
    paced_link = paced;
}

void kui_uikit_frame_presented(KuiAppRec *app) {
    if (app == NULL) return;
    int hz = app->target_hz > 0 ? app->target_hz : app->refresh_rate;
    if (hz <= 0) hz = 60;
    if (@available(iOS 17.0, *)) {
        if (paced_link == nil && getenv("KUI_PACE_LEGACY") == NULL) install_paced_link(hz);
        KuiPacedLink *paced = paced_link;
        if (paced != nil) {
            if (paced.hz != hz) {
                paced.link.preferredFrameRateRange = CAFrameRateRangeMake((float)hz, (float)hz, (float)hz);
                paced.hz = hz;
            }
            return;
        }
    }
    if (hz <= 60) return;
    if (frame_rate_link == nil) {
        frame_rate_link = [KuiFrameRateLink new];
        frame_rate_link.link = [CADisplayLink displayLinkWithTarget:frame_rate_link selector:@selector(tick:)];
        if (@available(iOS 15.0, *)) {
            frame_rate_link.link.preferredFrameRateRange = CAFrameRateRangeMake((float)hz, (float)hz, (float)hz);
        } else {
            frame_rate_link.link.preferredFramesPerSecond = hz;
        }
        [frame_rate_link.link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
    frame_rate_link.lastPresent = CACurrentMediaTime();
    frame_rate_link.link.paused = NO;
}

/* The longest that the run loop keeps a frame waiting when it always has more to do. */
#define KUI_PUMP_MOST 0.002

void kui_uikit_pump(double wait_ms) {
    CFTimeInterval until = CACurrentMediaTime() + KUI_PUMP_MOST;
    CFRunLoopRunResult did = CFRunLoopRunInMode(kCFRunLoopDefaultMode, wait_ms / 1000.0, true);
    while (did == kCFRunLoopRunHandledSource && CACurrentMediaTime() < until)
        did = CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true);
    /* A scroll view of the system that has a finger on it runs in a mode of its own. */
    until = CACurrentMediaTime() + KUI_PUMP_MOST;
    do did = CFRunLoopRunInMode((__bridge CFStringRef)UITrackingRunLoopMode, 0.0, true);
    while (did == kCFRunLoopRunHandledSource && CACurrentMediaTime() < until);
}

void kui_uikit_wake_loop(void) {
    dispatch_async(dispatch_get_main_queue(), ^{});
}

/* The moment whose scroll offset the next frame should show: its presentation time less two
 * refreshes, the lag UIKit's own content has. Zero when no display-paced drawable is waiting. */
double kui_uikit_frame_sample_time(void) {
    if (@available(iOS 17.0, *)) {
        KuiPacedLink *paced = paced_link;
        double shown = kui_uikit_frame_shown_time();
        return shown > 0.0 ? shown - 2.0 / (double)paced.hz : 0.0;
    }
    return 0.0;
}

double kui_uikit_frame_shown_time(void) {
    if (@available(iOS 17.0, *)) {
        KuiPacedLink *paced = paced_link;
        if (paced == nil || paced.hz <= 0 || paced.pendingDeadline <= 0.0) return 0.0;
        double period = 1.0 / (double)paced.hz;
        double target = paced.pendingDeadline;
        /* Without a drawable in hand, the next one the link delivers presents a refresh after
         * the last one, or on the first refresh still ahead after a pause. */
        if (paced.pending == nil) {
            double now = CACurrentMediaTime();
            target += period;
            if (target <= now) target += ceil((now - target) / period + 1e-6) * period;
        }
        return target;
    }
    return 0.0;
}

/* Paces an animating loop to the display: waits, with the main run loop running, for the link's
 * next drawable. False when frames are not display-paced (before iOS 17). */
bool kui_uikit_wait_vsync(KuiAppRec *app) {
    (void)app;
    if (@available(iOS 17.0, *)) {
        if (paced_link != nil) return paced_wait(NSDefaultRunLoopMode, 0.1);
    }
    return false;
}

void kui_uikit_detach_chrome(KuiAppRec *app) {
    if (chrome_app == app) chrome_app = NULL;
    if (@available(iOS 17.0, *)) {
        if (paced_link != nil) {
            [((KuiPacedLink *)paced_link).link invalidate];
            paced_link = nil;
        }
    }
    if (frame_rate_link != nil) {
        [frame_rate_link.link invalidate];
        frame_rate_link = nil;
    }
}

void kui_platform_apply_chrome(KuiAppRec *app) {
    if (app == NULL || app->headless) return;
    uint32_t color, text;
    kui_bar_colors(app, &color, &text);
    BOOL dark = kui_bar_is_dark(app);
    chrome_app = app;
    static dispatch_once_t observe_once;
    dispatch_once(&observe_once, ^{
        /* SDL sets the status bar style when its root controller loads, which can come after the app
         * sets its chrome. Applying again once the scene is active lets the app's style win. */
        [NSNotificationCenter.defaultCenter addObserverForName:UISceneDidActivateNotification
                                                        object:nil
                                                         queue:NSOperationQueue.mainQueue
                                                    usingBlock:^(NSNotification *note) {
            (void)note;
            if (chrome_app != NULL) kui_platform_apply_chrome(chrome_app);
        }];
    });
    dispatch_async(dispatch_get_main_queue(), ^{
        if (chrome_app != app) return;
        /* The window SDL made for the app. The shared application's window list can be empty while the
         * scene attaches, and then the chrome would never apply. */
        UIWindow *window = app->window != NULL ? (__bridge UIWindow *)SDL_GetPointerProperty(
            SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL) : nil;
        if (window == nil) {
            for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
                if (![scene isKindOfClass:UIWindowScene.class]) continue;
                window = ((UIWindowScene *)scene).windows.firstObject;
                if (window != nil) break;
            }
        }
        if (window == nil) return;
        window.backgroundColor = chrome_color(color);
        /* Apps opt out of view-controller-based status bar appearance, so the application-wide
         * style is the one UIKit reads. It is deprecated but has no scene-level setter. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        UIApplication.sharedApplication.statusBarStyle =
            dark ? UIStatusBarStyleLightContent : UIStatusBarStyleDarkContent;
#pragma clang diagnostic pop
    });
}

void kui_platform_status_bar(KuiAppRec *app, bool shown) {
    (void)app;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    dispatch_async(dispatch_get_main_queue(), ^{
        [UIApplication.sharedApplication setStatusBarHidden:!shown withAnimation:UIStatusBarAnimationFade];
    });
#pragma clang diagnostic pop
}

uint32_t kui_platform_selection_color(KuiAppRec *app) {
    (void)app;
    return 0x3F6BFF66u;
}

bool kui_platform_wheel_take(KuiAppRec *app, double sdl_x, double sdl_y, KuiWheel *out) {
    (void)app; (void)sdl_x; (void)sdl_y; (void)out;
    return false;
}

bool kui_platform_reduced_motion(void) {
    return UIAccessibilityIsReduceMotionEnabled();
}
