/* Pictures through Windows Imaging: WebP, HEIC, AVIF, TIFF and the others that this computer has a decoder for.
 * Windows 11 brings those for WebP and HEIC, and the Microsoft Store has them for Windows 10. */
#define COBJMACROS
#include "../internal.h"

#include <initguid.h>
#include <wincodec.h>
#include <stdlib.h>

/* What the ISO standard calls HEIF; older headers do not name it. */
static const GUID heif = {0xe1e62521, 0x6787, 0x405b, {0xa3, 0x39, 0x50, 0x07, 0x15, 0xb5, 0x76, 0x3f}};

static int orientation_of(IWICBitmapDecoder *decoder, IWICBitmapFrameDecode *frame) {
    GUID container;
    /* A HEIF decoder has turned the picture already, whatever the note of the camera says. */
    if (FAILED(IWICBitmapDecoder_GetContainerFormat(decoder, &container)) || IsEqualGUID(&container, &heif)) return 1;
    IWICMetadataQueryReader *notes = NULL;
    if (FAILED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &notes))) return 1;
    PROPVARIANT value;
    PropVariantInit(&value);
    int orientation = 1;
    if (SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(notes, L"System.Photo.Orientation", &value)) && value.vt == VT_UI2)
        orientation = value.uiVal;
    PropVariantClear(&value);
    IWICMetadataQueryReader_Release(notes);
    return orientation;
}

/* The upright size, and the pixels too unless `pixels` is NULL. */
static bool read_file(const char *path, int *width, int *height, unsigned char **pixels) {
    *width = *height = 0;
    WCHAR *name = path != NULL ? (WCHAR *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1) : NULL;
    if (name == NULL) return false;
    bool started = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)), known = false;
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapSource *picture = NULL;
    UINT w = 0, h = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory, name, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) &&
        SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &w, &h)) && w > 0 && h > 0 && w < 32768 && h < 32768) {
        int orientation = orientation_of(decoder, frame);
        if (pixels == NULL) {
            *width = (int)(orientation >= 5 ? h : w);
            *height = (int)(orientation >= 5 ? w : h);
            known = true;
        } else if ((uint64_t)w * h <= (uint64_t)1 << 28 &&
                   SUCCEEDED(WICConvertBitmapSource(&GUID_WICPixelFormat32bppRGBA, (IWICBitmapSource *)frame, &picture))) {
            unsigned char *decoded = malloc((size_t)w * h * 4);
            if (decoded != NULL && SUCCEEDED(IWICBitmapSource_CopyPixels(picture, NULL, w * 4, w * h * 4, decoded))) {
                *width = (int)w;
                *height = (int)h;
                *pixels = kui_picture_turn(decoded, orientation, width, height);
                known = *pixels != NULL;
            } else {
                free(decoded);
            }
        }
    }
    if (picture != NULL) IWICBitmapSource_Release(picture);
    if (frame != NULL) IWICBitmapFrameDecode_Release(frame);
    if (decoder != NULL) IWICBitmapDecoder_Release(decoder);
    if (factory != NULL) IWICImagingFactory_Release(factory);
    if (started) CoUninitialize();
    SDL_free(name);
    return known;
}

bool kui_platform_image_size(const char *path, int *width, int *height) { return read_file(path, width, height, NULL); }

unsigned char *kui_platform_decode_image(const char *path, int *width, int *height) {
    unsigned char *pixels = NULL;
    return read_file(path, width, height, &pixels) ? pixels : NULL;
}
