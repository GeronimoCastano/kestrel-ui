/* Pictures from a file: PNG, JPEG, GIF (its first frame), BMP and PPM, the same on every platform. A file
 * may come from a stranger, so Wuffs reads it, a library in a language that rules out reads and
 * writes outside a buffer. The system reads the other formats (decode_*); Linux has none for that,
 * so libwebp reads WebP there. A photo comes out the way its camera was held. */
#include "../internal.h"

#include <stdlib.h>
#include <string.h>
#ifdef KUI_HAVE_WEBP
#include <webp/decode.h>
#endif

#define WUFFS_IMPLEMENTATION
#define WUFFS_CONFIG__STATIC_FUNCTIONS
#define WUFFS_CONFIG__MODULES
#define WUFFS_CONFIG__MODULE__ADLER32
#define WUFFS_CONFIG__MODULE__BASE
#define WUFFS_CONFIG__MODULE__BMP
#define WUFFS_CONFIG__MODULE__CRC32
#define WUFFS_CONFIG__MODULE__DEFLATE
#define WUFFS_CONFIG__MODULE__GIF
#define WUFFS_CONFIG__MODULE__JPEG
#define WUFFS_CONFIG__MODULE__NETPBM
#define WUFFS_CONFIG__MODULE__PNG
#define WUFFS_CONFIG__MODULE__ZLIB
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "wuffs/wuffs.c"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

/* More pixels than this is refused before anything is allocated: a small file can claim any size. */
#define KUI_PICTURE_PIXELS ((uint64_t)1 << 28)
/* The size of a picture stands near the start of its file, behind a small copy at most. */
#define KUI_PICTURE_HEAD (128 * 1024)

static uint32_t number(const uint8_t *bytes, size_t count, bool big) {
    uint32_t value = 0;
    for (size_t i = 0; i < count; ++i) value |= (uint32_t)bytes[i] << 8 * (big ? count - 1 - i : i);
    return value;
}

/* The orientation in a block of Exif data, from 1 to 8. 1 is upright, and also the answer for data
 * that does not say or is damaged. */
static int exif_orientation(const uint8_t *data, size_t length) {
    if (length >= 6 && memcmp(data, "Exif\0\0", 6) == 0) data += 6, length -= 6;
    if (length < 8 || (memcmp(data, "II*\0", 4) != 0 && memcmp(data, "MM\0*", 4) != 0)) return 1;
    bool big = data[0] == 'M';
    size_t at = number(data + 4, 4, big);
    if (at > length || length - at < 2) return 1;
    size_t count = number(data + at, 2, big);
    for (at += 2; count > 0 && length - at >= 12; --count, at += 12) {
        const uint8_t *entry = data + at;
        if (number(entry, 2, big) != 0x0112 || number(entry + 2, 2, big) != 3) continue;
        uint32_t value = number(entry + 8, 2, big);
        return value >= 1 && value <= 8 ? (int)value : 1;
    }
    return 1;
}

static int orientation_of(const uint8_t *data, size_t length, uint32_t format) {
    size_t at;
    if (format == WUFFS_BASE__FOURCC__JPEG) {
        for (at = 2; length - at >= 4 && data[at] == 0xff; ) {
            uint8_t marker = data[at + 1];
            size_t size = number(data + at + 2, 2, true);
            if (marker == 0xda || size < 2 || size > length - at - 2) break;
            if (marker == 0xe1 && size >= 8 && memcmp(data + at + 4, "Exif\0\0", 6) == 0) return exif_orientation(data + at + 4, size - 2);
            at += size + 2;
        }
        return 1;
    }
    if (format != WUFFS_BASE__FOURCC__PNG) return 1;
    /* A PNG file is a list of blocks: the length, the name, the data and a checksum. A size is read
     * before the pixels, so a note behind them does not count. */
    for (at = 8; at <= length && length - at >= 12; ) {
        size_t size = number(data + at, 4, true);
        if (memcmp(data + at + 4, "IDAT", 4) == 0 || size > length - at - 12) break;
        if (memcmp(data + at + 4, "eXIf", 4) == 0) return exif_orientation(data + at + 8, size);
        at += 12 + size;
    }
    return 1;
}

