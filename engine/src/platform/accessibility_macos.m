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
/* What the attributes below were last set from. AppKit stores each one through an associated object
 * and a notification check, so a rebuild sets only those of the elements that changed. */
@property(nonatomic) uint64_t described;
@property(nonatomic) NSRect placed;
@property(nonatomic) uint64_t pass; /* the rebuild that last kept this element */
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
    kui_app_post_assistive(self.app, self.msg, 1, self.identity);
    kui_wake(self.app);
    return YES;
}

- (BOOL)accessibilityPerformDecrement {
    if (self.app == 0 || !self.slider || self.msg == 0) return NO;
    kui_app_post_assistive(self.app, self.msg, -1, self.identity);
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
    kui_app_post_assistive(self.app, self.msg, 0, self.identity);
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
    /* Without this a label that answers no press still offers one, and a client that takes the offer
     * presses nothing. Told that there is none, it clicks the point instead, as a mouse does. */
    if (selector == @selector(accessibilityPerformPress))
        return self.app != 0 && self.accessibilityEnabled && !self.slider && (self.msg != 0 || self.textInput);
    if (selector == @selector(accessibilityPerformIncrement) || selector == @selector(accessibilityPerformDecrement))
        return self.app != 0 && self.accessibilityEnabled && self.slider && self.msg != 0;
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
    if (strcmp(node->role, "separator") == 0) return NSAccessibilitySplitterRole;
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

/* A node's rectangle on the screen, from the screen rectangle of the whole view. */
static NSRect screen_frame(NSRect view_on_screen, const KuiNodeRec *node) {
    double frame[4] = {node->x, node->y, node->w, node->h};
    kui_transform_rect(node->transform, frame);
    return NSMakeRect(view_on_screen.origin.x + frame[0], NSMaxY(view_on_screen) - frame[1] - frame[3],
                      frame[2], frame[3]);
}

static uint64_t mix(uint64_t hash, const char *text) {
    for (const char *c = text; *c != '\0'; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211ULL;
    return (hash ^ 0xFF) * 1099511628211ULL;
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

bool kui_accessibility_mark_stale(KuiAppRec *app) {
    if (app_view(app) == nil) return false;
    ax_app = app;
    ax_stale = YES;
    if (NSProcessInfo.processInfo.systemUptime - ax_last_query < 2.0) {
        static double last;
        double now = NSProcessInfo.processInfo.systemUptime;
        if (now - last >= 0.1) { last = now; ax_rebuild(app); }
    }
    return ax_stale;
}

void kui_accessibility_say(KuiAppRec *app, const char *text, bool urgent) {
    NSString *words = [NSString stringWithUTF8String:text];
    NSWindow *window = app_view(app).window;
    if (words == nil || window == nil) return;
    NSAccessibilityPostNotificationWithUserInfo(window, NSAccessibilityAnnouncementRequestedNotification, @{
        NSAccessibilityAnnouncementKey: words,
        NSAccessibilityPriorityKey: @(urgent ? NSAccessibilityPriorityHigh : NSAccessibilityPriorityMedium),
    });
}

static uint64_t ax_children_signature;
static uint64_t ax_pass;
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
    kui_links_place(app);
    install_children(view);
    @autoreleasepool {
        /* Elements mostly come back in the order they were left in, so each is looked for at the
         * cursor first. The index is built the first time one is not there. */
        NSMutableArray<KuiAXElement *> *old = [NSMutableArray array];
        for (id child in view_children_raw(view))
            if ([child isKindOfClass:KuiAXElement.class]) [old addObject:child];
        NSMutableDictionary<NSNumber *, KuiAXElement *> *index = nil;
        NSUInteger cursor = 0;
        uint64_t pass = ++ax_pass;
        NSMutableArray *children = [NSMutableArray arrayWithCapacity:(NSUInteger)app->node_count];
        KuiAXElement *newFocus = nil;
        NSRect on_screen = [view.window convertRectToScreen:[view convertRect:view.bounds toView:nil]];
        for (int i = 0; i < app->node_count; i++) {
            KuiNodeRec *node = &app->nodes[i];
            if (!kui_focus_within_scope(app, i) || node->w <= 0.0 || node->h <= 0.0) continue;
            if (node->kind == KUI_TEXT && node->text[0] == '\0') continue;
            /* A node animating out after it was hidden is already gone for assistive technology. */
            BOOL leaving = NO;
            for (int a = i; a >= 0 && !leaving; a = app->nodes[a].parent) leaving = app->nodes[a].inert;
            if (leaving) continue;
            uint64_t identity = kui_node_identity(app, i);
            KuiAXElement *element = nil;
            if (cursor < old.count && old[cursor].identity == identity) {
                element = old[cursor++];
            } else {
                if (index == nil) {
                    index = [NSMutableDictionary dictionaryWithCapacity:old.count];
                    for (KuiAXElement *known in old) index[@(known.identity)] = known;
                }
                element = index[@(identity)];
                if (element != nil) {
                    NSUInteger at = [old indexOfObjectIdenticalTo:element];
                    if (at != NSNotFound) cursor = at + 1;
                }
            }
            if (element.pass == pass) element = nil; /* two nodes share an identity: one element each */
            BOOL created = element == nil;
            if (created) element = [[KuiAXElement alloc] init];
            BOOL wasFocused = element.accessibilityFocused;
            element.pass = pass;
            element.identity = identity;
            element.node = ((KuiNode)node->generation << 32) | (KuiNode)(i + 1);
            element.app = app->handle;
            element.focusable = kui_focus_allowed(app, i);
            element.textInput = node->kind == KUI_INPUT;
            element.slider = strcmp(node->role, "slider") == 0;
            element.msg = element.focusable && node->kind != KUI_INPUT ? node->msg : 0;
            NSRect placed = screen_frame(on_screen, node);
            if (created || !NSEqualRects(placed, element.placed)) {
                element.placed = placed;
                [element setAccessibilityFrame:placed];
            }
            const char *name = kui_accessibility_name(app, i);
            BOOL shows_text = node->kind == KUI_INPUT || node->kind == KUI_TEXT;
            BOOL is_enabled = enabled(app, i), is_focused = i == app->focused;
            uint64_t described = mix(mix(1469598103934665603ULL, name), node->role);
            if (shows_text && !node->secure) described = mix(described, node->text);
            BOOL speaks_value = !shows_text && node->value_text[0] != '\0';
            if (speaks_value) described = mix(described, node->value_text);
            uint64_t flags = (uint64_t)shows_text | (uint64_t)(node->secure != 0) << 1 | (uint64_t)is_enabled << 2 |
                             (uint64_t)is_focused << 3 | (uint64_t)(node->selected != 0) << 4 |
                             (uint64_t)(node->msg != 0) << 5;
            described = (described ^ flags) * 1099511628211ULL;
            /* A client can move the focus attribute itself, so compare with what the element says now. */
            if (created || described != element.described || wasFocused != is_focused) {
                element.described = described;
                [element setAccessibilityRole:role_for(node)];
                [element setAccessibilitySubrole:node->secure ? NSAccessibilitySecureTextFieldSubrole : nil];
                [element setAccessibilityLabel:[NSString stringWithUTF8String:name]];
                [element setAccessibilityEnabled:is_enabled];
                [element setAccessibilityFocused:is_focused];
                [element setAccessibilitySelected:node->selected];
                id value = nil;
                if (shows_text)
                    value = node->secure ? @"" : [NSString stringWithUTF8String:node->text];
                else if (speaks_value) value = [NSString stringWithUTF8String:node->value_text];
                else if ([element.accessibilityRole isEqualToString:NSAccessibilityCheckBoxRole] ||
                         [element.accessibilityRole isEqualToString:NSAccessibilityRadioButtonRole]) value = @(node->selected);
                [element setAccessibilityValue:value];
            }
            if (created) [element setAccessibilityParent:view];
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
        for (KuiAXElement *removed in old) {
            if (removed.pass == pass) continue;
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
