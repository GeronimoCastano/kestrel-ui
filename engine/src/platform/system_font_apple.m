#include <TargetConditionals.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif
#include "../internal.h"

/* The file CoreText draws the platform's system UI font from, the rounded design when rounded is set
 * and the platform has it. iOS keeps its system fonts where no fixed path names them, so text.c asks
 * here for the file instead of listing candidates. */
bool kui_platform_system_font_path(bool rounded, char *path, size_t path_capacity) {
    if (path == NULL || path_capacity == 0) return false;
    path[0] = '\0';
#if TARGET_OS_IPHONE
    UIFontDescriptor *descriptor = [UIFont systemFontOfSize:17.0].fontDescriptor;
    if (rounded) {
        UIFontDescriptor *design = [descriptor fontDescriptorWithDesign:UIFontDescriptorSystemDesignRounded];
        if (design != nil) descriptor = design;
    }
#else
    NSFontDescriptor *descriptor = [NSFont systemFontOfSize:17.0].fontDescriptor;
    if (rounded) {
        NSFontDescriptor *design = [descriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignRounded];
        if (design != nil) descriptor = design;
    }
#endif
    CTFontRef font = CTFontCreateWithFontDescriptor((__bridge CTFontDescriptorRef)descriptor, 17.0, NULL);
    if (font == NULL) return false;
    NSURL *url = (__bridge_transfer NSURL *)CTFontCopyAttribute(font, kCTFontURLAttribute);
    CFRelease(font);
    if (![url isKindOfClass:[NSURL class]] || !url.isFileURL) return false;
    const char *file = url.fileSystemRepresentation;
    if (file == NULL || strlen(file) >= path_capacity) return false;
    strcpy(path, file);
    return true;
}