unsigned char *kui_picture_turn(unsigned char *pixels, int orientation, int *width_value, int *height_value) {
    if (pixels == NULL || orientation < 2 || orientation > 8) return pixels;
    size_t width = (size_t)*width_value, height = (size_t)*height_value;
    const uint32_t *from = (const uint32_t *)(const void *)pixels;
    uint32_t *to = malloc(width * height * 4);
    bool sideways = orientation >= 5;
    bool right = orientation == 2 || orientation == 3 || orientation == 6 || orientation == 7;
    bool down = orientation == 3 || orientation == 4 || orientation == 7 || orientation == 8;
    size_t across = sideways ? height : width, along = sideways ? width : height;
    for (size_t y = 0; to != NULL && y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            size_t column = sideways ? y : x, row = sideways ? x : y;
            if (right) column = across - 1 - column;
            if (down) row = along - 1 - row;
            to[row * across + column] = from[y * width + x];
        }
    }
    free(pixels);
    *width_value = to != NULL ? (int)across : 0;
    *height_value = to != NULL ? (int)along : 0;
    return (unsigned char *)to;
}

#ifdef KUI_HAVE_WEBP
/* The note about the camera is a block behind the picture: the name, the length and the data, filled
 * up to an even length. */
static int webp_orientation(const uint8_t *data, size_t length) {
    for (size_t at = 12; at <= length && length - at >= 8; ) {
        size_t size = number(data + at + 4, 4, false), rest = length - at - 8;
        if (size > rest) break;
        if (memcmp(data + at, "EXIF", 4) == 0) return exif_orientation(data + at + 8, size);
        if (size + (size & 1) > rest) break;
        at += 8 + size + (size & 1);
    }
    return 1;
}

static bool read_webp(const uint8_t *data, size_t length, bool whole, int max_side, int *width, int *height,
                      unsigned char **pixels, bool *more) {
    if (!whole) {
        *more = true;
        return false;
    }
    int w = 0, h = 0;
    if (!WebPGetInfo(data, length, &w, &h) || w <= 0 || h <= 0 || (max_side > 0 && (w > max_side || h > max_side))) return false;
    int orientation = webp_orientation(data, length);
    if (pixels == NULL) {
        *width = orientation >= 5 ? h : w;
        *height = orientation >= 5 ? w : h;
        return true;
    }
    size_t size = (size_t)w * (size_t)h * 4;
    unsigned char *decoded = malloc(size);
    if (decoded == NULL || WebPDecodeRGBAInto(data, length, decoded, size, w * 4) == NULL) {
        free(decoded);
        return false;
    }
    *width = w;
    *height = h;
    *pixels = kui_picture_turn(decoded, orientation, width, height);
    return *pixels != NULL;
}
#endif

static kui_wuffs_base__image_decoder *decoder_for(const uint8_t *data, size_t length, uint32_t *format) {
    if (length >= 8 && memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0) {
        *format = WUFFS_BASE__FOURCC__PNG;
        return kui_wuffs_png__decoder__alloc_as__wuffs_base__image_decoder();
    }
    if (length >= 3 && memcmp(data, "\xff\xd8\xff", 3) == 0) {
        *format = WUFFS_BASE__FOURCC__JPEG;
        return kui_wuffs_jpeg__decoder__alloc_as__wuffs_base__image_decoder();
    }
    if (length >= 6 && (memcmp(data, "GIF87a", 6) == 0 || memcmp(data, "GIF89a", 6) == 0)) {
        *format = WUFFS_BASE__FOURCC__GIF;
        return kui_wuffs_gif__decoder__alloc_as__wuffs_base__image_decoder();
    }
    if (length >= 2 && memcmp(data, "BM", 2) == 0) {
        *format = WUFFS_BASE__FOURCC__BMP;
        return kui_wuffs_bmp__decoder__alloc_as__wuffs_base__image_decoder();
    }
    if (length >= 3 && data[0] == 'P' && (data[1] == '5' || data[1] == '6') && strchr(" \t\r\n", data[2]) != NULL) {
        *format = WUFFS_BASE__FOURCC__NPBM;
        return kui_wuffs_netpbm__decoder__alloc_as__wuffs_base__image_decoder();
    }
    return NULL;
}

