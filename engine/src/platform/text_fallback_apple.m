#include <TargetConditionals.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
#endif
#include "../internal.h"

bool kui_platform_fallback_face(uint32_t codepoint, bool bold, char *path, size_t path_capacity,
                                int *face_index, char *postscript, size_t postscript_capacity) {
    if (path == NULL || face_index == NULL || postscript == NULL || path_capacity == 0 ||
        postscript_capacity == 0 || codepoint == 0 || codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        return false;
    }
    bool found = false;
    @autoreleasepool {
        UniChar units[2] = {0, 0};
        CFIndex count = 1;
        if (codepoint > 0xFFFF) {
            uint32_t v = codepoint - 0x10000;
            units[0] = (UniChar)(0xD800 + (v >> 10));
            units[1] = (UniChar)(0xDC00 + (v & 0x3FF));
            count = 2;
        } else {
            units[0] = (UniChar)codepoint;
        }
        /* The base is the system UI face, which the platform's own cascade starts from. */
        CFStringRef text = CFStringCreateWithCharacters(kCFAllocatorDefault, units, count);
        CTFontRef base = CTFontCreateUIFontForLanguage(bold ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem, 12.0, NULL);
        CTFontRef font = CTFontCreateForString(base, text, CFRangeMake(0, count));
        CFRelease(base);
        CFRelease(text);
        if (font == NULL) return false;
        CGGlyph glyphs[2] = {0, 0};
        CTFontGetGlyphsForCharacters(font, units, glyphs, count);
        /* A supplementary character occupies two UTF-16 code units, but
         * CoreText maps the surrogate pair to one glyph and leaves the
         * trailing slot empty. Requiring two glyphs rejects emoji fallback. */
        bool mapped = glyphs[0] != 0;
        NSURL *url = (__bridge_transfer NSURL *)CTFontCopyAttribute(font, kCTFontURLAttribute);
        NSString *name = (__bridge_transfer NSString *)CTFontCopyPostScriptName(font);
        CFRelease(font);
        if (!mapped || url == nil || name == nil) return false;
        /* A collection holds several faces; the index is the one whose PostScript name matches. */
        NSArray *descriptors = (__bridge_transfer NSArray *)CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)url);
        /* A variable font lists each of its named weights too, and those share one face and its name table. */
        NSInteger index = -1, face = -1;
        NSData *names = nil;
        for (NSUInteger i = 0; i < descriptors.count; i++) {
            CTFontRef candidate = CTFontCreateWithFontDescriptor((__bridge CTFontDescriptorRef)descriptors[i], 12.0, NULL);
            NSString *candidate_name = (__bridge_transfer NSString *)CTFontCopyPostScriptName(candidate);
            NSData *table = (__bridge_transfer NSData *)CTFontCopyTable(candidate, kCTFontTableName, kCTFontTableOptionNoOptions);
            CFRelease(candidate);
            if (face < 0 || ![table isEqualToData:names]) face++;
            names = table;
            if ([candidate_name isEqualToString:name]) {
                index = face;
                break;
            }
        }
        if (index < 0) return false;
        const char *file = url.path.fileSystemRepresentation;
        if (file == NULL || strlen(file) + 1 > path_capacity) return false;
        if (![name getCString:postscript maxLength:postscript_capacity encoding:NSUTF8StringEncoding]) return false;
        snprintf(path, path_capacity, "%s", file);
        *face_index = (int)index;
        found = true;
    }
    return found;
}

/* CoreText's advances for a font file's glyphs at a size and weight. They carry the tracking term
 * that the platform's own layout measures with, which the font's own advances lack. Fonts are
 * cached by file, size and weight, since shaping asks for the same few over and over. */
typedef struct {
    char path[512];
    int face_index;
    int size64;
    int weight;
    CGFontRef cg;
    CTFontRef plain;
    CTFontRef font;
} PlatformFontEntry;

#define PLATFORM_FONT_CACHE 64
static PlatformFontEntry platform_fonts[PLATFORM_FONT_CACHE];
static int platform_font_next = 0;

/* An entry's CGFont stays alive with the fonts made from it: releasing it first left the variation
 * copy reading freed font data, which faulted in CoreText's font parser. */
