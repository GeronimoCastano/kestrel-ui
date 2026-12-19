#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>

__asm__(".linker_option \"-framework\", \"ImageIO\"");
__asm__(".linker_option \"-framework\", \"CoreGraphics\"");

#include "internal.h"
#include <stdlib.h>

/* The formats stb_image does not read (WebP, HEIC, AVIF, TIFF and others the system knows),
 * decoded by ImageIO into straight-alpha RGBA. Some artwork arrives as WebP, so a cover has to load from any of the formats the system knows. */
/* Decodes a raster image, no larger than max_side where the source is bigger. ImageIO applies
 * the EXIF orientation and downsamples while decoding, so a 48 pt avatar never allocates or
 * filters a 640 px photo. */
unsigned char *kui_platform_decode_image_scaled(const char *path, int max_side, int *width, int *height) {
    *width = 0;
    *height = 0;
    if (path == NULL) return NULL;
    if (max_side <= 0) return kui_platform_decode_image(path, width, height);
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (source == NULL) return NULL;
        NSDictionary *options = @{
            (__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
            (__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform: @YES,
            (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize: @(max_side),
            /* The pixels go to a texture at once; ImageIO need not keep its own decoded copy. */
            (__bridge NSString *)kCGImageSourceShouldCache: @NO,
            (__bridge NSString *)kCGImageSourceShouldCacheImmediately: @NO,
        };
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
    *width = 0;
    *height = 0;
    if (path == NULL) return NULL;
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (source == NULL) return NULL;
        CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, NULL);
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
