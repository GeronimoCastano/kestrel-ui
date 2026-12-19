#import <UIKit/UIKit.h>
#include <SDL3/SDL_main.h>
#include "internal.h"
#include <stdio.h>
static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)
static UIView *overlay(KuiApp app) { return (__bridge UIView *)kui_internal_app(app)->ios_accessibility; }
static void frame(KuiApp app, BOOL disabled, BOOL secure) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_COLUMN, 0, "root");
    KuiNode button = kui_node(app, KUI_TEXT, root, "action");
    kui_node_text(app, button, "Secret");
    kui_node_msg(app, button, 42);
    kui_node_secure(app, button, secure);
    kui_node_flag(app, root, KUI_FLAG_DISABLED, disabled);
    kui_frame_end(app);
}
static CGRect scrolled_button_frame(KuiApp app, double scroll) {
    kui_frame_begin(app);
    KuiNode root = kui_node(app, KUI_SCROLL, 0, "root");
    kui_node_f32(app, root, KUI_PROP_SCROLL_Y, scroll);
    KuiNode inner = kui_node(app, KUI_SCROLL, root, "inner");
    kui_node_f32(app, inner, KUI_PROP_HEIGHT, 200);
    kui_node_f32(app, inner, KUI_PROP_SCROLL_Y, 17);
    KuiNode button = kui_node(app, KUI_BUTTON, inner, "press");
    kui_node_f32(app, button, KUI_PROP_TOP, 100);
    kui_node_text(app, button, "Press");
    kui_frame_end(app);
    UIAccessibilityElement *element = overlay(app).accessibilityElements.firstObject;
    CHECK(element != nil && [element.accessibilityLabel isEqualToString:@"Press"]);
    CHECK(fabs(element.accessibilityFrameInContainerSpace.origin.y -
               (kui_node_y(app, button) - scroll - 17)) < 0.001);
    return element.accessibilityFrameInContainerSpace;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    @autoreleasepool {
        KuiApp first = kui_app_create("AX lifetime", 390, 844, 0);
        CHECK(first != 0);
        if (!first) return 1;
        frame(first, NO, NO);
        UIView *view = overlay(first);
        UIAccessibilityElement *old = view.accessibilityElements.firstObject;
        CHECK(old != nil && [old.accessibilityLabel isEqualToString:@"Secret"]);
        CHECK([old accessibilityActivate]);
        CHECK(kui_event_poll(first, 0) && kui_event_msg(first) == 42);
        frame(first, YES, NO);
        CHECK(![old accessibilityActivate]);
        UIAccessibilityElement *disabled = view.accessibilityElements.firstObject;
        CHECK(disabled.accessibilityTraits & UIAccessibilityTraitNotEnabled);
        CHECK(![disabled accessibilityActivate]);
        frame(first, NO, YES);
        UIAccessibilityElement *secure = view.accessibilityElements.firstObject;
        CHECK(![secure.accessibilityLabel containsString:@"Secret"]);
        CHECK(kui_native_tabbar_show(first, "Home\nSearch", 0));
        frame(first, NO, YES);
        CHECK(view.accessibilityElements.count == 1); /* no fabricated native tabs */
        /* SDL only permits one iPhone window. A second adapter owner sharing
         * the host checks isolation without claiming multiwindow SDL support. */
        KuiAppRec *record = calloc(1, sizeof(*record));
        record->window = kui_internal_app(first)->window;
        kui_accessibility_update(record);
        UIView *second_view = (__bridge UIView *)record->ios_accessibility;
        CHECK(second_view != view && view.superview != nil);
        kui_accessibility_shutdown(record);
        CHECK(view.superview != nil && second_view.superview == nil);
        free(record);
        CGRect initial = scrolled_button_frame(first, 20);
        CGRect moved = scrolled_button_frame(first, 55);
        CHECK(fabs(initial.origin.y - moved.origin.y - 35) < 0.001);
        kui_accessibility_shutdown(kui_internal_app(first));
        CHECK(![secure accessibilityActivate]);
        CHECK(view.superview == nil);
        kui_app_destroy(first);
    }
    printf("UIKit accessibility tests: %d failures\n", failures);
    fflush(stdout);
    return failures != 0;
}
