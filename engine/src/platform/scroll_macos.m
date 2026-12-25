/* Native scrolling on macOS. AppKit's own NSScrollView sits over each scroll node the app asks for,
 * transparent, and moves with the system's physics: trackpad tracking, momentum, rubber banding,
 * smooth mouse-wheel steps and overlay scroll bars, exactly as in any other Mac app. The engine
 * still draws the content; each frame it reads the scroll view's position into the node's offset.
 *
 * The scroll view takes only scroll-wheel events, and only where the node is the innermost native
 * region under the pointer, so clicks, hover and drags still reach the app's view beneath. A press
 * on the scroll bar is the scroll view's too; KuiScroller follows it without holding up the app. */
#import <Cocoa/Cocoa.h>
#include "../internal.h"
#include <SDL3/SDL.h>
#include <math.h>

void kui_platform_wheel_record(void *event);

@interface KuiScrollDocument : NSView
@end

@implementation KuiScrollDocument
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
/* Responsive scrolling would move the clip view on another thread; the engine reads the position
 * on the main thread each frame, so the scroll view stays on it. */
+ (BOOL)isCompatibleWithResponsiveScrolling { return NO; }
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
@end

@interface KuiScrollRegion : NSScrollView
@property(nonatomic) KuiAppRec *app;
@property(nonatomic, copy) NSString *key;
@property(nonatomic) BOOL requested;
@property(nonatomic) BOOL pushing;
@property(nonatomic) BOOL wakePending;
/* The offset the app last read, and one it set itself since, to apply after layout. */
@property(nonatomic) double reported;
@property(nonatomic) BOOL hasPush;
@property(nonatomic) double push;
@property(nonatomic) int nodeIndex;
@end

static int scroll_region_at(KuiAppRec *app, NSPoint kui);

/* KUI_SCROLL_TRACE=1 prints where scroll events go and how the regions move, to stderr. */
static bool scroll_trace(void) {
    static int on = -1;
    if (on < 0) on = getenv("KUI_SCROLL_TRACE") != NULL;
    return on == 1;
}

@implementation KuiScrollRegion
- (NSView *)hitTest:(NSPoint)point {
    if (self.hidden || self.app == NULL || !NSPointInRect(point, self.frame)) return nil;
    NSEvent *event = NSApp.currentEvent;
    if (event.type == NSEventTypeScrollWheel) {
        NSView *host = self.superview;
        NSPoint kui = NSMakePoint(point.x, host.isFlipped ? point.y : host.bounds.size.height - point.y);
        int region = scroll_region_at(self.app, kui);
        if (scroll_trace())
            fprintf(stderr, "%.4f scroll hit %s at %.0f,%.0f -> region %d (self %d) phase %lu momentum %lu dy %.1f\n",
                    [NSProcessInfo processInfo].systemUptime, self.key.UTF8String, kui.x, kui.y, region, self.nodeIndex, (unsigned long)event.phase,
                    (unsigned long)event.momentumPhase, event.scrollingDeltaY);
        return region == self.nodeIndex ? self : nil;
    }
    /* A click on the overlay scroll bar drags it, as in any Mac app; every other click is the app's. */
    NSView *hit = [super hitTest:point];
    if (hit != nil && self.verticalScroller != nil && !self.verticalScroller.hidden &&
        self.verticalScroller.alphaValue > 0.0 && [hit isDescendantOf:self.verticalScroller]) return hit;
    return nil;
}

- (void)clipMoved:(NSNotification *)note {
    (void)note;
    if (scroll_trace()) fprintf(stderr, "%.4f scroll moved %s y %.1f%s\n", [NSProcessInfo processInfo].systemUptime, self.key.UTF8String,
                                self.contentView.bounds.origin.y, self.pushing ? " (pushed)" : "");
    if (self.pushing || self.app == NULL) return;
    kui_native_scroll_moved(self.app->handle);
    if (self.wakePending) return;
    self.wakePending = YES;
    kui_wake(self.app->handle);
}
@end

/* NSScroller follows a press in a loop of its own until the button is released. The engine draws the
 * content, and the app could not draw a frame inside that loop, so the content jumped to its place
 * at the release. This scroller takes the same press as ordinary events: the app's loop runs on,
 * and each frame shows where the knob is. */
