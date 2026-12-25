/* Pictures from files: every format reads the same squares on every platform, a photo comes out the
 * way its camera was held, its size says so too, and a damaged file gives no picture. */
#include "../src/internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #value); failures++; } } while (0)

static const char *data(const char *name) {
    static char path[1024];
    snprintf(path, sizeof(path), "%s/engine/tests/data/%s", KUI_SOURCE_DIR, name);
    return path;
}

static bool near_color(const unsigned char *pixel, const int *wanted) {
    for (int i = 0; i < 3; i++) if (abs(pixel[i] - wanted[i]) > 14) return false;
    return pixel[3] == 255;
}

/* The middle of each of the six squares, row by row. `upright` is the picture turned to the right. */
static void squares(const char *name, bool turned) {
    static const int across[6][3] = {{200, 30, 30}, {30, 200, 30}, {30, 30, 200}, {240, 240, 240}, {10, 10, 10}, {120, 120, 120}};
    static const int upright[6][3] = {{240, 240, 240}, {200, 30, 30}, {10, 10, 10}, {30, 200, 30}, {120, 120, 120}, {30, 30, 200}};
    int columns = turned ? 2 : 3, w = 0, h = 0, wide = 0, high = 0;
    CHECK(kui_picture_size(data(name), &wide, &high) || kui_platform_image_size(data(name), &wide, &high));
    double natural_width = 0, natural_height = 0;
    CHECK(kui_image_intrinsic_size(data(name), &natural_width, &natural_height));
    unsigned char *pixels = kui_image_pixels(data(name), &w, &h);
    if (pixels == NULL) {
        fprintf(stderr, "FAIL: %s did not load\n", name);
        failures++;
        return;
    }
    CHECK(w == (turned ? 16 : 24) && h == (turned ? 24 : 16) && w == wide && h == high);
    CHECK(natural_width == w && natural_height == h);
    for (int i = 0; i < 6; i++) {
        const unsigned char *pixel = pixels + ((i / columns * 8 + 4) * w + i % columns * 8 + 4) * 4;
        if (near_color(pixel, turned ? upright[i] : across[i])) continue;
        fprintf(stderr, "FAIL: %s, square %d is %d %d %d %d\n", name, i, pixel[0], pixel[1], pixel[2], pixel[3]);
        failures++;
    }
    free(pixels);
}

/* A file that ends early, one with changed bytes and one that claims a huge size. */
static void damaged_files(void) {
    static const char *const names[] = {"squares.jpg", "squares.gif", "squares.bmp", "squares.ppm", "held-sideways.png", "held-sideways.webp", "held-sideways.jpg"};
    int w, h;
    unsigned seed = 7;
    for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); n++) {
        size_t length = 0;
        unsigned char *whole = SDL_LoadFile(data(names[n]), &length);
        CHECK(whole != NULL);
        if (whole == NULL) continue;
        for (size_t cut = 0; cut < length; cut += 1 + length / 200) {
            unsigned char *part = malloc(cut + 1);
            memcpy(part, whole, cut);
            free(kui_picture_decode(part, cut, 0, &w, &h));
            free(part);
        }
        for (int round = 0; round < 400; round++) {
            unsigned char *copy = malloc(length);
            memcpy(copy, whole, length);
            for (int i = 0; i < 4; i++) {
                seed = seed * 1103515245u + 12345u;
                copy[(seed >> 8) % length] = (unsigned char)(seed >> 24);
            }
            free(kui_picture_decode(copy, length, 4096, &w, &h));
            free(copy);
        }
        unsigned char *small = kui_picture_decode(whole, length, 20, &w, &h);
        CHECK(small == NULL && w == 0 && h == 0);
        SDL_free(whole);
    }
    static const unsigned char claim[] = "\x89PNG\r\n\x1a\n\0\0\0\rIHDR\x7f\xff\xff\xff\x7f\xff\xff\xff\x08\x06\0\0\0\0\0\0\0";
    CHECK(kui_picture_decode(claim, sizeof(claim) - 1, 0, &w, &h) == NULL);
    CHECK(!kui_picture_size(data("missing.png"), &w, &h) && kui_picture_load(data("missing.png"), &w, &h) == NULL);
}

int main(void) {
    squares("squares.jpg", false);
    squares("squares.gif", false);
    squares("squares.bmp", false);
    squares("squares.ppm", false);
    squares("held-sideways.jpg", true);
    squares("held-sideways.png", true);
    damaged_files();

    /* Linux reads WebP through a library, and Windows only where it has the decoder. */
    int w = 0, h = 0;
    if (!kui_picture_size(data("red-violet.webp"), &w, &h) && !kui_platform_image_size(data("red-violet.webp"), &w, &h)) {
#ifdef __APPLE__
        CHECK(!"this system reads WebP");
#endif
        printf("no WebP decoder here\n");
        return failures != 0;
    }
    squares("held-sideways.webp", true);

    /* One of Kestrel Music's own gradient covers, red into violet: a page header takes its tone. */
    unsigned char *pixels = kui_image_pixels(data("red-violet.webp"), &w, &h);
    CHECK(pixels != NULL && w == 32 && h == 32);
    if (pixels != NULL) CHECK(pixels[0] >= 150 && pixels[2] <= pixels[0] && pixels[3] == 255);
    free(pixels);
    CHECK(kui_image_accent_color(data("red-violet.webp")) != 0x535353FFu);

#ifdef __APPLE__
    /* The system reads the same file the same way, for the formats that only it knows. */
    CHECK(kui_platform_image_size(data("held-sideways.jpg"), &w, &h) && w == 16 && h == 24);
    pixels = kui_platform_decode_image(data("held-sideways.jpg"), &w, &h);
    CHECK(pixels != NULL && w == 16 && h == 24);
    free(pixels);
#endif
    if (failures == 0) printf("image decode ok\n");
    return failures != 0;
}
