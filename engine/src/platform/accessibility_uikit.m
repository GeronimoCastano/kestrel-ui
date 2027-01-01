#import <UIKit/UIKit.h>
#include "../internal.h"

@interface KuiIosAccessibilityElement : UIAccessibilityElement
@property(nonatomic) KuiApp app;
@property(nonatomic) int message;
@property(nonatomic) uint64_t identity;
@end

@implementation KuiIosAccessibilityElement
- (BOOL)accessibilityActivate {
    if (self.app == 0 || self.message == 0 ||
        (self.accessibilityTraits & UIAccessibilityTraitNotEnabled)) return NO;
    kui_app_post_assistive(self.app, self.message, 0, self.identity);
    kui_wake(self.app);
    return YES;
}
/* A swipe up or down on a slider. */
- (void)step:(int)step {
    if (self.app == 0 || self.message == 0 || (self.accessibilityTraits & UIAccessibilityTraitNotEnabled)) return;
    kui_app_post_assistive(self.app, self.message, step, self.identity);
    kui_wake(self.app);
}
- (void)accessibilityIncrement { [self step:1]; }
- (void)accessibilityDecrement { [self step:-1]; }
@end

@interface KuiIosAccessibilityOverlay : UIView
@property(nonatomic, strong) NSArray *snapshot;
@end
@implementation KuiIosAccessibilityOverlay
- (BOOL)isAccessibilityElement { return NO; }
@end

static UIView *root_view(KuiAppRec *app) {
    if (app->window == NULL) return nil;
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    return window.rootViewController.view;
}

static UIAccessibilityTraits traits_for(KuiNodeRec *node, BOOL disabled) {
    UIAccessibilityTraits traits = UIAccessibilityTraitNone;
    if (strcmp(node->role, "slider") == 0) traits |= UIAccessibilityTraitAdjustable;
    else if (node->msg != 0 || strcmp(node->role, "button") == 0) traits |= UIAccessibilityTraitButton;
    if (strcmp(node->role, "link") == 0) traits |= UIAccessibilityTraitLink;
    if (strcmp(node->role, "heading") == 0) traits |= UIAccessibilityTraitHeader;
    if (node->selected) traits |= UIAccessibilityTraitSelected;
    if (disabled) traits |= UIAccessibilityTraitNotEnabled;
    if (node->kind == KUI_TEXT) traits |= UIAccessibilityTraitStaticText;
    return traits;
}

static void invalidate(NSArray *elements) {
    for (KuiIosAccessibilityElement *element in elements) {
        element.app = 0;
        element.message = 0;
        element.accessibilityTraits |= UIAccessibilityTraitNotEnabled;
    }
}

void kui_accessibility_update(KuiAppRec *app) {
    if (app == NULL) return;
    UIView *root = root_view(app);
    if (root == nil) return;
    kui_links_place(app);
    KuiIosAccessibilityOverlay *overlay = (__bridge KuiIosAccessibilityOverlay *)app->ios_accessibility;
    if (overlay != nil && overlay.superview != root) {
        kui_accessibility_shutdown(app);
        overlay = nil;
    }
    if (overlay == nil) {
        overlay = [[KuiIosAccessibilityOverlay alloc] initWithFrame:root.bounds];
        overlay.userInteractionEnabled = NO;
        overlay.isAccessibilityElement = NO;
        app->ios_accessibility = (__bridge_retained void *)overlay;
        [root addSubview:overlay];
    }
    overlay.frame = root.bounds;
    /* Only engine nodes belong here. UIKit controls expose their own elements,
     * traits and activation. Synthesizing tab elements bypasses native state. */
    NSMutableArray *snapshot = [NSMutableArray array];
    for (int i = 0; i < app->node_count; i++) {
        KuiNodeRec *node = &app->nodes[i];
        if (!kui_accessibility_visible(app, i)) continue;
        if (kui_uikit_text_holds(app, node)) continue;
        BOOL disabled = NO;
        for (int ancestor = i; ancestor >= 0; ancestor = app->nodes[ancestor].parent)
            disabled |= app->nodes[ancestor].disabled;
        const char *label = kui_accessibility_name(app, i);
        if (label[0] == '\0' && node->msg == 0) continue;
        double visual[4] = {node->x, node->y, node->w, node->h};
        kui_transform_rect(node->transform, visual);
        CGRect frame = CGRectMake(visual[0], visual[1], visual[2], visual[3]);
        [snapshot addObject:@[[NSString stringWithUTF8String:label],
            @(traits_for(node, disabled)), @(node->msg),
            [NSValue valueWithCGRect:frame], [NSString stringWithUTF8String:node->key],
            [NSString stringWithUTF8String:kui_accessibility_value(app, i)],
            @(kui_node_identity(app, i))]];
    }
    if ([overlay.snapshot isEqualToArray:snapshot]) return;
    /* Retained elements from the previous tree cannot activate new content. */
    invalidate(overlay.accessibilityElements);
    NSMutableArray *elements = [NSMutableArray arrayWithCapacity:snapshot.count];
    for (NSArray *entry in snapshot) {
        KuiIosAccessibilityElement *element = [[KuiIosAccessibilityElement alloc]
            initWithAccessibilityContainer:overlay];
        element.app = app->handle;
        element.accessibilityLabel = entry[0];
        element.accessibilityTraits = [entry[1] unsignedLongLongValue];
        element.message = [entry[2] intValue];
        element.identity = [entry[6] unsignedLongLongValue];
        element.accessibilityFrameInContainerSpace = [entry[3] CGRectValue];
        element.accessibilityIdentifier = entry[4];
        if ([entry[5] length] > 0) element.accessibilityValue = entry[5];
        [elements addObject:element];
    }
    overlay.snapshot = snapshot;
    overlay.accessibilityElements = elements;
    UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, nil);
}

void kui_accessibility_say(KuiAppRec *app, const char *text, bool urgent) {
    (void)app;
    NSString *words = [NSString stringWithUTF8String:text];
    if (words == nil || !UIAccessibilityIsVoiceOverRunning()) return;
    /* A quiet message waits for what VoiceOver is saying. An alert comes in between. */
    NSAttributedString *said = [[NSAttributedString alloc] initWithString:words
        attributes:@{UIAccessibilitySpeechAttributeQueueAnnouncement: @(!urgent)}];
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, said);
}

bool kui_accessibility_mark_stale(KuiAppRec *app) {
    (void)app;
    return true;
}

void kui_accessibility_shutdown(KuiAppRec *app) {
    if (app == NULL || app->ios_accessibility == NULL) return;
    KuiIosAccessibilityOverlay *overlay = (__bridge_transfer KuiIosAccessibilityOverlay *)app->ios_accessibility;
    app->ios_accessibility = NULL;
    invalidate(overlay.accessibilityElements);
    overlay.accessibilityElements = @[];
    [overlay removeFromSuperview];
}