@interface KuiScroller : NSScroller
@property(nonatomic) BOOL held;      /* the knob follows the pointer */
@property(nonatomic) double grab;    /* from the knob's top to the pointer */
@property(nonatomic) int paging;     /* a press on the track: -1 up, 1 down, 0 none */
@property(nonatomic) double pointer; /* where the track is pressed */
@end

@implementation KuiScroller
+ (BOOL)isCompatibleWithOverlayScrollers { return YES; }

- (NSScrollView *)region {
    NSView *view = self.superview;
    return [view isKindOfClass:NSScrollView.class] ? (NSScrollView *)view : nil;
}

- (double)along:(NSEvent *)event {
    NSPoint at = [self convertPoint:event.locationInWindow fromView:nil];
    return self.isFlipped ? at.y : self.bounds.size.height - at.y;
}

/* Puts the knob's top at `top` and the content where that stands for. */
- (void)moveKnobTo:(double)top {
    NSScrollView *region = self.region;
    NSRect track = [self rectForPart:NSScrollerKnobSlot], knob = [self rectForPart:NSScrollerKnob];
    double travel = track.size.height - knob.size.height;
    double range = region.documentView.frame.size.height - region.contentView.bounds.size.height;
    if (region == nil || travel <= 0.0 || range <= 0.0) return;
    double at = fmin(fmax((top - NSMinY(track)) / travel, 0.0), 1.0);
    [region.contentView scrollToPoint:NSMakePoint(0, at * range)];
    [region reflectScrolledClipView:region.contentView];
    /* An overlay bar fades when nothing scrolls it; a drag keeps it on screen. */
    if (self.scrollerStyle == NSScrollerStyleOverlay) [region flashScrollers];
}

/* One page toward the press, then again while the button stays down, until the knob gets there. */
- (void)page {
    if (self.paging == 0 || self.window == nil || self.region.hidden) return;
    NSRect knob = [self rectForPart:NSScrollerKnob];
    if (self.paging < 0 ? self.pointer >= NSMinY(knob) : self.pointer <= NSMaxY(knob)) return;
    if (self.paging < 0) [self.region pageUp:self]; else [self.region pageDown:self];
}

- (void)pageAgain {
    [self page];
    if (self.paging != 0 && self.window != nil)
        [self performSelector:@selector(pageAgain) withObject:nil afterDelay:0.1 inModes:@[NSRunLoopCommonModes]];
}

- (void)mouseDown:(NSEvent *)event {
    double at = [self along:event];
    NSRect knob = [self rectForPart:NSScrollerKnob];
    self.held = NO;
    self.paging = 0;
    if (knob.size.height <= 0.0) return;
    if (at >= NSMinY(knob) && at <= NSMaxY(knob)) {
        self.held = YES;
        self.grab = at - NSMinY(knob);
        return;
    }
    /* System Settings chooses what a press on the track does; Option does the other. */
    BOOL jump = [NSUserDefaults.standardUserDefaults boolForKey:@"AppleScrollerPagingBehavior"];
    if (event.modifierFlags & NSEventModifierFlagOption) jump = !jump;
    if (jump) {
        self.held = YES;
        self.grab = knob.size.height / 2.0;
        [self moveKnobTo:at - self.grab];
        return;
    }
    self.pointer = at;
    self.paging = at < NSMinY(knob) ? -1 : 1;
    [self page];
    [self performSelector:@selector(pageAgain) withObject:nil afterDelay:0.4 inModes:@[NSRunLoopCommonModes]];
}

- (void)mouseDragged:(NSEvent *)event {
    if (self.held) [self moveKnobTo:[self along:event] - self.grab];
    else self.pointer = [self along:event];
}

- (void)mouseUp:(NSEvent *)event {
    (void)event;
    self.held = NO;
    self.paging = 0;
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
}
@end

static NSMutableDictionary<NSString *, KuiScrollRegion *> *scroll_table(KuiAppRec *app, BOOL create) {
    if (app == NULL) return nil;
    if (app->native_scrolls == NULL && create)
        app->native_scrolls = (__bridge_retained void *)[NSMutableDictionary dictionary];
    return (__bridge NSMutableDictionary<NSString *, KuiScrollRegion *> *)app->native_scrolls;
}

