#include "platform/words_apple.h"
#import <Cocoa/Cocoa.h>

#include "internal.h"
#include <SDL3/SDL.h>
#include <string.h>

/* Liquid Glass on macOS, built on AppKit's NSGlassEffectView (macOS 26 and later).
 *
 * A surface is an overlay that fills the window's content view and holds glass
 * views. The overlay and its parts carry the kestrel.native.glass identifiers that
 * the iOS surface uses, so one check reads both platforms. The overlay is published
 * with the Kestrel tree in accessibility_macos.m, and Dismiss is a native NSButton.
 * The calls return false on systems without NSGlassEffectView. The look comes from
 * AppKit, not from drawing: style, tint and corner radius only pass through. */

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
static NSString *const KuiGlassIDRoot = @"kestrel.native.glass";
static NSString *const KuiGlassIDCluster = @"kestrel.native.glass.cluster";

@class KuiGlassOverlay;

@interface KuiGlassChoice : NSObject
@property(nonatomic) KuiAppRec *app;
@property(nonatomic) int index;
@property(nonatomic, weak) KuiGlassOverlay *overlay;
- (void)chose:(id)sender;
@end

@interface KuiGlassOverlay : NSView
@property(nonatomic) KuiAppRec *app;
@property(nonatomic, strong) NSView *glass;
@property(nonatomic, strong) NSMutableArray<KuiGlassChoice *> *choices;
- (void)dismiss;
@end

@implementation KuiGlassChoice
- (void)chose:(id)sender {
    (void)sender;
    if (self.app != NULL) self.app->native_glass_selection = self.index;
    [self.overlay dismiss];
}
@end

@implementation KuiGlassOverlay
- (void)dismiss {
    KuiAppRec *app = self.app;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
        context.duration = 0.18;
        self.animator.alphaValue = 0.0;
    } completionHandler:^{
        [self removeFromSuperview];
        if (app != NULL) kui_accessibility_update(app);
    }];
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    if (!NSPointInRect(point, self.glass.frame)) [self dismiss];
}
@end

static NSView *kui_glass_host(KuiAppRec *app) {
    if (app == NULL || app->headless || app->window == NULL) return nil;
    NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    return window.contentView;
}

static void kui_glass_remove_existing(NSView *host) {
    for (NSView *view in [host.subviews copy]) {
        if ([view.accessibilityIdentifier hasPrefix:KuiGlassIDRoot]) [view removeFromSuperview];
    }
}

static NSString *kui_glass_string(const char *value) {
    return value != NULL ? [NSString stringWithUTF8String:value] : @"";
}

static NSColor *kui_glass_color(uint32_t argb) {
    return [NSColor colorWithRed:((argb >> 16) & 0xFF) / 255.0
                           green:((argb >> 8) & 0xFF) / 255.0
                            blue:(argb & 0xFF) / 255.0
                           alpha:((argb >> 24) & 0xFF) / 255.0];
}

static KuiGlassOverlay *kui_glass_overlay(KuiAppRec *app, NSView *host, NSString *identifier) {
    KuiGlassOverlay *overlay = [[KuiGlassOverlay alloc] initWithFrame:host.bounds];
    overlay.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    overlay.app = app;
    overlay.choices = [NSMutableArray array];
    overlay.accessibilityIdentifier = identifier;
    overlay.alphaValue = 0.0;
    [host addSubview:overlay];
    return overlay;
}

static NSGlassEffectView *kui_glass_view(int style, uint32_t tint, double corner_radius, bool interactive) {
    NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:NSZeroRect];
    glass.translatesAutoresizingMaskIntoConstraints = NO;
    glass.style = style == 1 ? NSGlassEffectViewStyleClear : NSGlassEffectViewStyleRegular;
    if (tint != 0) glass.tintColor = kui_glass_color(tint);
    glass.cornerRadius = corner_radius > 0.0 ? (CGFloat)corner_radius : 28.0;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
    if (@available(macOS 27.0, *)) glass.effectIsInteractive = interactive;
#else
    (void)interactive;
#endif
    return glass;
}

static NSTextField *kui_glass_label(const char *value, NSFont *font, NSColor *color, NSString *identifier) {
    NSTextField *label = [NSTextField labelWithString:kui_glass_string(value)];
    label.font = font;
    label.textColor = color;
    label.lineBreakMode = NSLineBreakByWordWrapping;
    label.maximumNumberOfLines = 0;
    label.preferredMaxLayoutWidth = 312.0;
    label.accessibilityIdentifier = identifier;
    return label;
}
#endif

