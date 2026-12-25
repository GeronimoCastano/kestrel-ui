/* Apple's push service on iOS and macOS. */
#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>
#include "push.h"
#if defined(SDL_PLATFORM_IOS)
#import <UIKit/UIKit.h>
#define SYSTEM_APP UIApplication.sharedApplication
#define SystemApp UIApplication
#else
#import <AppKit/AppKit.h>
#define SYSTEM_APP NSApplication.sharedApplication
#define SystemApp NSApplication
#endif

/* An app that Xcode or a test signed gets addresses of Apple's test service, and its profile says so. An app from
 * the store has no profile. */
static const char *service(void) {
#if TARGET_OS_SIMULATOR
    return "apple-test";
#else
#if defined(SDL_PLATFORM_IOS)
    NSString *path = [NSBundle.mainBundle pathForResource:@"embedded" ofType:@"mobileprovision"];
#else
    NSString *path = [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"Contents/embedded.provisionprofile"];
#endif
    NSData *profile = path != nil ? [NSData dataWithContentsOfFile:path] : nil;
    NSString *text = profile != nil ? [[NSString alloc] initWithData:profile encoding:NSISOLatin1StringEncoding] : nil;
    NSRange key = [text rangeOfString:@"aps-environment</key>"];
    if (text == nil || key.location == NSNotFound) return "apple";
    NSUInteger from = NSMaxRange(key);
    NSRange value = [text rangeOfString:@"development" options:0 range:NSMakeRange(from, MIN((NSUInteger)60, text.length - from))];
    return value.location == NSNotFound ? "apple" : "apple-test";
#endif
}

static void registered(__unused id self, __unused SEL name, __unused SystemApp *app, NSData *token) {
    NSMutableString *hex = [NSMutableString stringWithCapacity:token.length * 2];
    const unsigned char *bytes = token.bytes;
    for (NSUInteger i = 0; i < token.length; i++) [hex appendFormat:@"%02x", bytes[i]];
    kui_push_tell(KUI_PUSH_ON, service(), hex.UTF8String, "");
}

static void failed(__unused id self, __unused SEL name, __unused SystemApp *app, NSError *error) {
    kui_push_tell(KUI_PUSH_FAILED, "", "", error.localizedDescription.UTF8String);
}

/* The system answers through the app's delegate, which is SDL's. It looks at launch at what the delegate can take, so
 * this runs before that. Only an app with kui.push has this file. */
__attribute__((constructor)) static void take_answers(void) {
#if defined(SDL_PLATFORM_IOS)
    Class delegate = NSClassFromString(@"SDLUIKitSceneDelegate");
#else
    Class delegate = NSClassFromString(@"SDL3AppDelegate");
#endif
    class_addMethod(delegate, @selector(application:didRegisterForRemoteNotificationsWithDeviceToken:), (IMP)registered, "v@:@@");
    class_addMethod(delegate, @selector(application:didFailToRegisterForRemoteNotificationsWithError:), (IMP)failed, "v@:@@");
}

static void enlist(void) {
    kui_push_tell(KUI_PUSH_ASKING, "", "", "");
    dispatch_async(dispatch_get_main_queue(), ^{ [SYSTEM_APP registerForRemoteNotifications]; });
}

bool kui_push_system_open(bool ask) {
    if (NSBundle.mainBundle.bundleIdentifier == nil) {
        if (ask) kui_push_tell(KUI_PUSH_FAILED, "", "", "Push messages need the packaged app.");
        return true;
    }
    UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
    if (ask) {
        UNAuthorizationOptions options = UNAuthorizationOptionAlert | UNAuthorizationOptionSound | UNAuthorizationOptionBadge;
        [center requestAuthorizationWithOptions:options completionHandler:^(BOOL granted, __unused NSError *error) {
            if (granted) enlist();
            else kui_push_tell(KUI_PUSH_REFUSED, "", "", "");
        }];
    } else {
        [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
            if (settings.authorizationStatus == UNAuthorizationStatusAuthorized) enlist();
            else if (settings.authorizationStatus == UNAuthorizationStatusDenied) kui_push_tell(KUI_PUSH_REFUSED, "", "", "");
        }];
    }
    return true;
}

void kui_push_system_close(void) {
    dispatch_async(dispatch_get_main_queue(), ^{ [SYSTEM_APP unregisterForRemoteNotifications]; });
}
