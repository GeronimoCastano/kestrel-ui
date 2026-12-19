#include "internal.h"
#include <SDL3/SDL.h>
#include <stdio.h>

static SDL_Camera *g_camera;
static int g_width;
static int g_height;

bool kui_camera_start(KuiApp handle, int width, int height) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL || app->headless) return false;
    if (g_camera != NULL) return true;
    if (!SDL_InitSubSystem(SDL_INIT_CAMERA)) return false;
    int count = 0;
    SDL_CameraID *ids = SDL_GetCameras(&count);
    if (ids == NULL || count == 0) {
        SDL_free(ids);
        return false;
    }
    SDL_CameraID chosen = 0;
    for (int i = 0; i < count; i++) {
        const char *name = SDL_GetCameraName(ids[i]);
        if (name != NULL && SDL_strstr(name, "FaceTime") != NULL) {
            chosen = ids[i];
            break;
        }
    }
    if (chosen == 0) chosen = ids[0];
    SDL_free(ids);
    SDL_CameraSpec spec = {0};
    spec.format = SDL_PIXELFORMAT_RGBA32;
    spec.width = width > 0 ? width : 640;
    spec.height = height > 0 ? height : 480;
    spec.framerate_numerator = 30;
    spec.framerate_denominator = 1;
    g_camera = SDL_OpenCamera(chosen, &spec);
    if (g_camera == NULL) {
        g_camera = SDL_OpenCamera(chosen, NULL);
    }
    if (g_camera == NULL) return false;
    g_width = width;
    g_height = height;
    return true;
}

bool kui_camera_active(void) {
    return g_camera != NULL;
}

bool kui_camera_update(KuiApp handle, const char *path) {
    (void)handle;
    if (g_camera == NULL || path == NULL) return false;
    if (SDL_GetCameraPermissionState(g_camera) == SDL_CAMERA_PERMISSION_STATE_DENIED) return false;
    Uint64 timestamp = 0;
    SDL_Surface *frame = SDL_AcquireCameraFrame(g_camera, &timestamp);
    if (frame == NULL) return false;
    SDL_Surface *rgba = SDL_ConvertSurface(frame, SDL_PIXELFORMAT_RGBA32);
    SDL_ReleaseCameraFrame(g_camera, frame);
    if (rgba == NULL) return false;
    bool saved = SDL_SaveBMP(rgba, path);
    SDL_DestroySurface(rgba);
    return saved;
}

void kui_camera_stop(KuiApp handle) {
    (void)handle;
    if (g_camera != NULL) {
        SDL_CloseCamera(g_camera);
        g_camera = NULL;
    }
}
