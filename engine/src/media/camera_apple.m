/* What SDL leaves open about a camera of Apple: which lens it is, how it focuses, and the system's reader of codes. */
#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#include <TargetConditionals.h>
__asm__(".linker_option \"-framework\", \"AVFoundation\"");
__asm__(".linker_option \"-framework\", \"CoreVideo\"");
__asm__(".linker_option \"-framework\", \"Vision\"");

#include "../internal.h"

#if TARGET_OS_IPHONE
/* A code on a screen is about this wide, in millimetres, and should fill this part of the picture. */
#define CODE_MM 60.0
#define CODE_PART 0.6

static AVCaptureDevice *wide_lens(const char *name) {
    AVCaptureDeviceDiscoverySession *found = [AVCaptureDeviceDiscoverySession
        discoverySessionWithDeviceTypes:@[AVCaptureDeviceTypeBuiltInWideAngleCamera]
                              mediaType:AVMediaTypeVideo position:AVCaptureDevicePositionUnspecified];
    for (AVCaptureDevice *device in found.devices)
        if (name != NULL && strcmp(device.localizedName.UTF8String, name) == 0) return device;
    return nil;
}

/* A phone has up to three lenses at its back. The long one cannot focus on what a hand holds up to it, and the
 * widest bends the picture. */
bool kui_camera_is_main(const char *name) { return wide_lens(name) != nil; }

void kui_camera_focus(const char *name, bool codes) {
    AVCaptureDevice *device = wide_lens(name);
    if (device == nil || ![device lockForConfiguration:nil]) return;
    if ([device isFocusModeSupported:AVCaptureFocusModeContinuousAutoFocus])
        device.focusMode = AVCaptureFocusModeContinuousAutoFocus;
    if ([device isExposureModeSupported:AVCaptureExposureModeContinuousAutoExposure])
        device.exposureMode = AVCaptureExposureModeContinuousAutoExposure;
    if (codes) {
        if (device.isAutoFocusRangeRestrictionSupported)
            device.autoFocusRangeRestriction = AVCaptureAutoFocusRangeRestrictionNear;
        /* Someone holds the phone so near that the code fills the picture. Newer lenses are not sharp there, and
         * with this zoom the code is as large from farther away. */
        if (@available(iOS 15.0, *)) {
            double half = device.activeFormat.videoFieldOfView * 3.14159265358979 / 360.0;
            double across = 2.0 * tan(half) * 9.0 / 16.0; /* the narrow side of the picture, at a distance of one */
            double near = across > 0.0 ? CODE_MM / CODE_PART / across : 0.0;
            double zoom = near > 0.0 ? device.minimumFocusDistance / near : 1.0;
            device.videoZoomFactor = fmin(fmax(zoom, 1.0), fmin(2.0, device.activeFormat.videoMaxZoomFactor));
        }
    }
    [device unlockForConfiguration];
}
#else
bool kui_camera_is_main(const char *name) { (void)name; return true; }
void kui_camera_focus(const char *name, bool codes) { (void)name; (void)codes; }
#endif

/* Reads the code nearest to the middle of a grey picture with the system's reader, which finds small, tilted and
 * blurred ones too. False when it found none. */
bool kui_codes_system(const unsigned char *grey, int width, int height, char *out, size_t size) {
    @autoreleasepool {
        CVPixelBufferRef picture = NULL;
        if (CVPixelBufferCreateWithBytes(NULL, (size_t)width, (size_t)height, kCVPixelFormatType_OneComponent8, (void *)grey,
                                         (size_t)width, NULL, NULL, NULL, &picture) != kCVReturnSuccess) return false;
        VNDetectBarcodesRequest *request = [VNDetectBarcodesRequest new];
        request.symbologies = @[VNBarcodeSymbologyQR];
        VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithCVPixelBuffer:picture options:@{}];
        NSString *text = nil;
        double nearest = INFINITY;
        if ([handler performRequests:@[request] error:nil]) {
            for (VNBarcodeObservation *code in request.results) {
                double x = CGRectGetMidX(code.boundingBox) - 0.5, y = CGRectGetMidY(code.boundingBox) - 0.5;
                if (code.payloadStringValue.length == 0 || x * x + y * y >= nearest) continue;
                nearest = x * x + y * y;
                text = code.payloadStringValue;
            }
        }
        CVPixelBufferRelease(picture);
        return text != nil && SDL_strlcpy(out, text.UTF8String, size) < size;
    }
}
