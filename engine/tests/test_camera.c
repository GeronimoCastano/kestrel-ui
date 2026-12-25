/* Pictures of a camera that lies on its side, and codes as cameras see them. */
#include "../src/media/camera.c"

#include <stdio.h>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* 3 by 2 pixels, each with its own red. */
static unsigned char seen[2 * 16] = {1, 0, 0, 255, 2, 0, 0, 255, 3, 0, 0, 255, 9, 9, 9, 9, 4, 0, 0, 255, 5, 0, 0, 255, 6, 0, 0, 255, 9, 9, 9, 9};

static void shows(const SDL_Surface *from, int turn, bool mirror, const char *reds) {
    unsigned char out[18];
    copy_upright(out, from, turn, mirror, 1, 3);
    for (int i = 0; i < 6; i++) CHECK(out[i * 3] == reds[i] - '0');
}

/* The picture of a code, read through the camera's own reader. */
static void scans(const char *text, const char *as, int side, bool inverted) {
    int width = 0, height = 0;
    unsigned char *pixels = kui_qr_pixels(text, side, side, &width, &height);
    CHECK(pixels != NULL && width == side && height == side);
    unsigned char *grey = malloc((size_t)width * (size_t)height);
    for (int i = 0; i < width * height; i++) grey[i] = inverted ? (unsigned char)(255 - pixels[i * 4]) : pixels[i * 4];
    char *out = malloc(LONGEST);
    struct quirc *quirc = quirc_new();
    look(quirc, grey, width, height, inverted, out);
    CHECK(strcmp(out, as) == 0);
    /* In a mirror, and on its side. */
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) grey[y * width + x] = pixels[(x * width + y) * 4];
    look(quirc, grey, width, height, false, out);
    CHECK(strcmp(out, as) == 0);
    memset(grey, 128, (size_t)width * (size_t)height);
    look(quirc, grey, width, height, false, out);
    CHECK(out[0] == '\0');
    quirc_destroy(quirc);
    free(out);
    free(grey);
    free(pixels);
}

int main(void) {
    SDL_Surface *from = SDL_CreateSurfaceFrom(3, 2, SDL_PIXELFORMAT_RGBA32, seen, 16);
    shows(from, 0, false, "123456");
    shows(from, 0, true, "321654");
    shows(from, 90, false, "415263");
    shows(from, 90, true, "142536");
    shows(from, 180, false, "654321");
    shows(from, 180, true, "456123");
    shows(from, 270, false, "362514");
    shows(from, 270, true, "635241");
    SDL_DestroySurface(from);

    scans("0123456789", "0123456789", 240, false);
    scans("HTTPS://KESTREL-LANG.ORG", "HTTPS://KESTREL-LANG.ORG", 300, true);
    scans("Gr\xC3\xBC\xC3\x9F" "e, \xE9\x9B\xAA", "Gr\xC3\xBC\xC3\x9F" "e, \xE9\x9B\xAA", 260, false);
    scans("caf\xE9", "caf\xC3\xA9", 240, false); /* an old printer wrote Latin-1 */

    int width, height;
    char longest[KUI_QR_LONGEST + 2];
    memset(longest, 'x', sizeof(longest));
    longest[KUI_QR_LONGEST + 1] = '\0';
    CHECK(kui_qr_pixels(longest, 600, 600, &width, &height) == NULL);
    CHECK(kui_qr_pixels("", 100, 100, &width, &height) == NULL);
    longest[KUI_QR_LONGEST] = '\0';
    unsigned char *pixels = kui_qr_pixels(longest, 10, 10, &width, &height);
    CHECK(pixels != NULL && width == height && width > 80); /* never less than a pixel for each module */
    free(pixels);
    puts("camera tests pass");
    return 0;
}
