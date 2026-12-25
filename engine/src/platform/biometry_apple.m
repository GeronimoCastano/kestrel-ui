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

/* With the code of the device, or the password of a Mac, for a person whose finger or face does not work. */
bool kui_system_unlock(KuiAppRec *app, int id, const char *reason) {
    KuiApp handle = app->handle;
    LAContext *context = [LAContext new];
    NSError *problem = nil;
    if (![context canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:&problem]) {
        kui_system_error(app, problem.code == LAErrorPasscodeNotSet ? "Set a passcode on this device first."
                                                                    : problem.localizedDescription.UTF8String);
        return false;
    }
    [context evaluatePolicy:LAPolicyDeviceOwnerAuthentication
            localizedReason:[NSString stringWithUTF8String:reason]
                      reply:^(BOOL yes, NSError *error) {
        bool gave_up = error.code == LAErrorUserCancel || error.code == LAErrorSystemCancel || error.code == LAErrorAppCancel ||
                       error.code == LAErrorAuthenticationFailed || error.code == LAErrorUserFallback;
        if (yes) kui_answer_push(handle, id, KUI_ANSWER_GIVEN, "yes");
        else if (gave_up) kui_answer_push(handle, id, KUI_ANSWER_CLOSED, "");
        else kui_answer_push(handle, id, KUI_ANSWER_FAILED, error.localizedDescription.UTF8String);
    }];
    return true;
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
