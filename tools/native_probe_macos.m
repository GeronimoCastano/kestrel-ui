#import <Foundation/Foundation.h>
#import <LocalAuthentication/LocalAuthentication.h>
#include <stdio.h>

// Read-only SDK probe. This does not evaluate a policy or show an auth prompt.
int main(void) {
    @autoreleasepool {
        LAContext *context = [LAContext new];
        context.interactionNotAllowed = YES;
        NSError *error = nil;
        BOOL available = [context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&error];
        NSString *type = @"none";
        if (context.biometryType == LABiometryTypeTouchID) type = @"touch_id";
        else if (context.biometryType == LABiometryTypeFaceID) type = @"face_id";
        NSDictionary *result = @{
            @"platform": @"macos", @"api": @"LocalAuthentication.LAContext",
            @"scope": @"availability_probe_only_no_framework_binding",
            @"policy": @"biometrics_only", @"available_now": @(available),
            @"biometry_type": type, @"error_code": @(error.code),
            @"error_domain": error.domain ?: @"", @"prompt_shown": @NO,
        };
        NSData *data = [NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nil];
        fwrite(data.bytes, 1, data.length, stdout);
        putchar('\n');
    }
    return 0;
}
