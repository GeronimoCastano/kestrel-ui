#include <TargetConditionals.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif
#include "../internal.h"

/* The file CoreText draws the platform's system UI font from, in the rounded or the serif design
 * where the platform has it. iOS keeps its system fonts where no fixed path names them, so text.c asks
 * here for the file instead of listing candidates. */
bool kui_platform_system_font_path(int design, char *path, size_t path_capacity) {
    if (path == NULL || path_capacity == 0) return false;
    path[0] = '\0';
#if TARGET_OS_IPHONE
    UIFontDescriptor *descriptor = [UIFont systemFontOfSize:17.0].fontDescriptor;
    if (design != KUI_DESIGN_PLAIN) {
        UIFontDescriptor *drawn = [descriptor fontDescriptorWithDesign:design == KUI_DESIGN_SERIF ? UIFontDescriptorSystemDesignSerif
                                                                                          : UIFontDescriptorSystemDesignRounded];
        if (drawn != nil) descriptor = drawn;
    }
#else
    NSFontDescriptor *descriptor = [NSFont systemFontOfSize:17.0].fontDescriptor;
    if (design != KUI_DESIGN_PLAIN) {
        NSFontDescriptor *drawn = [descriptor fontDescriptorWithDesign:design == KUI_DESIGN_SERIF ? NSFontDescriptorSystemDesignSerif
                                                                                          : NSFontDescriptorSystemDesignRounded];
        if (drawn != nil) descriptor = drawn;
    }
#endif
    CTFontRef font = CTFontCreateWithFontDescriptor((__bridge CTFontDescriptorRef)descriptor, 17.0, NULL);
    if (font == NULL) return false;
    NSURL *url = (__bridge_transfer NSURL *)CTFontCopyAttribute(font, kCTFontURLAttribute);
    CFRelease(font);
#if TARGET_OS_IPHONE
    /* iOS names no file for its rounded design. It keeps the file beside the others. */
    if (design == KUI_DESIGN_ROUNDED && url == nil) {
        char plain[1024];
        if (!kui_platform_system_font_path(KUI_DESIGN_PLAIN, plain, sizeof(plain))) return false;
        NSString *fonts = [NSString stringWithUTF8String:plain].stringByDeletingLastPathComponent.stringByDeletingLastPathComponent;
        url = [NSURL fileURLWithPath:[fonts stringByAppendingPathComponent:@"CoreUI/SFUIRounded.ttf"]];
        if (![NSFileManager.defaultManager isReadableFileAtPath:url.path]) return false;
    }
#endif
    if (![url isKindOfClass:[NSURL class]] || !url.isFileURL) return false;
    const char *file = url.fileSystemRepresentation;
    if (file == NULL || strlen(file) >= path_capacity) return false;
    strcpy(path, file);
    return true;
}

#if TARGET_OS_IPHONE
typedef UIImage KuiSymbolImage;
#else
typedef NSImage KuiSymbolImage;
#endif

/* "20:600:tv.fill" at `scale` times its size. */
static KuiSymbolImage *symbol_image(const char *symbol, double scale) {
    double points = 0.0;
    int css = 0, name = 0;
    if (sscanf(symbol, "%lf:%d:%n", &points, &css, &name) != 2 || name == 0 || !(points > 0.0)) return nil;
    NSString *title = [NSString stringWithUTF8String:symbol + name];
    if (title.length == 0) return nil;
    int step = css < 150 ? 0 : css < 250 ? 1 : css < 350 ? 2 : css < 450 ? 3 : css < 550 ? 4 : css < 650 ? 5 : css < 750 ? 6 : css < 850 ? 7 : 8;
#if TARGET_OS_IPHONE
    const UIImageSymbolWeight weights[] = {
        UIImageSymbolWeightUltraLight, UIImageSymbolWeightThin, UIImageSymbolWeightLight,
        UIImageSymbolWeightRegular, UIImageSymbolWeightMedium, UIImageSymbolWeightSemibold,
        UIImageSymbolWeightBold, UIImageSymbolWeightHeavy, UIImageSymbolWeightBlack,
    };
    return [[UIImage systemImageNamed:title
                    withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:points * scale weight:weights[step]]]
        imageWithTintColor:UIColor.whiteColor renderingMode:UIImageRenderingModeAlwaysOriginal];
#else
    const NSFontWeight weights[] = {
        NSFontWeightUltraLight, NSFontWeightThin, NSFontWeightLight, NSFontWeightRegular, NSFontWeightMedium,
        NSFontWeightSemibold, NSFontWeightBold, NSFontWeightHeavy, NSFontWeightBlack,
    };
    return [[NSImage imageWithSystemSymbolName:title accessibilityDescription:nil]
        imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:points * scale weight:weights[step]]];
#endif
}

bool kui_platform_symbol_size(const char *symbol, double *width, double *height) {
    *width = *height = 0.0;
    @autoreleasepool {
        KuiSymbolImage *image = symbol_image(symbol, 1.0);
        if (image == nil) return false;
        *width = image.size.width;
        *height = image.size.height;
    }
    return *width > 0.0 && *height > 0.0;
}

unsigned char *kui_platform_symbol_pixels(const char *symbol, int width, int height) {
    double w = 0.0, h = 0.0;
    if (width <= 0 || height <= 0 || width > 2048 || height > 2048 || !kui_platform_symbol_size(symbol, &w, &h)) return NULL;
    unsigned char *pixels = calloc((size_t)width * (size_t)height, 4);
    if (pixels == NULL) return NULL;
    @autoreleasepool {
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef context = CGBitmapContextCreate(pixels, (size_t)width, (size_t)height, 8, (size_t)width * 4, space,
                                                     (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
        CGColorSpaceRelease(space);
        if (context == NULL) {
            free(pixels);
            return NULL;
        }
        /* The symbol is asked for at the size it fills, so its edges are drawn for these pixels. */
        KuiSymbolImage *image = symbol_image(symbol, fmax(width / w, height / h));
        CGRect whole = CGRectMake(0, 0, width, height);
#if TARGET_OS_IPHONE
        CGContextTranslateCTM(context, 0, height);
        CGContextScaleCTM(context, 1, -1);
        UIGraphicsPushContext(context);
        [image drawInRect:whole];
        UIGraphicsPopContext();
#else
        NSGraphicsContext *before = NSGraphicsContext.currentContext;
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context flipped:NO];
        [image drawInRect:whole];
        NSGraphicsContext.currentContext = before;
#endif
        CGContextRelease(context);
    }
    /* Only the coverage counts: the image is tinted when it is drawn. */
    for (size_t i = 0; i < (size_t)width * (size_t)height * 4; i += 4) pixels[i] = pixels[i + 1] = pixels[i + 2] = 255;
    return pixels;
}
