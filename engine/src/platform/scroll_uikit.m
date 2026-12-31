/* Native scrolling on iOS. UIKit's own UIScrollView sits over each scroll node the app asks for,
 * transparent, and moves with the system's physics: finger tracking, deceleration, bounce,
 * scroll-to-top and the scroll indicators, exactly as in any other iOS app. The engine still draws
 * the content; each frame it reads the scroll view's offset into the node.
 *
 * The scroll view takes no touches itself. Its pan gesture recognizer moves to the app's view, as
 * Apple shows for scroll views that drive custom drawing, and starts only where the node is the
 * innermost native region under the finger, so taps and other gestures still reach the app. */
#import <UIKit/UIKit.h>
#include "../internal.h"
#include <SDL3/SDL.h>
#include <math.h>

/* Offsets UIKit produced, with when it produced them. A frame does not show whatever offset is
 * newest when it happens to read it: UIKit's tick and the frame's run in either order within a
 * refresh, so the newest value was sometimes one tick old and the content moved unevenly while
 * the scroll indicator moved smoothly. Instead every frame shows the offset at the same point
 * before its presentation time, interpolated between these samples. */
#define KUI_SCROLL_SAMPLES 6

/* KUI_FRAME_LOG traces UIKit's offsets and each frame's read; KUI_SCROLL_LIVE=1 reads the newest
 * offset instead, as before, for comparison. Read once. */
static int scroll_env(const char *name, int *cache) {
    if (*cache < 0) *cache = getenv(name) != NULL;
    return *cache;
}
static int frame_log = -1, scroll_live = -1;

@interface KuiTouchScrollRegion : UIScrollView <UIScrollViewDelegate>
@property(nonatomic) KuiAppRec *app;
@property(nonatomic, copy) NSString *key;
@property(nonatomic) BOOL requested;
@property(nonatomic) BOOL pushing;
@property(nonatomic) BOOL wakePending;
@property(nonatomic) double reported;
@property(nonatomic) BOOL hasPush;
@property(nonatomic) double push;
@property(nonatomic) int nodeIndex;
@property(nonatomic) int sampleCount;
@end

static int touch_region_at(KuiAppRec *app, CGPoint kui);

@implementation KuiTouchScrollRegion {
    double sampleTime[KUI_SCROLL_SAMPLES];
    double sampleY[KUI_SCROLL_SAMPLES];
}

/* Records the current offset. A jump the engine made starts the history again. */
- (void)recordSample:(BOOL)restart {
    double now = CACurrentMediaTime();
    double y = self.contentOffset.y;
    if (restart) self.sampleCount = 0;
    int n = self.sampleCount;
    if (n > 0 && sampleY[n - 1] == y) return;
    if (n == KUI_SCROLL_SAMPLES) {
        memmove(sampleTime, sampleTime + 1, sizeof(double) * (KUI_SCROLL_SAMPLES - 1));
        memmove(sampleY, sampleY + 1, sizeof(double) * (KUI_SCROLL_SAMPLES - 1));
        n--;
    }
    sampleTime[n] = now;
    sampleY[n] = y;
    self.sampleCount = n + 1;
}

/* The offset at time t: interpolated between the samples around it, carried on along the last
 * two samples' velocity for at most a quarter of their spacing past the newest, and otherwise
 * the newest offset. */
- (double)offsetAt:(double)t {
    int n = self.sampleCount;
    double live = self.contentOffset.y;
    if (n == 0 || sampleY[n - 1] != live || t <= 0.0) return live;
    if (t <= sampleTime[0]) return sampleY[0];
    for (int i = 1; i < n; i++) {
        if (t <= sampleTime[i]) {
            double span = sampleTime[i] - sampleTime[i - 1];
            double f = span > 0.0 ? (t - sampleTime[i - 1]) / span : 1.0;
            return sampleY[i - 1] + (sampleY[i] - sampleY[i - 1]) * f;
        }
    }
    if (n >= 2 && (self.tracking || self.decelerating)) {
        double span = sampleTime[n - 1] - sampleTime[n - 2];
        double ahead = t - sampleTime[n - 1];
        if (span > 0.0 && ahead < span * 0.25)
            return sampleY[n - 1] + (sampleY[n - 1] - sampleY[n - 2]) * ahead / span;
    }
    return sampleY[n - 1];
}
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)recognizer {
    if (recognizer == self.panGestureRecognizer) {
        if (self.hidden || self.app == NULL || recognizer.view == nil) return NO;
        CGPoint point = [recognizer locationInView:recognizer.view];
        if (touch_region_at(self.app, point) != self.nodeIndex) return NO;
        /* A sheet takes a pull that finds this list at its top. */
        CGPoint speed = [self.panGestureRecognizer velocityInView:recognizer.view];
        if (speed.y > fabs(speed.x) && kui_finger_pulls(self.app, point.x, point.y)) return NO;
    }
    return [super gestureRecognizerShouldBegin:recognizer];
}

