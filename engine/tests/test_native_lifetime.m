#import <Cocoa/Cocoa.h>
#include "internal.h"
#include <stdio.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)
static NSSegmentedControl *tabs(KuiApp app) {
    KuiAppRec *record = kui_internal_app(app);
    NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(record->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    for (NSView *view in window.contentView.subviews)
        if ([view isKindOfClass:[NSSegmentedControl class]]) return (NSSegmentedControl *)view;
    return nil;
}
static NSWindow *window_for(KuiApp app) {
    KuiAppRec *record = kui_internal_app(app);
    return record != NULL ? (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(record->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL) : nil;
}
static NSMenuItem *menu_item(NSString *title) {
    for (NSMenuItem *holder in NSApp.mainMenu.itemArray)
        for (NSMenuItem *item in holder.submenu.itemArray)
            if ([item.title isEqualToString:title]) return item;
    return nil;
}
static BOOL received(KuiApp app, int message) {
    BOOL found = NO;
    while (kui_event_poll(app, 0)) if (kui_event_msg(app) == message) found = YES;
    return found;
}
int main(void) {
    @autoreleasepool {
        unsetenv("KUI_HEADLESS");
        KuiApp first = kui_app_create("Lifetime A", 320, 200, 0);
        KuiApp second = kui_app_create("Lifetime B", 320, 200, 0);
        CHECK(first && second);
        if (!first || !second) return 1;
        CHECK(kui_native_tabbar_height(first) == 0);
        /* Standard chrome gives the traffic lights their own bar above the app's pixels; overlay
         * keeps full-size content for custom title bars. */
        kui_app_set_chrome(first, 0, 0xFFFFFFFFu, 0xFF000000u);
        NSWindow *window = window_for(first);
        CHECK(window != nil);
        CHECK((window.styleMask & NSWindowStyleMaskFullSizeContentView) != 0);
        kui_app_set_titlebar_style(first, KUI_TITLEBAR_STANDARD);
        CHECK(kui_app_titlebar_style(first) == KUI_TITLEBAR_STANDARD);
        CHECK((window.styleMask & NSWindowStyleMaskFullSizeContentView) == 0);
        CHECK(window.frame.size.height > window.contentView.bounds.size.height);
        kui_app_set_titlebar_style(first, KUI_TITLEBAR_OVERLAY);
        CHECK(kui_app_titlebar_style(first) == KUI_TITLEBAR_OVERLAY);
        CHECK((window.styleMask & NSWindowStyleMaskFullSizeContentView) != 0);
        kui_app_set_titlebar_style(first, 99);
        CHECK(kui_app_titlebar_style(first) == KUI_TITLEBAR_OVERLAY);
        CHECK(kui_native_tabbar_show(first, "One\nTwo", 0));
        NSSegmentedControl *old = tabs(first);
        id old_target = old.target;
        SEL action = old.action;
        CHECK(old != nil);
        CHECK(kui_native_tabbar_show(second, "Other\nNext", 0));
        CHECK(tabs(first) == old);
        CHECK(tabs(second) != nil && tabs(second) != old);
        CHECK(kui_native_menu_add(first, "Shared", "First action", 0, 0, 71));
        CHECK(kui_native_menu_add(second, "Shared", "Second action", 0, 0, 72));
        NSMenuItem *first_item = menu_item(@"First action");
        id first_target = first_item.target;
        SEL first_action = first_item.action;
        kui_native_tabbar_hide(first);
        CHECK(tabs(first) == nil && tabs(second) != nil);
        CHECK(kui_native_tabbar_height(first) == 0);
        CHECK(old.target == nil && old.superview == nil);
        [NSApp sendAction:action to:old_target from:old];
        CHECK(!received(first, 1000));
        CHECK(kui_native_tabbar_show(first, "New\nAgain", 0));
        NSSegmentedControl *destroyed = tabs(first);
        id destroyed_target = destroyed.target;
        kui_app_destroy(first);
        CHECK(destroyed.target == nil && destroyed.superview == nil);
        CHECK(menu_item(@"First action") == nil);
        NSMenuItem *second_item = menu_item(@"Second action");
        CHECK(second_item != nil);
        [NSApp sendAction:second_item.action to:second_item.target from:second_item];
        CHECK(received(second, 72));
        /* Retained UI objects can outlive the C allocation and must be inert. */
        KuiApp replacement = kui_app_create("Replacement", 320, 200, 0);
        CHECK(replacement != 0);
        [NSApp sendAction:action to:destroyed_target from:destroyed];
        [NSApp sendAction:first_action to:first_target from:first_item];
        CHECK(!received(replacement, 1000));
        CHECK(!received(replacement, 71));
        NSSegmentedControl *remaining = tabs(second);
        remaining.selectedSegment = 1;
        [NSApp sendAction:remaining.action to:remaining.target from:remaining];
        CHECK(received(second, 1001));
        kui_app_destroy(replacement);
        CHECK(tabs(second) == remaining);
        kui_app_destroy(second);
        CHECK(remaining.target == nil && remaining.superview == nil);
    }
    printf("native lifetime tests: %d failures\n", failures);
    return failures != 0;
}
