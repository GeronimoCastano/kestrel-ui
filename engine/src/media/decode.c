#include "internal.h"

/* Linux has no picture decoder that every desktop brings: picture.c reads all that this engine knows. */
#if !defined(__APPLE__) && !defined(_WIN32) && !defined(__ANDROID__)
bool kui_platform_image_size(const char *path, int *width, int *height) {
    (void)path;
    *width = *height = 0;
    return false;
}

unsigned char *kui_platform_decode_image(const char *path, int *width, int *height) {
    (void)path;
    *width = *height = 0;
    return NULL;
}
#endif

#if !defined(__APPLE__) && !defined(__ANDROID__)
/* No downsampling decoder here: the caller decodes the whole picture. */
unsigned char *kui_platform_decode_image_scaled(const char *path, int max_side, int *width, int *height) {
    (void)path;
    (void)max_side;
    *width = *height = 0;
    return NULL;
}
#endif

#if !defined(__APPLE__)
bool kui_platform_symbol_size(const char *symbol, double *width, double *height) {
    (void)symbol;
    *width = *height = 0.0;
    return false;
}

unsigned char *kui_platform_symbol_pixels(const char *symbol, int width, int height) {
    (void)symbol;
    (void)width;
    (void)height;
    return NULL;
}
#endif