- (void)scrollViewDidScroll:(UIScrollView *)view {
    (void)view;
    [self recordSample:self.pushing];
    if (scroll_env("KUI_FRAME_LOG", &frame_log))
        fprintf(stderr, "uikit %.3f t %.4f\n", self.contentOffset.y, CACurrentMediaTime());
    if (self.pushing || self.app == NULL || self.wakePending) return;
    self.wakePending = YES;
    kui_wake(self.app->handle);
}
@end

static NSMutableDictionary<NSString *, KuiTouchScrollRegion *> *touch_table(KuiAppRec *app, BOOL create) {
    if (app == NULL) return nil;
    if (app->native_scrolls == NULL && create)
        app->native_scrolls = (__bridge_retained void *)[NSMutableDictionary dictionary];
    return (__bridge NSMutableDictionary<NSString *, KuiTouchScrollRegion *> *)app->native_scrolls;
}

/* The app's drawing view: the root view controller's view, which SDL's Metal view fills. */
static UIView *touch_host(KuiAppRec *app) {
    if (app == NULL || app->window == NULL) return nil;
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    return window.rootViewController.view;
}

static int touch_region_at(KuiAppRec *app, CGPoint kui) {
    NSMutableDictionary<NSString *, KuiTouchScrollRegion *> *table = touch_table(app, NO);
    if (table == nil) return -1;
    int hit = kui_hover_test(app, kui.x, kui.y);
    for (int i = hit; i >= 0 && i < app->node_count; i = app->nodes[i].parent) {
        if (app->nodes[i].kind != KUI_SCROLL) continue;
        KuiTouchScrollRegion *region = table[[NSString stringWithUTF8String:app->nodes[i].key]];
        if (region != nil && region.nodeIndex == i) return i;
    }
    return -1;
}

static int touch_node(KuiAppRec *app, NSString *key) {
    KuiNode handle = kui_node_find(app->handle, key.UTF8String);
    int index = handle ? (int)(handle & 0xffffffffLL) - 1 : -1;
    if (index < 0 || index >= app->node_count || !app->nodes[index].used) return -1;
    return app->nodes[index].kind == KUI_SCROLL ? index : -1;
}

bool kui_native_platform_scroll(KuiAppRec *app, const char *key, int flags) {
    UIView *host = touch_host(app);
    if (host == nil || key == NULL || key[0] == '\0') return false;
    NSString *name = [NSString stringWithUTF8String:key];
    NSMutableDictionary<NSString *, KuiTouchScrollRegion *> *table = touch_table(app, YES);
    KuiTouchScrollRegion *region = table[name];
    if (region == nil) {
        region = [[KuiTouchScrollRegion alloc] initWithFrame:CGRectZero];
        region.key = name;
        region.nodeIndex = -1;
        region.delegate = region;
        region.backgroundColor = UIColor.clearColor;
        region.opaque = NO;
        region.alwaysBounceVertical = YES;
        region.showsHorizontalScrollIndicator = NO;
        region.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        /* The view shows only its indicators: touches go to the app's view beneath, where the
         * scroll view's pan recognizer now lives. */
        region.userInteractionEnabled = NO;
        region.hidden = YES;
        [host addSubview:region];
        [host addGestureRecognizer:region.panGestureRecognizer];
        table[name] = region;
    }
    region.app = app;
    region.requested = YES;
    region.showsVerticalScrollIndicator = (flags & KUI_NATIVE_SCROLL_INDICATOR) != 0;
    region.bounces = (flags & KUI_NATIVE_SCROLL_NO_BOUNCE) == 0;
    region.alwaysBounceVertical = region.bounces;
    region.reported = region.contentOffset.y;
    return true;
}

bool kui_native_platform_scroll_offset(KuiAppRec *app, const char *key, double *y) {
    if (key == NULL) return false;
    KuiTouchScrollRegion *region = touch_table(app, NO)[[NSString stringWithUTF8String:key]];
    if (region == nil) return false;
    double live = region.contentOffset.y;
    double at = scroll_env("KUI_SCROLL_LIVE", &scroll_live) ? 0.0 : kui_uikit_frame_sample_time();
    region.reported = [region offsetAt:at];
    if (scroll_env("KUI_FRAME_LOG", &frame_log))
        fprintf(stderr, "scroll %s %.3f live %.3f at %.4f now %.4f\n", key, region.reported, live, at, CACurrentMediaTime());
    /* Until the shown offset catches up with UIKit's, another frame follows. */
    if (fabs(region.reported - live) > 0.01) kui_wake(app->handle);
    *y = region.reported;
    return true;
}

