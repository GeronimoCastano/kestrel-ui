/* Pictures through Android's own decoder: WebP, HEIC, AVIF and the others that the system knows, and any
 * but PNG at a smaller size without a full copy in memory first. It turns a photo the way the camera was held. */
#include "../internal.h"

#include <android/data_space.h>
#include <android/imagedecoder.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static AImageDecoder *opened(const char *path, int *file) {
    AImageDecoder *decoder = NULL;
    *file = path != NULL ? open(path, O_RDONLY | O_CLOEXEC) : -1;
    if (*file < 0) return NULL;
    if (AImageDecoder_createFromFd(*file, &decoder) == ANDROID_IMAGE_DECODER_SUCCESS) {
        /* Android does not turn a PNG file the way its note asks for. picture.c does. */
        const char *type = AImageDecoderHeaderInfo_getMimeType(AImageDecoder_getHeaderInfo(decoder));
        if (type == NULL || strcmp(type, "image/png") != 0) return decoder;
        AImageDecoder_delete(decoder);
    }
    close(*file);
    return NULL;
}

bool kui_platform_image_size(const char *path, int *width, int *height) {
    *width = *height = 0;
    int file;
    AImageDecoder *decoder = opened(path, &file);
    if (decoder == NULL) return false;
    const AImageDecoderHeaderInfo *header = AImageDecoder_getHeaderInfo(decoder);
    *width = AImageDecoderHeaderInfo_getWidth(header);
    *height = AImageDecoderHeaderInfo_getHeight(header);
    AImageDecoder_delete(decoder);
    close(file);
    return *width > 0 && *height > 0;
}

unsigned char *kui_platform_decode_image_scaled(const char *path, int max_side, int *width, int *height) {
    *width = *height = 0;
    int file;
    AImageDecoder *decoder = opened(path, &file);
    if (decoder == NULL) return NULL;
    const AImageDecoderHeaderInfo *header = AImageDecoder_getHeaderInfo(decoder);
    int w = AImageDecoderHeaderInfo_getWidth(header), h = AImageDecoderHeaderInfo_getHeight(header);
    AImageDecoder_setAndroidBitmapFormat(decoder, ANDROID_BITMAP_FORMAT_RGBA_8888);
    AImageDecoder_setUnpremultipliedRequired(decoder, true);
    AImageDecoder_setDataSpace(decoder, ADATASPACE_SRGB);
    /* Halves, quarters and eighths come straight out of a JPEG file. The caller filters the rest. */
    int side = w > h ? w : h, sample = 1;
    while (max_side > 0 && side / (sample * 2) >= max_side) sample *= 2;
    if (sample > 1) {
        int small_width = w, small_height = h;
        if (AImageDecoder_computeSampledSize(decoder, sample, &small_width, &small_height) == ANDROID_IMAGE_DECODER_SUCCESS &&
            AImageDecoder_setTargetSize(decoder, small_width, small_height) == ANDROID_IMAGE_DECODER_SUCCESS) {
            w = small_width;
            h = small_height;
        }
    }
    unsigned char *pixels = NULL;
    if (w > 0 && h > 0 && (int64_t)w * h <= (int64_t)1 << 28 && AImageDecoder_getMinimumStride(decoder) == (size_t)w * 4) {
        size_t size = (size_t)w * (size_t)h * 4;
        pixels = malloc(size);
        if (pixels != NULL && AImageDecoder_decodeImage(decoder, pixels, (size_t)w * 4, size) != ANDROID_IMAGE_DECODER_SUCCESS) {
            free(pixels);
            pixels = NULL;
        }
    }
    AImageDecoder_delete(decoder);
    close(file);
    if (pixels == NULL) return NULL;
    *width = w;
    *height = h;
    return pixels;
}

unsigned char *kui_platform_decode_image(const char *path, int *width, int *height) {
    return kui_platform_decode_image_scaled(path, 0, width, height);
}