static void release_platform_font(PlatformFontEntry *entry) {
    if (entry->font != NULL) CFRelease(entry->font);
    if (entry->plain != NULL) CFRelease(entry->plain);
    if (entry->cg != NULL) CGFontRelease(entry->cg);
    entry->font = NULL;
    entry->plain = NULL;
    entry->cg = NULL;
    entry->path[0] = '\0';
    entry->face_index = 0;
    entry->size64 = 0;
    entry->weight = 0;
}

static CTFontRef platform_font(const char *path, int face_index, int size64, int weight) {
    for (int i = 0; i < PLATFORM_FONT_CACHE; i++) {
        const PlatformFontEntry *entry = &platform_fonts[i];
        if (entry->font != NULL && entry->face_index == face_index && entry->size64 == size64 &&
            entry->weight == weight && strcmp(entry->path, path) == 0) {
            return entry->font;
        }
    }
    if (strlen(path) >= sizeof(platform_fonts[0].path) || face_index < 0) return NULL;
    CGFloat points = (CGFloat)size64 / 64.0;
    CGFontRef cg = NULL;
    CTFontRef plain = NULL;
    if (face_index == 0) {
        CGDataProviderRef provider = CGDataProviderCreateWithFilename(path);
        if (provider == NULL) return NULL;
        cg = CGFontCreateWithDataProvider(provider);
        CGDataProviderRelease(provider);
        if (cg == NULL) return NULL;
        /* Created at the point size, so CoreText's automatic optical sizing applies as it does for text. */
        plain = CTFontCreateWithGraphicsFont(cg, points, NULL, NULL);
    } else {
        /* A CGFont opens a file's first face only, so a collection's later faces come from their descriptors. */
        NSString *file = [NSString stringWithUTF8String:path];
        if (file == nil) return NULL;
        NSURL *url = [NSURL fileURLWithPath:file];
        NSArray *descriptors = (__bridge_transfer NSArray *)CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)url);
        if ((NSUInteger)face_index >= descriptors.count) return NULL;
        plain = CTFontCreateWithFontDescriptor((__bridge CTFontDescriptorRef)descriptors[(NSUInteger)face_index],
                                               points, NULL);
    }
    if (plain == NULL) {
        if (cg != NULL) CGFontRelease(cg);
        return NULL;
    }
    /* The weight is CoreText's variation attribute, keyed by the 'wght' tag. A file without that axis
     * ignores it. Setting it through CGFontCreateCopyWithVariations did not take effect. */
    NSDictionary *variation = @{ @(0x77676874) : @((double)weight) };
    CTFontDescriptorRef attributes = CTFontDescriptorCreateWithAttributes(
        (__bridge CFDictionaryRef)@{ (__bridge NSString *)kCTFontVariationAttribute : variation });
    CTFontRef font = CTFontCreateCopyWithAttributes(plain, points, NULL, attributes);
    CFRelease(attributes);
    if (font == NULL) {
        CFRelease(plain);
        if (cg != NULL) CGFontRelease(cg);
        return NULL;
    }
    PlatformFontEntry *slot = &platform_fonts[platform_font_next];
    platform_font_next = (platform_font_next + 1) % PLATFORM_FONT_CACHE;
    release_platform_font(slot);
    snprintf(slot->path, sizeof(slot->path), "%s", path);
    slot->face_index = face_index;
    slot->size64 = size64;
    slot->weight = weight;
    slot->cg = cg;
    slot->plain = plain;
    slot->font = font;
    return font;
}

static CTFontRef registered_font(const char *path, int face_index, int size64);

bool kui_platform_glyph_advances(const char *path, int face_index, int size64, int weight,
                                 const uint32_t *glyphs, int count, double *advances) {
    if (path == NULL || glyphs == NULL || advances == NULL || count <= 0 || size64 < 64 || face_index < 0) {
        return false;
    }
    bool done = false;
    @autoreleasepool {
        CTFontRef font = platform_font(path, face_index, size64, weight);
        /* Color glyph fonts advance on the same size curve as their boxes. */
        if (font != NULL && (CTFontGetSymbolicTraits(font) & kCTFontTraitColorGlyphs) != 0) {
            CTFontRef named = registered_font(path, face_index, size64);
            if (named != NULL) font = named;
        }
        CGGlyph *ids = font != NULL ? malloc(sizeof(CGGlyph) * (size_t)count) : NULL;
        CGSize *sizes = ids != NULL ? malloc(sizeof(CGSize) * (size_t)count) : NULL;
        if (sizes != NULL) {
            for (int i = 0; i < count; i++) ids[i] = (CGGlyph)glyphs[i];
            CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, ids, sizes, (CFIndex)count);
            for (int i = 0; i < count; i++) advances[i] = sizes[i].width;
            done = true;
        }
        free(ids);
        free(sizes);
    }
    return done;
}

