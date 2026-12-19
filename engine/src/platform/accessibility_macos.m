#import <Cocoa/Cocoa.h>

/* Mach-O autolinking for direct static-archive consumers, including Kestrel.
 * Keep this explicit instead of importing every AppKit framework module. */
__asm__(".linker_option \"-framework\", \"AppKit\"");

#include "internal.h"
#include <SDL3/SDL.h>
#include <objc/runtime.h>
#include <string.h>

@interface KuiAXElement : NSAccessibilityElement
@property(nonatomic) KuiApp app;
@property(nonatomic) KuiNode node;
@property(nonatomic) uint64_t identity;
@property(nonatomic) int msg;
@property(nonatomic) BOOL focusable;
@property(nonatomic) BOOL textInput;
@property(nonatomic) BOOL slider;
@end

@implementation KuiAXElement
- (NSArray *)accessibilityActionNames {
    BOOL actionable = self.msg != 0 || self.textInput;
    if (self.app == 0 || !actionable || !self.accessibilityEnabled) return @[];
    if (self.slider && self.msg != 0)
        return @[NSAccessibilityIncrementAction, NSAccessibilityDecrementAction];
    return @[NSAccessibilityPressAction];
}

- (BOOL)accessibilityPerformIncrement {
    if (self.app == 0 || !self.slider || self.msg == 0) return NO;
    kui_app_post_step(self.app, self.msg, 1);
    kui_wake(self.app);
    return YES;
}

- (BOOL)accessibilityPerformDecrement {
    if (self.app == 0 || !self.slider || self.msg == 0) return NO;
    kui_app_post_step(self.app, self.msg, -1);
    kui_wake(self.app);
    return YES;
}

- (BOOL)accessibilityPerformPress {
    if (self.app == 0 || !self.accessibilityEnabled) return NO;
    if (self.textInput) {
        kui_focus(self.app, self.node);
        kui_wake(self.app);
        return YES;
    }
    if (self.msg == 0) return NO;
    kui_app_post_activation(self.app, self.msg);
    kui_wake(self.app);
    return YES;
}

- (void)setAccessibilityFocused:(BOOL)focused {
    [super setAccessibilityFocused:focused];
    if (focused && self.app != 0 && self.focusable && kui_focused(self.app) != self.node) {
        kui_focus(self.app, self.node);
        kui_wake(self.app);
    }
}

- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
    /* Value changes must be routed to the app-owned Kestrel model. Until that
     * bridge exists, do not advertise an edit that only mutates this AX object. */
    if (selector == @selector(setAccessibilityValue:)) return NO;
    if (selector == @selector(setAccessibilityFocused:)) return self.focusable && self.app != 0;
    return [super isAccessibilitySelectorAllowed:selector];
}
@end

static NSString *role_for(const KuiNodeRec *node) {
    if (strcmp(node->role, "button") == 0) return NSAccessibilityButtonRole;
    if (strcmp(node->role, "text field") == 0 || strcmp(node->role, "textbox") == 0)
        return NSAccessibilityTextFieldRole;
    if (strcmp(node->role, "text") == 0 || strcmp(node->role, "heading") == 0) return NSAccessibilityStaticTextRole;
    if (strcmp(node->role, "image") == 0) return NSAccessibilityImageRole;
    if (strcmp(node->role, "switch") == 0 || strcmp(node->role, "checkbox") == 0) return NSAccessibilityCheckBoxRole;
    if (strcmp(node->role, "radio") == 0 || strcmp(node->role, "tab") == 0) return NSAccessibilityRadioButtonRole;
    if (strcmp(node->role, "link") == 0) return NSAccessibilityLinkRole;
    if (strcmp(node->role, "list") == 0) return NSAccessibilityListRole;
    if (strcmp(node->role, "listitem") == 0 || strcmp(node->role, "row") == 0) return NSAccessibilityRowRole;
    if (strcmp(node->role, "table") == 0) return NSAccessibilityTableRole;
    if (strcmp(node->role, "cell") == 0) return NSAccessibilityCellRole;
    if (strcmp(node->role, "tree") == 0) return NSAccessibilityOutlineRole;
    if (strcmp(node->role, "treeitem") == 0) return NSAccessibilityRowRole;
    if (strcmp(node->role, "slider") == 0) return NSAccessibilitySliderRole;
    if (strcmp(node->role, "progressbar") == 0) return NSAccessibilityProgressIndicatorRole;
    if (strcmp(node->role, "menu") == 0) return NSAccessibilityMenuRole;
    if (strcmp(node->role, "menuitem") == 0) return NSAccessibilityMenuItemRole;
    /* A box that answers a press is a button unless the app says otherwise; "group" is the default. */
    if (node->msg != 0 && (node->role[0] == '\0' || strcmp(node->role, "group") == 0)) return NSAccessibilityButtonRole;
    return NSAccessibilityGroupRole;
}

/* The content view holds the elements in a flat list, parents before children, so the last
 * element under a point is the topmost. Assistive technology asks the view for the element at a
 * screen point (VoiceOver's mouse tracking, AXUIElementCopyElementAtPosition); without this the
 * view answers with itself and a press reaches no control. An actionable element wins over the
 * text or image inside it, as a press on a button's label presses the button. */
