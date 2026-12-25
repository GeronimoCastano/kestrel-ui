/* The web view on Apple platforms: a WKWebView above the drawing of the app. */
#include "web.h"

#import <QuartzCore/QuartzCore.h>
#import <TargetConditionals.h>
#import <WebKit/WebKit.h>
#include <dlfcn.h>
#include <stdlib.h>
#if TARGET_OS_OSX
#import <Cocoa/Cocoa.h>
typedef NSView HostView;
#else
#import <UIKit/UIKit.h>
typedef UIView HostView;
#endif

/* The visible part of the page. It cuts the page at its corners and at a scroll container's edge. */
@interface KuiWebFrame : HostView
@end

@implementation KuiWebFrame
#if TARGET_OS_OSX
- (BOOL)isFlipped { return YES; }

/* The Edit menu of the app may hold the app's own copy and paste, so the page takes these first. */
- (BOOL)performKeyEquivalent:(NSEvent *)event {
    NSResponder *at = self.window.firstResponder;
    if (![at isKindOfClass:[NSView class]] || ![(NSView *)at isDescendantOf:self]) return [super performKeyEquivalent:event];
    NSEventModifierFlags held = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl |
                                                       NSEventModifierFlagOption | NSEventModifierFlagShift);
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    SEL action = NULL;
    if (held == NSEventModifierFlagCommand) {
        action = [key isEqualToString:@"c"] ? @selector(copy:) : [key isEqualToString:@"v"] ? @selector(paste:)
               : [key isEqualToString:@"x"] ? @selector(cut:) : [key isEqualToString:@"a"] ? @selector(selectAll:)
               : [key isEqualToString:@"z"] ? NSSelectorFromString(@"undo:") : NULL;
    } else if (held == (NSEventModifierFlagCommand | NSEventModifierFlagShift) && [key isEqualToString:@"z"]) {
        action = NSSelectorFromString(@"redo:");
    }
    if (action != NULL && [NSApp sendAction:action to:nil from:self]) return YES;
    return [super performKeyEquivalent:event];
}
#else
/* The keys of a real keyboard type once every view above has let them pass, and the app's view keeps them. */
- (UIResponder *)beyond { return self.superview.nextResponder; }
- (void)pressesBegan:(NSSet<UIPress *> *)keys withEvent:(UIPressesEvent *)event { [self.beyond pressesBegan:keys withEvent:event]; }
- (void)pressesChanged:(NSSet<UIPress *> *)keys withEvent:(UIPressesEvent *)event { [self.beyond pressesChanged:keys withEvent:event]; }
- (void)pressesEnded:(NSSet<UIPress *> *)keys withEvent:(UIPressesEvent *)event { [self.beyond pressesEnded:keys withEvent:event]; }
- (void)pressesCancelled:(NSSet<UIPress *> *)keys withEvent:(UIPressesEvent *)event { [self.beyond pressesCancelled:keys withEvent:event]; }
#endif
@end

@interface KuiWebPage : NSObject <WKNavigationDelegate, WKUIDelegate> {
  @public
    KuiWebNow now;
}
@property(nonatomic) int page;
@property(nonatomic, copy) NSString *sites;
@property(nonatomic) BOOL asked; /* the app chose this address, and it has not arrived */
@property(nonatomic, strong) KuiWebFrame *frame;
@property(nonatomic, strong) WKWebView *view;
@end

static void copy_text(char *to, size_t size, NSString *text) { SDL_strlcpy(to, text.UTF8String ?: "", size); }

@implementation KuiWebPage
- (void)tell {
    now.back = self.view.canGoBack;
    now.forward = self.view.canGoForward;
    copy_text(now.title, sizeof(now.title), self.view.title);
    NSString *address = self.view.URL.absoluteString;
    if ([address hasPrefix:@"about:"]) address = @"";
    if (address != nil) copy_text(now.address, sizeof(now.address), address);
    kui_web_tell(self.page, &now);
}

- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    (void)path; (void)object; (void)change; (void)context;
    [self tell];
}

- (void)fail:(NSString *)why {
    now.state = KUI_WEB_FAILED;
    copy_text(now.problem, sizeof(now.problem), why);
    [self tell];
}

- (void)webView:(WKWebView *)view decidePolicyForNavigationAction:(WKNavigationAction *)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    (void)view;
    NSString *address = action.request.URL.absoluteString ?: @"";
    /* A frame inside the page follows the page's own rules. */
    if (action.targetFrame != nil && !action.targetFrame.isMainFrame) { decide(WKNavigationActionPolicyAllow); return; }
    bool opens = false;
    if (kui_web_stays(self.sites.UTF8String, address.UTF8String, &opens)) {
        if (action.targetFrame == nil) { decide(WKNavigationActionPolicyCancel); [self.view loadRequest:action.request]; }
        else decide(WKNavigationActionPolicyAllow);
        return;
    }
    decide(WKNavigationActionPolicyCancel);
    /* Only a click opens the browser: a page must not do that by itself. */
    if (opens && action.navigationType == WKNavigationTypeLinkActivated) kui_web_leave(address.UTF8String);
    else if (self.asked) [self fail:[NSString stringWithFormat:@"The page went on to %@, which is not among its sites",
                                     action.request.URL.host ?: @"another address"]];
}

- (void)webView:(WKWebView *)view decidePolicyForNavigationResponse:(WKNavigationResponse *)response
    decisionHandler:(void (^)(WKNavigationResponsePolicy))decide {
    (void)view;
    if (response.canShowMIMEType) { decide(WKNavigationResponsePolicyAllow); return; }
    decide(WKNavigationResponsePolicyCancel);
    /* A file to download is for the person's browser, which has a place for it. */
    if (response.isForMainFrame && [response.response.URL.scheme isEqualToString:@"https"])
        kui_web_leave(response.response.URL.absoluteString.UTF8String);
}

- (void)webView:(WKWebView *)view didStartProvisionalNavigation:(WKNavigation *)navigation {
    (void)view; (void)navigation;
    now.state = KUI_WEB_LOADING;
    now.problem[0] = '\0';
    [self tell];
}

- (void)webView:(WKWebView *)view didCommitNavigation:(WKNavigation *)navigation {
    (void)view; (void)navigation;
    now.drawn = true;
    self.asked = NO;
    [self tell];
}

- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)navigation {
    (void)view; (void)navigation;
    now.state = KUI_WEB_READY;
    [self tell];
}

- (void)stopped:(NSError *)error {
    /* Another page took over, or this file refused the address and has said so. */
    if ([error.domain isEqualToString:NSURLErrorDomain] && error.code == NSURLErrorCancelled) return;
    if (error.code == 102 && now.state != KUI_WEB_LOADING) return;
    if (error.code == 102) { now.state = KUI_WEB_READY; self.asked = NO; [self tell]; return; }
    self.asked = NO;
    [self fail:error.localizedDescription];
}

- (void)webView:(WKWebView *)view didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error {
    (void)view; (void)navigation;
    [self stopped:error];
}

- (void)webView:(WKWebView *)view didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error {
    (void)view; (void)navigation;
    [self stopped:error];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)view {
    (void)view;
    [self fail:@"The page stopped working"];
}

/* The app has no way to ask on behalf of a page, so a page gets neither camera nor microphone. */
- (void)webView:(WKWebView *)view requestMediaCapturePermissionForOrigin:(WKSecurityOrigin *)origin
    initiatedByFrame:(WKFrameInfo *)frame type:(WKMediaCaptureType)type
    decisionHandler:(void (^)(WKPermissionDecision))decide API_AVAILABLE(macos(12.0), ios(15.0)) {
    (void)view; (void)origin; (void)frame; (void)type;
    decide(WKPermissionDecisionDeny);
}