static NSView *scroll_host(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return nil;
    NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    return window.contentView;
}

/* The node index of the innermost native region under a point, by what the engine draws on top. */
static int scroll_region_at(KuiAppRec *app, NSPoint kui) {
    NSMutableDictionary<NSString *, KuiScrollRegion *> *table = scroll_table(app, NO);
    if (table == nil) return -1;
    int hit = kui_hover_test(app, kui.x, kui.y);
    for (int i = hit; i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        if (app->nodes[i].kind != KUI_SCROLL) continue;
        KuiScrollRegion *region = table[[NSString stringWithUTF8String:app->nodes[i].key]];
        if (region != nil && region.nodeIndex == i) return i;
    }
    return -1;
}

static int scroll_node(KuiAppRec *app, NSString *key) {
    KuiNode handle = kui_node_find(app->handle, key.UTF8String);
    int index = handle ? (int)(handle & 0xffffffffLL) - 1 : -1;
    if (index < 0 || index >= app->node_count || !app->nodes[index].used) return -1;
    return app->nodes[index].kind == KUI_SCROLL ? index : -1;
}

static double scroll_position(KuiScrollRegion *region) {
    return region.contentView.bounds.origin.y;
}

bool kui_native_platform_scroll(KuiAppRec *app, const char *key, int flags) {
    NSView *host = scroll_host(app);
    if (host == nil || key == NULL || key[0] == '\0') return false;
    NSString *name = [NSString stringWithUTF8String:key];
    NSMutableDictionary<NSString *, KuiScrollRegion *> *table = scroll_table(app, YES);
    KuiScrollRegion *region = table[name];
    if (region == nil) {
        region = [[KuiScrollRegion alloc] initWithFrame:NSZeroRect];
        region.key = name;
        region.drawsBackground = NO;
        region.borderType = NSNoBorder;
        region.hasHorizontalScroller = NO;
        region.horizontalScrollElasticity = NSScrollElasticityNone;
        region.verticalScrollElasticity = NSScrollElasticityAllowed;
        region.verticalScroller = [[KuiScroller alloc] initWithFrame:NSMakeRect(0, 0, 16, 100)];
        region.autohidesScrollers = YES;
        region.contentView.drawsBackground = NO;
        region.contentView.postsBoundsChangedNotifications = YES;
        region.documentView = [[KuiScrollDocument alloc] initWithFrame:NSZeroRect];
        region.hidden = YES;
        [[NSNotificationCenter defaultCenter] addObserver:region selector:@selector(clipMoved:)
                                                     name:NSViewBoundsDidChangeNotification
                                                   object:region.contentView];
        [host addSubview:region];
        table[name] = region;
    }
    region.app = app;
    region.requested = YES;
    region.hasVerticalScroller = (flags & KUI_NATIVE_SCROLL_INDICATOR) != 0;
    region.verticalScrollElasticity = (flags & KUI_NATIVE_SCROLL_NO_BOUNCE) != 0
        ? NSScrollElasticityNone : NSScrollElasticityAllowed;
    region.reported = scroll_position(region);
    return true;
}

bool kui_native_platform_scroll_offset(KuiAppRec *app, const char *key, double *y) {
    if (key == NULL) return false;
    KuiScrollRegion *region = scroll_table(app, NO)[[NSString stringWithUTF8String:key]];
    if (region == nil) return false;
    region.reported = scroll_position(region);
    *y = region.reported;
    return true;
}

/* A Mac has no fingers on the glass. */
bool kui_native_platform_scroll_has(KuiAppRec *app, int index) {
    (void)app;
    (void)index;
    return false;
}

void kui_native_platform_scroll_prelayout(KuiAppRec *app) {
    if (scroll_trace()) fprintf(stderr, "%.4f frame\n", [NSProcessInfo processInfo].systemUptime);
    for (KuiScrollRegion *region in scroll_table(app, NO).allValues) {
        region.wakePending = NO;
        if (!region.requested) continue;
        int index = scroll_node(app, region.key);
        if (index < 0) continue;
        KuiNodeRec *node = &app->nodes[index];
        /* The app drew the offset it read back: the scroll view keeps it. Any other value is one the
         * app chose itself (jump to the newest message, a new page at the top), so the scroll view
         * moves there once layout knows the content's height. */
        if (fabs(node->style.scroll_y - region.reported) > 0.25) {
            region.hasPush = YES;
            region.push = node->style.scroll_y;
        }
    }
}