bool kui_native_platform_scroll_has(KuiAppRec *app, int index) {
    KuiTouchScrollRegion *region = touch_table(app, NO)[[NSString stringWithUTF8String:app->nodes[index].key]];
    return region != nil && region.nodeIndex == index;
}

void kui_native_platform_scroll_prelayout(KuiAppRec *app) {
    for (KuiTouchScrollRegion *region in touch_table(app, NO).allValues) {
        region.wakePending = NO;
        if (!region.requested) continue;
        int index = touch_node(app, region.key);
        if (index < 0) continue;
        KuiNodeRec *node = &app->nodes[index];
        /* An offset the app did not read back is one it chose: the scroll view moves there. */
        if (fabs(node->style.scroll_y - region.reported) > 0.25) {
            region.hasPush = YES;
            region.push = node->style.scroll_y;
        }
    }
}

void kui_native_platform_scroll_sync(KuiAppRec *app) {
    UIView *host = touch_host(app);
    NSMutableDictionary<NSString *, KuiTouchScrollRegion *> *table = touch_table(app, NO);
    if (host == nil || table == nil) return;
    NSMutableArray<NSString *> *gone = [NSMutableArray array];
    for (NSString *name in table) {
        KuiTouchScrollRegion *region = table[name];
        int index = region.requested ? touch_node(app, name) : -1;
        BOOL shown = index >= 0;
        for (int i = index; i >= 0 && shown; i = app->nodes[i].parent) {
            KuiNodeRec *ancestor = &app->nodes[i];
            if (ancestor->hidden || ancestor->inert || ancestor->style.opacity <= 0.0) shown = NO;
        }
        if (shown) {
            KuiNodeRec *node = &app->nodes[index];
            region.nodeIndex = index;
            double offset = node->style.scroll_y;
            double content = node->h;
            for (int child = node->first_child; child >= 0; child = app->nodes[child].next_sibling) {
                KuiNodeRec *item = &app->nodes[child];
                if (!item->used) continue;
                double bottom = item->y + offset - node->y + item->h + item->style.margin[3] + node->style.padding[3];
                if (bottom > content) content = bottom;
            }
            region.pushing = YES;
            double before = region.contentOffset.y;
            CGRect frame = CGRectMake(node->x, node->y, node->w, node->h);
            BOOL resized = !CGSizeEqualToSize(region.bounds.size, frame.size);
            if (!CGRectEqualToRect(region.frame, frame)) region.frame = frame;
            CGSize size = CGSizeMake(node->w, content);
            BOOL contentChanged = !CGSizeEqualToSize(region.contentSize, size);
            if (contentChanged) region.contentSize = size;
            // A taller window can eliminate the scroll range. UIKit may
            // retain the old offset, or clamp it while callbacks are muted.
            if ((resized || contentChanged) && !region.tracking && !region.decelerating) {
                double limit = fmax(0.0, content - node->h);
                double y = region.contentOffset.y;
                if (y < 0 || y > limit)
                    [region setContentOffset:CGPointMake(0, fmin(fmax(y, 0), limit)) animated:NO];
            }
            if (region.hasPush) {
                double limit = fmax(0.0, content - node->h);
                double target = fmin(fmax(region.push, 0.0), limit);
                /* A finger on the content wins over a position the app set. */
                if (!region.tracking && !region.decelerating)
                    [region setContentOffset:CGPointMake(0, target) animated:NO];
                region.hasPush = NO;
            }
            /* The app keeps the offset it read unless the engine just moved the scroll view. */
            if (fabs(region.contentOffset.y - before) > 0.01) region.reported = region.contentOffset.y;
            region.pushing = NO;
            if ((resized || contentChanged) && fabs(region.reported - offset) > 0.25)
                kui_wake(app->handle);
        } else {
            region.nodeIndex = -1;
            if (!region.requested) [gone addObject:name];
        }
        region.hidden = !shown;
        region.panGestureRecognizer.enabled = shown;
        region.requested = NO;
    }
    for (NSString *name in gone) {
        KuiTouchScrollRegion *region = table[name];
        region.app = NULL;
        [region.panGestureRecognizer.view removeGestureRecognizer:region.panGestureRecognizer];
        [region removeFromSuperview];
        [table removeObjectForKey:name];
    }
}

void kui_native_platform_scroll_clear(KuiAppRec *app) {
    if (app == NULL || app->native_scrolls == NULL) return;
    NSMutableDictionary<NSString *, KuiTouchScrollRegion *> *table = (__bridge_transfer id)app->native_scrolls;
    app->native_scrolls = NULL;
    for (KuiTouchScrollRegion *region in table.allValues) {
        region.app = NULL;
        region.delegate = nil;
        [region.panGestureRecognizer.view removeGestureRecognizer:region.panGestureRecognizer];
        [region removeFromSuperview];
    }
}
