#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>

__asm__(".linker_option \"-framework\", \"ImageIO\"");
__asm__(".linker_option \"-framework\", \"CoreGraphics\"");

#include "internal.h"
#include <stdlib.h>

/* ImageIO reads the formats that picture.c does not (HEIC, AVIF, TIFF and others the system knows)
 * into straight-alpha RGBA, turned the way the camera was held. It also downsamples while it decodes,
 * so a 48 pt avatar never allocates or filters a 640 px photo: no side is larger than max_side, and
 * 0 keeps the whole picture. */
unsigned char *kui_platform_decode_image_scaled(const char *path, int max_side, int *width, int *height) {
    *width = 0;
    *height = 0;
    if (path == NULL) return NULL;
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (source == NULL) return NULL;
        NSMutableDictionary *options = [@{
            (__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
            (__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform: @YES,
            /* The pixels go to a texture at once; ImageIO need not keep its own decoded copy. */
            (__bridge NSString *)kCGImageSourceShouldCache: @NO,
            (__bridge NSString *)kCGImageSourceShouldCacheImmediately: @NO,
        } mutableCopy];
        if (max_side > 0) options[(__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize] = @(max_side);
        CGImageRef image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
        CFRelease(source);
        if (image == NULL) return NULL;
        size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
        unsigned char *pixels = w > 0 && h > 0 && w < 16384 && h < 16384 ? calloc(w * h, 4) : NULL;
        if (pixels == NULL) {
            CGImageRelease(image);
            return NULL;
        }
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(pixels, w, h, 8, w * 4, space,
                                                     kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(space);
        if (context == NULL) {
            free(pixels);
            CGImageRelease(image);
            return NULL;
        }
        CGContextDrawImage(context, CGRectMake(0, 0, (CGFloat)w, (CGFloat)h), image);
        CGContextRelease(context);
        CGImageRelease(image);
        for (size_t i = 0; i < w * h; i++) {
            unsigned char *p = pixels + i * 4;
            if (p[3] != 0 && p[3] != 255) {
                p[0] = (unsigned char)((p[0] * 255 + p[3] / 2) / p[3]);
                p[1] = (unsigned char)((p[1] * 255 + p[3] / 2) / p[3]);
                p[2] = (unsigned char)((p[2] * 255 + p[3] / 2) / p[3]);
            }
        }
        *width = (int)w;
        *height = (int)h;
        return pixels;
    }
}

unsigned char *kui_platform_decode_image(const char *path, int *width, int *height) {
    return kui_platform_decode_image_scaled(path, 0, width, height);
}

bool kui_platform_image_size(const char *path, int *width, int *height) {
    *width = 0;
    *height = 0;
    if (path == NULL) return false;
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (source == NULL) return false;
        NSDictionary *facts = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
        CFRelease(source);
        int w = [facts[(__bridge NSString *)kCGImagePropertyPixelWidth] intValue];
        int h = [facts[(__bridge NSString *)kCGImagePropertyPixelHeight] intValue];
        if (w <= 0 || h <= 0) return false;
        bool sideways = [facts[(__bridge NSString *)kCGImagePropertyOrientation] intValue] >= 5;
        *width = sideways ? h : w;
        *height = sideways ? w : h;
        return true;
    }
}
