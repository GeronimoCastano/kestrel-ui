#include "../src/internal.h"

#include <stdio.h>
#include <stdlib.h>

/* A symbol of the system is an image named "symbol:<points>:<weight>:<name>". Apple's systems have its size and
 * shape; the others say that they have none, as every system does for a name it does not know. */

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

#ifdef __APPLE__
/* How much ink a symbol has, from 0 to 255 per pixel, and whether all of it is white. */
static double ink(const char *symbol, int width, int height, bool *white) {
    unsigned char *pixels = kui_platform_symbol_pixels(symbol, width, height);
    CHECK(pixels != NULL);
    if (pixels == NULL) return 0.0;
    double sum = 0.0;
    *white = true;
    for (int i = 0; i < width * height; i++) {
        sum += pixels[i * 4 + 3];
        if (pixels[i * 4] != 255 || pixels[i * 4 + 1] != 255 || pixels[i * 4 + 2] != 255) *white = false;
    }
    free(pixels);
    return sum / (width * height);
}
#endif

int main(void) {
    double w = -1.0, h = -1.0;
    CHECK(!kui_platform_symbol_size("20:400:no.such.symbol.here", &w, &h) && w == 0.0 && h == 0.0);
    CHECK(!kui_platform_symbol_size("20:400:", &w, &h));
    CHECK(!kui_platform_symbol_size("0:400:minus", &w, &h));
    CHECK(!kui_platform_symbol_size("minus", &w, &h));
    CHECK(kui_platform_symbol_pixels("20:400:no.such.symbol.here", 20, 20) == NULL);
    CHECK(kui_image_vector("symbol:20:400:minus"));
#ifdef __APPLE__
    double wide = 0.0, tall = 0.0;
    CHECK(kui_image_intrinsic_size("symbol:20.0:400:minus", &w, &h));
    CHECK(kui_image_intrinsic_size("symbol:40.0:400:minus", &wide, &tall));
    CHECK(w > 10.0 && w < 30.0 && wide > w * 1.8 && wide < w * 2.2);
    CHECK(kui_platform_symbol_pixels("20:400:minus", 0, 20) == NULL);
    bool white = false;
    double light = ink("20:200:plus", 60, 60, &white);
    CHECK(white);
    double heavy = ink("20:800:plus", 60, 60, &white);
    CHECK(light > 2.0 && heavy > light * 1.5 && heavy < 200.0);
    /* The right way up: a triangle that points up has more ink below than above. */
    unsigned char *arrow = kui_platform_symbol_pixels("20:400:arrowtriangle.up.fill", 60, 60);
    CHECK(arrow != NULL);
    if (arrow != NULL) {
        int top = 0, bottom = 0;
        for (int i = 0; i < 60 * 30; i++) top += arrow[i * 4 + 3], bottom += arrow[(60 * 30 + i) * 4 + 3];
        CHECK(bottom > top * 3 / 2);
        free(arrow);
    }
#endif
    if (failures == 0) printf("symbols: ok\n");
    return failures == 0 ? 0 : 1;
}
