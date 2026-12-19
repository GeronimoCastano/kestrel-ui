#import <Foundation/Foundation.h>
#import <LocalAuthentication/LocalAuthentication.h>
__asm__(".linker_option \"-framework\", \"LocalAuthentication\"");

#include "../internal.h"

int kui_biometry_platform_kind(void) {
    LAContext *context = [LAContext new];
    if (context.biometryType == LABiometryTypeFaceID) return KUI_BIOMETRY_FACE_ID;
    if (context.biometryType == LABiometryTypeTouchID) return KUI_BIOMETRY_TOUCH_ID;
    return KUI_BIOMETRY_NONE;
}

bool kui_biometry_platform_available(void) {
    LAContext *context = [LAContext new];
    NSError *error = nil;
    return [context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&error];
}

bool kui_biometry_platform_request(KuiApp handle, const char *reason) {
    LAContext *context = [LAContext new];
    NSError *error = nil;
    if (![context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&error]) {
        return false;
    }
    NSString *text = [NSString stringWithUTF8String:reason != NULL ? reason : "Authenticate"];
    [context evaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
            localizedReason:text
                      reply:^(BOOL success, NSError *authError) {
        int state = success ? KUI_BIOMETRY_SUCCESS : KUI_BIOMETRY_FAILED;
        NSString *message = authError.localizedDescription ?: @"";
        dispatch_async(dispatch_get_main_queue(), ^{
            kui_biometry_complete(handle, state, message.UTF8String);
        });
    }];
    return true;
}