#if TARGET_OS_OSX
- (void)webView:(WKWebView *)view runOpenPanelWithParameters:(WKOpenPanelParameters *)parameters
    initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(NSArray<NSURL *> *))done {
    (void)frame;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.allowsMultipleSelection = parameters.allowsMultipleSelection;
    panel.canChooseDirectories = parameters.allowsDirectories;
    [panel beginSheetModalForWindow:view.window completionHandler:^(NSModalResponse answer) {
        done(answer == NSModalResponseOK ? panel.URLs : nil);
    }];
}
#endif
@end

static HostView *host_of(KuiAppRec *app) {
    if (app->window == NULL) return nil;
#if TARGET_OS_OSX
    NSWindow *window = (__bridge NSWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    return window.contentView;
#else
    UIWindow *window = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(app->window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    return window.rootViewController.view;
#endif
}

static NSString *const watched[] = {@"title", @"URL", @"canGoBack", @"canGoForward"};

void *kui_web_system_open(KuiAppRec *app, const KuiWebStart *start, char *problem, size_t size) {
    /* An app without a page never loads WebKit. */
    static bool loaded;
    if (!loaded) loaded = dlopen("/System/Library/Frameworks/WebKit.framework/WebKit", RTLD_LAZY) != NULL;
    HostView *host = host_of(app);
    Class view_class = NSClassFromString(@"WKWebView"), settings_class = NSClassFromString(@"WKWebViewConfiguration");
    if (!loaded || view_class == Nil || settings_class == Nil) { SDL_strlcpy(problem, "This system has no web view", size); return NULL; }
    if (host == nil) { SDL_strlcpy(problem, "A page needs a window", size); return NULL; }
    WKWebViewConfiguration *settings = [settings_class new];
    if (!start->remembers) settings.websiteDataStore = [NSClassFromString(@"WKWebsiteDataStore") nonPersistentDataStore];
    if (@available(macOS 11.0, iOS 14.0, *)) settings.defaultWebpagePreferences.allowsContentJavaScript = start->scripts;
    settings.preferences.javaScriptCanOpenWindowsAutomatically = NO;
#if !TARGET_OS_OSX
    settings.allowsInlineMediaPlayback = YES;
#endif
    KuiWebPage *page = [KuiWebPage new];
    page.page = start->id;
    page.sites = [NSString stringWithUTF8String:start->sites] ?: @"";
    page->now.state = KUI_WEB_LOADING;
    page.frame = [[KuiWebFrame alloc] initWithFrame:CGRectZero];
    page.view = [[view_class alloc] initWithFrame:CGRectMake(0, 0, 320, 240) configuration:settings];
    page.view.navigationDelegate = page;
    page.view.UIDelegate = page;
#if TARGET_OS_OSX
    page.frame.wantsLayer = YES;
    page.frame.layer.masksToBounds = YES;
#else
    page.frame.clipsToBounds = YES;
#endif
    page.frame.accessibilityIdentifier = [NSString stringWithFormat:@"kestrel.native.web.%d", start->id];
    page.frame.hidden = YES;
    [page.frame addSubview:page.view];
    [host addSubview:page.frame];
    for (int i = 0; i < 4; i++) [page.view addObserver:page forKeyPath:watched[i] options:0 context:NULL];
    return (__bridge_retained void *)page;
}

void kui_web_system_close(void *web) {
    KuiWebPage *page = (__bridge_transfer KuiWebPage *)web;
    for (int i = 0; i < 4; i++) [page.view removeObserver:page forKeyPath:watched[i]];
    kui_web_system_blur((__bridge void *)page);
    page.view.navigationDelegate = nil;
    page.view.UIDelegate = nil;
    [page.view stopLoading];
    [page.frame removeFromSuperview];
}

void kui_web_system_go(void *web, const char *address) {
    KuiWebPage *page = (__bridge KuiWebPage *)web;
    kui_web_begins(&page->now);
    NSString *text = [NSString stringWithUTF8String:address];
    NSURL *url = text != nil ? [NSURL URLWithString:text] : nil;
    if (url == nil) { [page fail:@"The address is not valid"]; return; }
    page.asked = YES;
    [page.view loadRequest:[NSURLRequest requestWithURL:url]];
}

void kui_web_system_show(void *web, const char *html) {
    KuiWebPage *page = (__bridge KuiWebPage *)web;
    kui_web_begins(&page->now);
    page.asked = YES;
    [page.view loadHTMLString:[NSString stringWithUTF8String:html] ?: @"" baseURL:nil];
}

void kui_web_system_move(void *web, int step) {
    KuiWebPage *page = (__bridge KuiWebPage *)web;
    if (step < 0) [page.view goBack];
    else if (step > 0) [page.view goForward];
    else [page.view reload];
}

void kui_web_system_place(void *web, const KuiWebPlace *place) {
    KuiWebPage *page = (__bridge KuiWebPage *)web;
    page.frame.hidden = !place->shown;
    if (!place->shown) { if (kui_web_system_focused(web)) kui_web_system_blur(web); return; }
    CGRect part = CGRectMake(place->part[0], place->part[1], place->part[2], place->part[3]);
#if TARGET_OS_OSX
    NSView *host = page.frame.superview;
    if (!host.isFlipped) part.origin.y = host.bounds.size.height - part.origin.y - part.size.height;
#endif
    CGRect box = CGRectMake(place->box[0] - place->part[0], place->box[1] - place->part[1], place->box[2], place->box[3]);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (!CGRectEqualToRect(page.frame.frame, part)) page.frame.frame = part;
    if (!CGRectEqualToRect(page.view.frame, box)) page.view.frame = box;
    /* A page cut by a scroll container keeps square corners there. */
    page.frame.layer.cornerRadius = CGSizeEqualToSize(part.size, box.size) ? place->radius : 0;
    [CATransaction commit];
}

void kui_web_system_shoot(void *web) {
    KuiWebPage *page = (__bridge KuiWebPage *)web;
    int number = page.page;
    [page.view takeSnapshotWithConfiguration:nil completionHandler:^(id image, NSError *error) {
        (void)error;
        if (image == nil) return;
#if TARGET_OS_OSX
        CGImageRef picture = [(NSImage *)image CGImageForProposedRect:NULL context:nil hints:nil];
#else
        CGImageRef picture = [(UIImage *)image CGImage];
#endif
        size_t width = CGImageGetWidth(picture), height = CGImageGetHeight(picture);
        if (width == 0 || height == 0) return;
        unsigned char *pixels = calloc(height, width * 4);
        CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef into = pixels == NULL ? NULL : CGBitmapContextCreate(pixels, width, height, 8, width * 4, colors,
            (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        if (into != NULL) {
            CGContextDrawImage(into, CGRectMake(0, 0, width, height), picture);
            kui_web_shot(number, (int)width, (int)height, width * 4, true, pixels);
            CGContextRelease(into);
        }
        CGColorSpaceRelease(colors);
        free(pixels);
    }];
}

#if !TARGET_OS_OSX
static bool holds_keyboard(UIView *view) {
    if (view.isFirstResponder) return true;
    for (UIView *inside in view.subviews) if (holds_keyboard(inside)) return true;
    return false;
}
#endif

bool kui_web_system_focused(void *web) {
#if TARGET_OS_OSX
    KuiWebPage *page = (__bridge KuiWebPage *)web;
    NSResponder *at = page.frame.window.firstResponder;
    return [at isKindOfClass:[NSView class]] && [(NSView *)at isDescendantOf:page.frame];
#else
    return holds_keyboard(((__bridge KuiWebPage *)web).view);
#endif
}

void kui_web_system_blur(void *web) {
    KuiWebPage *page = (__bridge KuiWebPage *)web;
#if TARGET_OS_OSX
    if (kui_web_system_focused(web)) [page.frame.window makeFirstResponder:page.frame.superview];
#else
    [page.view endEditing:YES];
#endif
}