/* The tree is built when a client asks for it rather than every frame: the frame marks it stale,
 * and the view's accessibilityChildren rebuilds a stale tree before answering. While a client is
 * reading (it asked within the last two seconds) the frame also keeps it current. */
static KuiAppRec *ax_app;
static BOOL ax_stale;
static double ax_last_query;
static IMP view_children_fallback;

static void ax_rebuild(KuiAppRec *app);
static NSView *app_view(KuiAppRec *app);

static NSArray *view_children_raw(NSView *view) {
    return view_children_fallback != NULL ? ((NSArray *(*)(id, SEL))view_children_fallback)(view, @selector(accessibilityChildren))
                                          : view.accessibilityChildren;
}

static IMP view_hit_test_fallback;

static id kui_view_hit_test(NSView *view, SEL selector, NSPoint point) {
    KuiAXElement *inner = nil;
    if (ax_stale && ax_app != NULL) ax_rebuild(ax_app);
    for (id child in [view_children_raw(view) reverseObjectEnumerator]) {
        if (![child isKindOfClass:KuiAXElement.class]) continue;
        KuiAXElement *element = child;
        if (element.app == 0 || !NSPointInRect(point, element.accessibilityFrame)) continue;
        if ((element.msg != 0 || element.textInput) && element.accessibilityEnabled) return element;
        if (inner == nil) inner = element;
    }
    if (inner != nil) return inner;
    return view_hit_test_fallback != NULL ? ((id (*)(id, SEL, NSPoint))view_hit_test_fallback)(view, selector, point) : view;
}

static void install_hit_test(NSView *view) {
    Class cls = view.class;
    static Class installed = Nil;
    if (installed == cls) return;
    SEL selector = @selector(accessibilityHitTest:);
    if (view_hit_test_fallback == NULL) view_hit_test_fallback = [NSView instanceMethodForSelector:selector];
    class_replaceMethod(cls, selector, (IMP)kui_view_hit_test, "@@:{CGPoint=dd}");
    installed = cls;
}

static NSView *app_view(KuiAppRec *app) {
    if (app == NULL || app->headless || app->window == NULL) return nil;
    NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    return window.contentView;
}

static BOOL enabled(KuiAppRec *app, int index) {
    for (int i = index; i >= 0; i = app->nodes[i].parent)
        if (app->nodes[i].disabled) return NO;
    return YES;
}

static NSRect screen_frame(NSView *view, const KuiNodeRec *node) {
    double frame[4] = {node->x, node->y, node->w, node->h};
    kui_transform_rect(node->transform, frame);
    if (!view.isFlipped) frame[1] = view.bounds.size.height - frame[1] - frame[3];
    NSRect local = NSMakeRect(frame[0], frame[1], frame[2], frame[3]);
    return [view.window convertRectToScreen:[view convertRect:local toView:nil]];
}


static NSArray *kui_view_children(NSView *view, SEL selector) {
    (void)selector;
    ax_last_query = NSProcessInfo.processInfo.systemUptime;
    if (ax_stale && ax_app != NULL) ax_rebuild(ax_app);
    return view_children_raw(view);
}

static void install_children(NSView *view) {
    Class cls = view.class;
    static Class installed = Nil;
    if (installed == cls) return;
    SEL selector = @selector(accessibilityChildren);
    if (view_children_fallback == NULL) view_children_fallback = [cls instanceMethodForSelector:selector];
    class_replaceMethod(cls, selector, (IMP)kui_view_children, "@@:");
    installed = cls;
}

void kui_accessibility_mark_stale(KuiAppRec *app) {
    if (app_view(app) == nil) return;
    ax_app = app;
    ax_stale = YES;
    if (NSProcessInfo.processInfo.systemUptime - ax_last_query < 2.0) {
        static double last;
        double now = NSProcessInfo.processInfo.systemUptime;
        if (now - last >= 0.1) { last = now; ax_rebuild(app); }
    }
}

static uint64_t ax_children_signature;
void kui_accessibility_update(KuiAppRec *app) {
    if (app_view(app) == nil) return;
    ax_app = app;
    /* AppKit on macOS 26 answers AXChildren as unsupported for a view whose children were
     * installed long ago: the first query after an idle period sees no children, even though
     * AXChildrenInNavigationOrder still has them. Rebuilding at the frame's existing pacing
     * (app.c calls this ten times a second) keeps the installed children fresh, so a fresh
     * accessibility client - Computer Use's helper, VoiceOver - sees the whole tree on its
     * first query. Rebuilding only on query (the old ax_stale path) was too late: AppKit did
     * not call the view's accessibilityChildren getter again. */
    ax_rebuild(app);
}

