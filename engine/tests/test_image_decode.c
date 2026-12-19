/* Decoding images stb_image can't read: a WebP cover has to load and give a page header its
 * tone. The fixture is one of Kestrel Music's own gradient covers, red into violet. */
#include <kui/kui.h>
#include <stdio.h>
#include <stdlib.h>

unsigned char *kui_platform_decode_image(const char *path, int *width, int *height);

int main(void) {
    const char *path = KUI_SOURCE_DIR "/engine/tests/data/red-violet.webp";
#if defined(__APPLE__) || defined(KUI_HAVE_WEBP)
    int w = 0, h = 0;
    unsigned char *pixels = kui_platform_decode_image(path, &w, &h);
    if (pixels == NULL || w != 32 || h != 32) {
        fprintf(stderr, "webp decode failed: %dx%d\n", w, h);
        return 1;
    }
    /* The top-left corner is the warm end of the gradient: red well above blue, fully opaque. */
    if (pixels[0] < 150 || pixels[2] > pixels[0] || pixels[3] != 255) {
        fprintf(stderr, "unexpected corner %d %d %d %d\n", pixels[0], pixels[1], pixels[2], pixels[3]);
        return 1;
    }
    free(pixels);
    uint32_t accent = kui_image_accent_color(path);
    if (accent == 0x535353FFu) {
        fprintf(stderr, "accent fell back to grey\n");
        return 1;
    }
    printf("image decode ok (accent %08x)\n", accent);
#else
    printf("image decode skipped: no WebP decoder in this build\n");
    (void)path;
#endif
    return 0;
}