void kui_native_platform_scroll_sync(KuiAppRec *app) {
    NSView *host = scroll_host(app);
    NSMutableDictionary<NSString *, KuiScrollRegion *> *table = scroll_table(app, NO);
    if (host == nil || table == nil) return;
    NSMutableArray<NSString *> *gone = [NSMutableArray array];
    for (NSString *name in table) {
        KuiScrollRegion *region = table[name];
        int index = region.requested ? scroll_node(app, name) : -1;
        BOOL shown = index >= 0;
        for (int i = index; i >= 0 && shown; i = app->nodes[i].parent) {
            KuiNodeRec *ancestor = &app->nodes[i];
            if (ancestor->hidden || ancestor->inert || ancestor->style.opacity <= 0.0) shown = NO;
        }
        if (shown) {
            KuiNodeRec *node = &app->nodes[index];
            region.nodeIndex = index;
            /* The content's height: its children's extent below the node's top, with the padding. */
            double offset = node->style.scroll_y;
            double content = node->h;
            for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
                KuiNodeRec *item = &app->nodes[child];
                if (!item->used) continue;
                double bottom = item->y + offset - node->y + item->h + item->style.margin[3] + node->style.padding[3];
                if (bottom > content) content = bottom;
            }
            CGFloat y = host.isFlipped ? node->y : host.bounds.size.height - node->y - node->h;
            NSRect frame = NSMakeRect(node->x, y, node->w, node->h);
            region.pushing = YES;
            if (!NSEqualRects(region.frame, frame)) {
                if (scroll_trace()) fprintf(stderr, "%.4f scroll frame %s %.1f,%.1f %.1fx%.1f\n",
                                            [NSProcessInfo processInfo].systemUptime, name.UTF8String,
                                            frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);
                region.frame = frame;
            }
            NSSize size = NSMakeSize(node->w, content);
            if (!NSEqualSizes(region.documentView.frame.size, size)) [region.documentView setFrameSize:size];
            if (region.hasPush) {
                double limit = fmax(0.0, content - node->h);
                double target = fmin(fmax(region.push, 0.0), limit);
                [region.contentView scrollToPoint:NSMakePoint(0, target)];
                [region reflectScrolledClipView:region.contentView];
                region.hasPush = NO;
            }
            region.reported = scroll_position(region);
            region.pushing = NO;
        } else {
            region.nodeIndex = -1;
            if (!region.requested) [gone addObject:name];
        }
        region.hidden = !shown;
        region.requested = NO;
    }
    for (NSString *name in gone) {
        KuiScrollRegion *region = table[name];
        [[NSNotificationCenter defaultCenter] removeObserver:region];
        region.app = NULL;
        [region removeFromSuperview];
        [table removeObjectForKey:name];
    }
}

void kui_native_platform_scroll_clear(KuiAppRec *app) {
    if (app == NULL || app->native_scrolls == NULL) return;
    NSMutableDictionary<NSString *, KuiScrollRegion *> *table = (__bridge_transfer id)app->native_scrolls;
    app->native_scrolls = NULL;
    for (KuiScrollRegion *region in table.allValues) {
        [[NSNotificationCenter defaultCenter] removeObserver:region];
        region.app = NULL;
        [region removeFromSuperview];
    }
}

/* A test hook: KUI_FLICK_TEST="x,y" (window points) posts a trackpad flick into the app's own event
 * queue four seconds after launch, then again every four seconds: finger tracking, then momentum
 * at 120 Hz, as a MacBook trackpad sends it. The events take the same path a real trackpad's do,
 * so a frame trace shows how smoothly scrolling draws without anyone at the machine. */
