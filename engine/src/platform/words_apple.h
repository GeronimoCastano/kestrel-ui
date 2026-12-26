/* The engine's own words as an NSString. */
#ifndef KUI_WORDS_APPLE_H
#define KUI_WORDS_APPLE_H
#import <Foundation/Foundation.h>
#include "../internal.h"

static inline NSString *kui_said(NSString *english, NSString *app) {
    char out[512];
    kui_say(out, sizeof(out), english.UTF8String, app.UTF8String);
    NSString *said = [NSString stringWithUTF8String:out];
    return said != nil ? said : english;
}

#endif