static void ax_rebuild(KuiAppRec *app) {
    NSView *view = app_view(app);
    if (view == nil) return;
    ax_stale = NO;
    install_children(view);
    @autoreleasepool {
        NSMutableDictionary<NSNumber *, KuiAXElement *> *previous = [NSMutableDictionary dictionary];
        for (id child in view_children_raw(view)) {
            if ([child isKindOfClass:KuiAXElement.class]) {
                KuiAXElement *element = child;
                previous[@(element.identity)] = element;
            }
        }
        NSMutableArray *children = [NSMutableArray arrayWithCapacity:(NSUInteger)app->node_count];
        KuiAXElement *newFocus = nil;
        for (int i = 0; i < app->node_count; i++) {
            KuiNodeRec *node = &app->nodes[i];
            if (!kui_focus_within_scope(app, i) || node->w <= 0.0 || node->h <= 0.0) continue;
            if (node->kind == KUI_TEXT && node->text[0] == '\0') continue;
            /* A node animating out after it was hidden is already gone for assistive technology. */
            BOOL leaving = NO;
            for (int a = i; a >= 0 && !leaving; a = app->nodes[a].parent) leaving = app->nodes[a].inert;
            if (leaving) continue;
            uint64_t identity = kui_node_identity(app, i);
            KuiAXElement *element = previous[@(identity)];
            [previous removeObjectForKey:@(identity)];
            if (element == nil) element = [[KuiAXElement alloc] init];
            BOOL wasFocused = element.accessibilityFocused;
            element.identity = identity;
            element.node = ((KuiNode)node->generation << 32) | (KuiNode)(i + 1);
            element.app = app->handle;
            element.focusable = kui_focus_allowed(app, i);
            element.textInput = node->kind == KUI_INPUT;
            element.slider = strcmp(node->role, "slider") == 0;
            element.msg = element.focusable && node->kind != KUI_INPUT ? node->msg : 0;
            NSString *label = [NSString stringWithUTF8String:kui_accessibility_name(app, i)];
            [element setAccessibilityRole:role_for(node)];
            [element setAccessibilitySubrole:node->secure ? NSAccessibilitySecureTextFieldSubrole : nil];
            [element setAccessibilityFrame:screen_frame(view, node)];
            [element setAccessibilityLabel:label];
            [element setAccessibilityParent:view];
            [element setAccessibilityEnabled:enabled(app, i)];
            [element setAccessibilityFocused:i == app->focused];
            [element setAccessibilitySelected:node->selected];
            id value = nil;
            if (node->kind == KUI_INPUT || node->kind == KUI_TEXT)
                value = node->secure ? @"" : [NSString stringWithUTF8String:node->text];
            else if ([element.accessibilityRole isEqualToString:NSAccessibilityCheckBoxRole] ||
                     [element.accessibilityRole isEqualToString:NSAccessibilityRadioButtonRole]) value = @(node->selected);
            [element setAccessibilityValue:value];
            if (!wasFocused && i == app->focused) newFocus = element;
            [children addObject:element];
        }
        /* Native overlays, such as the Liquid Glass surface, sit beside the Kestrel
         * tree. Publish them with it, or assistive clients cannot reach their controls. */
        for (NSView *subview in view.subviews) {
            if ([subview.accessibilityIdentifier hasPrefix:@"kestrel.native."]) [children addObject:subview];
        }
        /* External AX clients may retain a removed element. Invalidate its
         * actions before removing it, so it cannot post into a later frame. */
        for (KuiAXElement *removed in previous.allValues) {
            removed.app = 0;
            removed.msg = 0;
            removed.slider = NO;
            removed.focusable = NO;
            [removed setAccessibilityFocused:NO];
            [removed setAccessibilityEnabled:NO];
            [removed setAccessibilityParent:nil];
        }
        uint64_t signature = 1469598103934665603ULL;
        for (id child in children) {
            uint64_t identity = [child isKindOfClass:KuiAXElement.class] ? ((KuiAXElement *)child).identity : 0;
            signature = (signature ^ identity) * 1099511628211ULL;
        }
        BOOL changed = signature != ax_children_signature;
        ax_children_signature = signature;
        [view setAccessibilityElement:YES];
        [view setAccessibilityRole:NSAccessibilityGroupRole];
        [view setAccessibilityLabel:@"Kestrel UI"];
        [view setAccessibilityChildren:children];
        install_hit_test(view);
        if (changed) NSAccessibilityPostNotification(view, NSAccessibilityLayoutChangedNotification);
        if (newFocus != nil) NSAccessibilityPostNotification(newFocus, NSAccessibilityFocusedUIElementChangedNotification);
    }
}

void kui_accessibility_shutdown(KuiAppRec *app) {
    NSView *view = app_view(app);
    if (view == nil) return;
    ax_stale = NO;
    ax_app = NULL;
    for (id child in view_children_raw(view)) {
        if ([child isKindOfClass:KuiAXElement.class]) {
            KuiAXElement *element = child;
            element.app = 0;
            element.msg = 0;
            element.slider = NO;
            element.focusable = NO;
            [element setAccessibilityFocused:NO];
            [element setAccessibilityEnabled:NO];
            [element setAccessibilityParent:nil];
        }
    }
    [view setAccessibilityChildren:@[]];
}
