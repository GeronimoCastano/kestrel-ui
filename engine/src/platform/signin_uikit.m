/* Apple's sheet for signing in on a web page. It shares Safari's sign-ins, shows the person which
 * site asks, and gives the last address to this app only. */
#import <AuthenticationServices/AuthenticationServices.h>
#import <UIKit/UIKit.h>
#include "../internal.h"
#include "../net/http.h"
__asm__(".linker_option \"-framework\", \"AuthenticationServices\"");

@interface KuiSignIn : NSObject <ASWebAuthenticationPresentationContextProviding>
@end

@implementation KuiSignIn
- (ASPresentationAnchor)presentationAnchorForWebAuthenticationSession:(ASWebAuthenticationSession *)session {
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class]) continue;
        for (UIWindow *window in ((UIWindowScene *)scene).windows)
            if (window.isKeyWindow) return window;
    }
    return [UIWindow new];
}
@end

/* The session ends when nothing holds it. */
static ASWebAuthenticationSession *g_session;
static KuiSignIn *g_anchor;

bool kui_signin_sheet(KuiApp app, const char *url, const char *scheme) {
    NSURL *address = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
    NSString *link = [NSString stringWithUTF8String:scheme];
    if (address == nil || link.length == 0) return false;
    if (g_anchor == nil) g_anchor = [KuiSignIn new];
    [g_session cancel];
    ASWebAuthenticationSession *session = [[ASWebAuthenticationSession alloc]
              initWithURL:address
        callbackURLScheme:link
        completionHandler:^(NSURL *back, NSError *error) {
            NSString *text = back.absoluteString;
            if (text == nil) {
                bool closed = error.code == ASWebAuthenticationSessionErrorCodeCanceledLogin;
                text = [NSString stringWithFormat:@"%@://signin?error=%@", link, closed ? @"closed" : @"failed"];
            }
            kui_open_push(app, text.UTF8String);
        }];
    session.presentationContextProvider = g_anchor;
    g_session = session;
    return [session start];
}
