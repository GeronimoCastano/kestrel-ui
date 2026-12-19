#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../internal.h"

/* Platforms without a system text fallback leave a codepoint the loaded faces lack unmapped. */
bool kui_platform_fallback_face(uint32_t codepoint, char *path, size_t path_capacity,
                                int *face_index, char *postscript, size_t postscript_capacity) {
    (void)codepoint; (void)path; (void)path_capacity; (void)face_index;
    (void)postscript; (void)postscript_capacity;
    return false;
}

/* Only CoreText names a platform's system font file. Elsewhere the named candidates stand. */
bool kui_platform_system_font_path(bool rounded, char *path, size_t path_capacity) {
    (void)rounded;
    if (path != NULL && path_capacity > 0) path[0] = '\0';
    return false;
}

/* Only CoreText reports where it draws a color glyph's image. Elsewhere the strike's metrics stand. */
bool kui_platform_glyph_box(const char *path, int face_index, int size64, uint32_t glyph,
                            double *x, double *y, double *width, double *height) {
    (void)path; (void)face_index; (void)size64; (void)glyph; (void)x; (void)y; (void)width; (void)height;
    return false;
}

/* Only CoreText provides a platform's glyph advances. Elsewhere the font's own advances stand. */
bool kui_platform_glyph_advances(const char *path, int face_index, int size64, int weight,
                                 const uint32_t *glyphs, int count, double *advances) {
    (void)path; (void)face_index; (void)size64; (void)weight; (void)glyphs; (void)count; (void)advances;
    return false;
}

bool kui_platform_glyph_image(const char *path, int face_index, int size64, uint32_t glyph, int phase,
                              unsigned char **pixels, int *width, int *height, int *left, int *top) {
    (void)phase;
    (void)path; (void)face_index; (void)size64; (void)glyph;
    (void)pixels; (void)width; (void)height; (void)left; (void)top;
    return false;
}

/* No system accent here: the browser's default accent-color. */
uint32_t kui_platform_accent_rgba(void) { return 0x0075FFFFu; }