/* Reads the size, and the pixels too unless `pixels` is NULL. `whole` is false for the first part of
 * a file; then `more` says that the rest is needed. */
static bool read_picture(const uint8_t *data, size_t length, bool whole, int max_side, int *width, int *height,
                         unsigned char **pixels, bool *more) {
#ifdef KUI_HAVE_WEBP
    if (length >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0)
        return read_webp(data, length, whole, max_side, width, height, pixels, more);
#endif
    uint32_t format = 0;
    kui_wuffs_base__image_decoder *decoder = decoder_for(data, length, &format);
    if (decoder == NULL) return false;
    bool done = false;
    uint8_t *work = NULL, *decoded = NULL;
    kui_wuffs_base__io_buffer source = kui_wuffs_base__ptr_u8__reader((uint8_t *)(uintptr_t)data, length, whole);
    kui_wuffs_base__image_config config = kui_wuffs_base__null_image_config();
    kui_wuffs_base__status status = kui_wuffs_base__image_decoder__decode_image_config(decoder, &config, &source);
    do {
        if (!kui_wuffs_base__status__is_ok(&status)) {
            *more = !whole;
            break;
        }
        uint32_t w = kui_wuffs_base__pixel_config__width(&config.pixcfg), h = kui_wuffs_base__pixel_config__height(&config.pixcfg);
        uint64_t count = (uint64_t)w * h;
        if (count == 0 || count > KUI_PICTURE_PIXELS || count > SIZE_MAX / 4) break;
        if (max_side > 0 && (w > (uint32_t)max_side || h > (uint32_t)max_side)) break;
        int orientation = orientation_of(data, length, format);
        *width = (int)(orientation >= 5 ? h : w);
        *height = (int)(orientation >= 5 ? w : h);
        if (pixels == NULL) {
            done = true;
            break;
        }
        uint64_t scratch = kui_wuffs_base__image_decoder__workbuf_len(decoder).max_incl;
        work = scratch < SIZE_MAX ? malloc((size_t)scratch + 1) : NULL;
        /* A GIF's frame may cover a part of the picture only. */
        decoded = calloc((size_t)count, 4);
        if (work == NULL || decoded == NULL) break;
        kui_wuffs_base__pixel_config__set(&config.pixcfg, WUFFS_BASE__PIXEL_FORMAT__RGBA_NONPREMUL, WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, w, h);
        kui_wuffs_base__pixel_buffer target = kui_wuffs_base__null_pixel_buffer();
        status = kui_wuffs_base__pixel_buffer__set_from_slice(&target, &config.pixcfg, kui_wuffs_base__make_slice_u8(decoded, (size_t)count * 4));
        if (!kui_wuffs_base__status__is_ok(&status)) break;
        status = kui_wuffs_base__image_decoder__decode_frame(decoder, &target, &source, WUFFS_BASE__PIXEL_BLEND__SRC, kui_wuffs_base__make_slice_u8(work, (size_t)scratch), NULL);
        if (!kui_wuffs_base__status__is_ok(&status)) break;
        *width = (int)w;
        *height = (int)h;
        *pixels = kui_picture_turn(decoded, orientation, width, height);
        decoded = NULL;
        done = *pixels != NULL;
    } while (0);
    free(decoded);
    free(work);
    free(decoder);
    if (!done) *width = *height = 0;
    return done;
}

unsigned char *kui_picture_decode(const void *data, size_t length, int max_side, int *width, int *height) {
    unsigned char *pixels = NULL;
    bool more = false;
    *width = *height = 0;
    return read_picture(data, length, true, max_side, width, height, &pixels, &more) ? pixels : NULL;
}

