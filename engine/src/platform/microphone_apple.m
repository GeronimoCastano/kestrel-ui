#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
__asm__(".linker_option \"-framework\", \"AVFoundation\"");

#include "../internal.h"

int kui_microphone_permission(char *why, size_t size) {
    /* The system ends a packaged app that asks without a reason in its Info.plist. */
    NSBundle *bundle = NSBundle.mainBundle;
    if (bundle.bundleIdentifier != nil && [bundle objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"] == nil) {
        SDL_strlcpy(why, "Package the app with a reason for using the microphone, in APP_MICROPHONE or --microphone", size);
        return KUI_MICROPHONE_UNDECLARED;
    }
    switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]) {
    case AVAuthorizationStatusAuthorized: return KUI_MICROPHONE_ALLOWED;
    case AVAuthorizationStatusNotDetermined: return KUI_MICROPHONE_UNASKED;
    default: return KUI_MICROPHONE_REFUSED;
    }
}

void kui_microphone_ask(void) {
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL allowed) {
        dispatch_async(dispatch_get_main_queue(), ^{ kui_record_answer(allowed); });
    }];
}