/* CoreText applies its size curve for fixed-strike color glyphs only to fonts it opened by name;
 * fonts made from the file keep the strike's 1 em box. Resolve the registered font for one of the
 * file's faces (a private UI face such as .AppleColorEmojiUI cannot be opened by name, but its
 * sibling face shares its glyphs and boxes). */
typedef struct {
    char path[1024];
    int face_index;
    int size64;
    CTFontRef font;
} PlatformBoxFont;
static PlatformBoxFont box_fonts[16];
static int box_font_next = 0;

static CTFontRef registered_font(const char *path, int face_index, int size64) {
    for (int i = 0; i < 16; i++) {
        if (box_fonts[i].font != NULL && box_fonts[i].face_index == face_index &&
            box_fonts[i].size64 == size64 && strcmp(box_fonts[i].path, path) == 0) return box_fonts[i].font;
    }
    if (strlen(path) >= sizeof(box_fonts[0].path)) return NULL;
    NSString *file = [NSString stringWithUTF8String:path];
    if (file == nil) return NULL;
    NSArray *descriptors = (__bridge_transfer NSArray *)CTFontManagerCreateFontDescriptorsFromURL(
        (__bridge CFURLRef)[NSURL fileURLWithPath:file]);
    if ((NSUInteger)face_index >= descriptors.count) return NULL;
    CGFloat points = (CGFloat)size64 / 64.0;
    CTFontRef found = NULL;
    NSMutableArray *order = [NSMutableArray arrayWithObject:descriptors[(NSUInteger)face_index]];
    for (id descriptor in descriptors) if (descriptor != descriptors[(NSUInteger)face_index]) [order addObject:descriptor];
    for (id descriptor in order) {
        NSString *name = (__bridge_transfer NSString *)CTFontDescriptorCopyAttribute(
            (__bridge CTFontDescriptorRef)descriptor, kCTFontNameAttribute);
        if (name == nil || [name hasPrefix:@"."]) continue;
        CTFontRef candidate = CTFontCreateWithName((__bridge CFStringRef)name, points, NULL);
        if (candidate == NULL) continue;
        NSString *got = (__bridge_transfer NSString *)CTFontCopyPostScriptName(candidate);
        NSURL *url = (__bridge_transfer NSURL *)CTFontCopyAttribute(candidate, kCTFontURLAttribute);
        if ([got isEqualToString:name] && [url.path isEqualToString:file]) { found = candidate; break; }
        CFRelease(candidate);
    }
    if (found == NULL) return NULL;
    PlatformBoxFont *slot = &box_fonts[box_font_next];
    box_font_next = (box_font_next + 1) % 16;
    if (slot->font != NULL) CFRelease(slot->font);
    snprintf(slot->path, sizeof(slot->path), "%s", path);
    slot->face_index = face_index;
    slot->size64 = size64;
    slot->font = found;
    return found;
}

bool kui_platform_glyph_box(const char *path, int face_index, int size64, uint32_t glyph,
                            double *x, double *y, double *width, double *height) {
    if (path == NULL || x == NULL || y == NULL || width == NULL || height == NULL || size64 < 64 || face_index < 0)
        return false;
    bool done = false;
    @autoreleasepool {
        CTFontRef font = registered_font(path, face_index, size64);
        if (font != NULL) {
            CGGlyph id = (CGGlyph)glyph;
            CGRect box = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &id, NULL, 1);
            if (!CGRectIsNull(box) && box.size.width > 0.0 && box.size.height > 0.0) {
                *x = box.origin.x;
                *y = box.origin.y;
                *width = box.size.width;
                *height = box.size.height;
                done = true;
            }
        }
    }
    return done;
}

