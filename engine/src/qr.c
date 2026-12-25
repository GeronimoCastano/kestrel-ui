/* Draws QR codes. The image "qr:<text>" is black on white with its quiet edge, and every module is a whole
 * number of pixels, so a camera reads it at any size. */
#include "internal.h"
#include "../../third_party/qrcodegen/qrcodegen.h"

#include <stdlib.h>
#include <string.h>

#define EDGE 4 /* the white modules around a code that readers expect */

unsigned char *kui_qr_pixels(const char *text, int target_width, int target_height, int *width, int *height) {
    size_t length = strlen(text);
    uint8_t *code = malloc(2 * (size_t)qrcodegen_BUFFER_LEN_MAX), *work = code + qrcodegen_BUFFER_LEN_MAX;
    unsigned char *pixels = NULL;
    if (code == NULL) return NULL;
    bool made = length > 0 && length <= KUI_QR_LONGEST;
    if (made && (qrcodegen_isNumeric(text) || qrcodegen_isAlphanumeric(text))) {
        made = qrcodegen_encodeText(text, work, code, qrcodegen_Ecc_MEDIUM, 1, 40, qrcodegen_Mask_AUTO, true);
    } else if (made) {
        memcpy(work, text, length);
        made = qrcodegen_encodeBinary(work, length, code, qrcodegen_Ecc_MEDIUM, 1, 40, qrcodegen_Mask_AUTO, true);
    }
    if (made) {
        int modules = qrcodegen_getSize(code), all = modules + 2 * EDGE;
        int side = SDL_max(SDL_min(target_width, target_height), all), each = side / all, first = (side - each * modules) / 2;
        pixels = malloc((size_t)side * (size_t)side * 4);
        if (pixels != NULL) {
            memset(pixels, 255, (size_t)side * (size_t)side * 4);
            for (int y = 0; y < each * modules; y++)
                for (int x = 0; x < each * modules; x++)
                    if (qrcodegen_getModule(code, x / each, y / each))
                        memset(pixels + ((size_t)(first + y) * (size_t)side + (size_t)(first + x)) * 4, 0, 3);
            *width = *height = side;
        }
    }
    free(code);
    return pixels;
}