static void flick_post(double x, double y, double dy, int phase, int momentum) {
    NSWindow *window = NSApp.windows.firstObject;
    for (NSWindow *candidate in NSApp.windows) if (candidate.isVisible && candidate.contentView != nil) { window = candidate; break; }
    if (window == nil) return;
    NSRect frame = window.frame;
    CGFloat screen_h = NSScreen.screens.firstObject.frame.size.height;
    CGEventRef cg = CGEventCreateScrollWheelEvent2(NULL, kCGScrollEventUnitPixel, 1, (int32_t)dy, 0, 0);
    if (cg == NULL) return;
    CGEventSetIntegerValueField(cg, kCGScrollWheelEventIsContinuous, 1);
    CGEventSetDoubleValueField(cg, kCGScrollWheelEventPointDeltaAxis1, dy);
    CGEventSetDoubleValueField(cg, kCGScrollWheelEventFixedPtDeltaAxis1, dy);
    CGEventSetIntegerValueField(cg, kCGScrollWheelEventScrollPhase, phase);
    CGEventSetIntegerValueField(cg, kCGScrollWheelEventMomentumPhase, momentum);
    CGEventSetLocation(cg, CGPointMake(frame.origin.x + x, screen_h - (frame.origin.y + frame.size.height) + y));
    CGEventSetIntegerValueField(cg, (CGEventField)91, window.windowNumber);
    CGEventSetIntegerValueField(cg, (CGEventField)92, window.windowNumber);
    NSEvent *event = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    if (event == nil) return;
    /* AppKit routes a scroll to the innermost scroll view under the pointer; this event names no
     * window, so route it the same way here. */
    NSView *content = window.contentView;
    NSPoint local = NSMakePoint(x, content.isFlipped ? y : content.bounds.size.height - y);
    KuiScrollRegion *target = nil;
    for (NSView *child in content.subviews)
        if ([child isKindOfClass:KuiScrollRegion.class] && !child.hidden && NSPointInRect(local, child.frame)) target = (KuiScrollRegion *)child;
    if (target != nil) { [target scrollWheel:event]; return; }
    kui_platform_wheel_record((__bridge void *)event);
    [window sendEvent:event];
}

/* One flick's samples: 1 may begin, 2 fingers (12 samples), 3 lift, then momentum decaying by 0.95
 * a frame. A background timer makes them at 120 Hz whatever the main thread is doing, and each
 * waits on the main queue until the app next pumps its events, as a real trackpad's do. */
static void flick_start(double x, double y) {
    __block int step = 0;
    __block double velocity = 45.0;
    dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0));
    dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 0), (uint64_t)(1e9 / 120.0), 200000);
    dispatch_source_set_event_handler(timer, ^{
        int phase = 0, momentum = 0;
        double dy = 0.0;
        if (step == 0) phase = 128;
        else if (step == 1) { phase = 1; dy = 4.0; }
        else if (step < 14) { phase = 2; dy = 8.0 + (step - 2) * 3.0; }
        else if (step == 14) phase = 4;
        else if (step == 15) { momentum = 1; dy = velocity; }
        else if (velocity > 0.6) { momentum = 2; dy = velocity; }
        else momentum = 3;
        if (step >= 16) velocity *= 0.95;
        int this_step = step++;
        double delta = -dy;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (this_step == 0) {
                NSWindow *window = NSApp.windows.firstObject;
                for (NSWindow *candidate in NSApp.windows) if (candidate.isVisible && candidate.contentView != nil) { window = candidate; break; }
                NSPoint at = NSMakePoint(x, window.contentView.frame.size.height - y);
                NSEvent *move = [NSEvent mouseEventWithType:NSEventTypeMouseMoved location:at modifierFlags:0
                                                  timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
                                                    context:nil eventNumber:0 clickCount:0 pressure:0];
                [window sendEvent:move];
            }
            flick_post(x, y, delta, phase, momentum);
        });
        if (momentum == 3) dispatch_source_cancel(timer);
    });
    dispatch_resume(timer);
}

static void flick_schedule(double x, double y) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * (int64_t)NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        fprintf(stderr, "%.4f flick\n", [NSProcessInfo processInfo].systemUptime);
        flick_start(x, y);
        flick_schedule(x, y);
    });
}

__attribute__((constructor)) static void flick_test_init(void) {
    const char *spec = getenv("KUI_FLICK_TEST");
    double x = 0.0, y = 0.0;
    if (spec == NULL || sscanf(spec, "%lf,%lf", &x, &y) != 2) return;
    flick_schedule(x, y);
}