bool kui_platform_glyph_image(const char *path, int face_index, int size64, uint32_t glyph, int phase,
                              unsigned char **pixels, int *width, int *height, int *left, int *top) {
    if (path == NULL || pixels == NULL || width == NULL || height == NULL || left == NULL || top == NULL ||
        size64 < 64 || face_index < 0)
        return false;
    *pixels = NULL;
    bool done = false;
    @autoreleasepool {
        CTFontRef font = registered_font(path, face_index, size64);
        if (font != NULL) {
            CGGlyph id = (CGGlyph)glyph;
            CGRect box = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &id, NULL, 1);
            if (!CGRectIsNull(box) && box.size.width > 0.0 && box.size.height > 0.0 &&
                box.size.width < 4096.0 && box.size.height < 4096.0) {
                int x0 = (int)floor(box.origin.x) - 1;
                int y1 = (int)ceil(box.origin.y + box.size.height) + 1;
                int w = (int)ceil(box.origin.x + box.size.width) + 1 - x0;
                int h = y1 - ((int)floor(box.origin.y) - 1);
                unsigned char *data = calloc((size_t)w * (size_t)h, 4);
                CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
                CGContextRef context = data != NULL && space != NULL
                    ? CGBitmapContextCreate(data, (size_t)w, (size_t)h, 8, (size_t)w * 4, space,
                                            kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little)
                    : NULL;
                if (context != NULL) {
                    CGPoint origin = CGPointMake(-x0 + (double)phase / 8.0, h - y1);
                    CTFontDrawGlyphs(font, &id, &origin, 1, context);
                    CGContextRelease(context);
                    *pixels = data;
                    *width = w;
                    *height = h;
                    *left = x0;
                    *top = y1;
                    done = true;
                } else {
                    free(data);
                }
                if (space != NULL) CGColorSpaceRelease(space);
            }
        }
    }
    return done;
}

/* The system accent as 0xRRGGBBAA: macOS's controlAccentColor, which is what the browser paints
 * a control with when the page leaves accent-color at auto. Other Apple platforms keep the
 * browser's default. */
uint32_t kui_platform_accent_rgba(void) {
#if TARGET_OS_OSX
    @autoreleasepool {
        NSColor *accent = [[NSColor controlAccentColor] colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
        if (accent != nil) {
            uint32_t r = (uint32_t)lround(fmin(fmax(accent.redComponent, 0.0), 1.0) * 255.0);
            uint32_t g = (uint32_t)lround(fmin(fmax(accent.greenComponent, 0.0), 1.0) * 255.0);
            uint32_t b = (uint32_t)lround(fmin(fmax(accent.blueComponent, 0.0), 1.0) * 255.0);
            return (r << 24) | (g << 16) | (b << 8) | 0xFFu;
        }
    }
#endif
    return 0x0075FFFFu;
}

#if TARGET_OS_OSX
/* AppKit's open and closed hand cursors as PNG data in their native point-sized bitmap. SDL creates
 * a colour cursor from this and owns the cursor from then on, so its event loop and cursor cache
 * agree with the shape instead of being bypassed by a direct NSCursor set. */
unsigned char *kui_platform_apple_cursor_image(int requested, size_t *length, int *hot_x, int *hot_y) {
    if (length == NULL || hot_x == NULL || hot_y == NULL) return NULL;
    @autoreleasepool {
        NSCursor *cursor = requested == KUI_CURSOR_GRAB ? [NSCursor closedHandCursor]
                           : requested == KUI_CURSOR_OPEN_HAND ? [NSCursor openHandCursor] : nil;
        NSImage *image = [cursor image];
        if (image == nil) return NULL;
        NSBitmapImageRep *rep = nil;
        for (NSImageRep *candidate in image.representations) {
            if (![candidate isKindOfClass:[NSBitmapImageRep class]]) continue;
            if (rep == nil || candidate.pixelsWide < rep.pixelsWide) rep = (NSBitmapImageRep *)candidate;
        }
        if (rep == nil) rep = [[NSBitmapImageRep alloc] initWithData:[image TIFFRepresentation]];
        NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if (png == nil || png.length == 0) return NULL;
        unsigned char *bytes = malloc(png.length);
        if (bytes == NULL) return NULL;
        memcpy(bytes, png.bytes, png.length);
        *length = png.length;
        NSPoint hot = [cursor hotSpot];
        double sx = image.size.width > 0 ? rep.pixelsWide / image.size.width : 1.0;
        double sy = image.size.height > 0 ? rep.pixelsHigh / image.size.height : 1.0;
        *hot_x = (int)lround(hot.x * sx);
        *hot_y = (int)lround(hot.y * sy);
        return bytes;
    }
}
#else
unsigned char *kui_platform_apple_cursor_image(int requested, size_t *length, int *hot_x, int *hot_y) {
    (void)requested; (void)length; (void)hot_x; (void)hot_y;
    return NULL;
}
#endif
