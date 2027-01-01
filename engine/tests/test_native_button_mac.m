#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include "internal.h"
#include <stdio.h>

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main(void) {
    @autoreleasepool {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
        if (@available(macOS 26.0, *)) {
            KuiApp handle = kui_app_create("hidden-native-button-test", 320, 240, KUI_APP_HEADLESS);
            CHECK(handle != 0);
            if (!handle) return 1;
            KuiAppRec *app = kui_internal_app(handle);
            NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(app->window),
                SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
            CHECK(window != nil && !window.isVisible);

            kui_frame_begin(handle);
            KuiNode root = kui_node(handle, KUI_COLUMN, 0, "root");
            KuiNode child = kui_node(handle, KUI_BOX, root, "button");
            kui_node_f32(handle, child, KUI_PROP_WIDTH, 50);
            kui_node_f32(handle, child, KUI_PROP_HEIGHT, 30);
            kui_frame_end(handle);
            int rootIndex = (int)(root & 0xffffffffLL) - 1;
            int childIndex = (int)(child & 0xffffffffLL) - 1;
            KuiNodeRec *r = &app->nodes[rootIndex], *n = &app->nodes[childIndex];
            r->x = 20; r->y = 30; r->w = 40; r->h = 60; r->clip = true;
            n->x = 10; n->y = 40; n->w = 50; n->h = 30;
            CHECK(!kui_native_platform_button(app, "bad", "this.symbol.does.not.exist", "Bad", 0, 0, 1));
            CHECK(kui_native_platform_button(app, "button", "plus", "Add", 0, 0, 42));
            kui_native_platform_sync_buttons(app);
            NSView *clip = window.contentView.subviews.lastObject;
            CHECK(!clip.hidden && clip.subviews.count == 1);
            CHECK(fabs(clip.frame.origin.x - 20) < .01 && fabs(clip.frame.size.width - 40) < .01);
            NSButton *button = (NSButton *)clip.subviews.firstObject;
            CHECK(fabs(button.frame.origin.x + 10) < .01 && fabs(button.frame.size.width - 50) < .01);
            CHECK([button.accessibilityLabel isEqualToString:@"Add"]);
            [button performClick:nil];
            BOOL received = NO;
            for (int i = 0; i < 10 && kui_event_poll(handle, 0); i++)
                if (kui_event_msg_is(handle, 42)) received = YES;
            CHECK(received);
            kui_native_platform_sync_buttons(app);
            CHECK(clip.hidden);
            CHECK(kui_native_platform_button(app, "button", "", "Confirm", 1, 0x55AA55FF, 43));
            n->hidden = true;
            kui_native_platform_sync_buttons(app);
            CHECK(clip.hidden);
            n->hidden = false;
            CHECK(kui_native_platform_button(app, "button", "", "Confirm", 1, 0x55AA55FF, 43));
            kui_native_platform_sync_buttons(app);
            CHECK(!clip.hidden && [button.title isEqualToString:@"Confirm"]);
            r->disabled = true;
            CHECK(kui_native_platform_button(app, "button", "", "Confirm", 1, 0, 43));
            kui_native_platform_sync_buttons(app);
            CHECK(!button.enabled);
            r->disabled = false;
            r->style.opacity = 0;
            CHECK(kui_native_platform_button(app, "button", "", "Confirm", 1, 0, 43));
            kui_native_platform_sync_buttons(app);
            CHECK(clip.hidden);
            r->style.opacity = 1;
            CHECK(!kui_native_platform_button_group(app, "root", "video\nphone", "Video", 0, 100, 1));
            /* The SDL window remains hidden; temporarily bypass the headless guard to exercise
             * the public platform dispatch without showing or activating the application. */
            app->headless = false;
            CHECK(kui_native_button_group(handle, "root", "video\nphone\nellipsis", "Video\nVoice\nMore", 0, 100, 1));
            app->headless = true;
            CHECK(!window.isVisible);
            kui_native_platform_sync_buttons(app);
            NSView *groupClip = window.contentView.subviews.lastObject;
            CHECK(!groupClip.hidden && groupClip.subviews.count == 1);
            NSGlassEffectView *surface = (NSGlassEffectView *)groupClip.subviews.firstObject;
            CHECK([surface isKindOfClass:[NSGlassEffectView class]]);
            CHECK(surface.contentView.subviews.count == 3);
            NSButton *more = (NSButton *)surface.contentView.subviews[2];
            CHECK([more.accessibilityLabel isEqualToString:@"More"]);
            NSEvent *hover = [NSEvent mouseEventWithType:NSEventTypeMouseMoved location:NSZeroPoint
                modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:0 clickCount:0 pressure:0];
            CHECK(hover != nil);
            [more mouseEntered:hover];
            CHECK(CGColorGetAlpha(more.layer.backgroundColor) > 0);
            [more mouseExited:hover];
            CHECK(CGColorGetAlpha(more.layer.backgroundColor) == 0);
            [more performClick:nil];
            received = NO;
            for (int i = 0; i < 10 && kui_event_poll(handle, 0); i++)
                if (kui_event_msg_is(handle, 102)) received = YES;
            CHECK(received);
            kui_native_platform_sync_buttons(app);
            CHECK(groupClip.hidden);
            kui_native_platform_buttons_clear(app);
            CHECK(app->native_buttons == NULL && clip.superview == nil && groupClip.superview == nil);
            kui_app_destroy(handle);
            return failures ? 1 : 0;
        }
#endif
        /* Older SDKs and runtimes must agree on the fallback capabilities. */
        KuiApp handle = kui_app_create("fallback-native-button-test", 320, 240, KUI_APP_HEADLESS);
        if (!handle) return 1;
        KuiAppRec *app = kui_internal_app(handle);
        CHECK(!kui_native_platform_available(app, KUI_NATIVE_GLASS));
        CHECK(!kui_native_platform_available(app, KUI_NATIVE_BUTTON));
        CHECK(!kui_native_platform_button(app, "button", "plus", "Add", 0, 0, 42));
        CHECK(!kui_native_platform_glass(app, "Title", "Body"));
        kui_app_destroy(handle);
    }
    return failures ? 1 : 0;
}