unsigned char *kui_picture_load(const char *file, int *width, int *height) {
    *width = *height = 0;
    size_t length = 0;
    void *data = file != NULL ? SDL_LoadFile(file, &length) : NULL;
    if (data == NULL) return NULL;
    unsigned char *pixels = kui_picture_decode(data, length, 0, width, height);
    SDL_free(data);
    return pixels;
}

bool kui_picture_size(const char *file, int *width, int *height) {
    *width = *height = 0;
    SDL_IOStream *stream = file != NULL ? SDL_IOFromFile(file, "rb") : NULL;
    if (stream == NULL) return false;
    unsigned char *head = malloc(KUI_PICTURE_HEAD);
    size_t length = head != NULL ? SDL_ReadIO(stream, head, KUI_PICTURE_HEAD) : 0;
    SDL_CloseIO(stream);
    bool more = false;
    bool known = read_picture(head, length, length < KUI_PICTURE_HEAD, 0, width, height, NULL, &more);
    free(head);
    if (known || !more) return known;
    void *data = SDL_LoadFile(file, &length);
    if (data == NULL) return false;
    known = read_picture(data, length, true, 0, width, height, NULL, &more);
    SDL_free(data);
    return known;
}

/* Unpacks zlib data. The tests read a PDF file back with it. */
bool kui_unpack(const void *data, size_t length, void *out, size_t capacity, size_t *written) {
    static uint8_t work[WUFFS_ZLIB__DECODER_WORKBUF_LEN_MAX_INCL_WORST_CASE];
    kui_wuffs_zlib__decoder *decoder = kui_wuffs_zlib__decoder__alloc();
    if (decoder == NULL) return false;
    kui_wuffs_base__io_buffer from = kui_wuffs_base__ptr_u8__reader((uint8_t *)(uintptr_t)data, length, true);
    kui_wuffs_base__io_buffer to = kui_wuffs_base__ptr_u8__writer(out, capacity);
    kui_wuffs_base__status status = kui_wuffs_zlib__decoder__transform_io(decoder, &to, &from, kui_wuffs_base__make_slice_u8(work, sizeof(work)));
    free(decoder);
    *written = to.meta.wi;
    return kui_wuffs_base__status__is_ok(&status);
}

/* Each new pixel is the mean of the ones it stands for. */
bool kui_picture_smaller(const char *from, const char *to, int longest) {
    int width = 0, height = 0;
    if (from == NULL || to == NULL || to[0] == '\0' || longest < 1) return false;
    unsigned char *pixels = kui_picture_load(from, &width, &height);
    if (pixels == NULL) pixels = kui_platform_decode_image(from, &width, &height);
    if (pixels == NULL) return false;
    int side = width > height ? width : height;
    int w = side <= longest ? width : (int)((int64_t)width * longest / side), h = side <= longest ? height : (int)((int64_t)height * longest / side);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    unsigned char *rgb = malloc((size_t)w * (size_t)h * 3);
    for (int y = 0; rgb != NULL && y < h; y++) {
        int top = (int)((int64_t)y * height / h), bottom = (int)(((int64_t)y + 1) * height / h);
        if (bottom <= top) bottom = top + 1;
        for (int x = 0; x < w; x++) {
            int left = (int)((int64_t)x * width / w), right = (int)(((int64_t)x + 1) * width / w);
            if (right <= left) right = left + 1;
            uint64_t sum[3] = {0}, count = (uint64_t)(bottom - top) * (uint64_t)(right - left) * 255;
            for (int v = top; v < bottom; v++) {
                const unsigned char *p = pixels + ((size_t)v * (size_t)width + (size_t)left) * 4;
                for (int u = left; u < right; u++, p += 4)
                    for (int c = 0; c < 3; c++) sum[c] += (uint64_t)p[c] * p[3] + 255u * (255u - p[3]);
            }
            for (int c = 0; c < 3; c++) rgb[((size_t)y * (size_t)w + (size_t)x) * 3 + (size_t)c] = (unsigned char)((sum[c] + count / 2) / count);
        }
    }
    free(pixels);
    bool wrote = rgb != NULL && kui_write_jpeg(to, rgb, w, h);
    free(rgb);
    return wrote;
}