bool kui_native_platform_glass_styled(KuiAppRec *app, const char *title, const char *body,
                                      int style, uint32_t tint, double corner_radius, bool interactive) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSView *host = kui_glass_host(app);
        if (host == nil) return false;
        kui_glass_remove_existing(host);

        KuiGlassOverlay *overlay = kui_glass_overlay(app, host, KuiGlassIDRoot);
        NSGlassEffectView *glass = kui_glass_view(style, tint, corner_radius, interactive);
        overlay.glass = glass;
        [overlay addSubview:glass];

        NSTextField *heading = kui_glass_label(title, [NSFont boldSystemFontOfSize:22.0],
            NSColor.labelColor, @"kestrel.native.glass.title");
        NSTextField *detail = kui_glass_label(body, [NSFont systemFontOfSize:14.0],
            NSColor.secondaryLabelColor, @"kestrel.native.glass.body");
        NSButton *button = [NSButton buttonWithTitle:kui_said(@"Dismiss", nil) target:overlay action:@selector(dismiss)];
        button.bezelStyle = NSBezelStyleGlass;
        button.accessibilityIdentifier = @"kestrel.native.glass.dismiss";

        NSStackView *stack = [NSStackView stackViewWithViews:@[heading, detail, button]];
        stack.orientation = NSUserInterfaceLayoutOrientationVertical;
        stack.alignment = NSLayoutAttributeLeading;
        stack.spacing = 12.0;
        stack.translatesAutoresizingMaskIntoConstraints = NO;
        [stack setCustomSpacing:20.0 afterView:detail];
        NSView *inset = [[NSView alloc] initWithFrame:NSZeroRect];
        inset.translatesAutoresizingMaskIntoConstraints = NO;
        [inset addSubview:stack];
        glass.contentView = inset;

        [NSLayoutConstraint activateConstraints:@[
            [glass.centerXAnchor constraintEqualToAnchor:overlay.centerXAnchor],
            [glass.centerYAnchor constraintEqualToAnchor:overlay.centerYAnchor],
            [glass.leadingAnchor constraintGreaterThanOrEqualToAnchor:overlay.leadingAnchor constant:24.0],
            [glass.widthAnchor constraintLessThanOrEqualToConstant:360.0],
            [stack.topAnchor constraintEqualToAnchor:inset.topAnchor constant:24.0],
            [stack.leadingAnchor constraintEqualToAnchor:inset.leadingAnchor constant:24.0],
            [stack.trailingAnchor constraintEqualToAnchor:inset.trailingAnchor constant:-24.0],
            [stack.bottomAnchor constraintEqualToAnchor:inset.bottomAnchor constant:-24.0],
        ]];

        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = 0.22;
            overlay.animator.alphaValue = 1.0;
        } completionHandler:nil];
        kui_accessibility_update(app);
        NSAccessibilityPostNotification(heading, NSAccessibilityLayoutChangedNotification);
        return true;
    }
#endif
    (void)app; (void)title; (void)body; (void)style; (void)tint;
    (void)corner_radius; (void)interactive;
    return false;
}

bool kui_native_platform_glass(KuiAppRec *app, const char *title, const char *body) {
    return kui_native_platform_glass_styled(app, title, body, 0, 0, 28.0, true);
}

bool kui_native_platform_glass_cluster(KuiAppRec *app, const char *first, const char *second,
                                       int style, uint32_t tint, double corner_radius, double spacing) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSView *host = kui_glass_host(app);
        if (host == nil) return false;
        kui_glass_remove_existing(host);

        KuiGlassOverlay *overlay = kui_glass_overlay(app, host, KuiGlassIDCluster);
        NSGlassEffectContainerView *container = [[NSGlassEffectContainerView alloc] initWithFrame:NSZeroRect];
        container.translatesAutoresizingMaskIntoConstraints = NO;
        container.spacing = spacing > 0.0 ? (CGFloat)spacing : 12.0;
        overlay.glass = container;
        [overlay addSubview:container];

        NSArray<NSString *> *labels = @[kui_glass_string(first), kui_glass_string(second)];
        NSArray<NSString *> *identifiers = @[@"kestrel.native.glass.cluster.first",
                                             @"kestrel.native.glass.cluster.second"];
        NSMutableArray<NSView *> *chips = [NSMutableArray array];
        for (int i = 0; i < 2; i++) {
            KuiGlassChoice *choice = [[KuiGlassChoice alloc] init];
            choice.app = app;
            choice.index = i;
            choice.overlay = overlay;
            [overlay.choices addObject:choice];

            NSButton *button = [NSButton buttonWithTitle:labels[i] target:choice action:@selector(chose:)];
            button.bezelStyle = NSBezelStyleGlass;
            button.translatesAutoresizingMaskIntoConstraints = NO;
            button.accessibilityIdentifier = identifiers[i];

            NSView *inset = [[NSView alloc] initWithFrame:NSZeroRect];
            inset.translatesAutoresizingMaskIntoConstraints = NO;
            [inset addSubview:button];
            [NSLayoutConstraint activateConstraints:@[
                [button.leadingAnchor constraintEqualToAnchor:inset.leadingAnchor constant:16.0],
                [button.trailingAnchor constraintEqualToAnchor:inset.trailingAnchor constant:-16.0],
                [button.topAnchor constraintEqualToAnchor:inset.topAnchor constant:8.0],
                [button.bottomAnchor constraintEqualToAnchor:inset.bottomAnchor constant:-8.0],
            ]];

            NSGlassEffectView *chip = kui_glass_view(style, tint, corner_radius, true);
            chip.contentView = inset;
            [chips addObject:chip];
        }

        NSStackView *row = [NSStackView stackViewWithViews:chips];
        row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        row.spacing = container.spacing;
        row.translatesAutoresizingMaskIntoConstraints = NO;
        container.contentView = row;

        [NSLayoutConstraint activateConstraints:@[
            [container.centerXAnchor constraintEqualToAnchor:overlay.centerXAnchor],
            [container.centerYAnchor constraintEqualToAnchor:overlay.centerYAnchor],
            [row.topAnchor constraintEqualToAnchor:container.topAnchor],
            [row.leadingAnchor constraintEqualToAnchor:container.leadingAnchor],
            [row.trailingAnchor constraintEqualToAnchor:container.trailingAnchor],
            [row.bottomAnchor constraintEqualToAnchor:container.bottomAnchor],
        ]];

        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = 0.22;
            overlay.animator.alphaValue = 1.0;
        } completionHandler:nil];
        kui_accessibility_update(app);
        NSAccessibilityPostNotification(container, NSAccessibilityLayoutChangedNotification);
        return true;
    }
#endif
    (void)app; (void)first; (void)second; (void)style; (void)tint;
    (void)corner_radius; (void)spacing;
    return false;
}
