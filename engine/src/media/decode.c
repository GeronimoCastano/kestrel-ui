#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(__APPLE__)
#if defined(KUI_HAVE_WEBP)
#include <webp/decode.h>
#endif

/* The formats stb_image does not read. Apple platforms use ImageIO (decode_apple.m); elsewhere
 * WebP decodes through libwebp when the build found it. The result is malloc'd RGBA. */
unsigned char *kui_platform_decode_image(const char *path, int *width, int *height) {
    *width = 0;
    *height = 0;
#if defined(KUI_HAVE_WEBP)
    if (path == NULL) return NULL;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return NULL;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    unsigned char *data = size > 12 && size < (64L << 20) ? malloc((size_t)size) : NULL;
    if (data == NULL || fread(data, 1, (size_t)size, file) != (size_t)size || memcmp(data, "RIFF", 4) != 0 ||
        memcmp(data + 8, "WEBP", 4) != 0) {
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    int w = 0, h = 0;
    uint8_t *decoded = WebPDecodeRGBA(data, (size_t)size, &w, &h);
    free(data);
    if (decoded == NULL) return NULL;
    unsigned char *pixels = malloc((size_t)w * (size_t)h * 4);
    if (pixels != NULL) memcpy(pixels, decoded, (size_t)w * (size_t)h * 4);
    WebPFree(decoded);
    if (pixels == NULL) return NULL;
    *width = w;
    *height = h;
    return pixels;
#else
    (void)path;
    return NULL;
#endif
}

/* No downsampling decoder here: the caller falls back to kui_platform_decode_image. */
unsigned char *kui_platform_decode_image_scaled(const char *path, int max_side, int *width, int *height) {
    (void)path;
    (void)max_side;
    *width = 0;
    *height = 0;
    return NULL;
}
#endif
