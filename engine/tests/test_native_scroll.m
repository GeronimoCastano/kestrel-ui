/* Dragging a native scroll bar: the app keeps drawing while the button is held, and each frame
 * reads the position the knob has reached. Needs a window, so the test opens one in the background. */
#import <Cocoa/Cocoa.h>
#include "internal.h"
#include "kui/kui.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

static double offset;

static void frame(KuiApp app) {
    if (kui_native_scroll(app, "list", KUI_NATIVE_SCROLL_INDICATOR)) offset = kui_native_scroll_offset(app, "list");
    kui_frame_begin(app);
    KuiNode list = kui_node(app, KUI_SCROLL, 0, "list");
    kui_node_f32(app, list, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, list, KUI_PROP_HEIGHT, 200.0);
    kui_node_f32(app, list, KUI_PROP_SCROLL_Y, offset);
    KuiNode content = kui_node(app, KUI_BOX, list, "content");
    kui_node_f32(app, content, KUI_PROP_WIDTH, 300.0);
    kui_node_f32(app, content, KUI_PROP_HEIGHT, 2000.0);
    kui_node_f32(app, content, KUI_PROP_FLEX_SHRINK, 0.0);
    kui_frame_end(app);
}

/* One turn of an app's loop: take what is queued, then draw. */
static void turn(KuiApp app) {
    for (int i = 0; i < 20 && kui_event_poll(app, i == 0 ? 20.0 : 0.0); i++) {}
    frame(app);
}

static NSScrollView *find_scroll(NSView *view) {
    for (NSView *child in view.subviews)
        if ([child isKindOfClass:NSScrollView.class]) return (NSScrollView *)child;
    return nil;
}

static void mouse(NSWindow *window, NSEventType type, NSPoint at) {
    NSEvent *event = [NSEvent mouseEventWithType:type location:at modifierFlags:0
                                       timestamp:NSProcessInfo.processInfo.systemUptime
                                    windowNumber:window.windowNumber context:nil eventNumber:0
                                      clickCount:1 pressure:type == NSEventTypeLeftMouseUp ? 0.0f : 1.0f];
    [NSApp postEvent:event atStart:NO];
}

/* A point in the scroll bar, `down` points below its top, in window coordinates. */
static NSPoint bar_point(NSScroller *bar, double down) {
    double y = bar.isFlipped ? down : bar.bounds.size.height - down;
    return [bar convertPoint:NSMakePoint(NSMidX(bar.bounds), y) toView:nil];
}

int main(void) {
    @autoreleasepool {
        setenv("KUI_WINDOW_BACKGROUND", "1", 1);
        setenv("SDL_MAC_BACKGROUND_APP", "1", 1);
        setenv("SDL_WINDOW_ACTIVATE_WHEN_SHOWN", "0", 1);
        KuiApp app = kui_app_create("native scroll", 300, 200, 0);
        if (app == 0) { fprintf(stderr, "no window server\n"); return 77; }
        for (int i = 0; i < 5; i++) turn(app);
        KuiAppRec *rec = kui_internal_app(app);
        NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
            SDL_GetWindowProperties(rec->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
        NSScrollView *scroll = find_scroll(window.contentView);
        CHECK(scroll != nil);
        if (scroll == nil) return 1;
        /* A bar that stays visible, whatever the machine's own setting is. */
        scroll.scrollerStyle = NSScrollerStyleLegacy;
        for (int i = 0; i < 3; i++) turn(app);
        NSScroller *bar = scroll.verticalScroller;
        double track = [bar rectForPart:NSScrollerKnobSlot].size.height;
        double knob = [bar rectForPart:NSScrollerKnob].size.height;
        CHECK(track > 100.0 && knob > 0.0 && knob < track);
        CHECK(offset == 0.0);

        /* If a press ever waits for the release again, this ends the wait so the test can fail. */
        __block BOOL held = YES;
        NSTimer *guard = [NSTimer timerWithTimeInterval:2.0 repeats:NO block:^(NSTimer *timer) {
            (void)timer;
            if (held) mouse(window, NSEventTypeLeftMouseUp, bar_point(bar, 60.0));
        }];
        [NSRunLoop.mainRunLoop addTimer:guard forMode:NSRunLoopCommonModes];

        /* Each move shows in the next frame, with the button still down. */
        double start = NSMidY([bar rectForPart:NSScrollerKnob]);
        double range = 2000.0 - 200.0, travel = track - knob;
        mouse(window, NSEventTypeLeftMouseDown, bar_point(bar, start));
        turn(app);
        CHECK(offset == 0.0);
        for (int step = 1; step <= 3; step++) {
            mouse(window, NSEventTypeLeftMouseDragged, bar_point(bar, start + step * 20.0));
            turn(app);
            turn(app);
            CHECK(fabs(offset - step * 20.0 / travel * range) < 2.0);
        }
        /* Past the end it stops at the end, and it comes back with the pointer. */
        mouse(window, NSEventTypeLeftMouseDragged, bar_point(bar, start + 900.0));
        turn(app);
        turn(app);
        CHECK(fabs(offset - range) < 1.0);
        mouse(window, NSEventTypeLeftMouseDragged, bar_point(bar, start + 40.0));
        turn(app);
        turn(app);
        CHECK(fabs(offset - 40.0 / travel * range) < 2.0);
        held = NO;
        double before = offset;
        mouse(window, NSEventTypeLeftMouseUp, bar_point(bar, start + 40.0));
        turn(app);
        turn(app);
        CHECK(fabs(offset - before) < 0.5);

        /* A press on the empty track moves toward the press. */
        mouse(window, NSEventTypeLeftMouseDown, bar_point(bar, track - 4.0));
        mouse(window, NSEventTypeLeftMouseUp, bar_point(bar, track - 4.0));
        for (int i = 0; i < 40; i++) turn(app);
        CHECK(offset > before + 50.0);

        kui_app_destroy(app);
        if (failures == 0) printf("native scroll tests passed\n");
    }
    return failures == 0 ? 0 : 1;
}
